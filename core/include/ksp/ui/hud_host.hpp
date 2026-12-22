// WP-UE-04: the state behind the C ABI domain "view" (kspcore/kspcore_view.h): one set of UI view-models per process, refreshed from
// the game host's snapshot. KSP's UI objects are scene MonoBehaviours, so everything here is dropped at each scene load.
//
// The game host calls HostSnapshot once at the end of every snapshot it builds and HostCommand for a command it does not handle
// itself; nothing here changes the simulation except what the C# UI changes (FlightGlobals.speedDisplayMode and
// Vessel.altimeterDisplayState, through the two commands and AltitudeTumbler's DEFAULT -> ASL write).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ksp/ui/flight_hud.hpp"
#include "ksp/ui/resource_display.hpp"
#include "ksp/ui/screen_messages.hpp"
#include "kspcore/kspcore_c.h"

namespace ksp::ui {

// one orbit line of the map view (an OrbitRendererBase's published values), in the dominant body frame
struct OrbitLine {
    int32_t vesselId = 0, bodyId = -1, referenceBodyId = -1;
    std::vector<double> points, sampleE;  // 3 per point; 1 per point
    int drawEnd = 0;
    Vector3d ap, pe, an, dn;
    bool apVisible = false, peVisible = false;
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
    std::vector<StagingIconState> icons;
};
struct StagingState {
    bool valid = false;
    int currentStage = 0;
    std::vector<StagingStageState> stages;
};

struct HudState {
    const kspcore_snapshot_view* owner = nullptr;  // the sim's snapshot (its address identifies the game host)
    uint64_t revision = 0;                         // bumped by every HostSnapshot
    bool valid = false;                            // a flight scene has run a frame
    FlightHudView flight;
    ScreenMessages messages;
    std::vector<OrbitLine> orbits;
    StagingState staging;
    KSP::UI::Screens::ResourceDisplay resources;
    std::vector<uint64_t> resourceListKey;  // what CreateResourceList was last run for (ResourceDisplay.cs:251 isDirty)
    float lastRealTime = 0.0f;
};

const HudState& Hud();
void HostSnapshot(const kspcore_snapshot_view& snapshot, bool flightScene);
void HostCommand(int kind, int i0);

}  // namespace ksp::ui
