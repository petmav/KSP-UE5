// See panels_host.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "panels_host.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/interior/internal_model.hpp"
#include "ksp/interior/interior_system.hpp"
#include "ksp/kerbals/experience.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_shading.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

using KSP::Localization::Localizer;

namespace {

constexpr const char* kEditorLock = "ActionGroupsFlightControllerPanel";

std::string Loc(const char* tag) { return Localizer::Format(tag); }
std::string Loc(const std::string& tag, const std::string& a) { return Localizer::Format(tag, std::vector<std::string>{a}); }
Vessel* Active() { return FlightGlobals::ActiveVessel; }
bool Flight() { return HighLogic::LoadedSceneIsFlight && HighLogic::CurrentGame() != nullptr; }

struct AppDef {
    int id, target;
    const char* name;
    const char* title;
};
// KnowledgeBase.appPrefabs, in the order of the toolbar (level7; core/tests/data/wp43d_prefabs.json)
const AppDef kApps[] = {
    {KSPCORE_KB_APP_PLANET_INFO, KSPCORE_KB_BODY, "Planet Info", "#autoLOC_900629"},
    {KSPCORE_KB_APP_PLANET_PARAMETERS, KSPCORE_KB_BODY, "Planet Parameters", "#autoLOC_900631"},
    {KSPCORE_KB_APP_PLANET_RESOURCES, KSPCORE_KB_BODY, "Planet Resources", "#autoLOC_444646"},
    {KSPCORE_KB_APP_VESSEL_INFO, KSPCORE_KB_VESSEL, "Vessel Info", "#autoLOC_900629"},
    {KSPCORE_KB_APP_VESSEL_CREW, KSPCORE_KB_VESSEL, "Vessel Crew", "#autoLoc_6002189"},
    {KSPCORE_KB_APP_UNOWNED_INFO, KSPCORE_KB_UNOWNED, "Unowned Info", "#autoLOC_900629"},
};

// KerbalPortraitGallery.cs:55-57 and the prefab's fields (level7)
constexpr float kPortraitWidth = 128.0f, kLeftScreenEdge = 0.5f, kLeftEdgePadding = 280.0f;

}  // namespace

PanelsHost::PanelsHost()
    : flightGroups_([this]() -> Vessel* { return editorOpen_ ? Active() : nullptr; }), actionView_(flightGroups_) {
    actionView_.partById = [](uint32_t id) -> Part* {
        if (Vessel* v = Active())
            for (Part* p : v->Parts())
                if (p->fields.flightID == id) return p;
        return nullptr;
    };
    actionView_.partId = [](const Part& p) { return p.fields.flightID; };
    actionView_.unlocked = [this] { return ActionGroupsUnlocked(); };
    actionView_.present = [this] { return editorOpen_ && Active() != nullptr; };
}

PanelsHost::~PanelsHost() {
    if (editorOpen_) InputLockManager::RemoveControlLock(kEditorLock);
}

// ---- knowledge base -------------------------------------------------------------------------------------------------------------

// which targets a focus has: KnowledgeBase.cs:165 (OnMapFocusChange)
PanelsHost::Focus PanelsHost::MapFocus() const {
    Focus f;
    if (!seams.mapShown || !seams.mapShown()) return f;
    Vessel* vessel = nullptr;
    CelestialBody* body = nullptr;
    seams.mapFocus(vessel, body);
    if (body != nullptr) {
        f.body = body, f.type = KSPCORE_KB_BODY;
    } else if (vessel != nullptr) {
        f.vessel = vessel;
        f.type = vessel->GetDiscoveryInfo().Level() != DiscoveryLevels::Owned ? KSPCORE_KB_UNOWNED : KSPCORE_KB_VESSEL;
    }
    return f;
}

bool PanelsHost::Kb(kspcore_kb_view& out) {
    if (!Flight()) return false;
    const Focus f = MapFocus();
    kspcore_kb_view o{};
    o.struct_size = sizeof o;
    o.shown = f.type != KSPCORE_KB_NONE ? 1 : 0;
    o.target_type = f.type;
    o.vessel_id = f.vessel != nullptr ? f.vessel->persistentId : 0u;
    o.body_id = f.body != nullptr ? f.body->flightGlobalsIndex : -1;
    kbApps_.clear();
    kbText_.clear();
    for (const AppDef& a : kApps) {
        if (a.target != f.type) continue;
        kspcore_kb_app app{};
        app.struct_size = sizeof app;
        app.id = a.id;
        app.name = a.name;
        app.title = Keep(kbText_, Loc(a.title));
        kbApps_.push_back(app);
    }
    o.app_count = static_cast<uint32_t>(kbApps_.size());
    o.apps = kbApps_.data();
    out = o;
    return true;
}

size_t PanelsHost::KbPanel(int app, const kspcore_kb_row** out) {
    *out = nullptr;
    if (!Flight()) return 0;
    const Focus f = MapFocus();
    const AppDef* def = nullptr;
    for (const AppDef& a : kApps)
        if (a.id == app && a.target == f.type) def = &a;
    if (def == nullptr) return 0;
    std::vector<ui::KbRow> rows;
    switch (app) {
        case KSPCORE_KB_APP_VESSEL_INFO: rows = ui::VesselInfoRows(*f.vessel); break;
        case KSPCORE_KB_APP_VESSEL_CREW: {
            ui::KbSeams s;
            s.seatName = [this](Vessel& v, uint32_t partId, int seat) -> std::string {
                interior::InteriorSystem* system = seams.interiors ? seams.interiors() : nullptr;
                if (system == nullptr || &v != Active()) return "";
                system->Request();
                for (Part* p : v.Parts()) {
                    if (p->fields.flightID != partId) continue;
                    const interior::InternalModel* model = interior::InteriorSystem::ModelOf(*p);
                    if (model != nullptr && seat >= 0 && seat < static_cast<int>(model->seats.size()))
                        return model->seats[static_cast<size_t>(seat)]->displayName;
                }
                return "";
            };
            rows = ui::VesselCrewRows(*f.vessel, s);
            break;
        }
        case KSPCORE_KB_APP_UNOWNED_INFO: rows = ui::UnownedInfoRows(*f.vessel); break;
        case KSPCORE_KB_APP_PLANET_INFO: rows = ui::PlanetInfoRows(*f.body); break;
        case KSPCORE_KB_APP_PLANET_PARAMETERS: rows = ui::PlanetParameterRows(*f.body); break;
        case KSPCORE_KB_APP_PLANET_RESOURCES: rows = ui::PlanetResourceRows(*f.body, resources_); break;
        default: return 0;
    }
    rowText_.clear();
    kbRows_.clear();
    for (ui::KbRow& r : rows) {
        kspcore_kb_row o{};
        o.struct_size = sizeof o;
        o.kind = r.kind;
        o.label = Keep(rowText_, std::move(r.label));
        o.value = Keep(rowText_, std::move(r.value));
        o.extra = Keep(rowText_, std::move(r.extra));
        o.icon = Keep(rowText_, std::move(r.icon));
        o.number = r.number;
        o.share = r.share;
        kbRows_.push_back(o);
    }
    *out = kbRows_.data();
    return kbRows_.size();
}

// ---- action groups --------------------------------------------------------------------------------------------------------------

// the launcher button exists when the building the vessel came from allows it: GetAppScenes, KSP/UI/Screens/ActionGroupsApp.cs:30
bool PanelsHost::ActionGroupsUnlocked() const {
    Vessel* v = Active();
    if (v == nullptr || GameVariables::Instance == nullptr) return false;
    const bool runway = ScenarioUpgradeableFacilities::IsRunway(v->launchedFrom);
    const SpaceCenterFacility f = runway ? SpaceCenterFacility::SpaceplaneHangar : SpaceCenterFacility::VehicleAssemblyBuilding;
    return GameVariables::Instance->UnlockedActionGroupsStock(ScenarioUpgradeableFacilities::GetFacilityLevel(f), !runway);
}

bool PanelsHost::ActionGroupsApp(kspcore_action_app& out) {
    Vessel* v = Active();
    if (!Flight() || v == nullptr) return false;
    appText_.clear();
    kspcore_action_app o{};
    o.struct_size = sizeof o;
    o.available = ActionGroupsUnlocked() ? 1 : 0;
    o.group_override = v->GroupOverride;
    o.additional = GameSettings::ADDITIONAL_ACTION_GROUPS ? 1 : 0;
    o.button_count = o.additional != 0 ? 5 : 1;
    o.override_text = Keep(appText_, v->GroupOverride == 0 ? std::string() : std::to_string(v->GroupOverride));
    for (int i = 0; i < 5; i++) {  // ActionGroupsPanel.cs: the toggles' texts
        std::string text;
        if (i < o.button_count) {
            if (i == 0)
                text = Loc("#autoLOC_6013000");
            else if (static_cast<size_t>(i - 1) < v->OverrideGroupNames.size() && v->OverrideGroupNames[static_cast<size_t>(i - 1)])
                text = *v->OverrideGroupNames[static_cast<size_t>(i - 1)];
            else
                text = Loc("#autoLOC_6013001", std::to_string(i));
        }
        o.buttons[i] = Keep(appText_, std::move(text));
    }
    o.edit_text = Keep(appText_, Loc("#autoLOC_6011122"));
    o.edit_shown = seams.mapShown && seams.mapShown() ? 0 : 1;
    o.editor_open = editorOpen_ ? 1 : 0;
    static const KSPActionGroup kGroups[] = {KSPActionGroup::Stage,  KSPActionGroup::Gear,     KSPActionGroup::Light,    KSPActionGroup::RCS,
                                             KSPActionGroup::SAS,    KSPActionGroup::Brakes,   KSPActionGroup::Abort,    KSPActionGroup::Custom01,
                                             KSPActionGroup::Custom02, KSPActionGroup::Custom03, KSPActionGroup::Custom04, KSPActionGroup::Custom05,
                                             KSPActionGroup::Custom06, KSPActionGroup::Custom07, KSPActionGroup::Custom08, KSPActionGroup::Custom09,
                                             KSPActionGroup::Custom10};
    for (const KSPActionGroup g : kGroups)
        if (v->ActionGroups()[g]) o.groups_on |= static_cast<uint32_t>(g);
    out = o;
    return true;
}

// the panel over the flying vessel, the game standing still once it has slid in: SelectPanelActions, ActionGroupsFlightController.cs:66
void PanelsHost::OpenActionEditor() {
    Vessel* v = Active();
    if (editorOpen_ || v == nullptr || v->state == Vessel::State::DEAD || !ActionGroupsUnlocked()) return;
    editorOpen_ = true;
    editorStopped_ = false;
    editorSince_ = 0.0f;
    InputLockManager::SetControlLock(ControlTypes::STAGING | ControlTypes::VESSEL_SWITCHING | ControlTypes::MAP_TOGGLE, kEditorLock);
}

void PanelsHost::CloseActionEditor() {
    if (!editorOpen_) return;
    flightGroups_.ClearSelection();
    editorOpen_ = false;
    if (editorStopped_) Time::timeScale = scaleBefore_;
    InputLockManager::RemoveControlLock(kEditorLock);
    if (Vessel* v = Active()) GameEvents::onVesselWasModified.Fire(v);
}

// ---- temperature ----------------------------------------------------------------------------------------------------------------

// TemperatureGaugeSystem.cs; each gauge as GaugeUpdate keeps it (KSP/UI/Screens/Flight/TemperatureGauge.cs:109). The order by distance to
// the camera is the shell's.
bool PanelsHost::Temperature(kspcore_temperature_view& out) {
    if (!Flight()) return false;
    kspcore_temperature_view o{};
    o.struct_size = sizeof o;
    o.mode = GameSettings::TEMPERATURE_GAUGES_MODE;
    o.overlay = PhysicsGlobals::ThermalColorsDebug() ? 1 : 0;
    const bool flightCamera = CameraManager::Instance == nullptr ||
                              CameraManager::Instance->currentCameraMode == CameraManager::CameraMode::Flight;
    o.active = o.mode >= 1 && flightCamera ? 1 : 0;
    gauges_.clear();
    if (Vessel* v = Active(); v != nullptr && o.active != 0) {
        for (Part* p : v->Parts()) {
            if (p->fields.thermalMass == 0.0) continue;
            float num = static_cast<float>(p->fields.skinTemperature / p->fields.skinMaxTemp);
            const float num2 = static_cast<float>(p->fields.temperature / p->fields.maxTemp);
            if (num2 > num) num = num2;
            num = Mathf::Clamp01(num);
            kspcore_temperature_gauge g{};
            g.struct_size = sizeof g;
            g.part_id = p->fields.flightID;
            g.value = num;
            g.gauge_shown = (o.mode & 1) > 0 && num > f32store(fx(PhysicsGlobals::TemperatureGaugeThreshold()) *
                                                              fx(p->fields.gaugeThresholdMult)) ? 1 : 0;
            const Color fill = Color::Lerp(Color(0.0f, 1.0f, 0.0f, 1.0f), Color(1.0f, 0.0f, 0.0f, 1.0f), num);
            g.color[0] = fill.r, g.color[1] = fill.g, g.color[2] = fill.b, g.color[3] = fill.a;
            const TemperatureEdge edge = TemperatureGaugeEdge(p->fields.skinTemperature, p->fields.skinMaxTemp, p->fields.temperature,
                                                              p->fields.maxTemp, p->fields.edgeHighlightThresholdMult, o.mode);
            g.highlight = edge.active ? 1 : 0;
            g.highlight_color[0] = edge.color.r, g.highlight_color[1] = edge.color.g;
            g.highlight_color[2] = edge.color.b, g.highlight_color[3] = edge.color.a;
            gauges_.push_back(g);
        }
    }
    o.gauge_count = static_cast<uint32_t>(gauges_.size());
    o.gauges = gauges_.data();
    out = o;
    return true;
}

// ---- crew portraits -------------------------------------------------------------------------------------------------------------

// KSP/UI/Screens/Flight/KerbalPortraitGallery.cs: a kerbal has a portrait when he sits in an interior's seat, in part order then seat order
std::vector<std::shared_ptr<ProtoCrewMember>> PanelsHost::GalleryCrew() {
    std::vector<std::shared_ptr<ProtoCrewMember>> out;
    Vessel* v = Active();
    if (v == nullptr) return out;
    if (v->isEVA()) {
        const auto& crew = v->GetVesselCrew();
        if (!crew.empty()) out.push_back(crew[0]);
        return out;
    }
    interior::InteriorSystem* system = seams.interiors ? seams.interiors() : nullptr;
    if (system == nullptr) return out;
    system->Request();
    for (Part* p : v->Parts()) {
        const interior::InternalModel* model = interior::InteriorSystem::ModelOf(*p);
        if (model == nullptr) continue;
        for (const interior::InternalSeat* seat : model->seats)
            if (seat->spawned && seat->crew) out.push_back(seat->crew);
    }
    return out;
}

// the window of the gallery: SetActivePortraitsForVessel (KerbalPortraitGallery.cs:562) and the limits of UIControlsUpdate (:804)
void PanelsHost::SyncGallery() {
    Vessel* v = Active();
    const float width = seams.screenWidth ? seams.screenWidth() : 0.0f;
    // GetMaxGalleryCapacity, KerbalPortraitGallery.cs:897
    const float room = f32store(fx(width) - fx(width) * fx(kLeftScreenEdge) - fx(kLeftEdgePadding));
    maxCapacity_ = std::max(Mathf::FloorToInt(f32store(fx(room) / fx(kPortraitWidth))), 0);
    count_ = static_cast<int>(GalleryCrew().size());
    capacity_ = std::min(capacity_, maxCapacity_);
    if (v != galleryVessel_) {
        galleryVessel_ = v;
        first_ = count_ < capacity_ ? 0 : std::max(std::min(capacity_, count_) - capacity_, 0);
    }
    first_ = std::clamp(first_, 0, std::max(count_ - 1, 0));
}

bool PanelsHost::Portraits(kspcore_portrait_view& out) {
    Vessel* v = Active();
    if (!Flight() || v == nullptr) return false;
    SyncGallery();
    const std::vector<std::shared_ptr<ProtoCrewMember>> crew = GalleryCrew();
    const bool eva = v->isEVA();
    const int cap = eva ? std::min(capacity_, 1) : capacity_;
    const int n = static_cast<int>(crew.size());
    const Game& game = *HighLogic::CurrentGame();
    const bool limits = game.Parameters->CustomParams<GameParameters::AdvancedParams>().GKerbalLimits;

    portraitText_.clear();
    portraits_.clear();
    for (int i = 0; i < n; i++) {
        ProtoCrewMember& pcm = *crew[static_cast<size_t>(i)];
        Part* part = eva ? v->rootPart : nullptr;
        const interior::InternalSeat* seat = nullptr;
        if (!eva)
            for (Part* p : v->Parts())
                if (const interior::InternalModel* model = interior::InteriorSystem::ModelOf(*p))
                    for (const interior::InternalSeat* in : model->seats)
                        if (in->spawned && in->crew.get() == &pcm) seat = in, part = p;
        kspcore_portrait k{};
        k.struct_size = sizeof k;
        k.part_id = part != nullptr ? part->fields.flightID : 0u;
        k.name = Keep(portraitText_, pcm.name().value_or(std::string()));
        k.role = Keep(portraitText_, pcm.experienceTrait != nullptr ? Localizer::Format(pcm.experienceTrait->TypeName()) : std::string());
        k.level = pcm.experienceLevel;
        k.state = pcm.rosterStatus() == ProtoCrewMember::RosterStatus::Dead ? KSPCORE_KERBAL_DEAD
                  : pcm.inactive()                                          ? KSPCORE_KERBAL_NO_SIGNAL
                                                                            : KSPCORE_KERBAL_ALIVE;
        k.visible = i >= first_ && i < first_ + cap ? 1 : 0;
        std::string ivaTip, evaTip;
        if (!eva) {  // the hover condition of both is the shell's
            k.buttons_shown = 1;  // CanIVA and CanEVA, KerbalPortrait.cs:269 and :278
            k.iva_enabled = seat != nullptr && game.Parameters->Flight.CanIVA ? 1 : 0;
            if (k.iva_enabled != 0) ivaTip = Loc("#autoLOC_459483");
            const bool unlocked = GameVariables::Instance->UnlockedEVA(
                ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::AstronautComplex));
            const bool noAutoEva = part != nullptr && (part->fields.noAutoEVAAny ||  // Part.cs:994
                                                       (part->fields.noAutoEVAMulti && v->Parts().size() > 1));
            k.eva_enabled = k.state == KSPCORE_KERBAL_ALIVE && part != nullptr && !part->fields.packed && game.Parameters->Flight.CanEVA &&
                                    !noAutoEva && !pcm.inactive() && pcm.type() != ProtoCrewMember::KerbalType::Tourist &&
                                    GameVariables::Instance->EVAIsPossible(unlocked, v)
                                ? 1 : 0;
            // GameVariables.cs:497: the branch that reads the live Kerbal's part comes here, the rest is GetEVALockedReason
            const bool partLocked = noAutoEva && !pcm.inactive() && pcm.type() != ProtoCrewMember::KerbalType::Tourist;
            evaTip = k.eva_enabled != 0 ? Loc("#autoLOC_459494")
                     : partLocked       ? Loc("#autoLOC_294622")
                                        : GameVariables::Instance->GetEVALockedReason(v, &pcm);
        }
        k.iva_tooltip = Keep(portraitText_, std::move(ivaTip));
        k.eva_tooltip = Keep(portraitText_, std::move(evaTip));
        k.gee_shown = limits ? 1 : 0;
        std::string geeTip;
        if (limits) {
            const double g = pcm.GExperiencedNormalized();
            k.gee_fill = Mathf::Clamp(static_cast<float>(g), 0.0f, 1.0f);
            geeTip = Loc("#autoLOC_7003284", dotnet::FormatDoubleF(g * 100.0, 1) + "%");
        }
        k.gee_tooltip = Keep(portraitText_, std::move(geeTip));
        portraits_.push_back(k);
    }

    // UIControlsUpdate, KerbalPortraitGallery.cs:804
    kspcore_portrait_view o{};
    o.struct_size = sizeof o;
    o.mode = eva ? KSPCORE_PORTRAITS_EVA : KSPCORE_PORTRAITS_IVA;
    o.capacity = cap;
    o.max_capacity = maxCapacity_;
    o.first = first_;
    o.arrows_shown = n > cap && cap > 0 ? 1 : 0;
    o.left_enabled = first_ > 0 ? 1 : 0;
    o.right_enabled = first_ < std::max(0, n - cap) ? 1 : 0;
    if (eva) {
        o.add_shown = o.add_shown_idle = cap == 0 ? 1 : 0;
        o.remove_shown = o.remove_shown_idle = cap > 0 ? 1 : 0;
        o.add_enabled = 1;
    } else {
        o.add_shown = n > 0 && n > cap ? 1 : 0;
        o.remove_shown = n > 0 && cap > 0 ? 1 : 0;
        o.add_shown_idle = cap == 0 && n > 0 ? 1 : 0;
        o.add_enabled = cap < maxCapacity_ ? 1 : 0;
    }
    o.remove_enabled = 1;
    o.picture_enabled = !eva || GameSettings::EVA_SHOW_PORTRAIT ? 1 : 0;
    o.portrait_count = static_cast<uint32_t>(portraits_.size());
    o.portraits = portraits_.data();
    out = o;
    return true;
}

// ---- time -----------------------------------------------------------------------------------------------------------------------

bool PanelsHost::TimeReadout(kspcore_time_view& out) {
    TimeWarp* tw = TimeWarp::fetch;
    if (!Flight() || tw == nullptr) return false;
    timeText_.clear();
    kspcore_time_view o{};
    o.struct_size = sizeof o;
    o.mode = TimeWarp::WarpMode() == TimeWarp::Modes::HIGH ? 0 : 1;
    o.rate_index = Mathf::Clamp(TimeWarp::CurrentRateIndex(), 0, 7);
    o.rate = TimeWarp::CurrentRate();
    o.high_shown = o.mode == 0 ? 1 : 0;
    ClearToSaveStatus reason{};
    o.max_rails_index = Active() != nullptr ? tw->getMaxOnRailsRateIdx(static_cast<int>(tw->warpRates.size()) - 1, true, reason) : 0;  // as TimeWarp.setRate asks
    // UITimeWarpController's stateTextHigh / stateTextLow (sharedassets7; core/tests/data/wp43d_prefabs.json)
    static const char* const kHigh[8] = {"#autoLoc_6002188", "#autoLoc_6002213", "#autoLoc_6002214", "#autoLoc_6002180",
                                         "#autoLoc_6002181", "#autoLoc_6002182", "#autoLoc_6002183", "#autoLoc_6002184"};
    static const char* const kLow[8] = {"#autoLoc_6002188", "#autoLoc_6002185", "#autoLoc_6002186", "#autoLoc_6002187", "", "", "", ""};
    for (int i = 0; i < 8; i++) {
        const char* tag = o.mode == 0 ? kHigh[i] : kLow[i];
        o.tooltips[i] = Keep(timeText_, *tag != '\0' ? Loc(tag) : std::string());
    }
    // LateUpdate, KSP/UI/Screens/Flight/METDisplay.cs:41; FlightLogger.met is the active vessel's mission time (FlightLogger.cs:158)
    const double ut = Planetarium::GetUniversalTime();
    o.met_mode = clockUT_ ? 1 : 0;
    o.clock_text = Keep(timeText_, clockUT_ ? KSPUtil::PrintDateCompact(ut, true, true)
                                            : Loc("#autoLOC_7003242") + " " + KSPUtil::PrintTimeStampCompact(Active() != nullptr ? Active()->missionTime : 0.0, true, true));
    o.clock_button_text = Keep(timeText_, Loc(clockUT_ ? "#autoLOC_6001498" : "#autoLOC_900615"));
    const float dt = Time::deltaTime, limit = GameSettings::PHYSICS_FRAME_DT_LIMIT;  // Time.maximumDeltaTime (GameSettings.cs:2016)
    o.clock_color = FlightDriver::pause ? KSPCORE_CLOCK_PAUSED
                    : dt < limit        ? KSPCORE_CLOCK_GREEN
                    : dt < f32store(fx(limit) * fx(1.3f)) ? KSPCORE_CLOCK_YELLOW
                                                          : KSPCORE_CLOCK_RED;
    o.date_text = Keep(timeText_, KSPUtil::PrintDate(ut, true, false));  // KSP/UI/UIPlanetariumDateTime.cs:36
    out = o;
    return true;
}

// ---- commands and Update ----------------------------------------------------------------------------------------------------------

bool PanelsHost::Command(const kspcore_command& c) {
    if (ActionPanelView::IsCommand(c.kind)) {
        if (!editorOpen_) return false;
        try {
            actionView_.Command(c);
        } catch (const std::exception& e) {
            log::Warning(std::string("[KspHost.Panels] command: ") + e.what());
        }
        return true;
    }
    if (c.kind < KSPCORE_CMD_KB_RESOURCE_TAB || c.kind > KSPCORE_CMD_CLOCK_MODE) return false;
    Vessel* v = Active();
    switch (c.kind) {
        case KSPCORE_CMD_KB_RESOURCE_TAB:
            if (c.i0 >= 0 && c.i0 <= 2) resources_.tab = static_cast<ui::KbResourceTab>(c.i0);
            break;
        case KSPCORE_CMD_KB_RESOURCE_SORT: resources_.sortByResource = c.i0 == 0, resources_.sortAscending = c.i1 != 0; break;
        case KSPCORE_CMD_ACTION_SET_SELECT:
            if (v != nullptr && ActionGroupsUnlocked() && c.i0 >= 0 && c.i0 <= Vessel::NumOverrideGroups) v->SetGroupOverride(c.i0);
            break;
        case KSPCORE_CMD_ACTION_SET_STEP:  // SelectNext / SelectPrev, ActionGroupsApp.cs:188 and :202
            if (v != nullptr && ActionGroupsUnlocked() && c.i0 != 0) {
                int next = v->GroupOverride + (c.i0 > 0 ? 1 : -1);
                if (next > Vessel::NumOverrideGroups) next = 0;
                if (next < 0) next = Vessel::NumOverrideGroups;
                v->SetGroupOverride(next);
            }
            break;
        case KSPCORE_CMD_ACTION_EDITOR:
            if (c.i0 != 0)
                OpenActionEditor();
            else
                CloseActionEditor();
            break;
        case KSPCORE_CMD_TEMPERATURE_GAUGES: {  // the F10 branch of FlightOverlays.cs:36
            int mode = GameSettings::TEMPERATURE_GAUGES_MODE + 1;
            if (mode > 3) mode = 0;
            GameSettings::TEMPERATURE_GAUGES_MODE = mode;
            GameSettings::SaveSettings();
            static const char* const kMode[] = {"#autoLOC_135690", "#autoLOC_135693", "#autoLOC_135696", "#autoLOC_135699"};
            if (seams.overlayMessage) seams.overlayMessage(Loc("#autoLOC_135685") + Loc(kMode[mode]), 4.0f);
            break;
        }
        case KSPCORE_CMD_TEMPERATURE_OVERLAY: {
            const bool on = !PhysicsGlobals::ThermalColorsDebug();
            PhysicsGlobals::SetThermalColorsDebug(on);
            if (seams.overlayMessage)
                seams.overlayMessage(Loc("#autoLOC_6003106") + ": " + Loc(on ? "#autoLOC_6001072" : "#autoLOC_6001071"), 4.0f);
            break;
        }
        case KSPCORE_CMD_PORTRAIT_SCROLL:  // onBtnRight / onBtnLeft, KerbalPortraitGallery.cs:720 and :726
            SyncGallery();
            if (c.i0 > 0) first_ = std::min(first_ + 1, std::max(0, count_ - capacity_));
            if (c.i0 < 0) first_ = std::max(first_ - 1, 0);
            break;
        case KSPCORE_CMD_PORTRAIT_SLOTS:  // onBtnAddSlot / onBtnRemSlot, KerbalPortraitGallery.cs:732 and :748
            SyncGallery();
            if (v != nullptr && v->isEVA()) {
                capacity_ = c.i0 > 0 ? 1 : 0;
            } else if (c.i0 > 0) {
                capacity_ = std::min(std::min(capacity_ + 1, count_), maxCapacity_);
                first_ = std::min(first_, std::max(0, count_ - capacity_));
            } else if (c.i0 < 0) {
                capacity_ = std::max(std::min(capacity_, count_) - 1, 0);
            }
            break;
        case KSPCORE_CMD_TIME_WARP_BUTTON: {  // ClickTimewarp0..7, KSP/UI/UITimeWarpController.cs:49 and on
            TimeWarp* tw = TimeWarp::fetch;
            if (tw == nullptr || c.i0 < 0 || c.i0 > 7 || !InputLockManager::IsUnlocked(ControlTypes::TIMEWARP) ||
                HighLogic::CurrentGame() == nullptr)
                break;
            if (!HighLogic::CurrentGame()->Parameters->Flight.CanTimeWarpHigh) {
                if (seams.screenMessage) seams.screenMessage(Loc("#autoLOC_481056"));
                break;
            }
            tw->CancelAutoWarp();
            TimeWarp::SetRate(c.i0, false);
            break;
        }
        case KSPCORE_CMD_CLOCK_MODE: clockUT_ = !clockUT_; break;
        default: return false;
    }
    return true;
}

void PanelsHost::Update(float unscaledDeltaTime) {
    if (editorOpen_) {
        if (Active() == nullptr || GameSettings::PAUSE->GetKeyUp()) {
            CloseActionEditor();
        } else {
            editorSince_ += unscaledDeltaTime;
            if (!editorStopped_ && editorSince_ >= 0.5f) {  // ActionGroupsFlightController.cs: after the panel's slide
                editorStopped_ = true;
                scaleBefore_ = Time::timeScale;
                Time::timeScale = 0.0f;
            }
        }
    }
    // the keys, in the flight camera only (FlightOverlays.cs:36)
    if (CameraManager::Instance != nullptr && CameraManager::Instance->currentCameraMode != CameraManager::CameraMode::Flight) return;
    kspcore_command c{};
    if (GameSettings::TOGGLE_TEMP_GAUGES && GameSettings::TOGGLE_TEMP_GAUGES->GetKeyDown() && !GameSettings::MODIFIER_KEY->GetKey()) {
        c.kind = KSPCORE_CMD_TEMPERATURE_GAUGES;
        Command(c);
    }
    if (GameSettings::TOGGLE_TEMP_OVERLAY && GameSettings::TOGGLE_TEMP_OVERLAY->GetKeyDown() && !GameSettings::MODIFIER_KEY->GetKey()) {
        c.kind = KSPCORE_CMD_TEMPERATURE_OVERLAY;
        Command(c);
    }
}

}  // namespace ksp::host
