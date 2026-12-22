// WP-UE-04: see ksp/ui/hud_host.hpp. No ported statement: the models are ksp/ui/flight_hud.hpp and ksp/ui/screen_messages.hpp.
#include "ksp/ui/hud_host.hpp"

#include <cstring>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/frame_profile.h"
#include "ksp/core/unity_time.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/resources/part_resource_list.hpp"
#include "ksp/resources/part_set.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/delta_v.hpp"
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
    constexpr int kDrawAllIcons = 3;  // MapViewFiltering / DiscoveryInfo are not ported: every icon type on, everything known
    o.apVisible = OrbitRendererBase::apIconVisible(orbit, true, true, kDrawAllIcons);
    o.peVisible = OrbitRendererBase::peIconVisible(orbit, ref, true, true, kDrawAllIcons);
    captions.Update(orbit);
    o.apCaption = captions.ap;
    o.peCaption = captions.pe;
    o.anCaption = captions.an;
    o.dnCaption = captions.dn;
    return o;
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
        o.captionLine1 = OrbitRendererBase::vesselCaptionLine1(v.orbit());
        o.captionLine2 = OrbitRendererBase::vesselCaptionLine2(v.orbit());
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
        h.orbits.push_back(std::move(o));
    }
}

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
            o.partId = i->part->fields.flightID;
            o.icon = i->part->fields.stagingIcon.value_or(std::string());
            o.inverseStage = i->InverseStage();
            o.groupLeadId = i->groupLead != nullptr && i->groupLead->part != nullptr ? i->groupLead->part->fields.flightID : 0u;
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

void HostSnapshot(const kspcore_snapshot_view& s, bool flightScene) {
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
            h.messages.PostScreenMessage(e.text, static_cast<float>(e.d[0]), e.a, now);
    }
    h.messages.Update(now);
    if (!flightScene || s.frame.frame_count == 0) return;
    h.flight.mapIsEnabled = s.camera.map_valid != 0;
    UpdateFlightHud(h.flight, now - h.lastRealTime);
    h.lastRealTime = now;
    KSP_FRAME_LAP("views: navball, readouts, spline");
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

void HostCommand(int kind, int /*i0*/) {
    HudState& h = State();
    if (kind == KSPCORE_CMD_CYCLE_SPEED_MODE && h.valid) {
        FlightGlobals::CycleSpeedModes();
    } else if (kind == KSPCORE_CMD_RESOURCE_MODE) {
        h.resources.showStage = !h.resources.showStage;  // ResourceDisplay.cs:465 ToggleStageView
    } else if (kind == KSPCORE_CMD_ALTIMETER_MODE && h.flight.started) {
        Vessel* v = FlightGlobals::ActiveVessel;
        h.flight.altitudeTumbler.vesselState = v != nullptr ? &v->altimeterDisplayState : nullptr;
        h.flight.altitudeTumbler.ChangeAltimeterMode();
    }
}

}  // namespace ksp::ui
