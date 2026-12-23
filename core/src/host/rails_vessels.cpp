// WP-FIX-12: see rails_vessels.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "rails_vessels.hpp"

#include <memory>
#include <vector>

#include "flight_frame.hpp"
#include "ksp/career/career.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {
namespace {

constexpr int kFrameCountBase = 1000000;

// Game.cs:125 CurrenciesAvailable
bool CurrenciesAvailable() {
    const Game* g = HighLogic::CurrentGame();
    if (g == nullptr) return true;
    switch (g->Mode) {
        default: return true;
        case Game::Modes::SCIENCE_SANDBOX: return ResearchAndDevelopment::Instance != nullptr;
        case Game::Modes::CAREER: return Funding::Instance != nullptr && ResearchAndDevelopment::Instance != nullptr && Reputation::Instance != nullptr;
    }
}

}  // namespace

void RailsVessels::Begin(const World& world, double universalTime) {
    End();
    world_ = world;
    active_ = true;
    FlightGlobals::Clear();
    Vessel::SpawnedVessels().clear();
    Vessel::env = VesselEnvironment{};
    Vessel::env.LoadedSceneIsFlight = false;
    Vessel::env.frameCount = kFrameCountBase;
    Vessel::env.pqsSurfaceHeight = [](CelestialBody& b, const Vector3d& n) {
        return b.pqsController != nullptr ? b.pqsController->GetSurfaceHeight(n, true) : b.Radius;
    };
    Vessel::env.currenciesAvailable = CurrenciesAvailable;
    SetHomeReferenceFrame(world_.system->Bodies(), *world_.home, world_.homeHoldsWorld);
    if (world_.attachHeightPqs) world_.attachHeightPqs();
    FlightGlobals::ready = false;  // no active vessel: nothing loads or unpacks (Vessel.cs:3010)
    FlightGlobals::ActiveVessel = nullptr;
    FlightGlobals::currentMainBody = world_.home;
    world_.planetarium->fixedDeltaTime = 0.02;
    world_.planetarium->timeScale = 1.0;
    Time::fixedDeltaTime = 0.02f;
    Time::timeScale = 1.0f;
    Planetarium::SetUniversalTime(universalTime);
    world_.planetarium->UpdateCBs();
    levelFrame0_ = Time::frameCount;
}

// Vessel.Start (Vessel.cs:1597) and OrbitDriver.Start (OrbitDriver.cs:98): before the latter an orbit is not followed and no sphere of
// influence is ever left. A landed vessel's driver is not started: it would take the orbit from Vessel.CoMD, which nothing has set yet
// (OrbitDriver.cs:226), and KSP then saves an orbit about the world's origin for it; here the ORBIT of the save stays.
void RailsVessels::Started() {
    for (Vessel* v : std::vector<Vessel*>(FlightGlobals::Vessels)) {
        if (v == nullptr || v->loaded || v->lastBody != nullptr) continue;
        v->Start();
        if (v->orbitDriver != nullptr && !v->orbitDriver->Ready() && v->orbitDriver->updateMode == OrbitDriver::UpdateMode::UPDATE)
            v->orbitDriver->Start();
    }
}

// the order of the flight scene without physics (ksp/vessel/flight_scene.hpp)
void RailsVessels::FixedUpdate() {
    if (!active_) return;
    Started();  // vessels made since the last step
    Vessel::env.frameCount = kFrameCountBase + 1000 + (Time::frameCount - levelFrame0_);
    world_.planetarium->FixedUpdate();
    FlightScene::FixedUpdate();
}

void RailsVessels::Update() {
    if (!active_) return;
    Vessel::env.timeSinceLevelLoad += Time::deltaTime;
    Vessel::env.deltaTime = Time::deltaTime;
    FlightScene::Update();
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->orbitDriver != nullptr) v->orbitDriver->RunDelayedCalls();  // Invoke("unlockFrameSwitch", 1f): OrbitDriver.cs:332
}

void RailsVessels::LateUpdate() {
    if (active_) FlightScene::LateUpdate();
}

void RailsVessels::End() {
    if (!active_) return;
    active_ = false;
    FlightGlobals::Clear();
    Vessel::SpawnedVessels().clear();
    Vessel::env = VesselEnvironment{};
    world_.planetarium->timeScale = 1.0;
    Time::timeScale = 1.0f;
    Time::fixedDeltaTime = 0.02f;
}

void RailsVessels::Reread(Game& game) {
    if (!game.flightState) return;
    ConfigNode node("FLIGHTSTATE");
    game.flightState->Save(node);
    // GamePersistence.LoadGame (GamePersistence.cs:228): without it every vessel would meet its own old id and get a new one
    SaveEnvironment::Current().persistentIds.ClearpersistentIdDictionaries();
    game.flightState = std::make_shared<FlightState>(node, &game);
}

}  // namespace ksp::host
