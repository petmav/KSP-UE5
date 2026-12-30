// WP-UE-04: the state behind the C ABI domain "view" (kspcore/kspcore_view.h): one set of UI view-models per process, refreshed from
// the game host's snapshot. KSP's UI objects are scene MonoBehaviours, so everything here is dropped at each scene load.
//
// The game host calls HostSnapshot once at the end of every snapshot it builds and HostCommand for a command it does not handle
// itself; nothing here changes the simulation except what the C# UI changes (FlightGlobals.speedDisplayMode and
// Vessel.altimeterDisplayState, through the two commands and AltitudeTumbler's DEFAULT -> ASL write).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ksp/ui/burn_vector.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/ui/orbit_targeter.hpp"
#include "ksp/ui/flight_panels.hpp"
#include "ksp/ui/resource_display.hpp"
#include "ksp/ui/screen_messages.hpp"
#include "kspcore/kspcore_c.h"

namespace ksp {
class VesselDeltaV;
}

namespace ksp::ui {

// one orbit line of the map view (an OrbitRendererBase's published values), in the dominant body frame
struct OrbitLine {
    int32_t vesselId = 0, bodyId = -1, referenceBodyId = -1;
    int32_t vesselType = -1;  // Vessel.vesselType of a vessel's orbit
    std::vector<double> points, sampleE;  // 3 per point; 1 per point
    int drawEnd = 0;
    Vector3d ap, pe, an, dn;
    bool apVisible = false, peVisible = false;
    float lineOpacity = 1.0f;          // OrbitRendererBase.lineOpacity
    bool opacityKnown = true;          // false: a body's camera ratios (prefab values) were not given
    bool lineActive = false;           // OrbitRenderer.GetActive: draw the line
    bool iconVisible = false;          // the object's own icon
    std::string apCaption, peCaption, anCaption, dnCaption, captionLine1, captionLine2;
};

// the staging stack as StageManager holds it (the models are ksp/staging/stage_manager.hpp, WP-16)
struct StagingIconState {
    uint32_t partId = 0, groupLeadId = 0, groupedCount = 0;
    std::string icon;
    int inverseStage = 0;
    bool grouped = false, expanded = false, active = false;
};
struct StagingStageState {
    int inverseStage = 0;
    bool hasDeltaV = false;
    float dvVac = 0.0f, dvAsl = 0.0f, dvActual = 0.0f, twrVac = 0.0f, twrAsl = 0.0f, twrActual = 0.0f, startMass = 0.0f, endMass = 0.0f;
    double burnTime = 0.0;
    std::vector<StagingIconState> icons;
};
struct StagingState {
    bool valid = false;
    int currentStage = 0;
    std::vector<StagingStageState> stages;
    bool deltaVReady = false;
    double totalDvVac = 0.0, totalDvAsl = 0.0, totalDvActual = 0.0, totalBurnTime = 0.0;
};

struct FlightStatus {
    float throttle = 0.0f;
    double gForce = 0.0;
    bool sas = false, rcs = false, sasUiVisible = false;
    int sasMode = 0;
    uint32_t sasShown = 0, sasUsable = 0, sasLit = 0;
    float pitch = 0.0f, yaw = 0.0f, roll = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
    bool precisionMode = false;
    float atmosphere = 0.0f;
};

// the flight scene's objects the panels read that are no statics of their own (the game host sets and clears them)
struct FlightSources {
    VesselDeltaV* deltaV = nullptr;
};
FlightSources& Sources();

// WP-PERF-1: a body's node captions with the values they show; its orbit never changes, so on the open map they are formatted once
struct NodeCaptions {
    double lan = 0.0, apA = 0.0, peA = 0.0;
    std::string ap, pe, an, dn;  // `ap` is empty until the first Update
    void Update(const Orbit& orbit);
};

struct HudState {
    const kspcore_snapshot_view* owner = nullptr;  // the sim's snapshot (its address identifies the game host)
    uint64_t revision = 0;                         // bumped by every HostSnapshot
    bool valid = false;                            // a flight scene has run a frame
    FlightHudView flight;
    ScreenMessages messages;
    std::vector<OrbitLine> orbits;
    std::map<int, NodeCaptions> bodyCaptions;  // by flightGlobalsIndex
    StagingState staging;
    FlightStatus status;
    std::vector<PatchView> patches;
    std::vector<ManeuverView> maneuvers;
    KSP::UI::Screens::ResourceDisplay resources;
    std::vector<uint64_t> resourceListKey;  // what CreateResourceList was last run for (ResourceDisplay.cs:251 isDirty)
    float lastRealTime = 0.0f;
    // WP-UE-04c
    BurnReadouts burn;
    BurnInput burnInput;
    uint32_t burnVesselId = 0;
    OrbitTargeterHost targeter;
    std::vector<TargetMarker> targetMarkers;
    int32_t targetVesselId = 0, targetBodyId = -1, mapFilter = 0;
    std::map<uint64_t, float> lineOpacity;                  // per renderer: a vessel's persistentId, (1 << 40) | body index
    std::map<int, std::pair<float, float>> bodyCamRatios;   // OrbitRendererData lower / upper (seam; kept across scenes)
};

const HudState& Hud();
void HostSnapshot(const kspcore_snapshot_view& snapshot, bool flightScene, bool trackingStation = false);
void HostCommand(int kind, int i0);
// the flight scene's objects are going away (the target vessel's conic solver)
void ReleaseFlightUi();
// a body orbit's OrbitRendererData camera ratios (seam)
void SetBodyOrbitRatios(int bodyId, float lower, float upper);

}  // namespace ksp::ui
