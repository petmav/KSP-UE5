// WP-44c: see tracking_station_host.hpp. The scene objects KSP's TRACKSTATION scene has (the planetarium, the flight state's vessels, the
// TimeWarp, the PlanetariumCamera, the career ScenarioModules) wired by code; the screen itself is ours (ksp/ui/tracking_station.hpp).
// What an action does to the game is the game's, cited at each.
#include "tracking_station_host.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

#include "host_internal.hpp"
#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/career/career.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/timing_manager.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/mouse.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/space_center/space_center.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_tracking.h"

namespace ksp::host {
namespace {

namespace ts = ksp::ui::ts;
using GE = events::GameEvents;

// the ScenarioModules of the career that the recovery and the facility rules need. Every other SCENARIO of the save is written back as it
// was read: a module core cannot host fully would lose its data if it were made and saved.
const char* const kModules[] = {"Funding",           "Reputation",     "ResearchAndDevelopment", "ScenarioUpgradeableFacilities", "ProgressTracking",
                                "ScenarioAchievements", "StrategySystem", "VesselRecovery",       "ScenarioDestructibles"};

bool Hosted(const std::string& name) {
    return std::any_of(std::begin(kModules), std::end(kModules), [&name](const char* m) { return name == m; });
}

constexpr int kFrameCountBase = 1000000;

}  // namespace

struct TrackingStationHost::Impl {
    TrackingStationDeps deps;
    CelestialBody* home = nullptr;
    std::vector<std::shared_ptr<ProtoScenarioModule>> scenarios;  // every SCENARIO of the save, hosted or not
    std::unique_ptr<GameVariables> variables;
    std::unique_ptr<SpaceCenter> spaceCenter;
    TimeWarp tw;
    TimeWarpEnvironment twEnv;
    std::unique_ptr<PlanetariumCamera> camera;
    std::vector<std::unique_ptr<MapObject>> mapObjects;
    TrackingState state;
    bool listening = false;
    bool saved = false;  // the save of the leave is written
    int levelFrame0 = 0;
    // the factory's registrations before the scene: the other scenes of this host do not run the career modules, so they are put back
    std::vector<std::pair<std::string, ScenarioModuleFactory::Creator>> registered;
    bool canTrack = true;

    ~Impl() { Teardown(); }

    void Teardown() {
        if (listening) GE::onGameSceneLoadRequested.Remove(this, &Impl::OnSceneLoadRequested);
        listening = false;
        if (deps.loop != nullptr) deps.loop->RemoveScript("KspHost.Tracking");
        PlanetariumCamera::env = PlanetariumCameraEnvironment{};
        camera.reset();
        mapObjects.clear();
        FlightGlobals::Clear();
        Vessel::SpawnedVessels().clear();
        if (TimeWarp::environment == &twEnv) TimeWarp::environment = nullptr;
        if (deps.planetarium != nullptr) deps.planetarium->timeScale = 1.0;
        Time::timeScale = 1.0f;
        Time::fixedDeltaTime = 0.02f;
        InputLockManager::RemoveControlLock("TimeWarpLock");
        InputLockManager::RemoveControlLock("TimeWarpTo");
        CareerEnvironment::Reset();
        ScienceEnvironment::Reset();
        for (const auto& [name, before] : registered) ScenarioModuleFactory::Swap(name, before);
        registered.clear();
        spaceCenter.reset();
        variables.reset();
        Vessel::env = VesselEnvironment{};
    }

    // ---- the career's seams (what Funding / R&D / Reputation / VesselRecovery ask of the scene) -----------------------------------
    void Seams() {
        const std::string gameRoot = GameProcess::Config().gameRoot;
        ScienceEnvironment::getConfigNodes = [](std::string_view type) { return ProcessGameData().database.GetConfigNodes(type); };
        ScienceEnvironment::loadedParts = [] {
            std::vector<const AvailablePart*> v;
            for (const auto& p : ProcessGameData().parts.loadedParts) v.push_back(p.get());
            return v;
        };
        ScienceEnvironment::loadConfigFile = [gameRoot](const std::string& path) { return ConfigNode::Load(gameRoot + "/" + path); };
        ScienceEnvironment::fundingInstanceExists = [] { return Funding::Instance != nullptr; };
        ScienceEnvironment::rndFacilityLevel = [] {
            return ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::ResearchAndDevelopment);
        };
        ScienceEnvironment::currencyEffectDelta = [](TransactionReasons reason, float science) {
            CurrencyModifierQuery q(reason, 0.0f, science, 0.0f);
            GE::Modifiers.OnCurrencyModifierQuery.Fire(&q);
            GE::Modifiers.OnCurrencyModified.Fire(&q);
            return q.GetEffectDelta(Currency::Science);
        };
        // SpaceCenter.cs:51: the space center's latitude / longitude from the KSC's place on the home world
        spaceCenter = std::make_unique<SpaceCenter>();
        spaceCenter->cb = home;
        spaceCenter->identityFrame = true;
        for (const PQSCityPrefab& p : StockPQSCities())
            if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") {
                const Vector3d radial(p.repositionRadial[0], p.repositionRadial[1], p.repositionRadial[2]);
                spaceCenter->transformPosition = [radial] { return radial; };
            }
        spaceCenter->Start();
        CareerEnvironment& c = CareerEnvironment::Current();
        c.scheduler = deps.scheduler;
        c.rndPresent = [] { return ResearchAndDevelopment::Instance != nullptr; };
        c.rndScience = [] { return ResearchAndDevelopment::Instance != nullptr ? ResearchAndDevelopment::Instance->Science() : 0.0f; };
        c.rndAddScience = [](float v, TransactionReasons r) {
            if (ResearchAndDevelopment::Instance != nullptr) ResearchAndDevelopment::Instance->AddScience(v, r);
        };
        c.rndCanAfford = [](float v) { return ResearchAndDevelopment::CanAfford(v); };
        c.spaceCenterBody = [this] { return home; };
        c.spaceCenterGreatCircleDistance = [this](double lat, double lon) {
            return spaceCenter->GreatCircleDistance(home->GetRelSurfaceNVector(lat, lon));
        };
    }

    // remembers what the factory had for each hosted module, then registers ours
    void Register() {
        for (const char* m : kModules) registered.emplace_back(m, ScenarioModuleFactory::Swap(m, {}));
        for (const auto& [name, before] : registered) ScenarioModuleFactory::Swap(name, before);
        RegisterCareerScenarioModules();
        ScenarioModuleFactory::Register("ResearchAndDevelopment", [](const std::string&) -> std::unique_ptr<ScenarioModule> {
            return std::make_unique<ResearchAndDevelopment>();
        });
    }

    // ---- the scene ----------------------------------------------------------------------------------------------------------------
    void Start() {
        for (CelestialBody* b : deps.system->Bodies())
            if (b->isHomeWorld) home = b;
        if (home == nullptr) throw std::runtime_error("no home world");
        // SpaceTracking.cs:146: the scene reads "persistent"
        if (!deps.saveFolder.empty()) {
            if (std::unique_ptr<Game> loaded = GamePersistence::LoadGame("persistent", deps.saveFolder, true, true)) {
                HighLogic::currentGameOwner = std::shared_ptr<Game>(std::move(loaded));
                HighLogic::CurrentGame(HighLogic::currentGameOwner.get());
            }
        }
        Game* game = HighLogic::CurrentGame();
        if (game == nullptr || !game->flightState) throw std::runtime_error("the tracking station needs a game");
        Register();
        Vessel::env = VesselEnvironment{};
        Vessel::env.LoadedSceneIsFlight = false;
        Vessel::env.frameCount = kFrameCountBase;
        Vessel::env.pqsSurfaceHeight = [](CelestialBody& b, const Vector3d& n) {
            return b.pqsController != nullptr ? b.pqsController->GetSurfaceHeight(n, true) : b.Radius;
        };
        for (CelestialBody* b : deps.system->Bodies()) b->inverseRotation = false;
        deps.attachHeightPqs();
        FlightGlobals::ready = false;  // no active vessel: nothing loads or unpacks (Vessel.cs:3010)
        FlightGlobals::ActiveVessel = nullptr;
        FlightGlobals::currentMainBody = home;
        deps.planetarium->fixedDeltaTime = 0.02;
        deps.planetarium->timeScale = 1.0;
        Time::fixedDeltaTime = 0.02f;
        Time::timeScale = 1.0f;
        Planetarium::SetUniversalTime(game->flightState->universalTime);
        deps.planetarium->UpdateCBs();
        twEnv.LoadedSceneValue = GameScenes::TRACKSTATION;
        TimeWarp::environment = &twEnv;
        tw.LoadStockPrefab();
        tw.Awake();
        tw.Start();
        if (GameVariables::Instance == nullptr) variables = std::make_unique<GameVariables>();
        Seams();
        // Game.cs:539 Load with the hosted modules only; the others are put back at the save
        scenarios = game->scenarios;
        std::vector<std::shared_ptr<ProtoScenarioModule>> hosted;
        for (const auto& p : scenarios)
            if (Hosted(p->moduleName.value_or(std::string()))) hosted.push_back(p);
        game->scenarios = hosted;
        game->Load();
        game->scenarios = scenarios;
        if (ScenarioRunner::Instance() != nullptr) {
            // the MonoBehaviour Start of the modules, which Unity calls before the first frame
            for (const std::unique_ptr<ScenarioModule>& m : ScenarioRunner::GetLoadedModules()) {
                if (auto* r = dynamic_cast<Reputation*>(m.get())) r->Start();
                if (auto* r = dynamic_cast<ResearchAndDevelopment*>(m.get())) r->Start();
                if (auto* r = dynamic_cast<ProgressTracking*>(m.get())) r->Start();
            }
        }
        canTrack = GameVariables::Instance->UnlockedSpaceObjectDiscovery(
            ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::TrackingStation));
        StartCamera();
        // added after the ScenarioRunner's own listener, so it runs before the modules are destroyed
        GE::onGameSceneLoadRequested.Add(this, &Impl::OnSceneLoadRequested);
        listening = true;
        levelFrame0 = Time::frameCount;
        deps.loop->AddScript("KspHost.Tracking", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal),
                             Delegate<void()>::Bind(this, &Impl::Update), Delegate<void()>::Bind(this, &Impl::FixedUpdate),
                             Delegate<void()>::Bind(this, &Impl::LateUpdate));
    }

    void StartCamera() {
        PlanetariumCameraEnvironment e;
        e.universalTime = [] { return Planetarium::GetUniversalTime(); };
        e.activeVesselMapObject = [] { return static_cast<MapObject*>(nullptr); };
        e.homeBodyMapObject = [this] { return ObjectOf(home); };
        e.pointerOverUI = deps.pointerOverUI;
        PlanetariumCamera::env = e;
        camera = std::make_unique<PlanetariumCamera>();
        camera->Awake();
        for (CelestialBody* b : deps.system->Bodies()) {
            auto m = std::make_unique<MapObject>();
            m->name = b->bodyName;
            m->celestialBody = b;
            m->bodyRadius = b->Radius;
            m->sphereOfInfluence = b->sphereOfInfluence;
            camera->AddTarget(m.get());
            mapObjects.push_back(std::move(m));
        }
        SyncMapObjects();
        camera->initialTarget = ObjectOf(home);
        camera->target = camera->initialTarget;
        camera->Start();
        camera->Activate();
        state.focusBody = home->flightGlobalsIndex;
    }

    MapObject* ObjectOf(const CelestialBody* b) const {
        for (const auto& m : mapObjects)
            if (m->celestialBody == b) return m.get();
        return nullptr;
    }
    MapObject* ObjectOf(const Vessel* v) const {
        for (const auto& m : mapObjects)
            if (m->vessel == v) return m.get();
        return nullptr;
    }

    void Drop(Vessel* v) {
        for (size_t i = 0; i < mapObjects.size(); ++i)
            if (mapObjects[i]->vessel == v) {
                camera->OnVesselDestroy(v, mapObjects[i].get());
                mapObjects.erase(mapObjects.begin() + static_cast<std::ptrdiff_t>(i));
                return;
            }
    }

    void SyncMapObjects() {
        for (size_t i = 0; i < mapObjects.size();) {
            Vessel* v = mapObjects[i]->vessel;
            if (v != nullptr && std::find(FlightGlobals::Vessels.begin(), FlightGlobals::Vessels.end(), v) == FlightGlobals::Vessels.end())
                Drop(v);
            else
                ++i;
        }
        for (Vessel* v : FlightGlobals::Vessels) {
            if (v == nullptr || ObjectOf(v) != nullptr) continue;
            auto m = std::make_unique<MapObject>();
            m->name = v->vesselName;
            m->vessel = v;
            camera->AddTarget(m.get());
            mapObjects.push_back(std::move(m));
        }
        const double isf = static_cast<double>(PlanetariumCamera::InverseScaleFactor);
        for (const auto& m : mapObjects) {
            if (m->celestialBody != nullptr) {
                m->transform.position = (m->celestialBody->position * isf).ToVector3f();
                m->transform.rotation = m->celestialBody->rotation.ToQuaternionf();
            } else {
                m->transform.position = (ts::Position(*m->vessel) * isf).ToVector3f();
                m->transform.rotation = m->vessel->vesselTransform.rotation;
                if (m->vessel->orbitDriver && m->vessel->orbitDriver->orbit) m->semiMajorAxis = m->vessel->orbit().semiMajorAxis;
            }
        }
    }

    void ReadWarpInput() {
        twEnv.TIME_WARP_INCREASE_down = GameSettings::TIME_WARP_INCREASE->GetKeyDown();
        twEnv.TIME_WARP_DECREASE_down = GameSettings::TIME_WARP_DECREASE->GetKeyDown();
        twEnv.TIME_WARP_STOP_down = GameSettings::TIME_WARP_STOP->GetKeyDown();
        twEnv.MODIFIER_KEY_held = GameSettings::MODIFIER_KEY->GetKey();
        twEnv.timewarpInputLocked = InputLockManager::IsLocked(ControlTypes::TIMEWARP);
    }

    // the order of the flight scene without physics: Planetarium, the vessels on rails, TimeWarp
    void FixedUpdate() {
        Vessel::env.frameCount = kFrameCountBase + 1000 + (Time::frameCount - levelFrame0);
        deps.planetarium->FixedUpdate();
        FlightScene::FixedUpdate();
        tw.FixedUpdate();
        ReadWarpInput();
        tw.ResumeAfterFixedUpdate();
    }

    void Update() {
        Mouse::Update();
        Vessel::env.timeSinceLevelLoad += Time::deltaTime;
        Vessel::env.deltaTime = Time::deltaTime;
        deps.applyCommands();
        ReadWarpInput();
        tw.Update();
        FlightScene::Update();
        Mouse::ResumeCoroutines();
        tw.ResumeAfterUpdate();
    }

    void LateUpdate() {
        FlightScene::LateUpdate();
        SyncMapObjects();
        camera->LateUpdate();
    }

    // ---- saving --------------------------------------------------------------------------------------------------------------------
    // GamePersistence.SaveGame of the scene's state (GamePersistence.cs:8-22): Game.Updated() takes the vessels and the hosted modules
    bool Save(const std::string& file, const std::string& folder) {
        Game* g = HighLogic::CurrentGame();
        if (g == nullptr || ScenarioRunner::Instance() == nullptr) return false;
        try {
            Game& u = g->Updated();
            std::vector<std::shared_ptr<ProtoScenarioModule>> merged;
            std::set<std::string> taken;
            auto plain = [](const ProtoScenarioModule& p) {
                // a copy without the module pointer: the modules go with the scene
                ConfigNode node("SCENARIO");
                p.Save(node);
                return std::make_shared<ProtoScenarioModule>(node);
            };
            for (const auto& old : scenarios) {
                std::shared_ptr<ProtoScenarioModule> now = old;
                for (const auto& p : u.scenarios)
                    if (p->moduleName == old->moduleName) now = p;
                taken.insert(old->moduleName.value_or(std::string()));
                merged.push_back(now->moduleRef != nullptr ? plain(*now) : now);
            }
            for (const auto& p : u.scenarios)
                if (taken.count(p->moduleName.value_or(std::string())) == 0) merged.push_back(plain(*p));
            scenarios = merged;
            u.scenarios = merged;
            return !GamePersistence::SaveGame(u, file, folder.empty() ? deps.saveFolder : folder, SaveMode::OVERWRITE).empty();
        } catch (const std::exception& e) {
            log::Error(std::string("tracking station save: ") + e.what());
            return false;
        }
    }

    void OnSceneLoadRequested(GameScenes) {
        if (!saved) Save("persistent", std::string());
        saved = true;
    }

    // ---- commands ------------------------------------------------------------------------------------------------------------------
    Vessel* Find(uint32_t id) const {
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->persistentId == id) return v;
        return nullptr;
    }

    ts::Permissions Permissions() const {
        ts::Permissions p;
        if (const Game* g = HighLogic::CurrentGame(); g != nullptr && g->Parameters) {
            p.canFly = g->Parameters->TrackingStation.CanFlyVessel;
            p.canEnd = g->Parameters->TrackingStation.CanAbortVessel;
        }
        p.canTrackObjects = canTrack;
        return p;
    }

    void Say(bool ok, const std::string& text) {
        state.lastOk = ok;
        state.message = text;
        ++state.messageSerial;
        if (deps.screenMessage) deps.screenMessage(text, 5.0f);
    }

    std::string ReasonText(const std::string& key) const { return ts::Format(key, ts::BodyDisplayName(*home)); }

    void Focus(MapObject* m) {
        if (m == nullptr) return;
        camera->SetTarget(m);
        state.focusVessel = m->vessel != nullptr ? m->vessel->persistentId : 0;
        state.focusBody = m->celestialBody != nullptr ? m->celestialBody->flightGlobalsIndex : -1;
    }

    // the common part of the actions: the vessel and the game's rule. null: refused (and said)
    Vessel* Act(const kspcore_command& c, ts::Action a) {
        state.lastCommand = c.kind;
        state.confirmEnd = 0;
        state.confirmText.clear();
        Vessel* v = Find(static_cast<uint32_t>(c.i0));
        if (v == nullptr) {
            Say(false, ReasonText("reason.no_vessel"));
            return nullptr;
        }
        const std::string why = ts::Refusal(*v, a, Permissions());
        if (!why.empty()) {
            Say(false, ReasonText(why));
            return nullptr;
        }
        return v;
    }

    void Done(const std::string& text) {
        if (Save("persistent", std::string()))
            Say(true, text);
        else
            Say(false, ReasonText("reason.save_failed"));
    }

    // Vessel leaves the game (SpaceTracking.cs:763-771 / :782-785): its map object, then the vessel
    void Destroy(Vessel* v) {
        if (state.selected == v->persistentId) state.selected = 0;
        Drop(v);
        Vessel::DestroyImmediate(v);
        if (state.focusVessel != 0 && Find(state.focusVessel) == nullptr) Focus(ObjectOf(home));
    }

    void Fly(const kspcore_command& c) {
        Vessel* v = Act(c, ts::Action::Fly);
        if (v == nullptr) return;
        const uint32_t id = v->persistentId;
        // SpaceTracking.cs:588-589: save "persistent", FlightDriver.StartAndFocusVessel
        if (!Save("persistent", std::string())) return Say(false, ReasonText("reason.save_failed"));
        const auto& saveds = HighLogic::CurrentGame()->flightState->protoVessels;
        for (size_t i = 0; i < saveds.size(); ++i)
            if (saveds[i]->persistentId == id) {
                state.lastOk = true;
                FlightDriver::StartAndFocusVessel("persistent", static_cast<int>(i));
                return;
            }
        Say(false, ReasonText("reason.no_vessel"));
    }

    void Rename(const kspcore_command& c) {
        Vessel* v = Act(c, ts::Action::Rename);
        if (v == nullptr) return;
        const std::string name = c.text != nullptr ? c.text : "";
        if (name.empty()) return Say(false, ReasonText("reason.name_empty"));  // Vessel.cs:4137 IsValidVesselName
        const std::string from = v->vesselName;
        v->vesselName = name;  // Vessel.cs:4115 onVesselRenameAccept
        GE::onVesselRename.Fire(GE::HostedFromToAction<Vessel*, std::string>(v, from, name));
        Done(ts::Format("done.renamed", name));
    }

    void SetType(const kspcore_command& c) {
        Vessel* v = Act(c, ts::Action::ChangeType);
        if (v == nullptr) return;
        if (c.i1 < 0 || c.i1 > 31 || (ts::AllowedTypes(*v) & (1u << c.i1)) == 0u) return Say(false, ReasonText("reason.type_not_allowed"));
        v->vesselType = static_cast<VesselType>(c.i1);  // Vessel.cs:4121
        Done(ts::Format("done.type", v->GetDisplayName(), ts::MakeRow(*v, Planetarium::GetUniversalTime(), *home).typeText));
    }

    void Recover(const kspcore_command& c) {
        Vessel* v = Act(c, ts::Action::Recover);
        if (v == nullptr) return;
        const std::string name = v->GetDisplayName();
        GE::onVesselRecovered.Fire(v->protoVessel, false);  // SpaceTracking.cs:781
        Destroy(v);
        Done(ts::Format("done.recovered", name));
    }

    void End(const kspcore_command& c) {
        Vessel* v = Act(c, ts::Action::End);
        if (v == nullptr) return;
        if (c.i1 != 1) {
            state.confirmEnd = v->persistentId;
            state.confirmText = ts::Format("confirm.end", v->GetDisplayName());
            state.lastOk = true;
            return;
        }
        const std::string name = v->GetDisplayName();
        GE::onVesselTerminated.Fire(v->protoVessel);  // SpaceTracking.cs:759
        if (v->protoVessel != nullptr) {
            // SpaceTracking.cs:763-770: the crew is lost, each starts the respawn period
            for (const KerbalRoster::PCM& pcm : v->protoVessel->GetVesselCrew()) pcm->StartRespawnPeriod();
        }
        Destroy(v);
        Done(ts::Format("done.ended", name));
    }

    void Track(const kspcore_command& c) {
        const bool start = c.i1 != 0;
        Vessel* v = Act(c, start ? ts::Action::Track : ts::Action::StopTracking);
        if (v == nullptr) return;
        DiscoveryInfo& d = v->GetDiscoveryInfo();
        if (start) {  // SpaceTracking.cs:393 StartTrackingObject
            d.SetLevel(static_cast<DiscoveryLevels>(static_cast<int>(d.Level()) | static_cast<int>(DiscoveryLevels::Name) |
                                                    static_cast<int>(DiscoveryLevels::StateVectors) | static_cast<int>(DiscoveryLevels::Appearance)));
            Done(ts::Format("done.tracking", v->GetDisplayName()));
        } else {  // :398 StopTrackingObject
            const std::string name = v->GetDisplayName();
            d.SetLevel(static_cast<DiscoveryLevels>(static_cast<int>(d.Level()) & ~static_cast<int>(DiscoveryLevels::StateVectors)));
            d.SetLastObservedTime(Planetarium::GetUniversalTime());
            Done(ts::Format("done.stopped", name));
        }
    }

    bool Command(const kspcore_command& c) {
        const std::string text = c.text != nullptr ? c.text : "";
        ts::Options& o = state.options;
        switch (c.kind) {
            case KSPCORE_CMD_MAP_SET_TARGET:
                Focus(c.text != nullptr ? (camera->GetTargetIndex(text) >= 0 ? camera->GetTarget(camera->GetTargetIndex(text)) : nullptr)
                      : c.i0 >= 0 && c.i0 < static_cast<int>(camera->targets.size()) ? camera->GetTarget(c.i0)
                                                                                     : nullptr);
                return true;
            case KSPCORE_CMD_TRACKING_SELECT: {
                Vessel* v = c.i0 != 0 ? Find(static_cast<uint32_t>(c.i0)) : nullptr;
                state.selected = v != nullptr ? v->persistentId : 0;
                state.confirmEnd = 0;
                state.confirmText.clear();
                if (v != nullptr && !ts::Unknown(*v)) Focus(ObjectOf(v));
                return true;
            }
            case KSPCORE_CMD_TRACKING_SEARCH: o.search = text; return true;
            case KSPCORE_CMD_TRACKING_FILTER_TYPES:
                o.typeMask = c.i0;
                SaveEnvironment::Current().mapViewFilteringVesselTypeFilter = c.i0;  // the map's lines follow the list
                return true;
            case KSPCORE_CMD_TRACKING_FILTER_BODY: o.bodyId = c.i0; return true;
            case KSPCORE_CMD_TRACKING_SORT:
                if (c.i0 >= 0 && c.i0 <= 3) o.sort = static_cast<ts::SortKey>(c.i0);
                o.descending = c.i1 != 0;
                return true;
            case KSPCORE_CMD_TRACKING_FOCUS:
                if (c.i0 == KSPCORE_TRACKING_FOCUS_VESSEL) {
                    if (Vessel* v = Find(static_cast<uint32_t>(c.i1))) Focus(ObjectOf(v));
                } else {
                    for (CelestialBody* b : deps.system->Bodies())
                        if (b->flightGlobalsIndex == c.i1) Focus(ObjectOf(b));
                }
                return true;
            case KSPCORE_CMD_TRACKING_WARP_TO: tw.WarpTo(c.d0); return true;
            case KSPCORE_CMD_TRACKING_FLY: Fly(c); return true;
            case KSPCORE_CMD_TRACKING_RENAME: Rename(c); return true;
            case KSPCORE_CMD_TRACKING_SET_TYPE: SetType(c); return true;
            case KSPCORE_CMD_TRACKING_RECOVER: Recover(c); return true;
            case KSPCORE_CMD_TRACKING_END: End(c); return true;
            case KSPCORE_CMD_TRACKING_CANCEL:
                state.confirmEnd = 0;
                state.confirmText.clear();
                return true;
            case KSPCORE_CMD_TRACKING_TRACK: Track(c); return true;
            default: return false;
        }
    }

    void Refresh() {
        static uint64_t revisions = 0;
        state.revision = ++revisions;
        const double ut = Planetarium::GetUniversalTime();
        state.ut = ut;
        state.totalCount = static_cast<int>(FlightGlobals::Vessels.size());
        state.rows = ts::BuildRows(FlightGlobals::Vessels, state.options, ut, *home);
        state.hasSelected = false;
        state.allowedTypes = 0;
        for (std::string& r : state.refusals) r.clear();
        if (state.confirmEnd != 0 && Find(state.confirmEnd) == nullptr) state.confirmEnd = 0;
        Vessel* v = state.selected != 0 ? Find(state.selected) : nullptr;
        if (v == nullptr) {
            state.selected = 0;
            state.panel = ts::VesselPanel{};
            return;
        }
        state.hasSelected = true;
        state.panel = ts::BuildVesselPanel(*v, ut, *home);
        state.allowedTypes = ts::AllowedTypes(*v);
        const ts::Permissions p = Permissions();
        for (int a = 0; a < static_cast<int>(ts::Action::Count); ++a) {
            const std::string why = ts::Refusal(*v, static_cast<ts::Action>(a), p);
            state.refusals[a] = why.empty() ? std::string() : ReasonText(why);
        }
    }
};

TrackingStationHost::TrackingStationHost(TrackingStationDeps deps) : impl_(std::make_unique<Impl>()) {
    impl_->deps = std::move(deps);
    impl_->Start();
}
TrackingStationHost::~TrackingStationHost() = default;

bool TrackingStationHost::Command(const kspcore_command& c) { return impl_->Command(c); }
bool TrackingStationHost::Save(const std::string& file, const std::string& folder) { return impl_->Save(file, folder); }
CelestialBody* TrackingStationHost::Home() const { return impl_->home; }

void TrackingStationHost::FillFrame(kspcore_frame_state& f) const {
    f.warp_rate = TimeWarp::CurrentRate();
    f.warp_index = TimeWarp::CurrentRateIndex();
    f.warp_mode = TimeWarp::WarpMode() == TimeWarp::Modes::LOW ? 1 : 0;
}

void TrackingStationHost::FillVessels(std::vector<kspcore_vessel_state>& vessels, std::deque<std::string>& text, const Vector3d& c) const {
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr) continue;
        kspcore_vessel_state vs{};
        vs.struct_size = sizeof(kspcore_vessel_state);
        vs.id = static_cast<int32_t>(v->persistentId);
        text.push_back(v->GetDisplayName());
        vs.name = text.back().c_str();
        vs.flags = KSPCORE_VESSEL_PACKED | (v->Landed ? KSPCORE_VESSEL_LANDED : 0u) | (v->Splashed ? KSPCORE_VESSEL_SPLASHED : 0u);
        vs.situation = static_cast<int32_t>(v->situation);
        const Vector3d p = ts::Position(*v) - c;
        double* out[2] = {vs.com, vs.root_position};
        for (double* o : out) o[0] = p.x, o[1] = p.y, o[2] = p.z;
        const Quaternionf q = v->vesselTransform.rotation;
        vs.root_rotation[0] = q.x, vs.root_rotation[1] = q.y, vs.root_rotation[2] = q.z, vs.root_rotation[3] = q.w;
        vs.altitude = v->altitude;
        vessels.push_back(vs);
    }
}

void TrackingStationHost::FillCamera(kspcore_camera_state& cam, const Vector3d& centre) const {
    const Vector3f mp = impl_->camera->GetCameraTransform().position();
    const Quaternionf mr = impl_->camera->GetCameraTransform().rotation();
    const double isf = static_cast<double>(PlanetariumCamera::InverseScaleFactor);
    cam.map_valid = 1;
    cam.map_position[0] = static_cast<double>(mp.x) - centre.x * isf;
    cam.map_position[1] = static_cast<double>(mp.y) - centre.y * isf;
    cam.map_position[2] = static_cast<double>(mp.z) - centre.z * isf;
    cam.map_rotation[0] = mr.x, cam.map_rotation[1] = mr.y, cam.map_rotation[2] = mr.z, cam.map_rotation[3] = mr.w;
}

const TrackingState& TrackingStationHost::Refresh() {
    impl_->Refresh();
    return impl_->state;
}
const TrackingState& TrackingStationHost::State() const { return impl_->state; }

ksp::ui::ts::BodyPanel TrackingStationHost::Body(int bodyId) const {
    for (CelestialBody* b : impl_->deps.system->Bodies())
        if (b->flightGlobalsIndex == bodyId) return ts::BuildBodyPanel(*b, FlightGlobals::Vessels);
    return {};
}

}  // namespace ksp::host
