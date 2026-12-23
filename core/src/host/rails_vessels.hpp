// WP-FIX-12: the vessels of a scene that has a planetarium but no flight (the space center and the tracking station). KSP makes them there
// too: SpaceCenterMain.cs:22 and SpaceTracking.cs:145 call Game.Load, whose FlightState.Load (FlightState.cs:164) creates a Vessel for every
// ProtoVessel. They stay unloaded and on rails: contracts, the progress tracking and the map read them through FlightGlobals.Vessels and
// ProtoVessel.vesselRef.
//
// The scene's order: Begin (the world at the saved time), Game.Load / FlightState.Load, Started, then a FixedUpdate / Update / LateUpdate of
// the scene's loop each, and End while nothing reads the vessels any more.
#pragma once

#include <functional>

namespace ksp {
class CelestialBody;
class CelestialSystem;
class Game;
class Planetarium;
}  // namespace ksp

namespace ksp::host {

class RailsVessels {
public:
    struct World {
        CelestialSystem* system = nullptr;
        Planetarium* planetarium = nullptr;
        CelestialBody* home = nullptr;
        // true: the home body holds the world, its attitude too (PSystemSetup.SetSpaceCentre, PSystemSetup.cs:978-993)
        bool homeHoldsWorld = false;
        std::function<void()> attachHeightPqs;  // every body's height-only PQS: the ground under a vessel (Vessel.CheckKill)
    };

    RailsVessels() = default;
    ~RailsVessels() { End(); }
    RailsVessels(const RailsVessels&) = delete;
    RailsVessels& operator=(const RailsVessels&) = delete;

    void Begin(const World& world, double universalTime);
    // the vessels exist: Unity's Start of each
    void Started();
    bool Active() const { return active_; }

    void FixedUpdate();  // Planetarium.FixedUpdate, then the vessels'
    void Update();
    void LateUpdate();

    // the vessels go; no ProtoVessel points at one afterwards
    void End();

    // The game's flight state as KSP's scenes get it: read back from its text (both scenes load the save). A captured one still points at
    // the last scene's vessels and parts.
    static void Reread(Game& game);

private:
    World world_;
    bool active_ = false;
    int levelFrame0_ = 0;
};

}  // namespace ksp::host
