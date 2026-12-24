// WP-28c: what the resource converters, drills, scanners and the heat modules ask of the running game besides their own part: the
// ResourceScenario of the save (ResourceScenario.cs: without it a converter does nothing, BaseConverter.cs:502), the bodies and resource
// configs of the ResourceMap, the clocks (Planetarium, Time.timeSinceLevelLoad, FlightGlobals.ready), whether the part's window is open, and
// the way of their screen messages to the player. The modules themselves are called by PartModuleForces (ksp/physics/part_processing.hpp).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace ksp {
class Part;
}

namespace ksp::host {

class ProcessingHost {
public:
    ~ProcessingHost() { End(); }
    // a new scene, before it loads the game's ScenarioModules
    void Prepare();
    // the scenarios are loaded: Unity's Start of ResourceScenario (ResourceScenario.cs:38)
    void Start();
    // before the vessels' FixedUpdate / Update: the statics the modules read
    void SetClocks();
    // once a frame: the windows nobody asked for any more are closed; the modules' screen messages go to `show`
    void Update(const std::function<void(const std::string& text, float duration)>& show);
    // the shell reads the window of this part of the flight (kspcore_part_window)
    void WindowRead(Part& part);
    void End();

private:
    bool WindowOpen(const Part* part) const;
    std::map<const Part*, uint64_t> windows_;  // the frame it was read last (looked up only: the order does not matter)
    uint64_t frame_ = 0;
    double milliseconds_ = 0.0;             // the tick count of a repeatable run
    bool prepared_ = false;
};

}  // namespace ksp::host
