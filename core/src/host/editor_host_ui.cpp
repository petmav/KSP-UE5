// WP-41a: the editor scene of the game host as the shell sees it: the per-frame view, the commands, files, crew, the engineer's report and the launch
// (include/kspcore/kspcore_editor.h). C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "editor_host_state.hpp"

#include <algorithm>
#include <filesystem>
#include <limits>
#include <stdexcept>

#include "host_internal.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/editor/editor_markers.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/input/mouse.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/resources/flow_graph.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/save/upgrade_pipeline.hpp"
#include "ksp/science/science.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using events::GameEvents;
using KSP::Localization::Localizer;
using KSP::UI::Screens::CraftBrowserDialog_LoadType;

namespace {

constexpr int kRunning = 1, kAsks = 2;

Game& CurrentGame() {
    Game* g = HighLogic::CurrentGame();
    if (g == nullptr) throw std::runtime_error("no current game");
    return *g;
}

void Put(float out[3], const Vector3f& v) { out[0] = v.x, out[1] = v.y, out[2] = v.z; }
void Put(float out[4], const Color& c) { out[0] = c.r, out[1] = c.g, out[2] = c.b, out[3] = c.a; }

// one part's share of ShipConstruct.GetShipCosts (ShipConstruct.cs:791)
float PartCost(Part& p) {
    const AvailablePart* info = p.partInfo;
    float dry = f32store(fx(info->cost) + fx(p.GetModuleCosts(info->cost))), fuel = 0.0f;
    for (int i = p.Resources.Count(); i-- > 0;) {
        PartResource& r = p.Resources[static_cast<size_t>(i)];
        if (r.info == nullptr) continue;
        dry = f32store(fx(dry) - fx(r.info->unitCost()) * fx(f32store(r.maxAmount)));
        fuel = f32store(fx(fuel) + fx(r.info->unitCost()) * fx(f32store(r.amount)));
    }
    return f32store(fx(dry) + fx(fuel));
}

SpaceCenterFacility LaunchFacilityOf(EditorFacility f) {  // EngineersReport.cs:217
    return f == EditorFacility::SPH ? SpaceCenterFacility::Runway : SpaceCenterFacility::LaunchPad;
}

constexpr ControlTypes kPanelLock =  // EditorLogic.cs:939, :998
    ControlTypes::EDITOR_ICON_HOVER | ControlTypes::EDITOR_ICON_PICK | ControlTypes::EDITOR_TAB_SWITCH | ControlTypes::EDITOR_PAD_PICK_PLACE |
    ControlTypes::EDITOR_PAD_PICK_COPY | ControlTypes::EDITOR_GIZMO_TOOLS | ControlTypes::EDITOR_ROOT_REFLOW | ControlTypes::EDITOR_SYM_SNAP_UI |
    ControlTypes::EDITOR_UNDO_REDO;

}  // namespace

void EditorHost::State::Notify(const std::string& text, float duration) {
    const double d[1] = {static_cast<double>(duration)};
    svc.post(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
}

// =================================================================================================================================
// crew (EditorLogic.cs:5179-5262, CrewAssignmentDialog.cs): the dialog's manifest is ShipConstruction.ShipManifest itself here, so every MergeInto of the
// two is the identity
// =================================================================================================================================

bool EditorHost::State::PartAttached(uint32_t craftId) const {  // :5218 partIsAttached
    if (editor.ship == nullptr) return false;
    for (const Part* p : editor.ship->liveParts)
        if (p->fields.craftID == craftId) return true;
    return false;
}

bool EditorHost::State::PartExists(uint32_t craftId) const {  // :5237 partExists over Part.allParts
    for (const Part* p : editor.SceneParts())
        if (p != nullptr && !editor.IsDestroyed(p) && p->fields.craftID == craftId) return true;
    return false;
}

void EditorHost::State::SetManifest(std::shared_ptr<VesselCrewManifest> m) {
    Manifest() = std::move(m);
    ShipConstruction::ShipManifest = Manifest().get();
}

void EditorHost::State::ResetCrew(bool autoHire) {  // :5179 ResetCrewAssignment
    Game& g = CurrentGame();
    if (!g.CrewRoster || !ShipConstruction::ShipConfig) return;
    SetManifest(g.CrewRoster->DefaultCrewForVessel(*ShipConstruction::ShipConfig, nullptr, autoHire));
    GameEvents::onEditorShipCrewModified.Fire(ShipConstruction::ShipManifest);
}

void EditorHost::State::RefreshCrew() {  // :5189 RefreshCrewAssignment(ShipConfig, partExists)
    if (!ShipConstruction::ShipConfig) return;
    if (ShipConstruction::ShipManifest == nullptr) return ResetCrew(false);
    SetManifest(ShipConstruction::ShipManifest->UpdateCrewForVessel(*ShipConstruction::ShipConfig,
                                                                   [this](PartCrewManifest& m) { return PartExists(m.PartID()); }));
    GameEvents::onEditorShipCrewModified.Fire(ShipConstruction::ShipManifest);
}

void EditorHost::State::OnCrewStep(EditorCrewStep step) {
    // a manifest that somebody else set (FlightDriver's prelaunch state) has no owner here: keep a copy of its own
    if (ShipConstruction::ShipManifest != nullptr && ShipConstruction::ShipManifest != Manifest().get())
        SetManifest(VesselCrewManifest::CloneOf(*ShipConstruction::ShipManifest, false));
    switch (step) {
        case EditorCrewStep::ResetAutoHire: return ResetCrew(true);   // EditorLogic.cs:1291
        case EditorCrewStep::Reset: return ResetCrew(false);          // :759, :2362
        case EditorCrewStep::Cached:                                  // :702-721
            if (ShipConstruction::ShipManifest == nullptr ||
                ShipConstruction::ShipManifest->AnyCrewInState(ProtoCrewMember_RosterStatus::Available, true))
                ResetCrew(false);
            return;
        case EditorCrewStep::NewPod: {                                // :1295-1298
            if (ShipConstruction::ShipManifest == nullptr) return ResetCrew(true);
            const auto exists = [this](PartCrewManifest& m) { return PartExists(m.PartID()); };
            ShipConstruction::ShipManifest->Filter(exists);
            Game& g = CurrentGame();
            if (!g.CrewRoster || !ShipConstruction::ShipConfig) return;
            const auto def = g.CrewRoster->DefaultCrewForVessel(*ShipConstruction::ShipConfig, ShipConstruction::ShipManifest);
            VesselCrewManifest::MergeInto(*ShipConstruction::ShipManifest, *def, exists);
            GameEvents::onEditorShipCrewModified.Fire(ShipConstruction::ShipManifest);
            return;
        }
        case EditorCrewStep::Refresh: return RefreshCrew();           // :1789, :1973, :2800, :3113
    }
}

size_t EditorHost::Crew(const kspcore_editor_seat** out) {
    State& s = *s_;
    s.seats.clear();
    s.listText.clear();
    Game& g = CurrentGame();
    if (ShipConstruction::ShipManifest != nullptr) {
        for (const auto& pm : ShipConstruction::ShipManifest->PartManifests()) {
            uint32_t id = 0;
            for (const Part* p : s.editor.SceneParts())
                if (p != nullptr && !s.editor.IsDestroyed(p) && p->fields.craftID == pm->PartID()) id = p->instanceID;
            for (size_t i = 0; i < pm->partCrew.size(); ++i) {
                kspcore_editor_seat o{};
                o.struct_size = sizeof(o);
                o.part_id = id;
                o.part_title = s.Keep(s.listText, pm->PartInfo() != nullptr ? pm->PartInfo()->title : std::string());
                o.seat = static_cast<int32_t>(i);
                o.kerbal = s.Keep(s.listText, pm->partCrew[i]);
                std::string trait;
                if (!pm->partCrew[i].empty() && g.CrewRoster)
                    if (const auto k = (*g.CrewRoster)[pm->partCrew[i]]) trait = k->trait.value_or("");
                o.trait = s.Keep(s.listText, trait);
                o.attached = s.PartAttached(pm->PartID()) ? 1u : 0u;
                s.seats.push_back(o);
            }
        }
    }
    if (out != nullptr) *out = s.seats.data();
    return s.seats.size();
}

namespace {
// BaseCrewAssignmentDialog.CreateAvailList (BaseCrewAssignmentDialog.cs:216): the available crew, then the tourists, without the seated ones
std::vector<std::shared_ptr<ProtoCrewMember>> Unseated(KerbalRoster& roster, const VesselCrewManifest* manifest) {
    std::vector<std::shared_ptr<ProtoCrewMember>> out;
    for (const auto type : {ProtoCrewMember_KerbalType::Crew, ProtoCrewMember_KerbalType::Tourist})
        for (const auto& k : roster.Kerbals(type, {ProtoCrewMember_RosterStatus::Available}))
            if (manifest == nullptr || !manifest->Contains(k)) out.push_back(k);
    return out;
}
}  // namespace

size_t EditorHost::CrewAvailable(const kspcore_editor_kerbal** out) {
    State& s = *s_;
    s.kerbals.clear();
    Game& g = CurrentGame();
    if (g.CrewRoster) {
        for (const auto& k : Unseated(*g.CrewRoster, ShipConstruction::ShipManifest)) {
            kspcore_editor_kerbal o{};
            o.struct_size = sizeof(o);
            o.name = s.Keep(s.listText, k->name().value_or(""));
            o.trait = s.Keep(s.listText, k->trait.value_or(""));
            o.experience_level = k->experienceLevel;
            o.courage = k->courage;
            o.stupidity = k->stupidity;
            o.veteran = k->veteran ? 1u : 0u;
            o.female = k->gender() == ProtoCrewMember_Gender::Female ? 1u : 0u;
            s.kerbals.push_back(o);
        }
    }
    if (out != nullptr) *out = s.kerbals.data();
    return s.kerbals.size();
}

void EditorHost::CrewAssign(uint32_t partId, int seat, const std::string& kerbal) {
    Game& g = CurrentGame();
    VesselCrewManifest* m = ShipConstruction::ShipManifest;
    Part* p = FindPart(partId);
    if (p == nullptr) throw std::invalid_argument("no such part");
    const auto pm = m != nullptr ? m->GetPartCrewManifest(p->fields.craftID) : nullptr;
    if (!pm || seat < 0 || seat >= static_cast<int>(pm->partCrew.size())) throw std::invalid_argument("the part has no such seat");
    if (!g.CrewRoster) throw std::runtime_error("the game has no crew roster");
    const std::string sitting = pm->partCrew[static_cast<size_t>(seat)];
    if (kerbal == sitting) return;
    if (kerbal.empty()) {
        pm->RemoveCrewFromSeat(seat);
    } else {
        const auto k = (*g.CrewRoster)[kerbal];
        if (!k) throw std::invalid_argument("no such kerbal: " + kerbal);
        if (k->rosterStatus() != ProtoCrewMember_RosterStatus::Available) throw std::invalid_argument(kerbal + " is not available");
        const auto from = m->GetPartForCrew(*k);
        const int fromSeat = from ? from->GetCrewSeat(*k) : -1;
        if (from) from->RemoveCrewFromSeat(fromSeat);
        if (!sitting.empty()) pm->RemoveCrewFromSeat(seat);
        pm->AddCrewToSeat(k, seat);
        if (from && !sitting.empty()) from->AddCrewToSeat((*g.CrewRoster)[sitting], fromSeat);
    }
    GameEvents::onEditorShipCrewModified.Fire(m);  // CrewAssignmentDialog.cs: onCrewDrop -> EditorLogic.UpdateCrewManifest
}

void EditorHost::CrewAction(int action) {
    State& s = *s_;
    Game& g = CurrentGame();
    if (action == KSPCORE_EDITOR_CREW_DEFAULT) return s.ResetCrew(false);  // CrewAssignmentDialog.cs ButtonReset: the default manifest
    VesselCrewManifest* m = ShipConstruction::ShipManifest;
    if (m == nullptr || !g.CrewRoster) throw std::runtime_error("no crew manifest (the ship has no parts)");
    if (action == KSPCORE_EDITOR_CREW_CLEAR) {                             // BaseCrewAssignmentDialog.cs:407
        for (const auto& pm : m->PartManifests())
            for (size_t i = 0; i < pm->partCrew.size(); ++i)
                if (!pm->partCrew[i].empty()) pm->RemoveCrewFromSeat(static_cast<int>(i));
    } else if (action == KSPCORE_EDITOR_CREW_FILL) {                       // :383
        const auto avail = Unseated(*g.CrewRoster, m);
        size_t next = 0;
        for (const auto& pm : m->PartManifests())
            for (size_t i = 0; i < pm->partCrew.size() && next < avail.size(); ++i)
                if (pm->partCrew[i].empty()) pm->AddCrewToSeat(avail[next++], static_cast<int>(i));
    } else {
        throw std::invalid_argument("unknown crew action");
    }
    GameEvents::onEditorShipCrewModified.Fire(m);
}

// =================================================================================================================================
// limits, the engineer's report
// =================================================================================================================================

void EditorHost::State::PrepareLimits() {
    EditorLimits& lim = EditorLimits::Instance();
    lim.facilityLevel = [](SpaceCenterFacility f) { return ScenarioUpgradeableFacilities::GetFacilityLevel(f); };
    lim.partCountLimit = [](float level, bool vab) { return GameVariables::Instance->GetPartCountLimit(level, vab); };
    lim.craftSizeLimit = [](float level, bool pad) { return GameVariables::Instance->GetCraftSizeLimit(level, pad); };
    lim.craftMassLimit = [](float level, bool pad) { return static_cast<double>(GameVariables::Instance->GetCraftMassLimit(level, pad)); };
    CrewAssignmentEnvironment::activeCrewLimit = [] {
        return GameVariables::Instance->GetActiveCrewLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::AstronautComplex));
    };
    CrewAssignmentEnvironment::recruitHireCost = [](int active) { return GameVariables::Instance->GetRecruitHireCost(active); };
    CrewAssignmentEnvironment::canAfford = [](float cost) { return Funding::CanAfford(cost); };
    CrewAssignmentEnvironment::fundingPresent = [] { return Funding::Instance != nullptr; };
    CrewAssignmentEnvironment::postScreenMessage = [this](const std::string& text, float duration) { Notify(text, duration); };
}

PreFlightTests::PreFlightEnvironment& EditorHost::State::PreparePreFlight() {
    PreFlightTests::PreFlightEnvironment& e = PreFlightTests::PreFlightEnvironment::Current();
    const auto finder = e.sccFlowGraphUCFinder;
    e = PreFlightTests::PreFlightEnvironment{};
    e.sccFlowGraphUCFinder = finder;
    Game& g = CurrentGame();
    e.ship = editor.ship;
    e.rootPart = editor.RootPart();
    e.commNetEnabled = CommNet::CommNetScenario::CommNetEnabled();
    if (Funding::Instance != nullptr) e.funds = Funding::Instance->Funds();
    e.careerMode = g.Mode == Game::Modes::CAREER;
    e.roster = g.CrewRoster.get();
    e.flightState = g.flightState.get();
    e.gameCompatible = g.compatible;
    e.isSpaceCenterFacility = [this](const std::string& n) { return setup->GetSpaceCenterFacility(n) != nullptr; };
    e.facilityDamage = [this](const std::string& n) -> std::optional<float> {
        PSystemSetup::SpaceCenterFacility* f = setup->GetSpaceCenterFacility(n);
        if (f == nullptr) return std::nullopt;
        return f->GetFacilityDamage();
    };
    e.isLaunchSite = [this](const std::string& n) { return setup->GetLaunchSite(n) != nullptr; };
    e.researchAndDevelopmentPresent = ResearchAndDevelopment::Instance != nullptr;
    e.techState = [](const std::string& id) -> std::optional<PreFlightTests::PreFlightEnvironment::TechState> {
        const auto node = ResearchAndDevelopment::Instance != nullptr ? ResearchAndDevelopment::Instance->GetTechState(id) : nullptr;
        if (!node) return std::nullopt;
        PreFlightTests::PreFlightEnvironment::TechState t;
        t.available = node->state == RDTech_State::Available;
        for (const AvailablePart* p : node->partsPurchased) t.partsPurchased.push_back(p->name);
        return t;
    };
    e.isExperimentalPart = [](const AvailablePart& p) { return ResearchAndDevelopment::IsExperimentalPart(&p); };
    // FlightEVA.HatchIsObstructedMore and KerbalSeat.EditorSeatBoundsAreClear need the physics scene of the editor: unset (they pass), STATUS.md "WP-41a"
    return e;
}

void EditorHost::State::BuildConcerns() {  // EngineersReport.CreateStockDesignConcern (EngineersReport.cs:446)
    using namespace PreFlightTests;
    concerns.clear();
    const auto add = [this](auto c) { concerns.push_back(std::move(c)); };
    add(std::make_unique<RequiredIScienceDataTransmitter>());
    add(std::make_unique<ParachuteOnFirstStage>());
    add(std::make_unique<ParachuteOnEngineStage>());
    add(std::make_unique<ParachutePresent>());
    add(std::make_unique<StationHubAttachments>());
    add(std::make_unique<NonRootCmdMissaligned>());
    add(std::make_unique<DecouplerFacing>());
    add(std::make_unique<MissingCrew>());
    add(std::make_unique<DecouplersBeforeClamps>());
    add(std::make_unique<EnginesJettisonedBeforeUse>());
    add(std::make_unique<LadderPresent>());
    add(std::make_unique<DockingPortFacing>());
    add(std::make_unique<DockingPortAsDecoupler>());
    add(std::make_unique<HatchObstructed>());
    add(std::make_unique<LandingGearPresent>(EditorDriver::editorFacility));
    add(std::make_unique<NoControlSources>());
    add(std::make_unique<KerbalSeatCollision>());
    add(std::make_unique<ElectricConsumerAndNoCharge>());
    add(std::make_unique<ElectricChargeAndNoConsumer>());
    add(std::make_unique<ElectricChargeAndNoBattery>());
    add(std::make_unique<ElectricBatteryAndNoCharge>());
    add(std::make_unique<AntennaPresent>());
    if (const PartResourceLibrary* lib = PartResourceLibrary::Instance()) {
        for (const auto& def : lib->resourceDefinitions) {
            if (static_cast<int>(def->resourceFlowMode()) == 0 || def->name() == "ElectricCharge") continue;
            add(std::make_unique<ResourceContainersReachable>(def.get()));
            add(std::make_unique<ResourceConsumersReachable>(def.get()));
        }
    }
}

void EditorHost::State::TickReport() {
    if (reportDelay < 0 || --reportDelay >= 0) return;
    RunReport();
}

void EditorHost::State::RunReport() {  // EngineersReport.RunTests (EngineersReport.cs:602 in the port's reading order: runDesignConcernTests)
    failedConcerns.clear();
    if (editor.ship == nullptr) return;
    PreFlightTests::PreFlightEnvironment& e = PreparePreFlight();
    e.sccFlowGraphUCFinder = std::make_shared<RUI::Algorithms::SCCFlowGraphUCFinder>(editor.ship->liveParts);
    if (editor.ship->liveParts.empty()) return;
    for (const auto& c : concerns) {
        // ShouldTest (:668)
        const int f = static_cast<int>(c->GetEditorFacilities());
        const bool sph = EditorDriver::editorFacility == EditorFacility::SPH;
        if ((f & static_cast<int>(sph ? EditorFacilities::SPH : EditorFacilities::VAB)) == 0) continue;
        c->Test();
        if (!c->GetPreviousResult()) failedConcerns.push_back(c.get());
    }
}

size_t EditorHost::Report(const kspcore_editor_concern** out) {
    State& s = *s_;
    s.concernView.clear();
    s.concernParts.clear();
    for (PreFlightTests::IDesignConcern* c : s.failedConcerns) {
        kspcore_editor_concern o{};
        o.struct_size = sizeof(o);
        o.type = s.Keep(s.listText, c->TypeName());
        o.severity = static_cast<int32_t>(c->GetSeverity());
        o.title = s.Keep(s.listText, c->GetConcernTitle());
        o.description = s.Keep(s.listText, c->GetConcernDescription());
        std::vector<uint32_t>& ids = s.concernParts.emplace_back();
        for (const Part* p : c->GetAffectedParts())
            if (p != nullptr && !s.editor.IsDestroyed(p)) ids.push_back(p->instanceID);
        o.part_count = static_cast<uint32_t>(ids.size());
        o.part_ids = ids.data();
        s.concernView.push_back(o);
    }
    if (out != nullptr) *out = s.concernView.data();
    return s.concernView.size();
}

// =================================================================================================================================
// commands
// =================================================================================================================================

namespace {

// PartListTooltipController.cs:345 onPurchaseProceed's editor branch with :301-:333: the part and the identical parts of its tech node are
// bought, Funding pays on OnPartPurchased, and the game is saved
void PurchaseProceed(const AvailablePart& partInfo) {
    std::shared_ptr<ProtoTechNode> techState = ResearchAndDevelopment::Instance->GetTechState(partInfo.TechRequired);
    techState->partsPurchased.push_back(&partInfo);
    GameEvents::OnPartPurchased.Fire(const_cast<AvailablePart*>(&partInfo));
    std::vector<std::string> array;
    std::string item;
    for (char c : partInfo.identicalParts + ",") {
        if (c != ',') {
            item += c;
            continue;
        }
        array.push_back(item);
        item.clear();
    }
    for (size_t num = array.size(); num-- > 0;) {
        std::string name = array[num];
        std::replace(name.begin(), name.end(), '_', '.');
        const size_t first = name.find_first_not_of(" \t\r\n"), last = name.find_last_not_of(" \t\r\n");
        name = first == std::string::npos ? std::string() : name.substr(first, last - first + 1);
        AvailablePart* other = const_cast<AvailablePart*>(ProcessGameData().parts.getPartInfoByName(name));
        if (other != nullptr && other->TechRequired == partInfo.TechRequired) {
            other->costsFunds = false;
            techState->partsPurchased.push_back(other);
            GameEvents::OnPartPurchased.Fire(other);
            other->costsFunds = true;
        }
    }
}

}  // namespace

void EditorHost::PurchasePart(const std::string& partName) {
    State& s = *s_;
    const AvailablePart* info = ProcessGameData().parts.getPartInfoByName(partName);
    if (info == nullptr) throw std::invalid_argument("no such part: " + partName);
    const kspcore_part_purchase offer = PartPurchase(partName);
    if (!offer.required || ResearchAndDevelopment::Instance == nullptr) return;
    if (!offer.affordable) return s.Notify(Localizer::Format("#autoLOC_7003246"), 3.0f);  // PartListTooltip.cs:795
    s.PreparePreFlight();
    PreFlightTests::FacilityOperational rnd("RnD", "Research & Development");  // PartListTooltipController.cs:345
    if (!rnd.Test()) return s.Notify(rnd.GetWarningDescription(), 5.0f);
    PurchaseProceed(*info);
    GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
}

void EditorHost::ShownCategory(int group, const std::string& name) {
    s_->editor.partListGroup = group;
    s_->editor.partListCategory = name;
}

void EditorHost::Command(const kspcore_command& c) {
    State& s = *s_;
    EditorLogic& e = s.editor;
    const std::string text = c.text != nullptr ? c.text : "";
    switch (c.kind) {
        case KSPCORE_CMD_EDITOR_PART_ICON: {  // EditorPartIcon.SpawnPart (KSP/UI/Screens/EditorPartIcon.cs:463)
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_ICON_PICK)) return;
            const AvailablePart* info = ProcessGameData().parts.getPartInfoByName(text);
            if (info == nullptr) throw std::invalid_argument("no such part: " + text);
            const bool podSelect = e.fsm.CurrentState() == &e.st_podSelect;
            if (podSelect && !EditorPartCatalog::RootPartsOnly(*info)) return;  // the icon is grey
            if (!ResearchAndDevelopment::PartModelPurchased(info)) return;      // grey: #autoLOC_6002378
            return e.OnPartListIconTap(*info);
        }
        case KSPCORE_CMD_EDITOR_LIST_CLICK: return e.OnPartListBackgroundTap();
        case KSPCORE_CMD_EDITOR_MODE:
            if (c.i0 < 0 || c.i0 > 3) throw std::invalid_argument("unknown construction mode");
            return e.toolsSetMode(static_cast<ConstructionMode>(c.i0));
        case KSPCORE_CMD_EDITOR_SYMMETRY:
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_SYM_SNAP_UI)) return;
            return e.symButton(c.i0 == 1 ? EditorLogic::SymButton::Right : c.i0 == 2 ? EditorLogic::SymButton::Middle : EditorLogic::SymButton::Left);
        case KSPCORE_CMD_EDITOR_SYMMETRY_SPACE:  // EditorLogic.cs:1157: the coordinate frame exists for the radial method only
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_SYM_SNAP_UI)) return;
            if (e.symmetryMethod == SymmetryMethod::Radial) e.ToggleSymmetryCoordSpace();
            return;
        case KSPCORE_CMD_EDITOR_ANGLE_SNAP:
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_SYM_SNAP_UI)) return;
            return e.snapButton();
        case KSPCORE_CMD_EDITOR_UNDO:
        case KSPCORE_CMD_EDITOR_REDO:
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_UNDO_REDO)) return;
            return e.RestoreState(c.kind == KSPCORE_CMD_EDITOR_UNDO ? -1 : 1);
        case KSPCORE_CMD_EDITOR_SHIP_NAME: {     // EditorLogic.cs:4064 onShipNameFieldSubmit, :4074 onShipNameFieldValueChanged
            std::string name = text;
            const int limit = GameSettings::VAB_CRAFTNAME_CHAR_LIMIT;
            if (static_cast<int>(name.size()) > limit) {
                size_t cut = static_cast<size_t>(limit);
                while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0u) == 0x80u) --cut;   // not inside a UTF-8 sequence
                name.resize(cut);
                s.Notify(Localizer::Format("#autoLOC_6003111", {std::to_string(limit)}), 2.0f);
            }
            if (name.empty())
                InputLockManager::SetControlLock(ControlTypes::EDITOR_SAVE, "EmptyName");
            else
                InputLockManager::RemoveControlLock("EmptyName");
            e.shipNameField = name;
            if (e.ship != nullptr) e.ship->shipName = name;
            return;
        }
        case KSPCORE_CMD_EDITOR_DESCRIPTION: e.shipDescriptionField = text; return;
        case KSPCORE_CMD_EDITOR_COM_MARKER:  // EditorVesselOverlays.ToggleCoM (EditorVesselOverlays.cs:117)
            if (e.ship != nullptr && !e.ship->Parts().empty()) e.comMarkerShown = !e.comMarkerShown;
            return;
        case KSPCORE_CMD_EDITOR_FLAG: e.FlagURL = text; return;
        case KSPCORE_CMD_EDITOR_SCREEN: {        // EditorLogic.cs:864-1000 SelectPanel*
            if (c.i0 < 0 || c.i0 > 3) throw std::invalid_argument("unknown editor screen");
            const EditorScreen screen = static_cast<EditorScreen>(c.i0);
            const bool holding = e.SelectedPart() != nullptr && e.EditorConstructionMode() == ConstructionMode::Place;
            if (screen == EditorScreen::Actions || screen == EditorScreen::Crew) {
                if (holding || e.ship == nullptr || e.ship->liveParts.empty()) return;
                if (screen == EditorScreen::Actions && GameVariables::Instance != nullptr) {  // :645 the button is hidden until unlocked
                    const SpaceCenterFacility f = EditorEnumExtensions::ToFacility(EditorDriver::editorFacility);
                    if (!GameVariables::Instance->UnlockedActionGroupsStock(ScenarioUpgradeableFacilities::GetFacilityLevel(f),
                                                                            f == SpaceCenterFacility::VehicleAssemblyBuilding))
                        return;
                }
                e.toolsSetMode(ConstructionMode::Place);
                InputLockManager::SetControlLock(kPanelLock, "Editor_outOfPartMode");
            } else if (screen == EditorScreen::Cargo) {
                InputLockManager::SetControlLock(ControlTypes::EDITOR_ICON_HOVER | ControlTypes::EDITOR_TAB_SWITCH | ControlTypes::EDITOR_PAD_PICK_COPY,
                                                 "Editor_outOfPartMode");
            } else {
                InputLockManager::RemoveControlLock("Editor_outOfPartMode");
            }
            e.editorScreen = screen;
            s.vehicle.reset();  // WP-40d: entering or leaving the action group panel starts with nothing selected
            GameEvents::onEditorScreenChange.Fire(screen);
            return;
        }
        case KSPCORE_CMD_EDITOR_LAUNCH_SITE:
            if (!EditorDriver::ValidLaunchSite(text)) throw std::invalid_argument("not a valid launch site: " + text);
            EditorDriver::setLaunchSite(text);
            s.launchSiteName = text;
            return;
        case KSPCORE_CMD_EDITOR_TEXT_FOCUS: s.input.textFocus = c.i0 != 0; return;
        case KSPCORE_CMD_EDITOR_STAGE_ADD:
        case KSPCORE_CMD_EDITOR_STAGE_REMOVE: {
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_EDIT_STAGES)) return;
            const auto stages = s.stageManager->Stages();
            if (c.i0 < 0 || c.i0 >= static_cast<int>(stages.size())) throw std::invalid_argument("no such stage");
            if (c.kind == KSPCORE_CMD_EDITOR_STAGE_ADD) return stages[static_cast<size_t>(c.i0)]->AddStageAfter();   // StageGroup.cs:632
            return stages[static_cast<size_t>(c.i0)]->Delete();                                                    // :619 (an empty stage only)
        }
        case KSPCORE_CMD_EDITOR_STAGE_MOVE_PART: {  // StageIcon.OnEndDrag (KSP/UI/Screens/StageIcon.cs:556) with the icon's whole symmetry group
            if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_EDIT_STAGES)) return;
            Part* p = FindPart(static_cast<uint32_t>(c.i0));
            StageIcon* icon = p != nullptr ? s.stageManager->IconOf(p) : nullptr;
            const auto stages = s.stageManager->Stages();
            if (icon == nullptr) throw std::invalid_argument("the part has no stage icon");
            if (c.i1 < 0 || c.i1 >= static_cast<int>(stages.size())) throw std::invalid_argument("no such stage");
            if (icon->groupLead != nullptr) icon = icon->groupLead;
            StageGroup* from = icon->stage;
            StageGroup* to = stages[static_cast<size_t>(c.i1)];
            if (from == nullptr || from == to) return;
            const int at = static_cast<int>(to->Icons().size());
            if (icon->isSymmetryCounterPart() && !icon->groupedIcons.empty()) {
                std::vector<StageIcon*> selected{icon};
                for (StageIcon* g : icon->groupedIcons)
                    if (g != icon) selected.push_back(g);
                to->MoveIconsInto(from, icon, selected, nullptr, {}, at, -1);
            } else {
                from->RemoveIcon(icon, false);
                to->AddIconAt(icon, at, -1);
                icon->SetManualStageOffset(icon->stage->inverseStageIndex);
            }
            from->UpdateInStageIndexes();
            to->UpdateInStageIndexes();
            if (from->Icons().empty())
                s.stageManager->SortIcons(false);
            else
                StageManager::SetSeparationIndices();
            GameEvents::StageManager::OnGUIStageSequenceModified.Fire();
            return;
        }
        case KSPCORE_CMD_EDITOR_PURCHASE_PART: return PurchasePart(text);  // WP-46c
        default: return VehicleCommand(c);  // WP-40d
    }
}

// =================================================================================================================================
// files, leaving, launch
// =================================================================================================================================

kspcore_part_purchase EditorHost::PartPurchase(const std::string& partName) {  // PartListTooltip.cs:234
    const AvailablePart* info = ProcessGameData().parts.getPartInfoByName(partName);
    if (info == nullptr) throw std::invalid_argument("no such part: " + partName);
    kspcore_part_purchase o{};
    o.entry_cost = static_cast<float>(info->entryCost);
    o.button_text = "";
    o.required = !ResearchAndDevelopment::PartModelPurchased(info) && ResearchAndDevelopment::PartTechAvailable(info) ? 1 : 0;
    if (!o.required) return o;
    CurrencyModifierQuery query = CurrencyModifierQuery::RunQuery(TransactionReasons::RnDPartPurchase, static_cast<float>(-info->entryCost), 0.0f, 0.0f);
    static thread_local std::string text;
    text = Localizer::Format("#autoLOC_7003265", {query.GetCostLine()});
    o.button_text = text.c_str();
    o.affordable = query.CanAfford() ? 1 : 0;
    return o;
}

int EditorHost::Exit(bool discard) {  // EditorLogic.exitEditor (EditorLogic.cs:4546)
    State& s = *s_;
    Game& g = CurrentGame();
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_EXIT)) throw std::runtime_error("leaving is locked");
    if (g.Mode == Game::Modes::SCENARIO_NON_RESUMABLE) {
        HighLogic::LoadScene(GameScenes::MAINMENU);
        return kRunning;
    }
    EditorLogic& e = s.editor;
    if (!discard && e.ship != nullptr && e.undoIndexAtLastSave != e.UndoLevel() && !e.ship->liveParts.empty()) return kAsks;  // :4582
    // onExitConfirm (:4601)
    if (e.ship != nullptr) ShipConstruction::CreateBackup(*e.ship);
    EditorDriver::saveselectedLaunchSite();
    GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
    const auto& p = g.Parameters->Editor;
    if (!p.CanLeaveToSpaceCenter && p.CanLeaveToMainMenu)
        HighLogic::LoadScene(GameScenes::MAINMENU);
    else if (p.CanLeaveToSpaceCenter)
        HighLogic::LoadScene(GameScenes::SPACECENTER);
    else
        throw std::runtime_error("the game's parameters allow no way out of the editor");
    return kRunning;
}

int EditorHost::NewShip(bool discard) {  // EditorLogic.cs:4023
    State& s = *s_;
    EditorLogic& e = s.editor;
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_NEW)) throw std::runtime_error("a new ship is locked");
    e.toolsSetMode(ConstructionMode::Place);
    if (!discard && e.ship != nullptr && e.undoIndexAtLastSave != e.UndoLevel() && !e.ship->liveParts.empty()) return kAsks;
    EditorDriver::StartupBehaviour = EditorDriver::StartupBehaviours::START_CLEAN;
    e.OnNewShipConfirm();
    return kRunning;
}

void EditorHost::LoadCraft(const std::string& path, bool merge) {
    State& s = *s_;
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_LOAD)) throw std::runtime_error("loading is locked");
    std::error_code ec;
    if (!fs::exists(fs::path(path), ec)) throw std::invalid_argument("no such craft file: " + path);
    ConfigNode::NodePtr craft = ConfigNode::Load(path), upgraded;
    if (!craft) throw std::runtime_error("cannot read the craft file: " + path);
    // CraftBrowserDialog.pipeSelectedItem (CraftBrowserDialog.cs:1387): KSP writes the upgraded node over the player's file and loads that file. The host
    // loads the upgraded node itself (EditorLogic.cs:4804, the variant for a node), so that no craft file changes by being opened.
    KSPUpgradePipeline::Process(craft, fs::path(path).stem().string(), SaveUpgradePipeline::LoadContext::Craft,
                                [&](const ConfigNode::NodePtr& n) { upgraded = n; }, [](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
    if (!upgraded) throw std::runtime_error("the craft failed the upgrade pipeline: " + path);
    std::string why;
    if (!ShipConstruction::IsCompatible(upgraded.get(), &why)) throw std::runtime_error("the craft cannot be loaded: " + why);
    // KSP lets the player press Load and then says "Loading Failed" (ShipConstruct.cs:551-555) over an emptied editor; here the ship stays as it was
    if (const std::string missing = UnusablePartsMessage(*upgraded); !missing.empty()) {
        const std::string text = Localizer::Format("#autoLOC_6002426") + ": " + missing;
        log::Error(text);
        throw std::runtime_error(text);
    }
    s.editor.toolsSetMode(ConstructionMode::Place);  // :4752
    s.editor.ShipToLoadSelected(upgraded, merge ? CraftBrowserDialog_LoadType::Merge : CraftBrowserDialog_LoadType::Normal);
}

bool EditorHost::State::SaveWouldOverwrite() const {  // EditorLogic.saveShip (EditorLogic.cs:4448-4456)
    std::string name = KSPUtil::SanitizeString(editor.shipNameField, '_', false);
    if (name.empty()) name = Localizer::Format("#autoLOC_900530");
    std::error_code ec;
    return name != KSPUtil::SanitizeString(editor.vesselNameAtLastSave, '_', false) && fs::exists(fs::path(ShipConstruction::GetSavePath(name)), ec);
}

int EditorHost::Save(bool overwrite) {
    State& s = *s_;
    EditorLogic& e = s.editor;
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_SAVE)) throw std::runtime_error("saving is locked (an empty name, or the game's parameters)");
    if (e.ship == nullptr || e.ship->liveParts.empty()) throw std::runtime_error("there is no ship to save");
    if (!overwrite && s.SaveWouldOverwrite()) return kAsks;
    // onSaveConfirm (:4517)
    ShipConstruct& ship = *e.ship;
    if (e.shipNameField != e.vesselNameAtLastSave) ship.steamPublishedFileId = 0;
    ship.shipName = e.shipNameField;
    ship.shipDescription = e.shipDescriptionField;
    ship.missionFlag = e.FlagURL;
    ShipConstruction::CreateBackup(ship);
    e.undoIndexAtLastSave = e.UndoLevel();
    e.vesselNameAtLastSave = ship.shipName;
    // SaveShipToPath returns the directory (ShipConstruction.cs:139); the shell gets the file
    const std::string folder = ShipConstruction::SaveShipToPath(e.shipNameField, EditorDriver::DefaultCraftSavePath);
    if (folder.empty()) throw std::runtime_error("the craft was not saved (see the log)");
    s.savedPath = folder + "/" + KSPUtil::SanitizeString(e.shipNameField, '_', true) + ".craft";
    return kRunning;
}

const std::string& EditorHost::SavedPath() const { return s_->savedPath; }

int EditorHost::Launch(const std::string& site) {  // EditorLogic.launchVessel (EditorLogic.cs:4855)
    State& s = *s_;
    EditorLogic& e = s.editor;
    Game& g = CurrentGame();
    if (!InputLockManager::IsUnlocked(ControlTypes::EDITOR_LAUNCH)) throw std::runtime_error("launching is locked");
    if (e.ship == nullptr || e.ship->liveParts.empty()) throw std::runtime_error("there is no ship to launch");
    if (s.launchStep != State::LaunchStep::None || s.check) throw std::runtime_error("a launch is under way");
    if (!site.empty()) s.launchSiteName = site;
    if (!EditorDriver::ValidLaunchSite(s.launchSiteName)) EditorDriver::setDefaultLaunchSite();
    if (g.Mode == Game::Modes::SCENARIO_NON_RESUMABLE) {
        HighLogic::LoadScene(GameScenes::MAINMENU);
        return kRunning;
    }
    e.ship->shipName = e.shipNameField;
    e.ship->shipDescription = e.shipDescriptionField;
    e.ship->missionFlag = e.FlagURL;
    ShipConstruction::CreateBackup(*e.ship);
    // Lock(lockLoad, lockExit, lockSave) (:5300)
    InputLockManager::SetControlLock(ControlTypes::EDITOR_LOCK | ControlTypes::EDITOR_NEW | ControlTypes::EDITOR_LAUNCH | ControlTypes::EDITOR_EDIT_STAGES |
                                         ControlTypes::EDITOR_LOAD | ControlTypes::EDITOR_EXIT | ControlTypes::EDITOR_SAVE,
                                     "EditorLogic_launchSequence");
    try {
        s.savedCraftPath = ShipConstruction::SaveShip(*e.ship, KSPUtil::SanitizeString(Localizer::Format("#autoLOC_123938"), '_', true));  // autoShipName
        if (s.savedCraftPath.empty()) throw std::runtime_error("the craft was not saved (see the log)");  // no launch of an older file
        if (ShipConstruction::ShipManifest != nullptr) {
            s.SetManifest(ShipConstruction::ShipManifest->UpdateCrewForVessel(*ShipConstruction::ShipConfig,
                                                                             [&s](PartCrewManifest& m) { return s.PartAttached(m.PartID()); }));
            GameEvents::onEditorShipCrewModified.Fire(ShipConstruction::ShipManifest);
        } else {
            s.SetManifest(g.CrewRoster->DefaultCrewForVessel(*ShipConstruction::ShipConfig));
        }
        s.PreparePreFlight();
        e.proceedWithVesselLaunch = [&s] { s.launchStep = State::LaunchStep::Proceed, s.launchDelay = 1; };
        e.abortLaunch = [&s] { s.launchStep = State::LaunchStep::Abort, s.launchDelay = 1; };
        s.check = e.GetStockPreFlightCheck(s.launchSiteName);
        s.check->showWrongVesselTypeConfirmation = &GameSettings::SHOW_WRONG_VESSEL_TYPE_CONFIRMATION;
        s.check->RunTests();
        ShipConstruction::ClearBackups();
    } catch (...) {
        s.check.reset();
        InputLockManager::RemoveControlLock("EditorLogic_launchSequence");
        throw;
    }
    if (s.launchStep == State::LaunchStep::None) return kAsks;
    s.check.reset();
    return kRunning;
}

bool EditorHost::CheckGet(kspcore_editor_check& out) {
    State& s = *s_;
    if (!s.check || s.check->failedTest == nullptr) return false;
    PreFlightTests::IPreFlightTest& t = *s.check->failedTest;
    const std::optional<std::string> proceed = t.GetProceedOption();
    const std::string text[5] = {t.TypeName(), t.GetWarningTitle(), t.GetWarningDescription(), proceed.value_or(""), t.GetAbortOption()};
    for (int i = 0; i < 5; ++i) s.checkText[i] = text[i];
    out.type = s.checkText[0].c_str();
    out.title = s.checkText[1].c_str();
    out.description = s.checkText[2].c_str();
    out.proceed = proceed ? s.checkText[3].c_str() : nullptr;
    out.abort = s.checkText[4].c_str();
    return true;
}

int EditorHost::CheckAnswer(bool proceed) {
    State& s = *s_;
    if (!s.check || s.check->failedTest == nullptr) throw std::runtime_error("no pre-flight check waits for an answer");
    if (proceed && !s.check->failedTest->GetProceedOption()) throw std::runtime_error("this check has no way to proceed");
    if (proceed)
        s.check->Proceed();
    else
        s.check->Abort();
    if (s.launchStep == State::LaunchStep::None) return kAsks;
    s.check.reset();
    return kRunning;
}

// proceedWithVesselLaunch / goForLaunch / DelayedAbort (EditorLogic.cs:5126-5177): one frame after the checks
void EditorHost::State::TickLaunch() {
    if (launchStep == LaunchStep::None || launchDelay-- > 0) return;
    const LaunchStep step = launchStep;
    launchStep = LaunchStep::None;
    InputLockManager::RemoveControlLock("EditorLogic_launchSequence");
    if (step == LaunchStep::Abort) return;
    Game& g = CurrentGame();
    if (g.flightState)
        for (ProtoVessel* v : ShipConstruction::FindVesselsLandedAt(g.flightState.get(), launchSiteName))
            ShipConstruction::RecoverVesselFromFlight(*v, *g.flightState);
    EditorDriver::saveselectedLaunchSite();
    FlightDriver::StartWithNewLaunch(savedCraftPath, editor.FlagURL, launchSiteName, ShipConstruction::ShipManifest);
}

// =================================================================================================================================
// the view
// =================================================================================================================================

const kspcore_editor_view* EditorHost::View() {
    if (!s_->started || s_->serial == 0) return nullptr;
    s_->BuildView();
    return &s_->view;
}

void EditorHost::State::BuildView() {
    EditorLogic& e = editor;
    viewText.clear();
    viewParts.clear();
    viewNodes.clear();
    viewHandles.clear();
    viewSites.clear();
    view = kspcore_editor_view{};
    view.struct_size = sizeof(view);
    view.valid = 1;
    view.facility = static_cast<int32_t>(EditorDriver::editorFacility);
    view.screen = static_cast<int32_t>(e.editorScreen);
    view.mode = static_cast<int32_t>(e.toolsConstructionMode);
    view.state = Keep(viewText, e.fsm.currentStateName);
    view.ship_name = Keep(viewText, e.shipNameField);
    view.ship_description = Keep(viewText, e.shipDescriptionField);
    view.flag_url = Keep(viewText, e.FlagURL);
    ShipConstruct* ship = e.ship;
    const bool any = ship != nullptr && !ship->liveParts.empty();
    view.part_count = ship != nullptr ? static_cast<uint32_t>(ship->liveParts.size()) : 0u;
    const auto id = [&](const Part* p) { return p != nullptr && !e.IsDestroyed(p) ? p->instanceID : 0u; };
    Part* root = e.RootPart();
    view.root_id = id(root);
    view.selected_id = id(e.SelectedPart());
    Part* hover = Mouse::HoveredPart;
    view.hovered_id = id(hover);

    // the attachment
    view.held = e.fsm.CurrentState() == &e.st_place && view.selected_id != 0 ? 1u : 0u;
    if (view.held != 0u) {
        const Attachment& a = e.CurrentAttachment();
        bool possible = a.possible;
        if (!e.SelectedPart()->symmetryCounterparts.empty())
            for (const Attachment& c : e.PartAttachments()) possible = possible && c.possible;
        view.attach_possible = possible ? 1u : 0u;
        view.attach_parent_id = id(a.potentialParent);
        view.attach_mode = static_cast<int32_t>(a.mode);
    }
    view.symmetry_count = e.symmetryMode + 1;
    view.symmetry_method = static_cast<int32_t>(e.symmetryMethod);
    view.symmetry_space = static_cast<int32_t>(e.symmetryCoordSpace);
    view.angle_snap = GameSettings::VAB_USE_ANGLE_SNAP ? 1u : 0u;
    view.snap_angle = GameSettings::Editor_fineTweak->GetKey() ? e.srfAttachAngleSnapFine : e.srfAttachAngleSnap;

    view.undo_level = e.UndoLevel();
    view.undo_count = static_cast<int32_t>(ShipConstruction::backups.size());
    const bool undoFree = InputLockManager::IsUnlocked(ControlTypes::EDITOR_UNDO_REDO);
    view.can_undo = undoFree && view.undo_level > 1 ? 1u : 0u;  // RestoreState (EditorLogic.cs:2771): levels 1..backups.Count
    view.can_redo = undoFree && view.undo_level < view.undo_count ? 1u : 0u;
    view.unsaved_changes = e.undoIndexAtLastSave != e.UndoLevel() && any ? 1u : 0u;
    view.can_save = InputLockManager::IsUnlocked(ControlTypes::EDITOR_SAVE) ? 1u : 0u;      // UpdateUI (:5276)
    view.can_launch = InputLockManager::IsUnlocked(ControlTypes::EDITOR_LAUNCH) ? 1u : 0u;
    view.can_new = InputLockManager::IsUnlocked(ControlTypes::EDITOR_NEW) ? 1u : 0u;
    view.can_load = InputLockManager::IsUnlocked(ControlTypes::EDITOR_LOAD) ? 1u : 0u;
    view.can_exit = InputLockManager::IsUnlocked(ControlTypes::EDITOR_EXIT) ? 1u : 0u;

    // EngineersReport.UpdateCratStats (EngineersReport.cs:614)
    const EditorFacility facility = EditorDriver::editorFacility;
    const SpaceCenterFacility pad = LaunchFacilityOf(facility);
    GameVariables& gv = *GameVariables::Instance;
    view.part_limit = gv.GetPartCountLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(EditorEnumExtensions::ToFacility(facility)), facility == EditorFacility::VAB);
    const float padLevel = ScenarioUpgradeableFacilities::GetFacilityLevel(pad);
    const float massLimit = gv.GetCraftMassLimit(padLevel, pad == SpaceCenterFacility::LaunchPad);
    view.mass_limit = massLimit < std::numeric_limits<float>::max() ? static_cast<double>(massLimit) : std::numeric_limits<double>::max();
    const Vector3f sizeLimit = gv.GetCraftSizeLimit(padLevel, pad == SpaceCenterFacility::LaunchPad);
    Put(view.size_limit, sizeLimit);
    Vector3f size{};
    float totalMass = 0.0f;
    if (any) {
        float dry = 0.0f, fuel = 0.0f;
        view.cost = static_cast<double>(ship->GetShipCosts(dry, fuel, ShipConstruction::ShipManifest));
        view.cost_dry = static_cast<double>(dry);
        view.cost_fuel = static_cast<double>(fuel);
        ship->GetShipMass(dry, fuel, ShipConstruction::ShipManifest);
        view.mass_dry = static_cast<double>(dry);
        view.mass_fuel = static_cast<double>(fuel);
        totalMass = ship->GetTotalMass();
        view.mass = static_cast<double>(totalMass);
        PlaceRendererBounds();
        size = ShipConstruction::CalculateCraftSize(*ship);
        for (Part* p : ship->liveParts) UpdatePartMass(*p);  // GetShipMass runs Part.UpdateMass, which forgets the crew until the next FixedUpdate
    }
    Put(view.size, size);
    view.limits_ok = static_cast<int>(view.part_count) <= view.part_limit && totalMass <= massLimit && size.x <= sizeLimit.x && size.y <= sizeLimit.y && size.z <= sizeLimit.z ? 1u : 0u;
    view.funds = Funding::Instance != nullptr ? Funding::Instance->Funds() : -1.0;

    // the parts, in the snapshot's order
    const HighlighterColors& hc = GameSettings::highlighterColors;
    const bool rootTool = !e.rootCandidates.empty();
    for (Part* p : alive) {
        kspcore_editor_part o{};
        o.struct_size = sizeof(o);
        o.id = p->instanceID;
        o.parent_id = id(p->parent);
        o.name = Keep(viewText, p->partInfo != nullptr ? p->partInfo->name : std::string());
        const bool held = view.held != 0u && Held(p), inShip = InShip(p) && !held;
        const bool candidate = rootTool && std::find(e.rootCandidates.begin(), e.rootCandidates.end(), p) != e.rootCandidates.end();
        o.flags = (inShip ? KSPCORE_EDITOR_PART_IN_SHIP : 0u) | (p == root ? KSPCORE_EDITOR_PART_ROOT : 0u) | (held ? KSPCORE_EDITOR_PART_HELD : 0u) |
                  (p == e.SelectedPart() ? KSPCORE_EDITOR_PART_SELECTED : 0u) | (!inShip && !held ? KSPCORE_EDITOR_PART_DETACHED : 0u) |
                  (!p->symmetryCounterparts.empty() ? KSPCORE_EDITOR_PART_SYMMETRY_COPY : 0u) | (candidate ? KSPCORE_EDITOR_PART_ROOT_CANDIDATE : 0u) |
                  (p == hover ? KSPCORE_EDITOR_PART_HOVERED : 0u) | (pick->IsFixture(*p) ? KSPCORE_EDITOR_PART_FIXTURE_COLLIDER : 0u);
        o.opacity = 1.0f;
        if (const auto it = paint.find(p); it != paint.end()) {
            o.opacity = it->second.opacity;
            if (it->second.lit) Put(o.highlight, it->second.color);
        }
        if (candidate)
            Put(o.highlight, p == hover ? hc.colorPartRootToolHover : hc.colorPartRootToolHighlight);  // PartSelector.cs:31
        else if (hover != nullptr && view.held == 0u) {
            // Part.HandleMouseOver -> SetHighlight(true, recursive: true): the hovered part and everything below it
            const Part* q = p;
            while (q != nullptr && q != hover) q = q->parent;
            if (q != nullptr) Put(o.highlight, hc.colorPartHighlightDefault);
        }
        o.stage = p->fields.inverseStage;
        o.mass = f32store(fx(p->fields.mass) + fx(p->GetResourceMass()));
        o.cost = p->partInfo != nullptr ? PartCost(*p) : 0.0f;
        o.symmetry_count = static_cast<uint32_t>(p->symmetryCounterparts.size());
        o.variant = -1;
        if (auto* v = dynamic_cast<ModulePartVariants*>(p->FindModuleOfClass("ModulePartVariants")); v != nullptr && !v->variantListNull)
            o.variant = v->GetCurrentVariantIndex();
        viewParts.push_back(o);

        for (auto& n : p->attachNodes) {  // EditorLogicBase.AssignAttachIcon (EditorLogicBase.cs:157)
            if (!e.HasNodeIcon(&n)) continue;
            kspcore_editor_node m{};
            m.struct_size = sizeof(m);
            m.part_id = p->instanceID;
            m.node_id = Keep(viewText, n.id);
            m.kind = static_cast<int32_t>(n.nodeType);
            Put(m.position, p->partTransform.TransformPoint(n.position));
            Put(m.direction, p->partTransform.TransformDirection(n.orientation));
            m.scale = NodeScale(n);
            // XKCDColors.GrassyGreen (stack) and AquaBlue (docking port) at half opacity (:171, :183; XKCDColors.cs)
            Put(m.color, n.nodeType == AttachNodeType::Dock ? Color(0.007843138f, 0.8470588f, 0.9137255f, 0.5f) : Color(0.254902f, 0.6117647f, 0.01176471f, 0.5f));
            viewNodes.push_back(m);
        }
    }
    view.editor_part_count = static_cast<uint32_t>(viewParts.size());
    view.parts = viewParts.data();
    view.node_count = static_cast<uint32_t>(viewNodes.size());
    view.nodes = viewNodes.data();

    // the gizmo
    const EditorGizmos::GizmoOffset* off = e.OffsetGizmo();
    const EditorGizmos::GizmoRotate* rot = e.RotateGizmo();
    if (off != nullptr || rot != nullptr) {
        view.gizmo = off != nullptr ? KSPCORE_EDITOR_GIZMO_OFFSET : KSPCORE_EDITOR_GIZMO_ROTATE;
        view.gizmo_space = static_cast<int32_t>(off != nullptr ? EditorGizmos::GizmoOffset::coordSpace : EditorGizmos::GizmoRotate::coordSpace);
        const PartTransform& t = off != nullptr ? off->transform : rot->transform;
        Put(view.gizmo_position, t.position);
        view.gizmo_rotation[0] = t.rotation.x, view.gizmo_rotation[1] = t.rotation.y, view.gizmo_rotation[2] = t.rotation.z, view.gizmo_rotation[3] = t.rotation.w;
        for (const Handle& h : handles) {
            kspcore_editor_gizmo_handle o{};
            o.struct_size = sizeof(o);
            o.axis = h.axis;
            Put(o.direction, h.direction);
            Put(o.position, h.position);
            o.radius = h.radius;
            o.visible = h.visible ? 1u : 0u;
            o.hovered = h.hovered ? 1u : 0u;
            o.dragged = h.dragged ? 1u : 0u;
            viewHandles.push_back(o);
        }
    }
    view.gizmo_handle_count = static_cast<uint32_t>(viewHandles.size());
    view.gizmo_handles = viewHandles.data();

    view.launch_site = Keep(viewText, launchSiteName);
    for (const std::string& name : EditorDriver::ValidLaunchSites()) {
        kspcore_editor_launch_site o{};
        o.struct_size = sizeof(o);
        o.name = Keep(viewText, name);
        o.title = Keep(viewText, Localizer::Format(setup->GetLaunchSiteDisplayName(name)));
        viewSites.push_back(o);
    }
    view.launch_site_count = static_cast<uint32_t>(viewSites.size());
    view.launch_sites = viewSites.data();

    // EditorVesselOverlays' markers (EditorMarker_CoM.cs, EditorMarker_CoL.cs, EditorMarker_CoT.cs)
    view.com_shown = e.comMarkerShown ? 1 : 0;
    if (any && view.root_id != 0) {
        view.com_valid = 1;
        Put(view.com, EditorMarker_CoM::findCenterOfMass(root));
        PlaceThrustTransforms();
        const EditorRay thrust = EditorMarker_CoT::FindCoT(root);
        if (Vector3f::Dot(thrust.direction, thrust.direction) > 0.0f) {
            view.cot_valid = 1;
            Put(view.cot, thrust.origin);
            Put(view.cot_direction, thrust.direction);
        }
        constexpr double refAlt = 100.0;  // EditorMarker_CoL.cs:18
        const Vector3f refVel = EditorMarker_CoL::EditorReferenceVelocity(e.vesselRotation, *root, 1.0f, 70.0f);
        const double stp = FlightGlobals::getStaticPressure(refAlt, svc.kerbin);
        const double temp = FlightGlobals::getExternalTemperature(refAlt, svc.kerbin);
        bool noLift = true;
        const EditorRay lift = EditorMarker_CoL::FindCoL(root, refVel, refAlt, stp, FlightGlobals::getAtmDensity(stp, temp, svc.kerbin), noLift);
        if (!noLift) {
            view.col_valid = 1;
            Put(view.col, lift.origin);
            Put(view.col_direction, lift.direction);
        }
    }
    Put(view.spawn_point, bounds.rootPartSpawnPoint);
}

}  // namespace ksp::host
