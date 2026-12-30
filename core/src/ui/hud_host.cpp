// WP-UE-04: see ksp/ui/hud_host.hpp. No ported statement: the models are ksp/ui/flight_hud.hpp and ksp/ui/screen_messages.hpp.
#include "ksp/ui/hud_host.hpp"

#include <cstring>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/frame_profile.h"
#include "ksp/core/unity_time.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/resources/part_resource_list.hpp"
#include "ksp/resources/part_set.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/ui/body_target.hpp"
#include "ksp/ui/map_view_filter.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/delta_v.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_view.h"

namespace ksp::ui {

namespace {

HudState& State() {
    static HudState state;
    return state;
}

void ResetScene(HudState& h) {
    h.valid = false;
    h.flight = FlightHudView{};
    h.messages.DestroyMessages();
    h.orbits.clear();
    h.bodyCaptions.clear();
    h.staging = StagingState{};
    h.status = FlightStatus{};
    h.patches.clear();
    h.maneuvers.clear();
    h.resources = KSP::UI::Screens::ResourceDisplay{};
    h.resourceListKey.clear();
    h.lastRealTime = InputEnvironment::realtimeSinceStartup;
    h.burn.Awake(GameSettings::DELTAV_BURN_PERCENTAGE);
    h.burnVesselId = 0;
    h.targeter.Release();
    h.targetMarkers.clear();
    h.lineOpacity.clear();
    SaveEnvironment& env = SaveEnvironment::Current();
    env.mapViewFilteringVesselTypeFilter = FilterStateAtStart(env.mapViewFilteringVesselTypeFilter);  // MapViewFiltering.Start
}

// The published values of one orbit, from an OrbitRendererBase whose UpdateSpline ran on it (OrbitRendererBase.cs:217 LateUpdate).
OrbitLine Line(const OrbitRendererBase& r, const Orbit& orbit, const Vector3d& centre, NodeCaptions& captions) {
    OrbitLine o;
    o.points.resize(r.orbitPoints.size() * 3);
    double* to = o.points.data();
    for (const Vector3d& p : r.orbitPoints) {
        const Vector3d q = p - centre;
        *to++ = q.x;
        *to++ = q.y;
        *to++ = q.z;
    }
    o.sampleE = r.sampleE;
    o.drawEnd = r.drawEnd;
    const CelestialBody& ref = *orbit.referenceBody;
    o.referenceBodyId = ref.flightGlobalsIndex;
    o.ap = r.apNodeWorldPosition(orbit) - centre;
    o.pe = r.peNodeWorldPosition(orbit, ref) - centre;
    o.an = r.ascNodeWorldPosition(orbit) - centre;
    o.dn = r.descNodeWorldPosition(orbit) - centre;
    captions.Update(orbit);
    o.apCaption = captions.ap;
    o.peCaption = captions.pe;
    o.anCaption = captions.an;
    o.dnCaption = captions.dn;
    return o;
}

// the flight map's renderers keep drawIcons = OBJ (OrbitRendererBase.cs:103, Vessel.cs:2287)
constexpr int kDrawObjectIcon = 1;

// what OrbitRenderer.LateUpdate decides for one orbit while the map is shown (OrbitRendererBase.cs:241, OrbitRenderer.cs:56)
void RendererState(HudState& h, OrbitLine& line, const Orbit& orbit, Vessel* v, const CelestialBody* body, bool map) {
    if (!map) return;
    Vessel* active = FlightGlobals::ActiveVessel;
    ITargetable* target = FlightGlobals::VesselTarget();
    const bool focused = target != nullptr && (v != nullptr ? target->GetVessel() == v
                                                            : target->GetOrbit() == &orbit);
    const bool passes = v == nullptr || CheckVesselAgainstFilter(*v);
    const bool debris = v != nullptr && v->vesselType == VesselType::Debris && !focused;
    const uint64_t key = v != nullptr ? v->persistentId : (1ull << 40) | static_cast<uint64_t>(body->flightGlobalsIndex);
    float& opacity = h.lineOpacity.try_emplace(key, 1.0f).first->second;
    const PlanetariumCamera* cam = PlanetariumCamera::fetch;
    if (!debris && passes && cam != nullptr && cam->target != nullptr) {
        OpacityInput in;
        in.isActiveVessel = v != nullptr && v == active;
        in.isFocused = focused;
        CelestialBody* focus = cam->target->celestialBody != nullptr ? cam->target->celestialBody
                               : cam->target->vessel != nullptr ? cam->target->vessel->mainBody()
                                                                : nullptr;
        const CelestialBody* sun = Planetarium::fetch != nullptr ? Planetarium::fetch->Sun : nullptr;
        in.renderable = focus != nullptr && sun != nullptr && IsRenderableOrbit(orbit, *focus, *sun);
        in.landed = v != nullptr && v->LandedOrSplashed();
        in.cameraDistance = cam->Distance();
        in.bodyRadius = orbit.referenceBody->Radius;
        in.semiMajorAxis = orbit.semiMajorAxis;
        in.deltaTime = Time::deltaTime;
        if (body != nullptr) {
            const auto it = h.bodyCamRatios.find(body->flightGlobalsIndex);
            line.opacityKnown = it != h.bodyCamRatios.end();
            if (line.opacityKnown) {
                in.lower = it->second.first;
                in.upper = it->second.second;
            }
        }
        if (line.opacityKnown) opacity = SplineOpacityUpdate(opacity, in);
    }
    line.lineOpacity = opacity;
    // OrbitRenderer.cs:30 / :39 orbitDisplayUnlocked
    bool unlocked = true;
    if (ScenarioUpgradeableFacilities::Instance != nullptr) {
        const auto mode = GameVariables::Instance->GetOrbitDisplayMode(
            ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::TrackingStation));
        unlocked = mode >= (v != nullptr ? GameVariables::OrbitDisplayMode::AllOrbits : GameVariables::OrbitDisplayMode::CelestialBodyOrbits);
    }
    // bodies: CelestialBody.DiscoveryInfo is Owned (CelestialBody.cs:470)
    const bool known = v == nullptr || v->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors);
    const int level = v == nullptr ? static_cast<int>(DiscoveryLevels::Owned) : static_cast<int>(v->GetDiscoveryInfo().Level());
    // drawMode OFF for a vessel with patched conics (MapView.cs:552): its patches are drawn instead
    const bool drawn = v == nullptr || !v->PatchedConicsAttached();
    line.lineActive = drawn && opacity > 0.0f && !debris && unlocked && known && passes;
    const bool icons = CanDrawAnyIcons(map, true, kDrawObjectIcon, passes, level, opacity);
    line.iconVisible = icons;
    const int mode = kDrawObjectIcon;  // GetCurrentDrawMode (:930): OBJ, landed or not
    line.apVisible = OrbitRendererBase::apIconVisible(orbit, icons, known, mode);
    line.peVisible = OrbitRendererBase::peIconVisible(orbit, *orbit.referenceBody, icons, known, mode);
}

void BuildOrbits(HudState& h, const kspcore_snapshot_view& s) {
    h.orbits.clear();
    const CelestialBody* dominant = nullptr;
    for (const CelestialBody* b : FlightGlobals::Bodies())
        if (b->flightGlobalsIndex == s.frame.dominant_body_id) dominant = b;
    const Vector3d centre = dominant != nullptr ? dominant->position : Vector3d();
    const bool map = s.camera.map_valid != 0;
    auto vesselLine = [&](Vessel& v, const OrbitRendererBase& r) {
        NodeCaptions captions;
        OrbitLine o = Line(r, v.orbit(), centre, captions);
        o.vesselId = static_cast<int32_t>(v.persistentId);
        o.vesselType = static_cast<int32_t>(v.vesselType);
        o.captionLine1 = OrbitRendererBase::vesselCaptionLine1(v.orbit());
        o.captionLine2 = OrbitRendererBase::vesselCaptionLine2(v.orbit());
        RendererState(h, o, v.orbit(), &v, nullptr, map);
        h.orbits.push_back(std::move(o));
    };
    auto hasOrbit = [](const Vessel* v) {
        return v != nullptr && v->orbitDriver != nullptr && v->orbitDriver->orbit != nullptr && v->orbitDriver->orbit->referenceBody != nullptr;
    };
    Vessel* active = FlightGlobals::ActiveVessel;
    if (hasOrbit(active)) vesselLine(*active, h.flight.activeOrbit);
    if (!map) return;
    OrbitRendererBase r;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == active || !hasOrbit(v)) continue;
        r.UpdateSpline(v->orbit());
        vesselLine(*v, r);
    }
    for (const CelestialBody* b : FlightGlobals::Bodies()) {
        const Orbit* orbit = BodyOrbit(b);
        if (orbit == nullptr || orbit->referenceBody == nullptr || orbit->referenceBody == b) continue;
        r.UpdateSpline(*orbit);
        OrbitLine o = Line(r, *orbit, centre, h.bodyCaptions[b->flightGlobalsIndex]);
        o.bodyId = b->flightGlobalsIndex;
        RendererState(h, o, *orbit, nullptr, b, true);
        h.orbits.push_back(std::move(o));
    }
}

// the snapshot's part id: Part.flightID in flight, the editor's instance id for a part that never flew (kspcore_editor.h, WP-41a)
uint32_t SnapshotId(const Part& p) { return HighLogic::LoadedSceneIsEditor ? p.instanceID : p.fields.flightID; }

void BuildStaging(HudState& h) {
    h.staging = StagingState{};
    StageManager* sm = StageManager::Instance;
    if (sm == nullptr) return;
    h.staging.valid = true;
    h.staging.currentStage = StageManager::CurrentStage();
    VesselDeltaV* dv = Sources().deltaV;
    if (dv != nullptr && dv->IsReady()) {
        h.staging.deltaVReady = true;
        h.staging.totalDvVac = dv->TotalDeltaVVac();
        h.staging.totalDvAsl = dv->TotalDeltaVASL();
        h.staging.totalDvActual = dv->TotalDeltaVActual();
        h.staging.totalBurnTime = dv->TotalBurnTime();
    }
    for (StageGroup* g : sm->Stages()) {
        StagingStageState s;
        s.inverseStage = g->inverseStageIndex;
        if (const DeltaVStageInfo* i = dv != nullptr && dv->IsReady() ? dv->GetStage(g->inverseStageIndex) : nullptr) {
            s.hasDeltaV = true;
            s.dvVac = i->deltaVinVac;
            s.dvAsl = i->deltaVatASL;
            s.dvActual = i->deltaVActual;
            s.twrVac = i->TWRVac;
            s.twrAsl = i->TWRASL;
            s.twrActual = i->TWRActual;
            s.startMass = i->startMass;
            s.endMass = i->endMass;
            s.burnTime = i->stageBurnTime;
        }
        for (const StageIcon* i : g->Icons()) {
            if (i == nullptr || i->part == nullptr) continue;
            StagingIconState o;
            o.partId = SnapshotId(*i->part);
            o.icon = i->part->fields.stagingIcon.value_or(std::string());
            o.inverseStage = i->InverseStage();
            o.groupLeadId = i->groupLead != nullptr && i->groupLead->part != nullptr ? SnapshotId(*i->groupLead->part) : 0u;
            o.groupedCount = static_cast<uint32_t>(i->groupedIcons.size());
            o.grouped = i->grouped;
            o.expanded = i->expanded;
            o.active = i->active;
            s.icons.push_back(std::move(o));
        }
        h.staging.stages.push_back(std::move(s));
    }
}

// ThrottleGauge.cs / GeeGauge.cs LateUpdate (the EVA jetpack's throttle lamp has no hosted kerbal), and the SAS button column
void BuildStatus(HudState& h) {
    h.status = FlightStatus{};
    Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr) return;
    h.status.throttle = v->ctrlState.mainThrottle;
    const FlightCtrlState& s = v->ctrlState;
    h.status.pitch = s.pitch, h.status.yaw = s.yaw, h.status.roll = s.roll, h.status.x = s.X, h.status.y = s.Y, h.status.z = s.Z;
    h.status.precisionMode = FlightInputHandler::fetch != nullptr && FlightInputHandler::fetch->precisionMode;
    // LinearAtmosphereGauge.cs LateUpdate (the gauge takes FlightGlobals.currentMainBody, the active vessel's)
    if (const CelestialBody* body = v->orbitDriver != nullptr ? v->mainBody() : nullptr; body != nullptr && body->atmosphere) {
        const double recip = 1.0 / body->GetDensity(body->GetPressure(0.0), body->GetTemperature(0.0));
        h.status.atmosphere = static_cast<float>(std::min(v->atmDensity * recip, 1.0));
    }
    h.status.gForce = v->geeForce;
    h.status.sas = v->ActionGroups()[KSPActionGroup::SAS];
    h.status.rcs = v->ActionGroups()[KSPActionGroup::RCS];
    h.status.sasMode = static_cast<int>(v->Autopilot().Mode());
    if (const VesselAutopilotUI* ui = VesselAutopilotUI::Instance) {
        h.status.sasUiVisible = ui->uiIsActive;
        for (int i = 0; i < VesselAutopilotUI::kButtons; i++) {
            const VesselAutopilotUI::Button& b = ui->modeButtons[static_cast<size_t>(i)];
            if (b.shown) h.status.sasShown |= 1u << i;
            if (b.shown && b.interactable) h.status.sasUsable |= 1u << i;
            if (b.shown && b.state) h.status.sasLit |= 1u << i;
        }
    }
}

// The map's conics (PatchedConicRenderer.LateUpdate draws nothing but the node UI outside the map) and the maneuver nodes
void BuildConics(HudState& h, const kspcore_snapshot_view& s) {
    h.patches.clear();
    h.maneuvers.clear();
    Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr || v->patchedConicSolver == nullptr || v->orbitDriver == nullptr || v->orbitDriver->orbit == nullptr) return;
    PatchedConicSolver& solver = *v->patchedConicSolver;
    h.maneuvers = BuildManeuvers(solver, v->orbit());
    // PatchedConicRenderer.cs:92, :123
    if (s.camera.map_valid == 0 || Planetarium::Pause() || Time::timeScale == 0.0f || v->orbitDriver->updateMode == OrbitDriver::UpdateMode::IDLE ||
        v->LandedOrSplashed())
        return;
    const CelestialBody* focus = nullptr;
    if (const PlanetariumCamera* cam = PlanetariumCamera::fetch; cam != nullptr && cam->target != nullptr)
        focus = cam->target->celestialBody != nullptr ? cam->target->celestialBody
                : cam->target->vessel != nullptr ? cam->target->vessel->mainBody()
                                                 : nullptr;
    Vector3d centre;
    for (const CelestialBody* b : FlightGlobals::Bodies())
        if (b->flightGlobalsIndex == s.frame.dominant_body_id) centre = b->position;
    h.patches = BuildPatches(solver, v->orbit(), focus, centre);
}

// NavBallBurnVector.LateUpdate (the read-outs) and OrbitTargeter.LateUpdate
void BuildBurnAndTarget(HudState& h, bool map) {
    Vessel* v = FlightGlobals::ActiveVessel;
    const uint32_t id = v != nullptr ? v->persistentId : 0u;
    if (id != h.burnVesselId) {  // OnVesselSwitch (NavBallBurnVector.cs:146)
        h.burn.ClearStageMarkers();
        h.burnVesselId = id;
    }
    GatherBurnInput(h.burnInput, FlightGlobals::ready);
    const bool autoStep = h.burn.LateUpdate(h.burnInput);
    if (h.burnInput.hasNode && h.burn.shown && v->patchedConicSolver != nullptr) {
        const std::shared_ptr<ManeuverNode> node = v->patchedConicSolver->maneuverNodes[0];
        node->startBurnIn = h.burn.startBurnIn;
        if (autoStep) node->RemoveSelf();  // :312 AutoStepNodes
    }
    RefreshBodyTargets();
    h.targeter.SyncTarget();
    h.targeter.UpdateTargetSolver();
    h.targeter.LateUpdate(map, h.targetMarkers);
    h.targetVesselId = 0;
    h.targetBodyId = -1;
    if (ITargetable* t = FlightGlobals::VesselTarget()) {
        if (Vessel* other = t->GetVessel()) {
            h.targetVesselId = static_cast<int32_t>(other->persistentId);
        } else if (t->GetOrbitDriver() != nullptr && t->GetOrbitDriver()->celestialBody != nullptr) {
            h.targetBodyId = t->GetOrbitDriver()->celestialBody->flightGlobalsIndex;
        }
    }
    h.mapFilter = SaveEnvironment::Current().mapViewFilteringVesselTypeFilter;
}

// NavBallBurnVector.cs:599 OnDismissButton, :616 OnWarpToButton
void BurnButton(HudState& h, bool warp) {
    Vessel* v = FlightGlobals::ActiveVessel;
    if (!h.valid || !h.burn.shown || v == nullptr || v->patchedConicSolver == nullptr || v->patchedConicSolver->maneuverNodes.empty()) return;
    const std::shared_ptr<ManeuverNode> node = v->patchedConicSolver->maneuverNodes[0];
    if (warp) {
        if (h.burn.warpToInteractable && TimeWarp::fetch != nullptr)
            TimeWarp::fetch->WarpTo(node->startBurnIn + Planetarium::GetUniversalTime() - static_cast<double>(GameSettings::WARP_TO_MANNODE_MARGIN));
        return;
    }
    if (InputLockManager::IsUnlocked(ControlTypes::MANNODE_DELETE)) {
        if (InputLockManager::IsLocked(ControlTypes::WARPTO_LOCK) && TimeWarp::fetch != nullptr) TimeWarp::fetch->CancelAutoWarp(0);
        node->RemoveSelf();
    } else {
        h.messages.PostScreenMessage(Localizer::Format("#autoLOC_460852"), 3.0f, KSPCORE_MESSAGE_UPPER_CENTER,
                                     InputEnvironment::realtimeSinceStartup);
    }
}

// the map click's "set as target" (MapContextMenuOptions.SetAsTarget) and the clear
void TargetCommand(int kind, int i0) {
    if (kind == KSPCORE_CMD_CLEAR_TARGET) {
        FlightGlobals::SetVesselTarget(nullptr);
    } else if (kind == KSPCORE_CMD_SET_TARGET_VESSEL) {
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != FlightGlobals::ActiveVessel && static_cast<int>(v->persistentId) == i0) {
                FlightGlobals::SetVesselTarget(v);
                break;
            }
    } else {
        for (CelestialBody* b : FlightGlobals::Bodies())
            if (b->flightGlobalsIndex == i0) {
                if (ITargetable* t = BodyTargetable(*b)) FlightGlobals::SetVesselTarget(t);
                break;
            }
    }
}

// The panel's live reads: ResourceDisplay.cs:301-376 (which parts) and ResourceItem.cs:92-135 (the sums). KSP runs ResourceItem's
// FixedUpdate every physics step; here it runs once per frame over the steps of that frame (the same values at one step per frame).
void UpdateResources(HudState& h, const kspcore_snapshot_view& s) {
    KSP::UI::Screens::ResourceDisplay& panel = h.resources;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (v == nullptr) return;
    std::vector<Part*> listed;
    std::unique_ptr<PartSet> stageSet;
    if (panel.showStage) {
        auto stageParts = std::make_shared<PartHashSet>();
        const int num2 = v->currentStage - 2;
        size_t count = v->parts.size();
        while (count-- > 0) {
            Part* part = v->parts[count];
            if (part->State() != PartStates::ACTIVE || !part->crossfeedPartSet) continue;
            for (Part* current : *part->crossfeedPartSet->GetParts())
                if (current->fields.inverseStage > num2) stageParts->Add(current);
        }
        stageSet = std::make_unique<PartSet>(stageParts);
        stageSet->RebuildInPlace();
        for (Part* p : *stageParts) listed.push_back(p);
    } else {
        listed.assign(v->parts.begin(), v->parts.end());
    }
    std::vector<uint64_t> key{v->persistentId, panel.showStage ? 1u : 0u};
    for (Part* p : listed) key.push_back(p->fields.flightID);
    if (key != h.resourceListKey) {
        std::vector<std::vector<KSP::UI::Screens::ResourceSample>> samples;
        for (Part* p : listed) {
            samples.emplace_back();
            PartResourceList& list = p->ResourceList();
            for (int i = 0; i < static_cast<int>(list.size()); ++i) {
                const PartResource& r = list.At(i);
                samples.back().push_back({r.info->id(), r.info->displayName(), r.amount, r.maxAmount, r.isVisible});
            }
        }
        panel.CreateResourceList(samples);
        h.resourceListKey = std::move(key);
    }
    const float dt = static_cast<float>(Time::fixedDeltaTime * static_cast<float>(s.frame.fixed_steps_last));
    for (KSP::UI::Screens::ResourceItem& item : panel.resourceItems) {
        if (s.frame.fixed_steps_last > 0) {
            double current = 0.0, total = 0.0;
            if (stageSet) {
                stageSet->GetConnectedResourceTotals(item.resourceID, current, total, true);
            } else {
                size_t count = v->parts.size();
                while (count-- > 0) {
                    const PartResource* r = v->parts[count]->ResourceList().Get(item.resourceID);
                    if (r != nullptr) {
                        total += r->maxAmount;
                        current += r->amount;
                    }
                }
            }
            item.FixedUpdate(current, total, dt);
        }
        item.Update();
    }
}

}  // namespace

void NodeCaptions::Update(const Orbit& orbit) {
    const double now[3] = {orbit.LAN, orbit.ApA(), orbit.PeA()}, shown[3] = {lan, apA, peA};
    if (!ap.empty() && std::memcmp(now, shown, sizeof now) == 0) return;
    lan = now[0];
    apA = now[1];
    peA = now[2];
    ap = OrbitRendererBase::apNodeCaption(orbit);
    pe = OrbitRendererBase::peNodeCaption(orbit);
    an = OrbitRendererBase::ascNodeCaption(orbit);
    dn = OrbitRendererBase::descNodeCaption(orbit);
}

const HudState& Hud() { return State(); }

FlightSources& Sources() {
    static FlightSources sources;
    return sources;
}

void HostSnapshot(const kspcore_snapshot_view& s, bool flightScene, bool trackingStation) {
    HudState& h = State();
    const float now = InputEnvironment::realtimeSinceStartup;
    bool loaded = false;
    for (uint32_t i = 0; i < s.event_count; ++i) loaded = loaded || s.events[i].kind == KSPCORE_EVENT_SCENE_LOADED;
    if (h.owner != &s || loaded || (!flightScene && h.valid)) ResetScene(h);
    h.owner = &s;
    ++h.revision;
    for (uint32_t i = 0; i < s.event_count; ++i) {
        const kspcore_event& e = s.events[i];
        if (e.kind == KSPCORE_EVENT_SCREEN_MESSAGE && e.text != nullptr)
            h.messages.PostScreenMessage(e.text, static_cast<float>(e.d[0]), e.a, now, e.b);
    }
    h.messages.Update(now);
    // WP-44c: our tracking station shows the orbit lines of every vessel and body, as the open map does, and nothing else of the HUD
    if (!flightScene) {
        h.orbits.clear();
        BuildStaging(h);  // the editor's stack (WP-41a); no StageManager in the other scenes: an invalid view
        if (trackingStation && s.frame.frame_count != 0) BuildOrbits(h, s);
        return;
    }
    if (s.frame.frame_count == 0) return;
    h.flight.mapIsEnabled = s.camera.map_valid != 0;
    UpdateFlightHud(h.flight, now - h.lastRealTime);
    h.lastRealTime = now;
    KSP_FRAME_LAP("views: navball, readouts, spline");
    BuildBurnAndTarget(h, s.camera.map_valid != 0);
    KSP_FRAME_LAP("views: burn, target");
    BuildOrbits(h, s);
    KSP_FRAME_LAP("views: orbit lines");
    BuildStaging(h);
    KSP_FRAME_LAP("views: staging");
    BuildStatus(h);
    KSP_FRAME_LAP("views: status");
    BuildConics(h, s);
    KSP_FRAME_LAP("views: conics");
    UpdateResources(h, s);
    KSP_FRAME_LAP("views: resources");
    h.valid = true;
}

void HostCommand(int kind, int i0) {
    HudState& h = State();
    if (kind == KSPCORE_CMD_CYCLE_SPEED_MODE && h.valid) {
        FlightGlobals::CycleSpeedModes();
    } else if (kind == KSPCORE_CMD_RESOURCE_MODE) {
        h.resources.showStage = !h.resources.showStage;  // ResourceDisplay.cs:465 ToggleStageView
    } else if (kind == KSPCORE_CMD_ALTIMETER_MODE && h.flight.started) {
        Vessel* v = FlightGlobals::ActiveVessel;
        h.flight.altitudeTumbler.vesselState = v != nullptr ? &v->altimeterDisplayState : nullptr;
        h.flight.altitudeTumbler.ChangeAltimeterMode();
    } else if (kind == KSPCORE_CMD_SET_TARGET_VESSEL || kind == KSPCORE_CMD_SET_TARGET_BODY || kind == KSPCORE_CMD_CLEAR_TARGET) {
        if (h.valid) TargetCommand(kind, i0);
    } else if (kind == KSPCORE_CMD_BURN_PERCENT && h.valid && h.burn.shown) {
        if (i0 < 0) h.burn.PercentMinus(GameSettings::DELTAV_BURN_PERCENTAGE);
        if (i0 > 0) h.burn.PercentPlus(GameSettings::DELTAV_BURN_PERCENTAGE);
    } else if (kind == KSPCORE_CMD_BURN_EXTENDED) {
        GameSettings::EXTENDED_BURNTIME = i0 != 0;  // NavBallBurnVector.cs:165 SetAdvancedMode
    } else if (kind == KSPCORE_CMD_BURN_DISMISS) {
        BurnButton(h, false);
    } else if (kind == KSPCORE_CMD_WARP_TO_MANEUVER) {
        BurnButton(h, true);
    } else if (kind == KSPCORE_CMD_MAP_FILTER_TOGGLE || kind == KSPCORE_CMD_MAP_FILTER_SOLO) {
        SaveEnvironment& env = SaveEnvironment::Current();
        const bool serenity = env.IsExpansionInstalled("Serenity");
        int& filter = env.mapViewFilteringVesselTypeFilter;
        filter = kind == KSPCORE_CMD_MAP_FILTER_SOLO ? SoloFilter(filter, i0, serenity) : SetFilter(filter ^ i0, serenity);
    }
}

void ReleaseFlightUi() { State().targeter.Release(); }

void SetBodyOrbitRatios(int bodyId, float lower, float upper) { State().bodyCamRatios[bodyId] = {lower, upper}; }

}  // namespace ksp::ui
