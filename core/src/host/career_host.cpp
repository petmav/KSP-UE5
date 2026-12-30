// WP-46b: see career_host.hpp.
#include "career_host.hpp"
#include "scene_hooks.hpp"
#include "science_dialog.hpp"
#include "space_objects_host.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>

#include "ksp/core/log.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/space_center.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/commnet/comm_net_vessel.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/commnet/science_transmitter.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/modules/module_data_transmitter.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/ui/space_center_screens.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/career/career.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/contracts/agents.hpp"
#include "ksp/contracts/contract_environment.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/contracts/contracts.hpp"
#include "ksp/contracts/text_gen.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/fineprint/scenario_contract_events.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/contracts.hpp"
#include "ksp/fineprint/prebuilt_spawn.hpp"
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
#include "map_host.hpp"

namespace ksp::host {
namespace {

using GE = events::GameEvents;

// RnDCommsStream as the transmitter sees it
struct RnDStream : CommNet::ICommsStream {
    std::shared_ptr<RnDCommsStream> stream;  // shared: its timeout coroutine outlives the transmitter's reference (WP-FIX-14)
    explicit RnDStream(std::shared_ptr<RnDCommsStream> s) : stream(std::move(s)) {}
    void StreamData(float dataAmount, ProtoVessel* protoVessel) override { stream->StreamData(dataAmount, protoVessel); }
};

std::vector<IScienceDataContainer*> Containers(Vessel& v) {
    std::vector<IScienceDataContainer*> out;
    for (PartModule* m : v.FindPartModulesImplementing([](PartModule& pm) { return dynamic_cast<IScienceDataContainer*>(&pm) != nullptr; }))
        out.push_back(dynamic_cast<IScienceDataContainer*>(m));
    return out;
}

// ScienceData.cs: the fields the transmitter's queue keeps
CommNet::TransmissionItem Item(const ScienceData& d) {
    CommNet::TransmissionItem item;
    item.dataAmount = d.dataAmount;
    item.triggered = d.triggered;
    item.subjectID = d.subjectID;
    item.baseTransmitValue = d.baseTransmitValue;
    item.transmitBonus = d.transmitBonus;
    item.scienceValueRatio = d.scienceValueRatio;
    item.container = d.container;
    return item;
}

// ModuleDataTransmitter as ScienceUtil sees it (IScienceDataTransmitter.cs:3): the science code and CommNet each declare the interface, and
// the module implements CommNet's
class ScienceTransmitter : public IScienceDataTransmitter {
public:
    ModuleDataTransmitter* module = nullptr;
    float DataRate() override { return module->DataRate(); }
    double DataResourceCost() override { return module->DataResourceCost(); }
    bool CanTransmit() override { return module->CanTransmit(); }
    bool IsBusy() override { return module->IsBusy(); }
    // ModuleDataTransmitter.cs:649
    void TransmitData(std::vector<std::shared_ptr<ScienceData>>& dataQueue) override {
        std::vector<CommNet::TransmissionItem> items;
        for (const std::shared_ptr<ScienceData>& d : dataQueue)
            if (d != nullptr) items.push_back(Item(*d));
        module->TransmitData(std::move(items));
    }
};

// ScienceUtil.cs:354 GetBestTransmitter without CommNet: the parts and their modules from the last
bool BestTransmitter(Vessel& v, IScienceDataTransmitter*& result) {
    static ScienceTransmitter best, candidate;
    result = nullptr;
    float score = std::numeric_limits<float>::max();
    for (size_t i = v.Parts().size(); i-- > 0;) {
        Part* part = v.Parts()[i];
        for (size_t j = part->Modules().Count(); j-- > 0;) {
            auto* module = dynamic_cast<ModuleDataTransmitter*>(part->Modules()[j]);
            if (module == nullptr || !module->CanTransmit()) continue;
            candidate.module = module;
            const float s = ScienceUtil::GetTransmitterScore(candidate);
            if (s < score) {
                score = s;
                best.module = module;
                result = &best;
            }
        }
    }
    return true;
}

// ScienceUtil.cs:354 GetBestTransmitter: with CommNet the vessel's connection chooses it (nullptr without a link)
bool SceneTransmitter(Vessel& v, IScienceDataTransmitter*& result) {
    if (!CommNet::CommNetNetwork::Initialized() || !CommNet::CommNetScenario::CommNetEnabled() || v.connection == nullptr)
        return BestTransmitter(v, result);
    static ScienceTransmitter chosen;
    result = nullptr;
    if (auto* module = dynamic_cast<ModuleDataTransmitter*>(v.connection->GetBestTransmitter())) {
        chosen.module = module;
        result = &chosen;
    }
    return true;
}

// What the transmitter asks of the flight scene (ModuleDataTransmitter.cs): the vessel's data, the stream to R&D, the way back.
void TransmitterSeams(CoroutineScheduler& scheduler) {
    TransmitterEnvironment::scheduler = &scheduler;
    ScienceEnvironment::commNetBestTransmitter = SceneTransmitter;
    // ExperimentResultDialogPage.cs:69-78: the signal bonus of a transmission, the antenna's science curve at the link's strength
    ScienceEnvironment::commNetEnabled = [] { return CommNet::CommNetScenario::CommNetEnabled() && CommNet::CommNetNetwork::Initialized(); };
    ScienceEnvironment::commNetScienceCurve = [](Vessel& v) -> std::optional<double> {
        if (v.connection == nullptr || v.connection->Comm() == nullptr || v.connection->Comm()->scienceCurve == nullptr) return std::nullopt;
        return v.connection->Comm()->scienceCurve->Evaluate(v.connection->ControlPath().signalStrength());
    };
    // ModuleDataTransmitter.cs:289-327 and queueVesselData (:336-353). KSP asks before it empties experiments that are not rerunnable
    // (they are then inoperable); no dialog is hosted, so they keep their data and the rerunnable ones are sent.
    TransmitterEnvironment::collectVesselData = [](ModuleDataTransmitter& t) -> std::optional<std::vector<CommNet::TransmissionItem>> {
        std::vector<CommNet::TransmissionItem> out;
        const Part* p = dynamic_cast<const Part*>(t.part);
        Vessel* v = p != nullptr ? p->vessel : nullptr;
        if (v == nullptr) return std::nullopt;
        const std::vector<IScienceDataContainer*> list = Containers(*v);
        const bool asks = std::any_of(list.begin(), list.end(), [](IScienceDataContainer* c) { return !c->IsRerunnable() && c->GetScienceCount() > 0; });
        for (IScienceDataContainer* c : list) {
            if (asks && !c->IsRerunnable()) continue;
            for (const std::shared_ptr<ScienceData>& d : c->GetData()) {
                if (d == nullptr) continue;
                const CommNet::TransmissionItem item = Item(*d);
                c->DumpData(d);
                out.push_back(item);
            }
        }
        return out;
    };
    // ModuleDataTransmitter.cs:384-388
    TransmitterEnvironment::createCommsStream = [](const CommNet::TransmissionItem& data, float totalData, float interval,
                                                   bool xmitIncomplete) -> std::unique_ptr<CommNet::ICommsStream> {
        if (ResearchAndDevelopment::Instance == nullptr) return nullptr;
        return std::make_unique<RnDStream>(std::make_shared<RnDCommsStream>(ResearchAndDevelopment::GetSubjectByID(data.subjectID), totalData, interval,
                                                                            f32store(fx(data.baseTransmitValue) * fx(data.transmitBonus)),
                                                                            data.scienceValueRatio, xmitIncomplete, ResearchAndDevelopment::Instance));
    };
    // ModuleDataTransmitter.cs:609-640 ReturnDataToContainer
    TransmitterEnvironment::returnData = [](ModuleDataTransmitter& t, const CommNet::TransmissionItem& data) {
        const Part* p = dynamic_cast<const Part*>(t.part);
        Vessel* v = p != nullptr ? p->vessel : nullptr;
        if (v == nullptr) return;
        for (PartModule* m : v->FindPartModulesImplementing([](PartModule& pm) { return dynamic_cast<IScienceDataContainer*>(&pm) != nullptr; }))
            if (const Part* held = dynamic_cast<const Part*>(m->part); held != nullptr && held->fields.flightID == data.container) {
                const std::shared_ptr<ScienceSubject> subject = ResearchAndDevelopment::GetSubjectByID(data.subjectID);
                dynamic_cast<IScienceDataContainer*>(m)->ReturnData(std::make_shared<ScienceData>(
                    data.dataAmount, data.scienceValueRatio, data.baseTransmitValue, data.transmitBonus, data.subjectID,
                    subject ? subject->title : std::string(), data.triggered, data.container));
                return;
            }
    };
}

// the facilities of the space center, by SpaceCenterBuilding.facilityName
const char* const kFacilities[] = {"Administration",  "AstronautComplex",       "LaunchPad",        "MissionControl",
                                   "ResearchAndDevelopment", "Runway",          "TrackingStation",  "SpaceplaneHangar",
                                   "VehicleAssemblyBuilding"};

void RegisterModules() {
    static bool done = false;
    if (done) return;
    done = true;
    RegisterCareerScenarioModules();
    SpaceObjectsHost::RegisterModules();
    RegisterContractScenarioModules();
    ScenarioModuleFactory::Register("ResearchAndDevelopment",
                                    [](const std::string&) -> std::unique_ptr<ScenarioModule> { return std::make_unique<ResearchAndDevelopment>(); });
}

struct Facility {
    std::unique_ptr<Upgradeables::UpgradeableFacility> object;  // nullptr: no prefab data for it
    SpaceCenterBuilding building;
};

}  // namespace

struct CareerHost::Impl {
    ConfigNode::NodePtr prefab, sites;
    std::vector<std::string> toRecover;  // VesselRetrieval.cs:11 IDsOfVesselsToRecover
    int recoveryFrames = 0;
    bool active = false;
    bool started = false;
    std::shared_ptr<Game> game;  // HighLogic.CurrentGame of the scene (held: a quickload replaces it before the scene ends)
    bool crewNames = false;
    ScienceDialog science;
    SpaceObjectsHost spaceObjects;  // WP-38e
    std::deque<CareerMessage> messages;
    uint32_t messageSerial = 0;
    bool writeBack = true;
    bool contracts = false;
    CelestialBody* home = nullptr;
    std::unique_ptr<GameVariables> variables;
    std::unique_ptr<SpaceCenter> spaceCenter;
    std::unique_ptr<Contracts::Agents::AgentList> agents;
    std::map<std::string, std::unique_ptr<Facility>> facilities;
    std::vector<std::string> names{std::begin(kFacilities), std::end(kFacilities)};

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
        InstallCrewNames();
        return CrewGenerator::KerbalNamesMale().has_value() || static_cast<bool>(CrewGenerator::loadTextAsset);
    }

    // WP-FIX-27: also when the data arrives, for a scene that no career host prepares (a mission's start makes its kerbals before one)
    void InstallCrewNames() const {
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
    }

    // HighLogic.LoadScene: the runner destroys its modules on this event, so the game takes their state first (the listener added last
    // runs first)
    void OnSceneLoadRequested(GameScenes) { Sync(); }

    void Sync() {
        if (started && game != nullptr && ScenarioRunner::Instance() != nullptr) game->scenarios = ScenarioRunner::GetUpdatedProtoModules();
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
        ScienceEnvironment::scheduler = &scheduler;
        TransmitterSeams(scheduler);
        InstallCareerHooks();  // WP-FIX-20
        CareerEnvironment::Current().postMessage = [this](const std::string& title, const std::string& text) {
            messages.push_back({++messageSerial, title, text});
            while (messages.size() > CareerHost::kMessagesKept) messages.pop_front();
        };

        // SpaceCenter.cs:51: latitude / longitude from the KSC's place on the home world (the recovery factor's distance)
        spaceCenter = std::make_unique<SpaceCenter>();
        spaceCenter->cb = home;
        spaceCenter->identityFrame = true;
        for (const PQSCityPrefab& p : StockPQSCities())
            if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") {
                const Vector3d radial(p.repositionRadial[0], p.repositionRadial[1], p.repositionRadial[2]);
                spaceCenter->transformPosition = [radial] { return radial; };
            }
        spaceCenter->Awake();  // SpaceCenter.Instance (/ksc, survey contracts, PQSCity)
        spaceCenter->Start();

        CareerEnvironment& c = CareerEnvironment::Current();
        c.scheduler = &scheduler;
        c.rndPresent = [] { return ResearchAndDevelopment::Instance != nullptr; };
        c.rndScience = [] { return ResearchAndDevelopment::Instance != nullptr ? ResearchAndDevelopment::Instance->Science() : 0.0f; };
        c.rndAddScience = [](float v, TransactionReasons r) {
            if (ResearchAndDevelopment::Instance != nullptr) ResearchAndDevelopment::Instance->AddScience(v, r);
        };
        c.rndCanAfford = [](float v) { return ResearchAndDevelopment::CanAfford(v); };
        c.spaceCenterBody = [this] { return home; };
        c.spaceCenterGreatCircleDistance = [this](double lat, double lon) {
            return spaceCenter->GreatCircleDistance(home->GetRelSurfaceNVector(lat, lon));
        };
        c.spaceCenterFacilities = [this] {
            std::vector<CareerEnvironment::SpaceCenterFacilityInit> out;
            for (const char* name : kFacilities)
                if (const ConfigNode* n = PrefabFacility(name))
                    out.push_back({name, "", "SpaceCenter/" + std::string(name), static_cast<int>(n->GetNodes("LEVEL").size()) - 1});
            return out;
        };
    }

    // the story and agent definitions and the contract types (GameDatabase's AGENT and STORY_DEF nodes)
    void Contracts_() {
        Contracts::ContractSystem::RegisterStockTypes();
        ksp::FinePrint::InstallAll();
        Contracts::Lite::PreBuiltShipSpawner::Install();  // WP-FIX-24: an accepted construction contract puts its vessel into the world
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

CareerHost::CareerHost() : impl_(std::make_unique<Impl>()) {}
CareerHost::~CareerHost() { End(); }

void CareerHost::SetPrefabData(const std::string& text) {
    ConfigNode::NodePtr n = ConfigNode::Parse(text);
    if (!n) throw std::runtime_error("the space center prefab data does not parse");
    impl_->prefab = std::move(n);
    impl_->InstallCrewNames();
}

bool CareerHost::Active() const { return impl_->active; }
ScienceDialog& CareerHost::Science() { return impl_->science; }
bool CareerHost::CrewNames() const { return impl_->crewNames; }

void CareerHost::Prepare(CoroutineScheduler& scheduler, const std::string& gameRoot, CelestialBody& home) {
    End();
    Impl& m = *impl_;
    Game* game = HighLogic::CurrentGame();
    if (game == nullptr) return;
    RegisterModules();
    m.active = true;
    m.home = &home;
    m.Seams(scheduler, gameRoot);
    MapRegistry::Install();  // WP-UE-71: waypoints, NavWaypoint and the contracts' orbits reach the map
    m.science.Install();
    if (GameVariables::Instance == nullptr) {
        m.variables = std::make_unique<GameVariables>();
        if (m.prefab) {
            if (const ConfigNode* curves = m.prefab->GetNode("REPUTATION_CURVES")) {
                if (const ConfigNode* a = curves->GetNode("addition")) m.variables->reputationAddition = Impl::Curve(*a);
                if (const ConfigNode* s = curves->GetNode("subtraction")) m.variables->reputationSubtraction = Impl::Curve(*s);
            }
        }
    }
    // the contract system, its types and FinePrint's progression rewards are a career game's (ContractSystem.cs:11 KSPScenario options)
    m.contracts = game->Mode == Game::Modes::CAREER;
    if (m.contracts) {
        m.Contracts_();
        m.SiteNames();
        ksp::ui::sc::InstallContractTexts();
    }
    m.crewNames = m.CrewNames();
    // WP-38e: after the contract system's seams (FinePrint::InstallAll), before the scene makes its ScenarioModules
    if (HighLogic::LoadedSceneHasPlanetarium()) m.spaceObjects.Prepare();
}

void CareerHost::Start(bool writeBack) {
    Impl& m = *impl_;
    if (!m.active || ScenarioRunner::Instance() == nullptr) return;
    Game* g = HighLogic::CurrentGame();
    if (g == nullptr) return;
    m.game = g->weak_from_this().lock();
    if (!m.game) m.game = std::shared_ptr<Game>(g, [](Game*) {});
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
    m.started = true;
    m.spaceObjects.Start();  // WP-38e: ScenarioDiscoverableObjects.Start and the comet vessels'
    m.writeBack = writeBack;
    if (writeBack) GE::onGameSceneLoadRequested.Add(&m, &Impl::OnSceneLoadRequested);
}

void CareerHost::Update() {
    if (!impl_->started || ScenarioRunner::Instance() == nullptr) return;
    ksp::Contracts::Lite::FinePrintEnvironment::RunDeferred();  // ContractSystem's coroutines of the contract parameters (SpecificVesselParameter.cs:311)
    for (const std::unique_ptr<ScenarioModule>& module : ScenarioRunner::GetLoadedModules()) {
        if (auto* p = dynamic_cast<ProgressTracking*>(module.get())) p->Update();                // ProgressTracking.cs
        if (auto* s = dynamic_cast<Strategies::StrategySystem*>(module.get())) s->Update();      // StrategySystem.cs:241
        // WP-38e: its Invoke (CheckSpecificVessels) and the tourists' departure coroutine (ScenarioContractEvents.cs:126, :142)
        if (auto* e = dynamic_cast<FinePrint::ScenarioContractEvents*>(module.get())) e->AdvanceTime(Time::deltaTime);
    }
    impl_->spaceObjects.Update();
}

const std::deque<CareerMessage>& CareerHost::Messages() const { return impl_->messages; }

void CareerHost::Sync() {
    if (impl_->writeBack) impl_->Sync();
}

void CareerHost::RequestRecovery(const std::string& vesselGuid) {
    impl_->toRecover.push_back(vesselGuid);
    impl_->recoveryFrames = 0;
}

// VesselRetrieval's Start, recoverVessels and recoverVessel (VesselRetrieval.cs:37, :58, :88)
bool CareerHost::RecoveryFrame() {
    Impl& m = *impl_;
    if (!m.started || m.toRecover.empty() || !m.game || !m.game->flightState) return false;
    if (++m.recoveryFrames <= 8) return false;  // VesselRetrieval.cs:9 KSCFrameDelay
    std::vector<std::shared_ptr<ProtoVessel>>& protos = m.game->flightState->protoVessels;
    for (const std::string& id : m.toRecover) {
        const auto it = std::find_if(protos.begin(), protos.end(), [&id](const auto& pv) { return pv->vesselID.ToString() == id; });
        if (it == protos.end()) continue;
        const std::shared_ptr<ProtoVessel> pv = *it;  // held over the event
        GE::onVesselRecovered.Fire(pv.get(), false);
        if (pv->vesselRef != nullptr) Vessel::DestroyImmediate(pv->vesselRef);
        const auto again = std::find(protos.begin(), protos.end(), pv);
        if (again != protos.end()) protos.erase(again);
    }
    m.toRecover.clear();
    m.Sync();
    return true;
}

void CareerHost::End() {
    Impl& m = *impl_;
    if (!m.active) return;
    if (m.writeBack) m.Sync();
    if (m.started && m.writeBack) GE::onGameSceneLoadRequested.Remove(&m, &Impl::OnSceneLoadRequested);
    m.spaceObjects.End();  // WP-38e
    m.writeBack = true;
    m.started = false;
    m.active = false;
    for (auto& [name, f] : m.facilities) {
        f->building.OnGameSceneChange(GameScenes::LOADINGBUFFER);  // SpaceCenterBuilding.cs:130: the destructibles' listeners go
        if (f->object) {
            f->object->UnregisterInstance();
            f->object->OnDestroy();
        }
    }
    m.facilities.clear();
    ScenarioRunner* runner = ScenarioRunner::Instance();
    if (runner != nullptr) ScenarioRunner::SetProtoModules(std::vector<std::shared_ptr<ProtoScenarioModule>>());
    m.game.reset();
    if (m.spaceCenter) m.spaceCenter->OnDestroy();
    m.spaceCenter.reset();
    m.variables.reset();
    MapRegistry::Clear();  // WP-UE-71
    m.science.Uninstall();
    ClearCareerHooks();
    ScienceEnvironment::Reset();
    TransmitterEnvironment::Reset();
    CareerEnvironment::Reset();
    if (m.contracts) {
        ksp::Contracts::Lite::FinePrintEnvironment::deferred.clear();  // the coroutines end with their ContractSystem
        Contracts::ContractRichText::provider = nullptr;
        m.agents.reset();
        Contracts::ContractDefsLite::Clear();
        ksp::Contracts::Lite::FinePrintEnvironment::siteGeneratorInfo = nullptr;
        ksp::Contracts::Lite::StringUtilities::LoadSiteGenerationInfo();
        Contracts::ContractsEnvironment::Reset();
        m.contracts = false;
    }
}

SpaceCenterBuilding* CareerHost::Building(const std::string& facilityName) {
    const auto it = impl_->facilities.find(facilityName);
    return it != impl_->facilities.end() ? &it->second->building : nullptr;
}
const std::vector<std::string>& CareerHost::FacilityNames() const { return impl_->names; }

}  // namespace ksp::host
