// WP-46a: see space_center_host.hpp.
#include "space_center_host.hpp"

#include <map>
#include <stdexcept>

#include "kspcore/kspcore_space_center.h"
#include "ksp/career/career.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/contracts/agents.hpp"
#include "ksp/contracts/contract_environment.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/contracts/contracts.hpp"
#include "ksp/contracts/text_gen.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/contracts.hpp"
#include "ksp/fineprint/utilities.hpp"
#include "ksp/kerbals/crew_generator.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/space_center/space_center_building.hpp"
#include "ksp/host/game_host.hpp"
#include "host_internal.hpp"

namespace ksp::host {
namespace {

namespace sc = ksp::ui::sc;
using GE = events::GameEvents;

// the facilities of the space center, by SpaceCenterBuilding.facilityName
const char* const kFacilities[] = {"Administration",  "AstronautComplex",       "LaunchPad",        "MissionControl",
                                   "ResearchAndDevelopment", "Runway",          "TrackingStation",  "SpaceplaneHangar",
                                   "VehicleAssemblyBuilding"};

void RegisterModules() {
    static bool done = false;
    if (done) return;
    done = true;
    RegisterCareerScenarioModules();
    RegisterContractScenarioModules();
    ScenarioModuleFactory::Register("ResearchAndDevelopment",
                                    [](const std::string&) -> std::unique_ptr<ScenarioModule> { return std::make_unique<ResearchAndDevelopment>(); });
}

struct Facility {
    std::unique_ptr<Upgradeables::UpgradeableFacility> object;  // nullptr: no prefab data for it
    SpaceCenterBuilding building;
};

}  // namespace

struct SpaceCenterHost::Impl {
    ConfigNode::NodePtr prefab, sites;
    Game* game = nullptr;
    bool crewNames = false;
    std::unique_ptr<GameVariables> variables;
    std::unique_ptr<Contracts::Agents::AgentList> agents;
    std::map<std::string, std::unique_ptr<Facility>> facilities;
    std::vector<std::string> names{std::begin(kFacilities), std::end(kFacilities)};
    sc::ActionResult last;
    int lastCommand = 0;

    const ConfigNode* PrefabFacility(const std::string& name) const {
        if (!prefab) return nullptr;
        for (const ConfigNode* n : prefab->GetNodes("FACILITY")) {
            const std::optional<std::string> id = n->GetValue("id");
            if (id && *id == "SpaceCenter/" + name) return n;
        }
        return nullptr;
    }

    static AnimationCurve Curve(const ConfigNode& node) {
        std::vector<Keyframe> keys;
        for (const std::string& k : node.GetValues("key")) {
            std::vector<float> f;
            std::string part;
            for (char c : k + " ") {
                if (c != ' ' && c != '\t') {
                    part += c;
                } else if (!part.empty()) {
                    f.push_back(ksp::dotnet::ParseSingle(part));
                    part.clear();
                }
            }
            if (f.size() < 2) throw std::runtime_error("curve key needs time and value: " + k);
            Keyframe key(f[0], f[1]);
            if (f.size() >= 4) key.inTangent = f[2], key.outTangent = f[3];
            keys.push_back(key);
        }
        return AnimationCurve(keys);
    }

    void MakeFacility(const std::string& name) {
        auto f = std::make_unique<Facility>();
        f->building.facilityName = name;
        if (const ConfigNode* n = PrefabFacility(name)) {
            auto object = std::make_unique<Upgradeables::UpgradeableFacility>();
            object->name = name;
            object->compiledId = "SpaceCenter/" + name;
            const std::vector<ConfigNode*> levels = n->GetNodes("LEVEL");
            object->UpgradeLevels().resize(levels.size());
            SpaceCenterFacility value = SpaceCenterFacility::Administration;
            for (const auto& m : ksp::dotnet::EnumTraits<SpaceCenterFacility>::members)
                if (name == m.name) value = m.value;
            for (size_t i = 0; i < levels.size(); ++i) {
                Upgradeables::UpgradeLevel& l = object->UpgradeLevels()[i];
                if (const auto v = levels[i]->GetValue("cost")) l.levelCost = ksp::dotnet::ParseSingle(*v);
                const auto prefix = levels[i]->GetValue("linePrefix");
                const auto text = levels[i]->GetValue("textBase");
                if (text)
                    l.levelStats = std::make_shared<Upgradeables::KSCFacilityLevelText>(
                        Upgradeables::KSCFacilityLevelText::CreateFromAsset(prefix ? *prefix : std::string("*"), *text, value));
            }
            object->Awake();
            object->Start();
            f->object = std::move(object);
            f->building.upgradeableFacility = f->object.get();
        }
        f->building.SetupDestructibles();
        facilities[name] = std::move(f);
    }

    // the kerbal name tables of the prefab data (the shape of the game's TextAssets); false when there are none at all
    bool CrewNames() const {
        const ConfigNode* n = prefab ? prefab->GetNode("CREW_NAMES") : nullptr;
        if (n != nullptr) {
            auto list = [n](const char* table) {
                const ConfigNode* t = n->GetNode(table);
                return t != nullptr ? t->GetValues("Element") : std::vector<std::string>();
            };
            const auto last = n->GetValue("lastName");
            CrewGenerator::SetNameTables(list("KerbalNamesMale"), list("KerbalNamesFemale"), list("KerbalSpecialNamesMale"),
                                         list("KerbalSpecialNamesFemale"), last ? std::string(*last) : std::string("Kerman"));
        }
        return CrewGenerator::KerbalNamesMale().has_value() || static_cast<bool>(CrewGenerator::loadTextAsset);
    }

    // HighLogic.LoadScene: the runner destroys its modules on this event, so the game takes their state first (the listener added last
    // runs first)
    void OnSceneLoadRequested(GameScenes) {
        if (game != nullptr && ScenarioRunner::Instance() != nullptr) game->scenarios = ScenarioRunner::GetUpdatedProtoModules();
    }

    // FinePrint's site names are a TextAsset (TextAssets/SiteGenerator/<lang>/SiteGeneratorInfo) the data does not hold: the prefab
    // data's SITE_GENERATOR node, or lists of one empty element each (names without the parts it would add)
    void SiteNames() {
        const ConfigNode* n = prefab ? prefab->GetNode("SITE_GENERATOR") : nullptr;
        if (n != nullptr) {
            sites = n->CreateCopy();
        } else {
            sites = std::make_shared<ConfigNode>("SITE_GENERATOR");
            for (const char* list : {"GreekMap", "Alphanumeric", "UniqueSites", "GenericPrefixes", "DeveloperPrefixes", "AbstractPrefixes",
                                     "AbstractSuffixes", "planetSuffixes", "LandSuffixes", "HomeSuffixes"})
                sites->AddNode(list)->AddValue("Element", "");
        }
        ksp::Contracts::Lite::FinePrintEnvironment::siteGeneratorInfo = sites.get();
        ksp::Contracts::Lite::StringUtilities::LoadSiteGenerationInfo();
    }

    void Seams(CoroutineScheduler& scheduler, const std::string& gameRoot) {
        ScienceEnvironment::getConfigNodes = [](std::string_view type) { return ProcessGameData().database.GetConfigNodes(type); };
        ScienceEnvironment::loadedParts = [] {
            std::vector<const AvailablePart*> v;
            for (const auto& p : ProcessGameData().parts.loadedParts) v.push_back(p.get());
            return v;
        };
        ScienceEnvironment::loadConfigFile = [gameRoot](const std::string& path) { return ConfigNode::Load(gameRoot + "/" + path); };
        ScienceEnvironment::fundingInstanceExists = [] { return Funding::Instance != nullptr; };
        ScienceEnvironment::rndFacilityLevel = [] {
            return ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::ResearchAndDevelopment);
        };
        // CurrencyModifierQuery(reason, 0, science, 0) through the modifiers: what they add to the science
        ScienceEnvironment::currencyEffectDelta = [](TransactionReasons reason, float science) {
            CurrencyModifierQuery q(reason, 0.0f, science, 0.0f);
            GE::Modifiers.OnCurrencyModifierQuery.Fire(&q);
            GE::Modifiers.OnCurrencyModified.Fire(&q);
            return q.GetEffectDelta(Currency::Science);
        };

        CareerEnvironment& c = CareerEnvironment::Current();
        c.scheduler = &scheduler;
        c.rndPresent = [] { return ResearchAndDevelopment::Instance != nullptr; };
        c.rndScience = [] { return ResearchAndDevelopment::Instance != nullptr ? ResearchAndDevelopment::Instance->Science() : 0.0f; };
        c.rndAddScience = [](float v, TransactionReasons r) {
            if (ResearchAndDevelopment::Instance != nullptr) ResearchAndDevelopment::Instance->AddScience(v, r);
        };
        c.rndCanAfford = [](float v) { return ResearchAndDevelopment::CanAfford(v); };
        c.spaceCenterFacilities = [this] {
            std::vector<CareerEnvironment::SpaceCenterFacilityInit> out;
            for (const char* name : kFacilities)
                if (const ConfigNode* n = PrefabFacility(name))
                    out.push_back({name, "", "SpaceCenter/" + std::string(name), static_cast<int>(n->GetNodes("LEVEL").size()) - 1});
            return out;
        };
    }

    static void RemoveSeams() {
        ScienceEnvironment::Reset();
        CareerEnvironment::Reset();
    }

    // the story and agent definitions and the contract types (GameDatabase's AGENT and STORY_DEF nodes)
    void Contracts_() {
        Contracts::ContractSystem::RegisterStockTypes();
        ksp::FinePrint::InstallAll();
        GameDatabase* db = GameDatabase::Instance();
        if (db == nullptr) throw std::runtime_error("no game database");
        // ContractDefs: the game database's Contracts node
        for (ConfigNode* n : db->GetConfigNodes("Contracts")) {
            Contracts::ContractDefsLite::Load(*n);
            break;
        }
        Contracts::TextGen::Reset();
        Contracts::TextGen::Setup();
        agents = std::make_unique<Contracts::Agents::AgentList>();
        agents->LoadAgents(db->GetConfigNodes("AGENT"));
    }
};

SpaceCenterHost::SpaceCenterHost() : impl_(std::make_unique<Impl>()) {}
SpaceCenterHost::~SpaceCenterHost() { End(); }

void SpaceCenterHost::SetPrefabData(const std::string& text) {
    ConfigNode::NodePtr n = ConfigNode::Parse(text);
    if (!n) throw std::runtime_error("the space center prefab data does not parse");
    impl_->prefab = std::move(n);
}

bool SpaceCenterHost::Active() const { return impl_->game != nullptr; }

void SpaceCenterHost::Start(Game& game, CoroutineScheduler& scheduler, const std::string& gameRoot) {
    End();
    Impl& m = *impl_;
    RegisterModules();
    m.Seams(scheduler, gameRoot);
    if (GameVariables::Instance == nullptr) {
        m.variables = std::make_unique<GameVariables>();
        if (m.prefab) {
            if (const ConfigNode* curves = m.prefab->GetNode("REPUTATION_CURVES")) {
                if (const ConfigNode* a = curves->GetNode("addition")) m.variables->reputationAddition = Impl::Curve(*a);
                if (const ConfigNode* s = curves->GetNode("subtraction")) m.variables->reputationSubtraction = Impl::Curve(*s);
            }
        }
    }
    m.Contracts_();
    m.SiteNames();
    ksp::ui::sc::InstallContractTexts();
    m.game = &game;
    // Planetarium at the space center: universal time runs on from the save's
    if (Planetarium::fetch != nullptr && game.flightState) Planetarium::fetch->time = game.flightState->universalTime;
    // the roster fills its applicant list from the name tables: without them it is left as the save has it
    m.crewNames = m.CrewNames();
    if (game.CrewRoster && m.crewNames) game.CrewRoster->Init(game);
    // What Game.Load does for the modules (Game.cs:560): the scene's ScenarioRunner takes the game's scenario modules (the flight state's vessels are not made: the
    // screens read the ProtoVessels)
    ScenarioRunner::SetProtoModules(game.scenarios);
    // the MonoBehaviour Start of the modules, which Unity calls before the first frame
    for (const std::unique_ptr<ScenarioModule>& module : ScenarioRunner::GetLoadedModules()) {
        if (auto* r = dynamic_cast<Reputation*>(module.get())) r->Start();
        if (auto* r = dynamic_cast<ResearchAndDevelopment*>(module.get())) r->Start();
        if (auto* r = dynamic_cast<ProgressTracking*>(module.get())) r->Start();
    }
    for (const char* name : kFacilities) {
        m.MakeFacility(name);
        if (Facility& f = *m.facilities[name]; f.object) f.object->RegisterInstance();
    }
    ksp::ui::sc::AdministrationOpen();
    GE::onGameSceneLoadRequested.Add(&m, &Impl::OnSceneLoadRequested);
    if (m.crewNames) ksp::ui::sc::AstronautOpen();
}

// Planetarium.cs FixedUpdate: time += fixedDeltaTime (the space center runs at warp 1); FlightState.universalTime is what is saved
void SpaceCenterHost::Advance(double dt) {
    if (!Active() || Planetarium::fetch == nullptr) return;
    Planetarium::fetch->time += dt;
    if (impl_->game->flightState) impl_->game->flightState->universalTime = Planetarium::fetch->time;
}

void SpaceCenterHost::Sync() {
    if (!Active() || ScenarioRunner::Instance() == nullptr) return;
    impl_->game->scenarios = ScenarioRunner::GetUpdatedProtoModules();
}

void SpaceCenterHost::End() {
    Impl& m = *impl_;
    if (!Active()) return;
    Sync();
    GE::onGameSceneLoadRequested.Remove(&m, &Impl::OnSceneLoadRequested);
    for (auto& [name, f] : m.facilities)
        if (f->object) {
            f->object->UnregisterInstance();
            f->object->OnDestroy();
        }
    m.facilities.clear();
    ksp::ui::sc::AdministrationClose();
    m.game = nullptr;
    ScenarioRunner::SetProtoModules(std::vector<std::shared_ptr<ProtoScenarioModule>>());
    Contracts::ContractRichText::provider = nullptr;
    m.agents.reset();
    m.variables.reset();
    Impl::RemoveSeams();
    Contracts::ContractDefsLite::Clear();
    ksp::Contracts::Lite::FinePrintEnvironment::siteGeneratorInfo = nullptr;
    ksp::Contracts::Lite::StringUtilities::LoadSiteGenerationInfo();
    Contracts::ContractsEnvironment::Reset();
}

SpaceCenterBuilding* SpaceCenterHost::Building(const std::string& facilityName) {
    const auto it = impl_->facilities.find(facilityName);
    return it != impl_->facilities.end() ? &it->second->building : nullptr;
}
const std::vector<std::string>& SpaceCenterHost::FacilityNames() const { return impl_->names; }
const sc::ActionResult& SpaceCenterHost::LastResult() const { return impl_->last; }
int SpaceCenterHost::LastCommand() const { return impl_->lastCommand; }

bool SpaceCenterHost::Command(int kind, double d0, const std::string& text) {
    if (kind < KSPCORE_CMD_RD_RESEARCH || kind > KSPCORE_CMD_FACILITY_REPAIR) return false;
    Impl& m = *impl_;
    m.lastCommand = kind;
    m.last = sc::ActionResult{};
    if (!Active()) return true;
    switch (kind) {
        case KSPCORE_CMD_RD_RESEARCH: m.last = sc::RDResearch(text); break;
        case KSPCORE_CMD_RD_PURCHASE_ALL: m.last = sc::RDPurchaseAll(text); break;
        case KSPCORE_CMD_RD_PURCHASE_PART: {
            const auto& byName = SaveEnvironment::Current().getPartInfoByName;
            const AvailablePart* ap = byName ? byName(text) : nullptr;
            if (ap != nullptr) m.last = sc::RDPurchasePart(ap->TechRequired, text);
            break;
        }
        case KSPCORE_CMD_CREW_HIRE: m.last = sc::AstronautHire(text); break;
        case KSPCORE_CMD_CREW_DISMISS: m.last = sc::AstronautDismiss(text); break;
        case KSPCORE_CMD_CONTRACT_ACCEPT: m.last = sc::MissionAccept(text); break;
        case KSPCORE_CMD_CONTRACT_DECLINE: m.last = sc::MissionDecline(text); break;
        case KSPCORE_CMD_CONTRACT_CANCEL: m.last = sc::MissionCancel(text); break;
        case KSPCORE_CMD_STRATEGY_ACTIVATE: m.last = sc::AdministrationActivate(text, static_cast<float>(d0)); break;
        case KSPCORE_CMD_STRATEGY_DEACTIVATE: m.last = sc::AdministrationDeactivate(text); break;
        case KSPCORE_CMD_FACILITY_UPGRADE:
            if (SpaceCenterBuilding* b = Building(text)) m.last = sc::FacilityUpgrade(*b);
            break;
        case KSPCORE_CMD_FACILITY_REPAIR:
            if (SpaceCenterBuilding* b = Building(text)) m.last = sc::FacilityRepair(*b);
            break;
        default: break;
    }
    return true;
}

}  // namespace ksp::host
