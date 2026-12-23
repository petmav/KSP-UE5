// WP-58a: the game's debug console (ConsoleCommands.cs, DebugScreenConsole.cs) and the Alt+F12 cheats (KSP/UI/Screens/DebugToolbar) for
// the game host. Owned by GameHost for its whole life; CheatOptions and HackGravity are process state while it lives.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "debug_screens.hpp"

namespace ksp {
class VesselDeltaV;
class Vessel;
}

namespace ksp::host {

struct DebugDeps {
    std::function<bool()> inFlight;                                    // a flight scene is running
    std::function<void()> exitMapView;                                 // MapView.ExitMapView
    std::function<void(const std::string&, float)> screenMessage;      // ScreenMessages.PostScreenMessage
    std::function<VesselDeltaV*()> deltaV;                             // the active vessel's, in flight
    std::function<void(Vessel&)> switchVessel;                         // FlightGlobals.ForceSetActiveVessel
    std::function<bool(const std::string&, int)> flyVessel;            // out of flight: save folder, vessel index of "persistent"
    std::function<bool(bool)> settings;                               // true: save, false: load
};

struct DebugCommandInfo {
    const char* name;
    const char* help;
};

// a switch or figure a debug window shows (kspcore_debug_values)
struct DebugValue {
    const char* group;  // "cheat", "gravity", "physics"
    const char* name;
    bool isSwitch;
    double value, original;
};

class DebugHost {
public:
    explicit DebugHost(DebugDeps deps);
    ~DebugHost();

    // status: KSPCORE_CONSOLE_*
    int Execute(const std::string& line);
    const std::string& Output() const;

    static size_t CommandCount();
    static DebugCommandInfo Command(size_t i);
    static uint32_t Cheats();

    void SceneStarted();
    std::vector<DebugValue> Values() const;
    // KSPCORE_CONSOLE_*; a switch takes 0 / not 0
    int SetValue(const std::string& group, const std::string& name, double value);
    // the last queries' rows: their strings live until the next call
    const std::vector<DebugContractRow>& Contracts();
    const std::vector<DebugKerbalRow>& Kerbals();
    // once per frame (and at a scene start): the switches reach their modules, the pending calls of the setters run
    void Frame();

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
