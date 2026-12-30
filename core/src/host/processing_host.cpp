// WP-28c: see processing_host.hpp.
#include "processing_host.hpp"

#include <iterator>
#include <utility>
#include <vector>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/misc_modules.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/planetary_resources.hpp"
#include "ksp/resources/resource_flow_host.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/thermal/thermal_modules.hpp"
#include "ksp/vessel/vessel.hpp"

#include "host_internal.hpp"

namespace ksp::host {
namespace {
// A window counts as open while the shell keeps reading it. It reads every frame; the margin is for a shell that skips some.
constexpr uint64_t kWindowFrames = 10;
}  // namespace

void ProcessingHost::Prepare() {
    ResourceScenario::Register();
    ResourceCache::getConfigNodes = [](const std::string& type) { return ProcessGameData().database.GetConfigNodes(type); };
    ResourceEnvironment::bodies = []() -> const std::vector<CelestialBody*>& { return FlightGlobals::Bodies(); };
    ResourceEnvironment::universalTime = [] { return Planetarium::GetUniversalTime(); };
    // new KSPRandom() of a new game's seeds (ResourceGameSettings.cs:49): Environment.TickCount, from the host's start in a repeatable run
    ResourceEnvironment::tickCount = [this] {
        return GameProcess::Config().guidSeed != 0 ? static_cast<int32_t>(milliseconds_) : SaveEnvironment::Current().TickCount();
    };
    if (ResourceSetup::database != &ProcessGameData().database) {
        ResourceSetup::database = &ProcessGameData().database;
        ResourceSetup::ResetConfig();
    }
    ResourceProcessingEnvironment::screenMessages.clear();
    windows_.clear();
    frame_ = 0;
    ResourceFlowEnvironment::partActionUIContains = [this](const Part* p) { return WindowOpen(p); };
    DeployablesEnvironment::partActionUIContains = [this](const Part* p) { return WindowOpen(p); };  // the sunlight line of a solar panel
    ModuleGPSEnvironment::itemListContains = [this](Part& p) { return WindowOpen(&p); };
    prepared_ = true;
    SetClocks();
}

void ProcessingHost::Start() {
    if (ResourceScenario* s = ResourceScenario::Instance()) s->Start();
}

void ProcessingHost::SetClocks() {
    const float level = Vessel::env.timeSinceLevelLoad;
    const bool ready = FlightGlobals::ready;
    ResourceProcessingEnvironment::timeSinceLevelLoad = level;
    ResourceProcessingEnvironment::flightReady = ready;
    ThermalModuleEnvironment::timeSinceLevelLoad = level;
    ThermalModuleEnvironment::flightGlobalsReady = ready;
    ThermalModuleEnvironment::universalTime = Planetarium::GetUniversalTime();
    ThermalModuleEnvironment::loadedSceneIsFlight = ResourceFlowEnvironment::LoadedSceneIsFlight();
}

bool ProcessingHost::WindowOpen(const Part* part) const { return !windows_.empty() && windows_.count(part) != 0; }

void ProcessingHost::WindowRead(Part& part) {
    if (!prepared_) return;
    const bool opened = windows_.insert_or_assign(&part, frame_).second;
    if (opened) {
        events::GameEvents::onPartActionUICreate.Fire(&part);  // UIPartActionWindow.cs:376 (Setup)
        // WP-FIX-27: the window is on screen (a docking port then offers its rotation, ModuleDockingNode.OnPartMenuOpen)
        events::GameEvents::onPartActionUIShown.Fire(nullptr, &part);
    }
}

void ProcessingHost::Update(const std::function<void(const std::string& text, float duration)>& show) {
    ++frame_;
    milliseconds_ += 1000.0 * static_cast<double>(Time::deltaTime);
    for (auto it = windows_.begin(); it != windows_.end();) it = it->second + kWindowFrames < frame_ ? windows_.erase(it) : std::next(it);
    if (ResourceProcessingEnvironment::screenMessages.empty()) return;
    std::vector<std::string> messages;
    messages.swap(ResourceProcessingEnvironment::screenMessages);
    for (const std::string& m : messages) show(m, 5.0f);  // ScreenMessages.PostScreenMessage(.., 5f, UPPER_CENTER) in every one of these modules
}

void ProcessingHost::End() {
    if (!prepared_) return;
    prepared_ = false;
    windows_.clear();
    ResourceProcessingEnvironment::screenMessages.clear();
    ResourceFlowEnvironment::partActionUIContains = nullptr;
    DeployablesEnvironment::partActionUIContains = nullptr;
    ModuleGPSEnvironment::itemListContains = nullptr;
    ResourceCache::getConfigNodes = nullptr;
    ResourceSetup::database = nullptr;  // the process may load other game data before the next game (capi.lifetime)
    ResourceSetup::ResetConfig();
    ResourceEnvironment::bodies = nullptr;
    ResourceEnvironment::universalTime = nullptr;
    ResourceEnvironment::tickCount = nullptr;
    // the values of a process without a host (the unit tests')
    ResourceProcessingEnvironment::timeSinceLevelLoad = ThermalModuleEnvironment::timeSinceLevelLoad = 10.0f;
    ResourceProcessingEnvironment::flightReady = ThermalModuleEnvironment::flightGlobalsReady = true;
    ThermalModuleEnvironment::universalTime = 0.0;
    ThermalModuleEnvironment::loadedSceneIsFlight = true;
}

}  // namespace ksp::host
