// WP-44c: the TRACKSTATION scene in the game host: the planetarium at the saved time with the vessels on rails, the map camera, time warp,
// the commands of our tracking station (kspcore/kspcore_tracking.h) and the save on leaving. game_host.cpp only creates it at the scene's
// start, hands it the commands and asks it for its part of the snapshot.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/ui/tracking_station.hpp"
#include "kspcore/kspcore_frame.h"

namespace ksp {
class CelestialBody;
class CelestialSystem;
class CoroutineScheduler;
class Planetarium;
class PlayerLoop;
}

namespace ksp::host {

class CareerHost;

// what the scene needs of the host
struct TrackingStationDeps {
    CelestialSystem* system = nullptr;
    Planetarium* planetarium = nullptr;
    PlayerLoop* loop = nullptr;
    CoroutineScheduler* scheduler = nullptr;
    std::string saveFolder;
    CareerHost* career = nullptr;  // the ScenarioModules' seams and their Start / Update (the host ends it)
    std::function<void()> attachHeightPqs;
    std::function<void()> applyCommands;  // the host's command queue (ours come back to Command)
    std::function<void(const std::string& message, float duration)> screenMessage;
    std::function<bool()> pointerOverUI;
    std::function<float()> unscaledDeltaTime;
};

// what kspcore_tracking_* hands out, refreshed once per frame
struct TrackingState {
    uint64_t revision = 0;  // unique over every station of the process, one per Refresh
    double ut = 0.0;
    std::vector<ksp::ui::ts::Row> rows;
    int totalCount = 0;
    ksp::ui::ts::Options options;
    uint32_t selected = 0, confirmEnd = 0, focusVessel = 0;
    int focusBody = -1;
    int lastCommand = 0;
    bool lastOk = false;
    std::string message, confirmText;
    uint32_t messageSerial = 0;
    bool hasSelected = false;
    ksp::ui::ts::VesselPanel panel;  // of the selected vessel
    std::string refusals[static_cast<int>(ksp::ui::ts::Action::Count)];
    unsigned allowedTypes = 0;
};

class TrackingStationHost {
public:
    // loads <saveFolder>/persistent (or keeps the current game when there is none) and starts the scene; throws when there is no game
    explicit TrackingStationHost(TrackingStationDeps deps);
    ~TrackingStationHost();
    TrackingStationHost(const TrackingStationHost&) = delete;
    TrackingStationHost& operator=(const TrackingStationHost&) = delete;

    // false: not ours, the host's own handling goes on
    bool Command(const kspcore_command& c);
    // "persistent" as the scene has it now (leaving the scene, the main menu, the shell's save); false when it could not be written
    bool Save(const std::string& file = "persistent", const std::string& folder = std::string());

    CelestialBody* Home() const;
    // the snapshot: the frame's warp state, the vessels on rails and the map camera
    void FillFrame(kspcore_frame_state& frame) const;
    void FillVessels(std::vector<kspcore_vessel_state>& vessels, std::deque<std::string>& text, const Vector3d& centre) const;
    void FillCamera(kspcore_camera_state& camera, const Vector3d& centre) const;

    // rebuilds the view (the host calls it once per snapshot)
    const TrackingState& Refresh();
    const TrackingState& State() const;
    ksp::ui::ts::BodyPanel Body(int bodyId) const;  // bodyId -1 in the result: no such body

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
