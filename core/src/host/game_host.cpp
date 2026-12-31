// WP-UE-02: the game host (include/ksp/host/game_host.hpp). Host glue: the C# counterpart of each call is cited where there is one;
// the composition itself (which MonoBehaviours exist in the flight scene and in what order they are made and ticked) is the Unity
// scene's, recorded in STATUS.md WP-20g "Host contract" and in tests/{vessel_physics,physics_bubble,flight_integrator,contact}_fixture.hpp,
// tests/test_vab_launch.cpp and tests/test_flight_input_feed.cpp, which this file promotes to product code.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "flight_frame.hpp"
#include "rails_vessels.hpp"
#include "host_internal.hpp"
#include "part_transforms.hpp"
#include "scene_hooks.hpp"
#include "eva_host.hpp"
#include "mission_host.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/tutorial/tutorial_scenario.hpp"
#include "tutorial_host.hpp"
#include "career_host.hpp"
#include "ksp/ui/settings_screen.hpp"
#include "ksp/host/lamps_host.hpp"
#include "ksp/host/commnet_host.hpp"  // WP-39c
#include "science_dialog.hpp"
#include "interior_host.hpp"
#include "processing_host.hpp"
#include "inventory_host.hpp"
#include "space_center_host.hpp"
#include "ksp/host/space_object_colliders.hpp"
#include "tracking_station_host.hpp"
#include "panels_host.hpp"
#include "part_transfer_host.hpp"
#include "transfer_host.hpp"
#include "ksp/eva/kerbal_eva.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/career/scenario_misc.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/core/frame_profile.h"
#include "ksp/core/log.hpp"
#include "ksp/core/timing_manager.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/host/editor_host.hpp"
#include "ksp/host/scene_camera_host.hpp"
#include "ksp/host/unique_ids_host.hpp"
#include "air_fx_host.hpp"
#include "ksp/host/fx_host.hpp"
#include "ksp/host/claw_ray.hpp"
#include "ksp/host/fairing_colliders.hpp"
#include "ksp/host/fairing_panels.hpp"
#include "map_host.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/host/fireworks.hpp"
#include "ksp/physics/physical_object.hpp"
#include "ksp/host/model_rules.hpp"
#include "ksp/host/moving_colliders.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/host/part_shading_host.hpp"
#include "ksp/host/part_window.hpp"
#include "ksp/parts/compound_part.hpp"
#include "ksp/host/scatter_stream.hpp"
#include "ksp/input/flight_ui_mode_controller.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/kerbals/crew_manifest.hpp"
#include "ksp/kerbals/kerbal_misc.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/host/debris_pieces.hpp"
#include "ksp/modules/module_decouplers.hpp"
#include "ksp/modules/module_docking_node.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/modules/module_structural.hpp"
#include "debug_host.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/modules/vessel_module.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/physics/active_joint.hpp"
#include "ksp/physics/contact_host.hpp"
#include "ksp/physics/floating_origin.hpp"
#include "ksp/physics/flight_integrator.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/orbit_physics_manager.hpp"
#include "ksp/physics/part_forces.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/physics/scenery_host.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/physics/vessel_wheels.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/quick_save_load.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/save/upgrade_pipeline.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/science/science.hpp"
#include "ksp/ship/ship_template.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/space_center/scenery_colliders.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/terrain/biome_map.hpp"
#include "ksp/terrain/pq.hpp"
#include "ksp/contracts/fineprint_lite.hpp"
#include "ksp/terrain/pqs_cache.hpp"
#include "ksp/terrain/pqs_ksp_binder.hpp"
#include "ksp/terrain/pqs_mods_quad.hpp"
#include "ksp/terrain/pqs_ocean.hpp"
#include "ksp/terrain/pqs_parallel.hpp"
#include "ksp/terrain/pqs_prefab.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/util/simplex.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/module_trip_logger.hpp"
#include "ksp/vessel/vessel_autopilot.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_assembly.hpp"
#include "ksp/vessel/vessel_switching.hpp"
#include "ksp/cameras/camera_fx.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/input/mouse.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "kspcore/kspcore_camera.h"
#include "ksp/ui/hud_host.hpp"
#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/vessel/delta_v.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using namespace ksp::physics;

namespace {

// ---- small helpers -------------------------------------------------------------------------------------------------------------

constexpr int kFrameCountBase = 2000;  // Vessel.env.frameCount at the scene's first frame (>= the physics hold, Vessel.PhysicsHoldExpired)

// Building a PQS reseeds UnityEngine.Random and rewrites the static Simplex permutation tables (Simplex.cs:155, as in KSP): the
// process-wide state later users depend on is restored when the host goes (tests/vessel_physics_fixture.hpp SimplexStateGuard).
struct StaticStateGuard {
    std::array<int, 256> simplexP = Simplex::StaticPermutation();
    std::array<int, 256> simplexNoiseP = SimplexNoise::StaticPermutation();
    UnityRandom::State random = UnityRandom::Global().state();
    // what PQS.Start took from the game's settings, and the bindings (PQS_KSPBinder leaves a handler behind: sic, PQS_KSPBinder.cs:90)
    PQS_GameBindings pqsBindings = PQS::GameBindings();
    bool allowScatter = PQS::Global_AllowScatter, forceShaderModel = PQS::Global_ForceShaderModel;
    double scatterFactor = PQS::Global_ScatterFactor;
    ~StaticStateGuard() {
        PQS::GameBindings() = pqsBindings;
        PQS::Global_AllowScatter = allowScatter;
        PQS::Global_ForceShaderModel = forceShaderModel;
        PQS::Global_ScatterFactor = scatterFactor;
        Simplex::StaticPermutation() = simplexP;
        SimplexNoise::StaticPermutation() = simplexNoiseP;
        UnityRandom::Global().SetState(random);
    }
};

double Hash1(uint64_t& h, const void* p, size_t n) {
    const unsigned char* b = static_cast<const unsigned char*>(p);
    for (size_t i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 1099511628211ull;
    }
    return 0.0;
}

// UnityEngine.Input fed from the shell's kspcore_input_frame (D12: KSP's own bindings read these through ExtendedInput)
class FrameInputDevice final : public IInputDevice {
public:
    void Set(const kspcore_input_frame& f) {
        down_.assign(f.keys_down, f.keys_down + (f.keys_down != nullptr ? f.keys_down_count : 0));
        up_.assign(f.keys_up, f.keys_up + (f.keys_up != nullptr ? f.keys_up_count : 0));
        held_.assign(f.keys_held, f.keys_held + (f.keys_held != nullptr ? f.keys_held_count : 0));
        axes_.clear();
        for (uint32_t i = 0; f.axes != nullptr && i < f.axis_count; ++i)
            if (f.axes[i].name != nullptr) axes_[f.axes[i].name] = f.axes[i].value;
        mouseHeld_ = f.mouse_buttons_held;
        mouseDown_ = f.mouse_buttons_down;
        mouseUp_ = f.mouse_buttons_up;
        mouse_ = Vector3f(static_cast<float>(f.mouse_position[0]), static_cast<float>(f.mouse_position[1]), 0.0f);
        text_ = Utf8ToUtf16(f.text_utf8);
    }
    // keys of one frame only: down / up / typed text are consumed by the frame (Unity resets them every frame)
    void EndFrame() {
        down_.clear();
        up_.clear();
        mouseDown_ = mouseUp_ = 0;
        text_.clear();
    }
    bool GetKey(KeyCode key) const override { return Has(held_, static_cast<int>(key)); }
    bool GetKeyDown(KeyCode key) const override { return Has(down_, static_cast<int>(key)); }
    bool GetKeyUp(KeyCode key) const override { return Has(up_, static_cast<int>(key)); }
    float GetAxis(const std::string& axisName) const override {
        const auto it = axes_.find(axisName);
        return it != axes_.end() ? it->second : 0.0f;
    }
    bool GetMouseButton(int button) const override { return button >= 0 && button < 32 && ((mouseHeld_ >> button) & 1u) != 0; }
    bool GetMouseButtonDown(int button) const override { return button >= 0 && button < 32 && ((mouseDown_ >> button) & 1u) != 0; }
    bool GetMouseButtonUp(int button) const override { return button >= 0 && button < 32 && ((mouseUp_ >> button) & 1u) != 0; }
    Vector3f mousePosition() const override { return mouse_; }
    std::u16string inputString() const override { return text_; }
    std::vector<std::string> GetJoystickNames() const override { return {}; }

private:
    static bool Has(const std::vector<int32_t>& v, int key) { return std::find(v.begin(), v.end(), key) != v.end(); }
    std::vector<int32_t> down_, up_, held_;
    std::map<std::string, float> axes_;
    uint32_t mouseHeld_ = 0, mouseDown_ = 0, mouseUp_ = 0;
    Vector3f mouse_;
    std::u16string text_;
};

// The flight scene's staging host: StageManager's waits are counted in the player loop's frames
struct FrameStagingHost final : FlightStagingHost {
    std::function<void(const char*)> play;
    int FrameCount() const override { return Time::frameCount; }
    void PlayOneShot(const char* cue) override {
        if (play) play(cue);
    }
};

// ---- engine models (host glue: the model reader's answer to Part.FindModelTransforms) -----------------------------------------------
// The reduced .mu files of the stock engines behind MuPartColliders (WP-mucol): used for a part whose .mu in the game root is a
// zero-byte stub (the repository's GameData mirror). A real game root reads the .mu itself. Origin: reduced_model_dir/
// mucollider_reference.json (the sha256 of every original is in that file).
std::shared_ptr<const mu::Model> LoadPartModel(const std::string& path) {
    const std::string file = ProcessModelFile(path);
    if (file.empty()) return nullptr;
    try {
        return std::make_shared<const mu::Model>(mu::ReadModelFile(file));
    } catch (const std::exception&) {
        return nullptr;
    }
}

void CollectDrawable(PQS& sphere, std::vector<PQ*>& out) {
    out.clear();
    std::vector<PQ*> stack(sphere.quads.begin(), sphere.quads.end());
    while (!stack.empty()) {
        PQ* q = stack.back();
        stack.pop_back();
        if (q == nullptr) continue;
        if (q->isSubdivided) {
            for (PQ* c : q->subNodes)
                if (c != nullptr) stack.push_back(c);
        } else if (q->isBuilt && q->rendererEnabled) {
            out.push_back(q);
        }
    }
}

// WP-UE-11c: the ocean child sphere of a terrain sphere (ksp/terrain/pqs_ocean.hpp)
struct OceanSphere {
    std::unique_ptr<PQS> sphere;
    const PQSMod_CelestialBodyTransform::AltitudeFade* fade = nullptr;  // the parent's secondaryFades entry that names this GameObject
    std::map<int, int> known;                                           // as TerrainSphere::known
    uint32_t nextSerial = 1;
    std::vector<PQ*> drawable;
};

// ---- the PQS sphere of the dominant body (WP-12a; the logic of kspcore_pqs_* in src/capi/kspcore_c.cpp) ----------------------------------
// What a sphere writes that other code reads later: the shared noise tables (PQS.Start) and UnityEngine.Random (every quad with scatter)
struct RandomAndNoiseGuard {
    std::array<int, 256> simplexP = Simplex::StaticPermutation();
    std::array<int, 256> simplexNoiseP = SimplexNoise::StaticPermutation();
    UnityRandom::State random = UnityRandom::Global().state();
    ~RandomAndNoiseGuard() {
        Simplex::StaticPermutation() = simplexP;
        SimplexNoise::StaticPermutation() = simplexNoiseP;
        UnityRandom::Global().SetState(random);
    }
};

struct TerrainSphere {
    PQSCache cache;
    std::unique_ptr<PQSHeightWorkers> workers;
    PQSTarget target;
    std::unique_ptr<PQS> sphere;
    std::unique_ptr<OceanSphere> ocean;  // null without one
    PQSMod_CelestialBodyTransform* cbt = nullptr;
    bool started = false;
    std::map<int, int> known;  // quads reported to the shell: id -> the edge index set (PQMesh::triangleSet) they were reported with
    std::map<int, uint32_t> serial;
    uint32_t nextSerial = 1;
    std::vector<PQ*> drawable;
    std::vector<std::pair<int, int>> reported;  // (id, triangleSet) of `drawable` when DrawableChanged last asked

    // WP-PERF-1: false while the quads to draw are those of the last call, in most frames, and `known` still holds them (its size tells: whoever
    // clears it to have every quad reported again gets that)
    bool DrawableChanged() {
        bool same = reported.size() == drawable.size() && known.size() == drawable.size();
        for (size_t i = 0; same && i < drawable.size(); ++i) same = reported[i].first == drawable[i]->id && reported[i].second == drawable[i]->mesh.triangleSet;
        if (same) return false;
        reported.clear();
        for (const PQ* q : drawable) reported.emplace_back(q->id, q->mesh.triangleSet);
        return true;
    }

    // spaceCenter: the sphere of the SPACECENTER scene (PSystemSetup.SetSpaceCentre, PSystemSetup.cs:956): cb.forceActivate, and the target is
    // the camera's, not a vessel's
    TerrainSphere(const std::string& body, terrain::MapLibrary& maps, int heightThreads, const std::string& extractionRoot, bool spaceCenter = false) {
        cache.cachePQInitialCount = 64;
        if (heightThreads > 0) {
            terrain::MapLibrary* m = &maps;
            workers = std::make_unique<PQSHeightWorkers>([m, body] { return terrain::LoadStockPQS(body, *m); }, heightThreads);
        }
        sphere = terrain::CreateStockPQS(body, maps);
        sphere->cache = &cache;
        sphere->heightWorkers = workers.get();
        const PQSTarget* t = &target;
        for (auto& m : sphere->childMods)
            if (auto* cb = dynamic_cast<PQSMod_CelestialBodyTransform*>(m.get())) {
                cb->host.hasBody = [] { return true; };
                cb->host.flightGlobalsExists = [] { return true; };
                cb->host.activeVessel = [t] { return t; };
                cb->host.isCurrentMainBody = [] { return true; };
                cb->host.loadedScene = [spaceCenter] { return static_cast<int>(spaceCenter ? GameScenes::SPACECENTER : GameScenes::FLIGHT); };
                cb->forceActivate = spaceCenter;
                cb->host.mapIsEnabled = [] { return false; };
                cbt = cb;
            }
        if (std::unique_ptr<PQS> o = terrain::LoadOceanPQS(body, extractionRoot, maps)) {
            ocean = std::make_unique<OceanSphere>();
            ocean->sphere = std::move(o);
            ocean->sphere->cache = &cache;
            ocean->sphere->parentSphere = sphere.get();
            sphere->childSpheres.push_back(ocean->sphere.get());
            if (cbt != nullptr)
                for (const auto& f : cbt->secondaryFades)
                    if (std::find(f.secondaryRendererNames.begin(), f.secondaryRendererNames.end(), ocean->sphere->name) != f.secondaryRendererNames.end())
                        ocean->fade = &f;
        }
        // Time.realtimeSinceStartup, for PQS.targetSpeed (PQS.cs:1296): without a clock the speed is not a number and no scatter quad but
        // those of the sphere's start is ever filled (PQSMod_LandClassScatterQuad.cs:135). The shell's time stands still during a frame,
        // so the frame budget of the subdivision (PQ.cs, maxFrameEnd) never runs out here.
        sphere->realtimeSinceStartup = [] { return InputEnvironment::realtimeSinceStartup; };
        if (!PQSCache::PresetList) PQSCache::CreateDefaultPresetList();  // WP-50b: settings.cfg's TERRAIN preset stays
        sphere->SetTarget(&target);
    }
    void Start() {
        sphere->Start();
        if (ocean) ocean->sphere->Start();  // PQS.Start of the child: after the parent, which has started it already (StartSphere :788)
        started = true;
    }
    void Update(int fixedUpdates) {
        for (int i = 0; i < fixedUpdates; ++i) sphere->FixedUpdate();
        sphere->FrameUpdate();
        if (ocean) {
            for (int i = 0; i < fixedUpdates; ++i) ocean->sphere->FixedUpdate();
            ocean->sphere->FrameUpdate();
            CollectDrawable(*ocean->sphere, ocean->drawable);
        }
        drawable.clear();
        std::vector<PQ*> stack(sphere->quads.begin(), sphere->quads.end());
        while (!stack.empty()) {
            PQ* q = stack.back();
            stack.pop_back();
            if (q->isSubdivided) {
                for (PQ* c : q->subNodes)
                    if (c != nullptr) stack.push_back(c);
            } else if (q->isBuilt && q->rendererEnabled) {
                drawable.push_back(q);
            }
        }
    }
};

}  // namespace

std::u16string Utf8ToUtf16(const char* s) {
    std::u16string out;
    if (s == nullptr) return out;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p != 0) {
        uint32_t cp = 0;
        int extra = 0;
        if (*p < 0x80) {
            cp = *p;
        } else if ((*p & 0xE0) == 0xC0) {
            cp = *p & 0x1F;
            extra = 1;
        } else if ((*p & 0xF0) == 0xE0) {
            cp = *p & 0x0F;
            extra = 2;
        } else {
            cp = *p & 0x07;
            extra = 3;
        }
        ++p;
        for (int i = 0; i < extra && *p != 0; ++i, ++p) cp = (cp << 6) | (*p & 0x3F);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(cp));
        }
    }
    return out;
}

// =================================================================================================================================
// the flight scene
// =================================================================================================================================

struct GameHost::Impl : MissionHostScene {
    // WP-54e: the mission system and what it asks of the scene (mission_host.cpp)
    std::unique_ptr<MissionHost> missions;
    std::unique_ptr<TutorialHost> tutorial;  // WP-57a (tutorial_host.hpp)
    CommNetHost commnet;  // WP-39c (ksp/host/commnet_host.hpp): the communication network of the scene
    void CommNetFrame(double dt);
    CareerHost career;  // WP-46b (career_host.hpp): the ScenarioModules of the flight, space center and editor scenes
    ProcessingHost processing;  // WP-28c (processing_host.hpp): what converters, drills, scanners and heat modules read of the game
    std::unique_ptr<TrackingStationHost> tracking;  // WP-44c
    std::unique_ptr<SpaceCenterHost> spaceCenter;  // WP-46a (space_center_host.hpp)
    std::unique_ptr<DebugHost> debug;              // WP-58a (debug_host.hpp)
    void MakeDebugHost(GameHost* host);
    void MissionScreenMessage(const std::string& text, float duration) override;
    PQSCity* MissionKscCity() override;
    std::optional<Contracts::Lite::SpawnTransformPose> MissionSpawnPose(const std::string& spawnPointName) override;
    void MissionColliderBounds(Part& part) override;
    void MissionSetActiveVessel(Vessel& vessel) override;
    bool MissionCommNetAvailable() override { return commnet.HasStations(); }
    void MissionLeaveScene() override;
    void MissionInLaunchWorld(const std::function<void()>& fn) override;

    // ---- the Unity objects that outlive a scene: the sim's "process of the game" -------------------------------------------------
    StaticStateGuard guard;  // first member: restored last
    CoroutineScheduler scheduler;
    std::unique_ptr<PlayerLoop> loop;
    Planetarium planetarium;
    std::unique_ptr<CelestialSystem> sys;
    // CelestialBody.pqsController: in KSP every body's PQS exists for the whole game. Bodies the flight has no built sphere for hold
    // these height-only spheres (same mods, same GetSurfaceHeight); the dominant body holds the flight's own sphere while it lasts.
    std::map<std::string, std::unique_ptr<PQS>> heightPqs;
    void AttachHeightPqs();
    HighLogic hl;
    FrameInputDevice device;
    bool hasFocus = true;
    bool uiHover = false;                // the input frame's ui_hover_lock (EventSystem.current.IsPointerOverGameObject())
    float unscaledDeltaTime = 0.02f;     // Time.unscaledDeltaTime: the real frame delta of kspcore_frame
    std::deque<kspcore_command> commands;
    std::deque<std::string> commandText;
    std::string saveFolder;
    uint32_t guidState = 0;       // WP-FIX-11: the Guid.NewGuid() sequence of GameConfig.guidSeed (unique_ids_host.hpp)
    int scene = -1;               // the scene core is in (HighLogic.LoadedScene), -1 while a load is pending
    int requestedScene = -1;      // HighLogic.LoadScene recorded this: the old scene goes at the next frame
    bool sceneRunning = false;
    std::string error;
    std::unique_ptr<ScenarioRunner> runner;

    // events (since the last snapshot) and the snapshot arrays
    std::vector<kspcore_event> pendingEvents;
    std::deque<std::string> eventText, snapEventText;
    std::vector<kspcore_event> events;
    std::deque<std::string> snapText;
    std::vector<kspcore_body_state> bodies;
    std::vector<kspcore_vessel_state> vessels;
    std::vector<kspcore_part_state> parts;
    std::vector<kspcore_node_pose> nodes;           // WP-UE-10: the model nodes that differ from their default
    std::vector<kspcore_node_detail> nodeDetails;
    std::vector<kspcore_terrain_quad> quadsAdded;
    std::vector<kspcore_terrain_removed> quadsRemoved;
    kspcore_snapshot_view snapshot{};
    uint64_t frameCount = 0, fixedSteps = 0;
    uint32_t fixedStepsLast = 0, frameChangeSerial = 0;
    int lastFrameKind = KSPCORE_FRAME_ROTATING;

    // the scene flow's GameEvents as text, in firing order (kspcore_game_scene_events)
    struct SceneLog;
    std::unique_ptr<SceneLog> sceneLog;
    std::string title, revertAge, exitAge;  // texts of kspcore_game_pause_menu
    uint32_t pauseKeySerial = 0;            // GameSettings.PAUSE.GetKeyUp frames seen (PauseMenu.Update)

    struct Flight;
    struct Tap;
    std::unique_ptr<Flight> flight;
    std::unique_ptr<Tap> tap;
    std::shared_ptr<VesselCrewManifest> launchManifest = std::make_shared<VesselCrewManifest>();  // the launch dialog's crew assignment (LaunchCraft fills the seats)
    // the EDITOR scene (WP-41a, editor_host.cpp) and what the shell gave it for the process
    EditorSceneValues editorValues;
    std::unique_ptr<EditorHost> editor;
    // WP-47b: the editor / space center camera, a script after the scene's own; only once asked for
    std::unique_ptr<SceneCameraHost> sceneCamera;
    bool sceneCameraEnabled = false;
    void StartSceneCamera();
    void StopSceneCamera();
    std::unique_ptr<EditorLibrary> library;
    void StartEditorScene();
    void EnterEditor(int facility, int startup, const std::string& craftPath);

    Impl();
    ~Impl();
    void PostEvent(int kind, int a = 0, int b = 0, int id = 0, const char* text = nullptr, const double* d = nullptr, int nd = 0);
    CelestialBody& Kerbin() { return *sys->GetBodyByName("Kerbin"); }
    void StartScene(GameScenes scene);
    void LeaveForSpaceCenter(bool recover);  // WP-46b
    void SaveBeforeLeaving();                // WP-46b
    void StartTrackingStation();
    // WP-46c: kspcore_career.h
    std::unique_ptr<KSP::UI::Screens::MissionRecoveryDialog> recovery;
    std::shared_ptr<Coroutine> autoSave;
    Enumerator FlightAutoSave();
    bool autoSaveOn = true;  // KSPCORE_CMD_FLIGHT_AUTOSAVE switches it off (WP-FIX-20: on by default, as in KSP)
    void CareerCommand(const kspcore_command& c);
    void UpdateCareerDialogs();
    void ScreenLine(const std::string& text, float seconds, int style, int slot) {  // WP-FIX-20 (scene_hooks.hpp)
        const double d[1] = {static_cast<double>(seconds)};
        PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, style, slot, 0, text.c_str(), d, 1);
    }
    void EndScene();
    void BuildSnapshot();
    void AddNodes(PartModel& model, uint32_t partId);
    // KSPCORE_EVENT_STRUCTURE_CHANGED: the parts (flightIDs, sorted) of every vessel as the last snapshot had them
    std::map<uint32_t, std::vector<uint32_t>> vesselParts;
    void PostStructureChanges();
    std::vector<kspcore_terrain_quad> oceanAdded;  // WP-UE-11c, as the three terrain lists
    std::vector<kspcore_terrain_removed> oceanRemoved, droppedOceanQuads;
    kspcore_ocean_view ocean{};
    void BuildOcean();
    // WP-UE-11d: the scatter stream (kspcore_scatter) and the game's settings for it
    PQS_KSPBinder pqsBinder;
    ScatterStream scatter;
    void BindTerrainSettings();
    void BuildScatter();
    std::vector<kspcore_terrain_removed> droppedQuads;  // the quads of a terrain sphere the flight left (another dominant body)
    // WP-UE-64: Kerbin's ground, sea and scatter in the space center scene (kspcore_space_center_terrain); no vessel stands on it
    std::unique_ptr<TerrainSphere> homeGround;
    bool homeGroundOn = false;
    std::pair<bool, float> homeGroundScatter;  // the settings it was started with (PQS.Start reads them)
    void StartHomeGround();
    void UpdateHomeGround();
    void LeaveHomeGround(bool keep);
    TerrainSphere* ShownTerrain() const;  // the sphere whose quads the snapshot lists: the flight's or the space center's
    int ShownTerrainBody() const;
    std::string partTitle;  // kspcore_part_title
    // kspcore_part_window: the items of the last call and the strings they point to
    std::vector<PartWindowItem> windowItems;
    std::vector<PartResourceRow> resourceRows;
    Part* LoadedPart(uint32_t flightId) const;
    void ListLamps();  // WP-48a: the parts of the loaded vessels, or of the editor's ship, into `lamps`
    LampLists lamps;
    FairingPanelLists fairingPanels;  // WP-UE-48 (kspcore_fairing.h)
    std::vector<kspcore_part_variant_shown> variantsShown;  // WP-UE-62 (kspcore_variants.h)
    std::vector<kspcore_debris_piece> debrisList;           // WP-UE-62 (kspcore_debris.h)
    std::vector<kspcore_debris_node> debrisNodes;
    void ApplyCommands();
    // WP-33b: made by the first call of kspcore_inventory.h, or by a kerbal outside
    std::unique_ptr<InventoryHost> inventory;
    InventoryHost& Inventory();
    void InventoryFrame();
    void AddInventoryScript() {
        loop->AddScript("KspHost.Inventory", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal), Delegate<void()>::Bind(this, &Impl::InventoryFrame),
                        Delegate<void()>::Bind(this, &Impl::InventoryNothing), Delegate<void()>::Bind(this, &Impl::InventoryNothing));
    }
    void InventoryNothing() {}
};

// The flight scene as the Unity scene objects made it, in WP-20g's host-contract order
struct GameHost::Impl::Flight {
    Impl& im;
    const GameConfig& cfg;
    TimeWarp tw;
    TimeWarpEnvironment twEnv;
    SceneryColliders scenery;
    std::unique_ptr<MuPartColliders> colliders;
    std::map<uint32_t, std::vector<ColliderProxy>> proxyView;  // what kspcore_part_collider_proxies last returned per part (keeps the hull points alive)
    PhysicsWorldConfig worldCfg;
    std::unique_ptr<PhysicsWorld> world;
    PhysicsBubbleOptions bubbleOptions;
    std::unique_ptr<PhysicsBubble> bubble;
    std::unique_ptr<OrbitPhysicsManager> opm;
    std::unique_ptr<PartTransforms> transforms;         // WP-FIX-20: thrust, gimbal, RCS and intake transforms of the parts
    std::unique_ptr<PartModelHost> models;              // WP-UE-10: the loaded parts' models and the modules that move them
    std::unique_ptr<MovingColliders> movers;            // WP-FIX-17: the colliders that ride on them
    std::unique_ptr<FairingColliders> fairings;         // WP-FIX-19: a fairing's panels, on it and flying off
    std::unique_ptr<Fireworks> fireworks;               // WP-FIX-27 (kspcore_firework.h)
    std::unique_ptr<FxHost> fxHost;                         // WP-UE-16b: effects (before `models` in destruction order)
    std::unique_ptr<AirFxHost> airFx;                       // WP-UE-65: reentry flames, vapour, engine ground effect
    std::unique_ptr<EvaHost> eva;                           // WP-32b: kerbals outside the ship
    std::unique_ptr<physics::WheelPhysicsHost> wheels;  // the wheels, gears and legs (WP-29c..e), on the same models
    FlightInputHandler fih;
    std::unique_ptr<FlightUIModeController> uiMode;  // WP-FIX-24
    FrameStagingHost stagingHost;
    std::unique_ptr<StageManager> stageManager;
    std::unique_ptr<QuickSaveLoad> quickSave;
    // the active vessel's flight-UI components (Vessel.Start: VesselDeltaV; MakeActive: PatchedConicSolver) and the SAS button column
    std::unique_ptr<VesselDeltaV> deltaV;
    std::unique_ptr<PatchedConicSolver> solver;
    Vessel* componentVessel = nullptr;
    std::unique_ptr<ksp::ui::VesselAutopilotUI> sasUi;
    void AttachVesselComponents(Vessel& v);
    void DetachVesselComponents();
    void SyncVesselComponents();
    std::unique_ptr<FlightDriver> driver;
    std::unique_ptr<TerrainSphere> sphere;  // Kerbin's (PSystemSetup and the launch sites hold its PQS)
    std::map<std::string, std::unique_ptr<TerrainSphere>> otherSpheres;  // built when a body first dominates the flight
    TerrainSphere* terrain = nullptr;                                    // the sphere of the dominant body; null where it has no PQS
    CelestialBody* terrainBody = nullptr;
    void SelectTerrain(CelestialBody& body);
    const bool scatterOn = GameSettings::PLANET_SCATTER;  // as the scene started: BindTerrainSettings
    const float scatterFactor = GameSettings::PLANET_SCATTER_FACTOR;
    std::unique_ptr<VesselSwitching> switching;  // VesselSwitching.cs: the [ and ] keys
    std::set<uint32_t> startedOrbits;            // persistentIds whose OrbitDriver.Start has run
    void StartSwitching();
    void CommandSetActiveVessel(uint32_t id);
    void StartNewVessels();
    PQS cityPqs;
    std::unique_ptr<PQSCity> city;
    std::unique_ptr<SceneryCityHost> kscHost;
    std::unique_ptr<PSystemSetup> setup;
    std::vector<std::shared_ptr<ProtoVessel>> protos;  // WP-33b: of the vessels made from a node in this flight
    std::vector<std::unique_ptr<Vessel>> owned;  // vessels the launch path made (the host owns the Vessel objects)
    int spawnIndex = -1;
    std::string spawnTitle = "Launch Pad";  // displaylandedAt of the launch
    std::vector<bool> present;
    std::vector<SceneryObjectPose> poses;
    int levelFrame0 = 0;
    uint64_t sphereFrames = 0;
    // WP-UE-03: the scene's cameras (FlightCamera on the "Camera 00" rig, CameraManager, PlanetariumCamera with the MapObjects of the
    // bodies and vessels in scaled space)
    std::unique_ptr<FlightCamera> camera;
    // WP-47b: the camera shake (CameraFX, FlightCameraFX, the camera part of AerodynamicsFX); its real-time clock accumulates the frames
    std::unique_ptr<cameras::CameraFX> cameraFx;
    std::unique_ptr<cameras::FlightCameraFX> flightCameraFx;
    std::unique_ptr<cameras::AerodynamicsFXCamera> aeroCameraFx;
    float cameraFxClock = 0.0f;
    CameraManager cameraManager;
    std::unique_ptr<InteriorHost> interior;  // WP-34a: the cockpit interiors (interior_host.hpp)
    std::unique_ptr<PlanetariumCamera> mapCamera;
    std::vector<std::unique_ptr<MapObject>> mapObjects;
    std::vector<std::string> mapNames;  // kspcore_camera_map_targets
    // MapView's state across enter / exit (MapView.cs:69-75); Start's flight branch sets it (:296-304)
    float mapCamDistance = 0.0f, mapCamHdg = 0.0f, mapCamPitch = 0.0f;
    int mapCamFocus = 0;
    std::vector<MapSite> MapSites() const;  // WP-UE-71
    bool MapShown() const { return cameraManager.currentCameraMode == CameraManager::CameraMode::Map; }
    bool CanUseMap() const;
    void UpdateMapView();
    void EnterMapView();
    void ExitMapView();
    void StartCameras();
    void StopCameras();
    void SyncMapObjects();
    MapObject* MapObjectOf(const Vessel* v);
    MapObject* MapObjectOf(const CelestialBody* b);

    TransferHost transfer;  // WP-07b: the maneuver tool
    PartTransferHost partTransfer;  // WP-43b: resources and crew between parts
    PanelsHost panels;  // WP-43d
    MapHost mapExtras;  // WP-UE-71
    Flight(Impl& i, const GameConfig& c) : im(i), cfg(c) {}
    ~Flight();

    void Compose();
    std::vector<ColliderProxy> ClampColliders(const Part& part, const std::function<std::vector<ColliderProxy>(const Part&)>& prefab);
    void Awake();
    void LaunchSetup();
    // PlayerLoop scripts
    void ReadWarpInput();
    void PostWarpMessages();
    std::string warpSlotText;  // the last warpMessage text posted as an event, and when (real seconds)
    float warpSlotTime = 0.0f;
    void FixedUpdateScript();
    void UpdateScript();
    void LateUpdateScript();
    void UpdateTerrain();
    // WP-UE-65: ModuleSurfaceFX's Physics.Raycast(.., 1073774592 = "Local Scenery" | layer 30) over the static world and the pad's
    // smoke receivers (triggers, which Unity's raycasts hit in KSP)
    bool SurfaceRay(const Vector3f& origin, const Vector3f& direction, float maxDistance, fx_air::SurfaceRayHit& hit);

    const PQSCityPrefab& KscPrefab() {
        for (const PQSCityPrefab& p : StockPQSCities())
            if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") return p;
        throw std::runtime_error("no stock Kerbin/KSC PQSCity");
    }
    int SpawnObject(const std::string& siteName, std::string* title) const;
    void WorldPose(int i, Vector3d& pos, QuaternionD& rot) {
        CelestialBody& kerbin = im.Kerbin();
        const QuaternionD cityRot(city->localRotation);
        pos = kerbin.position + kerbin.rotation * (Vector3d(city->localPosition) + cityRot * Vector3d(poses[static_cast<size_t>(i)].position));
        rot = kerbin.rotation * cityRot * QuaternionD(poses[static_cast<size_t>(i)].rotation);
    }
    void EnterScene(Vessel& v);
};


bool GameHost::Impl::Flight::SurfaceRay(const Vector3f& origin, const Vector3f& direction, float maxDistance, fx_air::SurfaceRayHit& hit) {
    bool found = false;
    const Vector3d o(origin);
    Vector3d d(direction);
    d = d.normalized();
    std::vector<physics::BodyId> ignore;
    for (;;) {
        const PhysicsWorld::RayHitShape h = bubble->World().RayCastIgnoring(bubble->StaticPhysicsFromWorld(o), d,
                                                                            static_cast<double>(maxDistance), PhysicsWorld::kLayerStatic, ignore);
        if (!h.hit) break;
        const physics::StaticColliderInfo& info = bubble->Contacts().StaticInfo(h.userData);
        if (info.layer != 15 && info.layer != 30) {
            ignore.push_back(h.body);
            continue;
        }
        hit.distance = static_cast<float>(h.distance);
        hit.point = origin + d.ToVector3f() * hit.distance;
        hit.normal = h.normal.ToVector3f();
        hit.wheelPistonTag = info.tag == "Wheel_Piston_Collider";
        hit.launchpadFxTag = false;
        hit.padReceiver = -1;
        found = true;
        break;
    }
    const SceneryCity& ksc = *scenery.Find("Kerbin/KSC");
    for (size_t i = 0; i < ksc.objects.size() && i < poses.size() && i < present.size(); ++i) {
        const SceneryObjectSpec& obj = ksc.objects[i];
        if (!present[i] || obj.tag != "LaunchpadFX") continue;
        Vector3d position;
        QuaternionD rotation;
        WorldPose(static_cast<int>(i), position, rotation);
        const QuaternionD inverse = QuaternionD::Inverse(rotation);
        const Vector3f& scale = poses[i].scale;
        for (const SceneryColliderSpec& c : obj.colliders) {
            if (!c.enabled || c.type != SceneryColliderSpec::Type::Box) continue;
            const Vector3d lo = inverse * (o - position), ld = inverse * d;
            double tmin = 0.0, tmax = static_cast<double>(maxDistance);
            int hitAxis = -1;
            double sign = 0.0;
            bool miss = false;
            for (int k = 0; k < 3 && !miss; ++k) {
                const double centre = static_cast<double>(c.center[k]) * scale[k], half = std::abs(static_cast<double>(c.size[k]) * scale[k]) * 0.5;
                const double a = lo[k], b = ld[k];
                if (std::abs(b) < 1e-12) {
                    miss = std::abs(a - centre) > half;
                    continue;
                }
                double t0 = (centre - half - a) / b, t1 = (centre + half - a) / b;
                if (t0 > t1) std::swap(t0, t1);
                if (t0 > tmin) {
                    tmin = t0;
                    hitAxis = k;
                    sign = b > 0.0 ? -1.0 : 1.0;
                }
                tmax = std::min(tmax, t1);
                miss = tmin > tmax;
            }
            // Unity: a ray that starts inside a collider does not hit it
            if (miss || hitAxis < 0 || (found && tmin >= hit.distance)) continue;
            Vector3d n(hitAxis == 0 ? sign : 0.0, hitAxis == 1 ? sign : 0.0, hitAxis == 2 ? sign : 0.0);
            found = true;
            hit.distance = static_cast<float>(tmin);
            hit.point = origin + d.ToVector3f() * hit.distance;
            hit.normal = (rotation * n).ToVector3f();
            hit.launchpadFxTag = true;
            hit.wheelPistonTag = false;
            hit.padReceiver = obj.srcPathId;
        }
    }
    return found;
}

// =================================================================================================================================
// Impl: the sim's scene-independent objects
// =================================================================================================================================

namespace {

// Collider.bounds of a part's colliders in its current pose (world AABB): what ShipConstruction.PutShipToGround reads from the part's
// GetComponentsInChildren<Collider>() (ShipConstruction.cs:521); here the bubble's proxies of the part (tests/test_vab_launch.cpp)
std::vector<Bounds> ProxyBounds(const Part& p, const std::vector<ColliderProxy>& proxies) {
    std::vector<Bounds> out;
    for (const ColliderProxy& c : proxies) {
        std::vector<Vector3f> pts;
        auto add = [&](const Vector3f& local) { pts.push_back(c.center + c.rotation * local); };
        switch (c.kind) {
            case ShapeKind::Box:
                for (int k = 0; k < 8; ++k)
                    add(Vector3f((k & 1) ? c.halfExtents.x : -c.halfExtents.x, (k & 2) ? c.halfExtents.y : -c.halfExtents.y, (k & 4) ? c.halfExtents.z : -c.halfExtents.z));
                break;
            case ShapeKind::ConvexHull:
                if (c.hull)
                    for (const Vector3f& h : *c.hull) add(h);
                break;
            default:
                for (int k = 0; k < 8; ++k)
                    add(Vector3f((k & 1) ? c.radius : -c.radius, ((k & 2) ? 1.0f : -1.0f) * (c.halfHeight + c.radius), (k & 4) ? c.radius : -c.radius));
                break;
        }
        if (pts.empty()) continue;
        Vector3f lo(3.4e38f, 3.4e38f, 3.4e38f), hi(-3.4e38f, -3.4e38f, -3.4e38f);
        for (const Vector3f& q : pts) {
            const Vector3f w = p.partTransform.TransformPoint(q);
            lo = Vector3f(std::min(lo.x, w.x), std::min(lo.y, w.y), std::min(lo.z, w.z));
            hi = Vector3f(std::max(hi.x, w.x), std::max(hi.y, w.y), std::max(hi.z, w.z));
        }
        out.push_back(Bounds((lo + hi) * 0.5f, hi - lo));
    }
    return out;
}

}  // namespace

// listeners for the events of the snapshot
struct GameHost::Impl::Tap {
    GameHost::Impl* im;
    explicit Tap(GameHost::Impl* i) : im(i) {
        events::GameEvents::onVesselCreate.Add(this, &Tap::OnCreate);
        events::GameEvents::onVesselDestroy.Add(this, &Tap::OnDestroy);
        events::GameEvents::onVesselChange.Add(this, &Tap::OnChange);
        events::GameEvents::onPartDie.Add(this, &Tap::OnPartDie);
        events::GameEvents::onPartExplode.Add(this, &Tap::OnExplode);
        events::GameEvents::onFloatingOriginShift.Add(this, &Tap::OnShift);
    }
    ~Tap() {
        events::GameEvents::onVesselCreate.Remove(this, &Tap::OnCreate);
        events::GameEvents::onVesselDestroy.Remove(this, &Tap::OnDestroy);
        events::GameEvents::onVesselChange.Remove(this, &Tap::OnChange);
        events::GameEvents::onPartDie.Remove(this, &Tap::OnPartDie);
        events::GameEvents::onPartExplode.Remove(this, &Tap::OnExplode);
        events::GameEvents::onFloatingOriginShift.Remove(this, &Tap::OnShift);
    }
    void OnCreate(Vessel* v) { if (v != nullptr) im->PostEvent(KSPCORE_EVENT_VESSEL_CREATED, 0, 0, static_cast<int>(v->persistentId)); }
    void OnDestroy(Vessel* v) { if (v != nullptr) im->PostEvent(KSPCORE_EVENT_VESSEL_DESTROYED, 0, 0, static_cast<int>(v->persistentId)); }
    void OnChange(Vessel* v) {
        if (v != nullptr) im->PostEvent(KSPCORE_EVENT_VESSEL_SWITCHED, 0, 0, static_cast<int>(v->persistentId));
    }
    void OnPartDie(Part* p) {
        if (p != nullptr) im->PostEvent(KSPCORE_EVENT_PART_DIED, p->vessel != nullptr ? static_cast<int>(p->vessel->persistentId) : 0, 0, static_cast<int>(p->fields.flightID));
    }
    void OnExplode(events::GameEvents::ExplosionReaction r) {
        (void)r;
        im->PostEvent(KSPCORE_EVENT_PART_EXPLODED);
    }
    void OnShift(Vector3d offset, Vector3d offsetNonKrakensbane) {
        if (im->flight && im->flight->fxHost) im->flight->fxHost->AddShift(offsetNonKrakensbane, Time::fixedDeltaTime);
        const double d[3] = {offset.x, offset.y, offset.z};
        im->PostEvent(KSPCORE_EVENT_FLOATING_ORIGIN_REBASE, 0, 0, 0, nullptr, d, 3);
    }
};

struct GameHost::Impl::SceneLog {
    std::string text;
    void Line(const std::string& s) { text += s + "\n"; }
    void Request(GameScenes s) { Line("request:" + std::to_string(static_cast<int>(s))); }
    void Switch(events::GameEvents::FromToAction<GameScenes, GameScenes> a) {
        Line("switch:" + std::to_string(static_cast<int>(a.from)) + ">" + std::to_string(static_cast<int>(a.to)));
    }
    void Loaded(GameScenes s) { Line("loaded:" + std::to_string(static_cast<int>(s))); }
    void Gui(GameScenes s) { Line("gui:" + std::to_string(static_cast<int>(s))); }
    SceneLog() {
        events::GameEvents::onGameSceneLoadRequested.Add(this, &SceneLog::Request);
        events::GameEvents::onGameSceneSwitchRequested.Add(this, &SceneLog::Switch);
        events::GameEvents::onLevelWasLoaded.Add(this, &SceneLog::Loaded);
        events::GameEvents::onLevelWasLoadedGUIReady.Add(this, &SceneLog::Gui);
    }
    ~SceneLog() {
        events::GameEvents::onGameSceneLoadRequested.Remove(this, &SceneLog::Request);
        events::GameEvents::onGameSceneSwitchRequested.Remove(this, &SceneLog::Switch);
        events::GameEvents::onLevelWasLoaded.Remove(this, &SceneLog::Loaded);
        events::GameEvents::onLevelWasLoadedGUIReady.Remove(this, &SceneLog::Gui);
    }
};

GameHost::Impl::Impl() {
    // process start of the game (STATUS.md WP-20g "Host contract"): the World fixture's constructor, over the process-level GameData
    SaveEnvironment::Reset();
    FlightGlobals::Clear();
    GameData& data = ProcessGameData();
    KSPUpgradePipeline::Init();  // MainMenu.cs:312: the part renames of the upgrade scripts are known before any craft file is read
    SaveEnvironment& env = SaveEnvironment::Current();
    env.getPartInfoByName = [&data](std::string_view n) { return data.parts.getPartInfoByName(n); };
    env.partExists = [&data](std::string_view n) { return data.parts.getPartInfoByName(n) != nullptr; };
    env.partCrewCapacity = [&data](std::string_view n) {  // ProtoVessel.cs:484 (WP-FIX-20): the empty seats of a vessel in the save
        const AvailablePart* ap = data.parts.getPartInfoByName(n);
        return ap != nullptr && ap->partPrefab ? ap->partPrefab->fields.CrewCapacity : 0;
    };
    // ShipTemplate.cs:146-153: the craft list marks a craft with parts the game has not researched (no R&D, a sandbox game: all are there)
    ShipTemplateEnvironment::isExperimentalPart = [](const AvailablePart& p) { return ResearchAndDevelopment::IsExperimentalPart(&p); };
    ShipTemplateEnvironment::partTechAvailable = [](const AvailablePart& p) { return ResearchAndDevelopment::PartTechAvailable(&p); };
    // the v1.8.0 upgrade scripts read the prefab's ctrlSurfaceRange (v180_ModuleControlSurface.cs:52 GetBaseModule): PartLoader's prefab,
    // the LAST module of the class in partPrefab.Modules
    env.prefabModuleFloat = [&data](std::string_view part, std::string_view moduleClass, std::string_view field) -> std::optional<float> {
        const AvailablePart* ap = data.parts.getPartInfoByName(part);
        if (ap == nullptr || !ap->partPrefab) return std::nullopt;
        PartModuleList& mods = ap->partPrefab->Modules();
        for (size_t i = mods.Count(); i-- > 0;) {
            PartModule* m = mods.GetModule(i);
            if (m->ClassName() != moduleClass) continue;
            const ModuleValue v = m->Fields().GetValue(field);
            if (const float* f = std::get_if<float>(&v)) return *f;
            return std::nullopt;
        }
        return std::nullopt;
    };
    InstallUniqueIds(guidState);  // WP-FIX-11: Guid.NewGuid()
    if (data.physics) PhysicsGlobals::SetInstance(data.physics.get());
    planetarium.Awake();
    sys = CelestialSystem::Spawn(KerbolSystemPrefab(), planetarium);
    // WP-FIX-30: the biome maps of the user's game (<extraction root>/biomes, ue5/Tools/extract_biome_maps.py); the repository's mirror has its
    // copy beside it (testdata/biomes). Without them a body has no biome, as before.
    {
        std::vector<std::string> biomeDirectories;
        const auto& config = GameProcess::Config();
        if (!config.extractionRoot.empty()) biomeDirectories.push_back(config.extractionRoot + "/biomes");
        const fs::path root = dotnet::PathFromUtf8(config.gameRoot);
        if (root.filename() == "GameData-mirror") biomeDirectories.push_back(config.gameRoot + "/../biomes");
        biome_maps::SetDirectories(std::move(biomeDirectories));
        for (CelestialBody* body : sys->SpawnOrder())
            if (body->BiomeMap) body->BiomeMap->FormatLocalizationTags();  // CelestialBody.cs:455 Awake
    }
    env.localBodies = sys->SpawnOrder();
    Vessel::env = VesselEnvironment{};
    VesselModuleManager::CompileModules();
    GameSettings::AwakeOptions so;
    so.gameRoot = GameProcess::Config().gameRoot;
    ui::WireTerrainPresets();  // WP-50b: settings.cfg's TERRAIN node
    GameSettings::Awake(so);  // GameSettings.cs:1506
    hl.Awake();               // HighLogic.cs:112
    HighLogic::scheduler = &scheduler;
    BindTerrainSettings();
    HighLogic::sceneLoader = [this](int buildIndex, bool buffered) {
        // host glue: SceneManager.LoadScene(buildIndex): the shell builds the scene's actors and answers kspcore_scene_loaded. A buffered
        // load first goes to the LOADINGBUFFER scene (HighLogic.cs:266), which the shell does not see as a scene of its own.
        if (buffered && buildIndex == static_cast<int>(GameScenes::LOADINGBUFFER)) return;
        requestedScene = buildIndex;
        PostEvent(KSPCORE_EVENT_SCENE_LOAD_REQUESTED, buildIndex);
    };
    KerbalInventory::Install();  // ProtoCrewMember.kerbalModule: what a kerbal carries (its mass in flight, the default INVENTORY of a new one)
    loop = std::make_unique<PlayerLoop>(scheduler);
    InputEnvironment::device = &device;
    tap = std::make_unique<Tap>(this);
    sceneLog = std::make_unique<SceneLog>();
    missions = std::make_unique<MissionHost>(*this);
    tutorial = std::make_unique<TutorialHost>(GameProcess::Config().gameRoot, GameProcess::Config().dataDir, GameProcess::Config().savesDir, [this] {
        if (flight) flight->EnterMapView();
    });
    tutorial::TutorialEnvironment::Current().editorParts = [this] { return editor ? static_cast<int>(editor->CollectParts().size()) : 0; };  // WP-57b
    tutorial::TutorialEnvironment::Current().editorActionGroup = [this] { return editor ? editor->SelectedActionGroup() : 0; };  // WP-57c
    tutorial::TutorialEnvironment::Current().gameRoot = GameProcess::Config().gameRoot;
    tutorial::TutorialEnvironment::Current().savesDir = GameProcess::Config().savesDir;
    spaceCenter = std::make_unique<SpaceCenterHost>(career);
}

// WP-58b: CelestialUtilities.GetHighestPeak (FinePrint/Utilities/CelestialUtilities.cs:111) sums, over the body's PQS mods (the sphere's and
// its child spheres', enabled or not), the public fields "deformity", "heightMapDeformity" and "heightMapOffset" that are doubles
static double HighestPeakOfMods(const PQS& sphere) {
    double num = 0.0;
    const auto add = [&num](const std::string& path, const SerializedValue& value) {
        if (value.kind == SerializedValue::Kind::Double && (path == "deformity" || path == "heightMapDeformity" || path == "heightMapOffset"))
            num += value.number;
    };
    for (size_t i = sphere.childMods.size(); i-- > 0;) sphere.childMods[i]->VisitSerialized(add);
    for (const PQS* child : sphere.childSpheres)
        for (size_t i = child->childMods.size(); i-- > 0;) child->childMods[i]->VisitSerialized(add);
    return num;
}

void GameHost::Impl::StartSceneCamera() {
    StopSceneCamera();
    if (!sceneCameraEnabled || HighLogic::CurrentGame() == nullptr) return;
    auto host = std::make_unique<SceneCameraHost>();
    if (scene == static_cast<int>(GameScenes::EDITOR) && editor) {
        host->StartEditor(*editor);
    } else if (scene == static_cast<int>(GameScenes::SPACECENTER)) {
        AttachHeightPqs();
        host->StartSpaceCenter(Kerbin(), uiHover);
    } else {
        return;
    }
    sceneCamera = std::move(host);
    SceneCameraHost* c = sceneCamera.get();
    loop->AddScript("KspHost.SceneCamera", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal), Delegate<void()>::Bind(c, &SceneCameraHost::Update),
                    Delegate<void()>(), Delegate<void()>());
}

// PSystemSetup.SetSpaceCentre (PSystemSetup.cs:956): Kerbin's sphere is started with the flight camera, here the scene camera, as its target
// (SetPQSActive -> PQS.ForceStart, :976 and :993). PSystemSetup.SetPQSInactive throws the quads away in the editor and KSP builds them anew at
// every return; here the sphere of the last visit is kept until a flight starts and only follows the camera, so a return costs next to nothing.
// The random numbers and the noise tables are put back after every use, so that a game goes on the same with the ground and without it.
void GameHost::Impl::StartHomeGround() {
    if (!homeGroundOn || scene != static_cast<int>(GameScenes::SPACECENTER) || HighLogic::CurrentGame() == nullptr) return;
    const std::pair<bool, float> scatterNow{GameSettings::PLANET_SCATTER, GameSettings::PLANET_SCATTER_FACTOR};
    if (homeGround && homeGroundScatter != scatterNow) LeaveHomeGround(false);
    if (!homeGround) {
        homeGroundScatter = scatterNow;
        const RandomAndNoiseGuard guard;
        homeGround = std::make_unique<TerrainSphere>("Kerbin", ProcessMaps(), GameProcess::Config().pqsHeightThreads, GameProcess::Config().extractionRoot, true);
        PQS body;
        body.radius = Kerbin().Radius;
        for (const PQSCityPrefab& p : StockPQSCities())
            if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") {
                PQSCity city(p, &Kerbin(), &body);
                city.Orientate();
                homeGround->target.position = Vector3d(city.localPosition).normalized() * (body.radius + 70.0);  // until the camera has a pose
            }
        homeGround->Start();
    }
    UpdateHomeGround();
}

void GameHost::Impl::UpdateHomeGround() {
    if (!homeGround || scene != static_cast<int>(GameScenes::SPACECENTER)) return;
    if (sceneCamera) {
        kspcore_scene_camera_info camera{};
        sceneCamera->Info(camera);
        const Vector3d at(camera.position[0], camera.position[1], camera.position[2]);  // relative to Kerbin's centre, world axes
        if (camera.valid && camera.kind == KSPCORE_SCENE_CAMERA_SPACE_CENTER && at.magnitude() > 0.5 * Kerbin().Radius)
            homeGround->target.position = QuaternionD::Inverse(Kerbin().rotation) * at;
    }
    const RandomAndNoiseGuard guard;
    homeGround->Update(1);
}

void GameHost::Impl::LeaveHomeGround(bool keep) {
    if (!homeGround) return;
    scatter.Drop();
    // the shell drops the scene's views: the next space center lists every quad again
    homeGround->known.clear();
    if (homeGround->ocean) homeGround->ocean->known.clear();
    if (!keep) homeGround.reset();
}

TerrainSphere* GameHost::Impl::ShownTerrain() const {
    if (flight) return flight->terrain;
    return scene == static_cast<int>(GameScenes::SPACECENTER) ? homeGround.get() : nullptr;
}

int GameHost::Impl::ShownTerrainBody() const {
    if (flight) return flight->terrainBody != nullptr ? flight->terrainBody->flightGlobalsIndex : -1;
    return ShownTerrain() != nullptr ? sys->GetBodyByName("Kerbin")->flightGlobalsIndex : -1;
}

void GameHost::Impl::StopSceneCamera() {
    if (!sceneCamera) return;
    loop->RemoveScript("KspHost.SceneCamera");
    sceneCamera.reset();
}

void GameHost::Impl::AttachHeightPqs() {
    Contracts::Lite::CelestialUtilities::highestPeakProvider = [](CelestialBody* b) {
        return b != nullptr && b->pqsController != nullptr ? HighestPeakOfMods(*b->pqsController) : 0.0;  // CelestialUtilities.cs:119
    };
    for (CelestialBody* b : sys->Bodies()) {
        if (terrain::FindStockPQS(b->bodyName) == nullptr) continue;
        std::unique_ptr<PQS>& p = heightPqs[b->bodyName];
        if (!p) p = terrain::LoadStockPQS(b->bodyName, ProcessMaps(), terrain::StockPQSOptions{});
        b->pqsController = p.get();
    }
}

GameHost::Impl::~Impl() {
    biome_maps::SetDirectories({});  // the loaded maps are this session's
    sceneLog.reset();
    tap.reset();
    EndScene();
    LeaveHomeGround(false);  // WP-UE-64
    runner.reset();
    missions.reset();
    tutorial.reset();
    FlightGlobals::Clear();
    Vessel::SpawnedVessels().clear();
    FlightDriver::ResetStatics();
    EditorDriver::ResetStatics();
    ShipConstruction::ClearBackups();
    ShipConstruction::ShipConfig = nullptr;
    ShipConstruction::ShipManifest = nullptr;
    ShipConstruction::shipManifestOwner.reset();
    ShipConstruction::ShipType = EditorFacility::None;
    QuickSaveLoad::ResetStatics();
    HighLogic::currentGameOwner = nullptr;
    SaveEnvironment::Current().currentGame = nullptr;
    KerbalInventory::ClearAll();
    KerbalInventory::Uninstall();
    loop.reset();
    ResearchAndDevelopment::ForgetMiniBiomes();  // WP-FIX-20: they point into the bodies
    ScenarioUpgradeableFacilities::ClearStatics();  // the next session's game must not find this one's building levels
    EditorPartCatalog::lessonFilter = nullptr;      // nor the part list of a lesson that was left
    sys.reset();
    Planetarium::Zup = Planetarium::AwakeZup(0.0);
    InputEnvironment::device = nullptr;
    InputLockManager::Reset();
    GameSettings::OnDestroy();
    PQSCache::PresetList.reset();  // WP-50b: the next game reads its own
    hl.OnDestroy();
    HighLogic::ResetStatics();
    SaveEnvironment::Reset();
    Vessel::env = VesselEnvironment{};
    Time::fixedDeltaTime = 0.02f;
    Time::timeScale = 1.0f;
    Time::deltaTime = 0.02f;
}

void GameHost::Impl::PostEvent(int kind, int a, int b, int id, const char* text, const double* d, int nd) {
    kspcore_event e{};
    e.struct_size = sizeof(kspcore_event);
    e.kind = kind;
    e.a = a;
    e.b = b;
    e.id = id;
    for (int i = 0; i < nd && i < 7; ++i) e.d[i] = d[i];
    if (text != nullptr) {
        eventText.emplace_back(text);
        e.text = eventText.back().c_str();
    }
    pendingEvents.push_back(e);
}

// =================================================================================================================================
// Flight: composition
// =================================================================================================================================

GameHost::Impl::Flight::~Flight() {
    // scene end (STATUS.md WP-20g host contract): the cameras (they hold the vessels' callbacks), the vessels, then the scenery / wheel /
    // servo hosts, then the bubble (Uninstall)
    switching.reset();
    ModuleDecouplerBase::forceSetActiveVessel = nullptr;
    FlightGlobals::env.postScreenMessage = nullptr;
    ProtoCrewMember::PostScreenMessage = nullptr;
    ModuleExperienceManagement::postScreenMessage = nullptr;
    StopCameras();
    DetachVesselComponents();
    sasUi.reset();
    DeltaVGlobals::homeBody = nullptr;
    if (driver) {
        HighLogic::Scheduler().StopAllCoroutines(driver->owner);
        driver->OnDestroy();
    }
    im.loop->RemoveScript("KspHost.Flight");
    FlightGlobals::ready = false;
    FlightGlobals::ActiveVessel = nullptr;
    stageManager.reset();
    quickSave.reset();
    opm.reset();
    FlightGlobals::Clear();
    // the navball speed modes (FlightGlobals.cs:128-130) follow the active vessel's altitude in every FlightGlobals.Update: a flight that
    // reached orbit leaves Orbit; the next scene starts at the Surface default (what the Unity scene's new FlightGlobals object has)
    FlightGlobals::ResetSpeedModesForTests();
    for (const auto* list : {&owned, &Vessel::SpawnedVessels()})
        for (const std::unique_ptr<Vessel>& v : *list)
            for (Part* p : v->parts)
                if (auto* k = p != nullptr ? dynamic_cast<KerbalEVA*>(p->FindModuleOfClass("KerbalEVA")) : nullptr) k->ForgetLadderPart();
    owned.clear();
    Vessel::SpawnedVessels().clear();
    eva.reset();  // after the kerbals' parts, before the bubble
    RemoveClawRay();
    fairings.reset();
    fireworks.reset();
    FireworkEnvironment::cannon = nullptr;
    FireworkEnvironment::activeVesselInAtmosphere = nullptr;
    FireworkEnvironment::krakensbaneFrameSpeed = nullptr;
    FireworkEnvironment::vesselRbVelocityD = nullptr;
    FireworkEnvironment::setTertiaryColorVisible = nullptr;
    movers.reset();
    wheels.reset();
    ClearFlightHooks();
    transforms.reset();  // reads the models
    models.reset();
    kscHost.reset();
    if (bubble && terrainBody != nullptr) bubble->Contacts().DropTerrain(*terrainBody);
    im.scatter.Drop();
    terrain = nullptr;
    otherSpheres.clear();
    sphere.reset();
    im.AttachHeightPqs();  // the flight's spheres are gone: every body's pqsController is a height-only one again
    Vessel::env.pqsSurfaceHeight = nullptr;
    Vessel::env.pqsLevels = nullptr;
    DisconnectAutopilotSpeedMode();
    setup.reset();
    space_center::SceneGraph::Reset();
    // (FlightDriver's statics are not reset here: they hold what the NEXT flight scene starts from, set by StartWithNewLaunch /
    // StartAndFocusVessel before HighLogic.LoadScene; the sim's destructor resets them)
    FlightDriver::host = FlightDriver::Host{};
    driver.reset();
    ShipConstruction::env.CurrentGame = nullptr;  // the host's game outlives no scene: a later spawn must not reach it through this pointer
    FlightInputHandler::host = FlightInputHost{};
    if (bubble) bubble->SetFlightInputHandler(nullptr);
    fih.OnDestroy();
    FlightInputHandler::fetch = nullptr;
    FlightInputHandler::state = FlightCtrlState();
    uiMode.reset();  // FlightUIModeController.cs:258 OnDestroy
    InputLockManager::RemoveControlLock("lockStage");  // host glue: the next flight's stage stack is shown again
    InputLockManager::RemoveControlLock("stageDockInMap");
    HighLogic::LoadedSceneIsFlight = false;
    bubble.reset();
    world.reset();
    TimeWarp::fetch = nullptr;
    TimeWarp::environment = nullptr;
    OrbitPhysicsManager::env = OrbitPhysicsManager::Environment{};
    FlightScene::hooks = FlightScene::Hooks{};
    DockingEnvironment::modelTransformPose = nullptr;
    DockingEnvironment::rotationTransformEuler = nullptr;
    DockingEnvironment::setRotationTransformLocalRotation = nullptr;
    GrappleEnvironment::setNodeRotation = nullptr;
    GrappleEnvironment::resumeVesselCtrlState = nullptr;
    GrappleEnvironment::minDistanceBackaway = nullptr;
    SetHomeReferenceFrame(im.sys->Bodies(), im.Kerbin(), false);
    GameSettings::PHYSICS_EASE = true;
    Vessel::SpawnedVessels().clear();
}

// The colliders of a part; those of a launch clamp at the pose its tower has now. LaunchClamp.OnStart (LaunchClamp.cs:220-234) stretches the
// tower down to the ground, and Vessel.CheckGroundCollision (Vessel.cs:2493) then finds the vessel's lowest point there: with the prefab's
// short tower it would lower the whole vessel onto the clamps.
// Docking ports likewise take their colliders from the live model: an inline or shielded port's cover opens (ModuleAnimateGeneric) and its colliders
// move with the transforms (MovingColliders); with the prefab's closed pose (or the drag-cube box where the .mu is a stub) two ports stop short of
// captureRange.
std::vector<ColliderProxy> GameHost::Impl::Flight::ClampColliders(const Part& part, const std::function<std::vector<ColliderProxy>(const Part&)>& prefab) {
    Part& p = const_cast<Part&>(part);
    if (std::vector<ColliderProxy> kerbal; eva && eva->Colliders(part, kerbal)) return kerbal;  // WP-32b
    if (std::vector<ColliderProxy> now; movers && movers->Colliders(part, now)) return now;                     // WP-FIX-17
    const auto* clamp = dynamic_cast<const LaunchClamp*>(p.FindModuleOfClass("LaunchClamp"));
    const std::shared_ptr<mu::PartModelRig> rig = models ? models->LiveRig(p) : nullptr;
    // WP-FIX-26: a strut's or a fuel line's far end stands at its target, not beside the part (`Proxies`: the model file is there)
    if (rig && dynamic_cast<const CompoundPart*>(&part) != nullptr) {
        mu::PartModelRig linked = *rig;
        std::vector<ColliderProxy> posed;
        if (PoseLinkedMesh(part, linked) && colliders->Proxies(part, posed)) return physics::ProxiesFromShapes(linked.Colliders(true));
    }
    if (rig && rig->Valid() && (clamp != nullptr || p.FindModuleOfClass("ModuleDockingNode") != nullptr)) {
        std::vector<ColliderProxy> posed = physics::ProxiesFromShapes(rig->Colliders());
        if (!posed.empty()) return posed;
    }
    // A part with animations collides at the pose its modules have set, not at the model file's: the Mk3 cargo ramp's file pose is open, and a craft
    // saved with it closed was set on the open ramp, above its wheels (WP-FIX-15)
    if (std::vector<ColliderProxy> posed; clamp == nullptr && rig && colliders->Posed(part, *rig, posed)) return posed;
    if (clamp == nullptr) return prefab(part);
    // FIXTURE where the model is not readable (the repository's GameData mirror has no launchClamp1/model.mu): only a plate at the tower's
    // foot, `height` below obj_girder. The drag-cube box MuPartColliders falls back to is no use here: it ends 3.1 m above the ground and
    // reaches into the boosters the clamp holds, which then hang on the released clamp. kGirderY is obj_girder's part-space height: `height`
    // less the clamp's own height above the VAB floor, the same in every stock craft with this clamp to 2e-6 m (harness/inputs/Ships/VAB;
    // LaunchClamp.cs:294 height = towerStretch.position.y).
    const float height = clamp->Get<float>("height");
    if (!(height > 0.0f)) return prefab(part);
    constexpr float kGirderY = 0.66015f, kPlate = 0.05f;
    ColliderProxy foot;
    foot.kind = ShapeKind::Box;
    foot.halfExtents = Vector3f(0.5f, kPlate, 0.5f);
    foot.center = Vector3f(0.0f, kGirderY - height + kPlate, 0.0f);
    return {foot};
}

void GameHost::Impl::Flight::Compose() {
    CelestialBody& kerbin = im.Kerbin();
    SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;  // HighLogic.LoadedSceneIsFlight (module FixedUpdates check it)
    // data: kspcore's derived scenery colliders (WP-12c)
    scenery = LoadSceneryColliders(cfg.dataDir + "/scenery/scenery_colliders.json");
    // PhysicsGlobals.Start (PhysicsGlobals.cs:2752): bodyLiftCurve = GetLiftingSurfaceCurve("BodyLift")
    PhysicsGlobals::Instance()->bodyLiftCurve = PhysicsGlobals::GetLiftingSurfaceCurve("BodyLift");
    PhysicsGlobals::Instance()->CalculateValues(im.sys->Bodies(), im.planetarium.Sun);
    ClearReferenceFrame(im.sys->Bodies());
    // TimeWarp, the Planetarium clock (tests/physics_bubble_fixture.hpp BubbleScene)
    twEnv.LoadedSceneValue = GameScenes::FLIGHT;
    TimeWarp::environment = &twEnv;
    FlightGlobals::currentMainBody = &kerbin;
    im.planetarium.fixedDeltaTime = 0.02;
    im.planetarium.timeScale = 1.0;
    Time::fixedDeltaTime = 0.02f;
    Time::timeScale = 1.0f;
    // the scene's TimeWarp MonoBehaviour: prefab data, Awake (the singleton), Start (TimeWarp.cs:213: rate index 0 -> curr_rate 1)
    tw.LoadStockPrefab();
    tw.Awake();
    tw.Start();
    GameSettings::ORBIT_DRIFT_COMPENSATION = true;
    Vessel::env.frameCount = kFrameCountBase;
    // the physics world with the game's PhysicMaterials (WP-12c)
    scenery.ApplyTo(worldCfg);
    worldCfg.threads = std::max(1, cfg.physicsThreads + 1);
    world = std::make_unique<PhysicsWorld>(worldCfg);
    // real colliders from the parts' .mu files, drag-cube boxes where there is no readable model (WP-mucol, the FIXTURE of MuPartColliders)
    const std::string root = cfg.gameRoot;
    colliders = std::make_unique<MuPartColliders>([](const std::string& path) { return LoadPartModel(path); });
    bubbleOptions.vessel.colliders = [this, prefab = colliders->Hook()](const Part& p) {
        std::vector<ColliderProxy> c;
        if (!SpaceObjectColliders(p, c)) c = ClampColliders(p, prefab);  // WP-09b: an asteroid's or comet's own body
        if (fairings) fairings->Append(p, c);
        return c;
    };
    bubbleOptions.vessel.mutableColliders = [this](const Part& p) { return (eva && eva->HasMovingColliders(p)) || (movers && movers->Moves(p)); };  // WP-32b, WP-FIX-17
    bubbleOptions.vessel.keepInertia = [this](const Part& p) { return (movers && movers->Follows(p)) || FairingColliders::Of(p) != nullptr; };
    bubble = std::make_unique<PhysicsBubble>(*world, bubbleOptions);
    bubble->FlightIntegrators().kernel = AeroKernel::SoA;  // bit for bit the exact port's results (WP-20d's gates), 2.2 times as fast
    bubble->Install();
    bubble->SetFrameOriginWorld(kerbin.position);  // the physics origin at the dominant body's centre (WP-20b's choice)
    // the rotating frame of the home body: a launch assembles the ship in it; a resumed flight leaves it in Awake
    SetHomeReferenceFrame(im.sys->Bodies(), kerbin, true);
    im.planetarium.UpdateCBs();
    // WP-UE-10: the parts' models. Before any part is instantiated: the modules look their transforms up from OnAwake on
    models = std::make_unique<PartModelHost>(
        [](const Part& p) { return p.partInfo != nullptr ? GameProcess::Prototype(GameProcess::ModelId(p.partInfo->name)) : nullptr; }, bubble.get());
    models->Install();
    transforms = std::make_unique<PartTransforms>(cfg.dataDir, *models);
    transforms->Install(bubble->ModuleForces());
    InstallFlightHooks([this](const std::string& text, float seconds, int style, int slot) { im.ScreenLine(text, seconds, style, slot); });  // WP-FIX-20
    // Part.FindModelTransform for the docking and grapple nodes (ModuleDockingNode.cs:311, ModuleGrappleNode.cs): the world pose of a transform of the
    // part's model, at its current local transforms; no model or no such transform: null
    DockingEnvironment::modelTransformPose = [this](Part& p, const std::string& name) -> std::optional<DockPose> {
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(p);
        const int node = rig != nullptr && rig->Valid() ? rig->Find(name) : -1;
        if (node < 0) {
            // WP-FIX-27: without a model file to read (the repository's mirror) a port's turning ring is taken to be there, as the part's
            // own frame: the port can turn
            if (rig == nullptr || !rig->Valid())
                for (size_t i = 0; i < p.Modules().Count(); ++i)
                    if (auto* port = dynamic_cast<ModuleDockingNode*>(p.Modules().GetModule(i));
                        port != nullptr && !port->IsNull("rotationTransformName") && port->Get<std::string>("rotationTransformName") == name)
                        return DockPose{p.partTransform.position, p.partTransform.forward(), p.partTransform.up(), p.partTransform.right()};
            return std::nullopt;
        }
        const auto local = rig->PartSpace(node);
        PartTransform l;
        l.position = local.position;
        l.rotation = local.rotation;
        const PartTransform w = ChildTransform(p.partTransform, l);
        DockPose pose;
        pose.position = w.position;
        pose.forward = w.rotation * Vector3f(0.0f, 0.0f, 1.0f);
        pose.up = w.rotation * Vector3f(0.0f, 1.0f, 0.0f);
        pose.right = w.rotation * Vector3f(1.0f, 0.0f, 0.0f);
        return pose;
    };
    // WP-FIX-27: the turning ring of a docking port (rotationTransform.localRotation, ModuleDockingNode.cs:1566-1567)
    DockingEnvironment::rotationTransformEuler = [this](ModuleDockingNode& port) -> Vector3f {
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(*port.PartOf());
        const int node = rig != nullptr && rig->Valid() ? rig->Find(port.Get<std::string>("rotationTransformName")) : -1;
        return node >= 0 ? UnityNative::EulerAngles(rig->At(node).lr) : Vector3f();
    };
    DockingEnvironment::setRotationTransformLocalRotation = [this](ModuleDockingNode& port, const Vector3f& initialEuler, const Quaternionf& delta) {
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(*port.PartOf());
        const int node = rig != nullptr && rig->Valid() ? rig->Find(port.Get<std::string>("rotationTransformName")) : -1;
        if (node >= 0) rig->SetLocalRotation(node, UnityNative::Euler(initialEuler) * delta);
    };
    // WP-FIX-25: what a claw asks of its model, the controls and the camera (ModuleGrappleNode.cs:654, :409, :719)
    GrappleEnvironment::setNodeRotation = [this](ModuleGrappleNode& claw, const Quaternionf& rotation) {
        Part& p = *claw.PartOf();
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(p);
        const int node = rig != nullptr && rig->Valid() ? rig->Find(claw.Get<std::string>("nodeTransformName")) : -1;
        if (node >= 0) rig->SetPartSpaceRotation(node, UnityNative::Multiply(UnityNative::Inverse(p.partTransform.rotation), rotation));
    };
    GrappleEnvironment::resumeVesselCtrlState = [](Vessel* v) { FlightInputHandler::ResumeVesselCtrlState(v); };
    GrappleEnvironment::minDistanceBackaway = [] { FlightCamera::MinDistanceBackaway(); };
    fxHost = std::make_unique<FxHost>(*models, ProcessGameData());  // WP-UE-16b
    fxHost->LoadPrefabData(cfg.extractionRoot);                      // WP-UE-16c
    WheelPhysicsOptions wo;
    wo.modelRig = [this](const Part& p) { return models->FreshRig(p); };
    wo.liveRig = [this](Part& p) { return models->LiveRig(p); };
    wo.liveAnimation = [this](Part& p, int animation) { return models->LiveAnimation(p, animation); };
    wo.startWithParts = true;
    wheels = std::make_unique<WheelPhysicsHost>(*bubble, wo);
    wheels->Install();
    movers = std::make_unique<MovingColliders>(*models, *colliders, *bubble);
    movers->Install();
    fairings = std::make_unique<FairingColliders>(*bubble);
    // WP-FIX-27: the firework launcher (ModulePartFirework.cs:473): its cannon is a child object of the part's model, the shell a physicalObject
    fireworks = std::make_unique<Fireworks>(*bubble);
    FireworkEnvironment::cannon = [this](PartModule& m, const std::string& name) -> std::optional<FireworkEnvironment::Cannon> {
        Part* p = dynamic_cast<Part*>(m.part);
        if (p == nullptr) return std::nullopt;
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(*p);
        if (rig == nullptr || !rig->Valid())  // no model file to read (the repository's mirror): the part's own place and up
            return FireworkEnvironment::Cannon{p->partTransform.position, p->partTransform.up()};
        const std::optional<DockPose> pose = DockingEnvironment::modelTransformPose(*p, name);
        if (!pose) return std::nullopt;
        return FireworkEnvironment::Cannon{pose->position, pose->up};
    };
    FireworkEnvironment::activeVesselInAtmosphere = [] {
        const Vessel* v = FlightGlobals::ActiveVessel;
        const CelestialBody* body = v != nullptr && v->orbitDriver != nullptr ? v->mainBody() : nullptr;
        return body != nullptr && body->atmosphere && v->altitude < body->atmosphereDepth;
    };
    FireworkEnvironment::setTertiaryColorVisible = [](PartModule& m, bool visible) {  // UI_Control.SetSceneVisibility
        if (BaseField* f = m.Fields()["tertiaryBurstColorChanger"]) f->guiActive = f->guiActiveEditor = visible;
    };
    FireworkEnvironment::krakensbaneFrameSpeed = [] { return Vector3d(Krakensbane::GetFrameVelocity()).magnitude(); };
    FireworkEnvironment::vesselRbVelocityD = [](PartModule& m) {
        const Part* p = dynamic_cast<const Part*>(m.part);
        return p != nullptr && p->vessel != nullptr ? p->vessel->rb_velocityD : Vector3d::zero();
    };
    InstallClawRay(*bubble);
    // the flight scene's input side as FlightDriver sets it up (tests/test_flight_input_feed.cpp InputScene)
    HighLogic::LoadedSceneIsFlight = true;
    FlightDriver::pause = false;
    FlightInputHandler::host = FlightInputHost{};
    FlightInputHandler::host.postScreenMessage = [this](const std::string& text, float duration) {
        const double d[1] = {static_cast<double>(duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
    };
    // FlightUIModeController.cs:157 Awake, :194 Start: the scene starts in the staging mode. Without it every binding counts in every mode, and with RCS on
    // W A S D and the throttle keys translate the ship too (InputBinding.cs:31).
    uiMode = std::make_unique<FlightUIModeController>();
    uiMode->mapIsEnabled = [this] { return MapShown(); };
    uiMode->Start();
    fih.Awake();
    fih.Start();
    bubble->SetFlightInputHandler(&fih);
    // WP-32b: kerbals outside; nothing runs before the first one
    EvaHostScene es;
    es.bubble = bubble.get();
    es.partShapes = [this](Part& p) {
        const std::shared_ptr<mu::PartModelRig> rig = models->LiveRig(p);
        return rig && rig->Valid() ? rig->Colliders() : colliders->Shapes(p);
    };
    es.screenMessage = [this](const std::string& text, float duration) { im.MissionScreenMessage(text, duration); };
    es.camera = [this] { return camera.get(); };
    es.mapShown = [this] { return MapShown(); };
    es.beginEffects = [this](Vessel& v) {
        fxHost->BeginParts(v);
        fxHost->InitializeParts(v);
    };
    es.extractionRoot = cfg.extractionRoot;
    eva = std::make_unique<EvaHost>(std::move(es));
    partTransfer.loadedPart = [this](uint32_t id) { return im.LoadedPart(id); };
    partTransfer.screenMessage = [this](const std::string& text, float duration) { im.MissionScreenMessage(text, duration); };
    // WP-43d
    // WP-UE-71
    mapExtras.seams.mapShown = [this] { return MapShown(); };
    mapExtras.seams.mapFocus = [this](Vessel*& vessel, CelestialBody*& body) {
        MapObject* target = mapCamera ? mapCamera->target : nullptr;
        vessel = target != nullptr ? target->vessel : nullptr;
        body = target != nullptr ? target->celestialBody : nullptr;
    };
    mapExtras.seams.cameraWorld = [this] {
        if (!mapCamera) return Vector3d();
        const Vector3f p = mapCamera->GetCameraTransform().position();
        return Vector3d(p) * 6000.0;  // ScaledSpace.scaleFactor
    };
    mapExtras.seams.dominant = [this]() -> CelestialBody* {
        for (CelestialBody* b : FlightGlobals::Bodies())
            if (b->flightGlobalsIndex == im.snapshot.frame.dominant_body_id) return b;
        return nullptr;
    };
    mapExtras.seams.home = [this] { return &im.Kerbin(); };
    mapExtras.seams.sites = [this] { return MapSites(); };
    mapExtras.seams.screenMessage = [this](const std::string& text, float seconds) { im.MissionScreenMessage(text, seconds); };
    panels.seams.mapShown = [this] { return MapShown(); };
    panels.seams.mapFocus = [this](Vessel*& vessel, CelestialBody*& body) {
        MapObject* target = mapCamera ? mapCamera->target : nullptr;
        vessel = target != nullptr ? target->vessel : nullptr;
        body = target != nullptr ? target->celestialBody : nullptr;
    };
    panels.seams.interiors = [this] { return interior ? &interior->system : nullptr; };
    panels.seams.screenWidth = [] { return InputEnvironment::screenWidth; };
    panels.seams.overlayMessage = [this](const std::string& text, float seconds) {
        const double d[1] = {static_cast<double>(seconds)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 3, 6, 0, text.c_str(), d, 1);  // LOWER_CENTER, persistent slot 6
    };
    panels.seams.screenMessage = [this](const std::string& text) { im.MissionScreenMessage(text, 5.0f); };
    partTransfer.showWindows = [this] {
        const CameraManager::CameraMode mode = cameraManager.currentCameraMode;
        return mode != CameraManager::CameraMode::IVA && mode != CameraManager::CameraMode::Internal && mode != CameraManager::CameraMode::Map;
    };
}

// PQS sphere of Kerbin around the KSC, the KSC colliders at the sandbox facility levels, PSystemSetup's launch sites
void GameHost::Impl::Flight::LaunchSetup() {
    CelestialBody& kerbin = im.Kerbin();
    GameData& data = ProcessGameData();
    (void)data;
    // PQSCity.Orientate (WP-42): the KSC's pose on the body
    cityPqs.radius = kerbin.Radius;
    city = std::make_unique<PQSCity>(KscPrefab(), &kerbin, &cityPqs);
    city->Orientate();
    // Kerbin's PQS sphere as the flight scene has it (PQS.Start, two frames), the target at the KSC until a vessel is active
    terrain::MapLibrary* maps = nullptr;
    maps = &ProcessMaps();
    sphere = std::make_unique<TerrainSphere>("Kerbin", *maps, GameProcess::Config().pqsHeightThreads, GameProcess::Config().extractionRoot);
    sphere->target.position = Vector3d(city->localPosition).normalized() * (kerbin.Radius + 70.0);
    sphere->Start();
    for (int f = 0; f < 2; ++f) sphere->Update(1);
    im.AttachHeightPqs();
    kerbin.pqsController = sphere->sphere.get();
    // Vessel.CheckGroundCollision and getCorrectedLandedAltitude (Vessel.cs:2504, :2717): GetSurfaceHeight(n, true)
    Vessel::env.pqsSurfaceHeight = [](CelestialBody& b, const Vector3d& n) {
        return b.pqsController != nullptr ? b.pqsController->GetSurfaceHeight(n, true) : b.Radius;
    };
    // Vessel.checkLanded, GoOffRails (Vessel.cs:1036-1037, :2403-2412): a landed vessel saved on ground of the same detail is left as it stood (WP-FIX-10)
    Vessel::env.pqsLevels = [](CelestialBody& b, int& minLevel, int& maxLevel) {
        if (b.pqsController == nullptr) return false;
        minLevel = b.pqsController->minLevel;
        maxLevel = b.pqsController->maxLevel;
        return true;
    };
    ConnectAutopilotSpeedMode();
    bubble->Contacts().HostTerrain(kerbin, *sphere->sphere);
    terrain = sphere.get();
    terrainBody = &kerbin;
    // the KSC colliders (WP-12c), every facility at its top level (sandbox)
    const SceneryCity& ksc = *scenery.Find("Kerbin/KSC");
    SceneryLevels lv;
    lv.fallback = -1;
    kscHost = std::make_unique<SceneryCityHost>(*bubble, ksc, 0x5343000000000000ull, lv);
    kscHost->PlaceOnBody(kerbin, Vector3d(city->localPosition), QuaternionD(city->localRotation));
    kscHost->ActivateAll();
    world->OptimizeBroadPhase();
    present = SceneryPresence(ksc, lv);
    poses = SceneryObjectPoses(ksc);
    auto find = [this, &ksc](const std::string& pqsName, const std::string& path) -> std::optional<Vector3d> {
        if (pqsName != "Kerbin") return std::nullopt;
        const int i = SceneryFindObject(ksc, path, present);
        if (i < 0) return std::nullopt;
        Vector3d pos;
        QuaternionD rot;
        WorldPose(i, pos, rot);
        return pos;
    };
    space_center::SceneGraph::FindInPQS = find;
    space_center::SceneGraph::FindChild = [find](const std::string& pqsName, const std::string& parent, const std::string& child) {
        return find(pqsName, parent + "/" + child);
    };
    // PSystemSetup's facility table (data/scenery: WP-12c's extraction of the PSystemSetup prefab)
    setup = std::make_unique<PSystemSetup>();
    setup->Awake();
    setup->pqsArray = {{"Kerbin", sphere->sphere.get()}};
    setup->bodyOfPQS = [&kerbin](const space_center::PQSInfo&) { return &kerbin; };
    for (const SceneryFacility& f : scenery.facilities) {
        PSystemSetup::SpaceCenterFacility fac;
        fac.name = f.name;
        fac.pqsName = f.pqsName;
        fac.facilityTransformName = f.facilityTransformName;
        fac.facilityDisplayName = f.facilityName;
        fac.editorFacility = static_cast<EditorFacility>(f.editorFacility);
        for (const auto& [name, url] : f.spawnPoints) {
            PSystemSetup::SpaceCenterFacility::SpawnPoint sp;
            sp.name = name;
            sp.spawnTransformURL = url;
            fac.spawnPoints.push_back(sp);
        }
        setup->facilities.push_back(std::move(fac));
    }
    setup->SetupFacilities();
    spawnIndex = SceneryFindObject(ksc, "KSC/SpaceCenter/LaunchPad/Facility/LaunchPad_spawn", present);
    // FlightDriver.Start (FlightDriver.cs:290-310): the spawn point of the selected site when it is not the pad's (WP-41a: launches from the SPH)
    if (FlightDriver::LaunchSiteName != "LaunchPad") {
        std::string title;
        if (const int i = SpawnObject(FlightDriver::LaunchSiteName, &title); i >= 0) {
            spawnIndex = i;
            spawnTitle = title;
        }
    }
}

// WP-UE-71: MapView.cs:470-505 CreateLaunchSiteNodes and CreateKSCNode. A site stands at its PQSCity's place (the data has no spawn
// transform of the launch sites); Making History's are only there with the expansion, a POI's only once it was visited.
std::vector<MapSite> GameHost::Impl::Flight::MapSites() const {
    std::vector<MapSite> out;
    const auto place = [](const std::string& gameObject, MapSite& site) {
        for (const PQSCityPrefab& c : StockPQSCities()) {
            if (gameObject != c.gameObject) continue;
            if (c.isCity2) {
                site.latitude = c.lat, site.longitude = c.lon;
            } else {
                const double x = c.repositionRadial[0], y = c.repositionRadial[1], z = c.repositionRadial[2];
                site.latitude = dotnet::Math::Asin(y / dotnet::Math::Sqrt(x * x + y * y + z * z)) * 57.29577951308232;
                site.longitude = dotnet::Math::Atan2(z, x) * 57.29577951308232;
            }
            return true;
        }
        return false;
    };
    for (const SceneryLaunchSite& s : scenery.launchSites) {
        if (s.bundleName == "makinghistory_assets") continue;
        if (s.requiresPOIVisit && (ProgressTracking::Instance() == nullptr || !ProgressTracking::Instance()->NodeComplete({s.poiName}))) continue;
        MapSite site;
        site.name = s.name;
        site.displayName = KSP::Localization::Localizer::Format(s.launchSiteName);
        site.nodeType = s.nodeType;
        if (place("Kerbin/" + s.launchSiteTransformURL, site)) out.push_back(site);
    }
    MapSite ksc;
    ksc.name = "KSC";
    ksc.displayName = KSP::Localization::Localizer::Format("#autoLOC_8003001");
    ksc.nodeType = 2;
    ksc.ksc = true;
    if (place("Kerbin/KSC", ksc)) out.push_back(ksc);
    return out;
}

// the object of the spawn point of a facility (or of the point itself) of the space center, -1 without one; the facility's title
int GameHost::Impl::Flight::SpawnObject(const std::string& siteName, std::string* title) const {
    const SceneryCity& ksc = *scenery.Find("Kerbin/KSC");
    for (const SceneryFacility& f : scenery.facilities)
        for (const auto& [name, url] : f.spawnPoints) {
            if (f.name != siteName && name != siteName) continue;
            const int i = SceneryFindObject(ksc, f.facilityTransformName + "/" + url, present);
            if (i < 0) continue;
            if (title != nullptr) *title = KSP::Localization::Localizer::Format(f.facilityName);
            return i;
        }
    return -1;
}

// the vessel enters the flight scene (what Unity runs before its first FixedUpdate: Part.Start with the module lifecycle, the
// Rigidbodies, FlightIntegrator.UpdateMassStats, OrbitDriver.Start; tests/test_vab_launch.cpp)
void GameHost::Impl::Flight::EnterScene(Vessel& v) {
    CelestialBody& kerbin = im.Kerbin();
    StartPartRigidbodies(v);
    v.UpdateMassStats();
    v.loaded = true;
    v.packed = true;
    kerbin.GetLatLonAlt(Vector3d(v.vesselTransform.position), v.latitude, v.longitude, v.altitude);
    v.srfRelRotation = QuaternionExtensions::Inverse(kerbin.rotation.ToQuaternionf()) * v.vesselTransform.rotation;
    {
        // the vessel-frame centre of mass (rb.mass weights over the parts with a Rigidbody)
        Vector3d s;
        double m = 0;
        for (Part* p : v.parts) {
            if (!p->hasRigidbody) continue;
            const double pm = PartRigidbodyMass(*p);
            s += Vector3d(p->fields.orgPos + UnityNative::TransformRotation(p->fields.orgRot) * p->fields.CoMOffset) * pm;
            m += pm;
        }
        v.localCoM = (s * (1.0 / m)).ToVector3f();
    }
    v.lastBody = &kerbin;
    {
        const double ut = Planetarium::GetUniversalTime();
        const Vector3d rel = Vector3d(v.vesselTransform.position) - kerbin.position;
        auto o = std::make_shared<Orbit>();
        o->UpdateFromStateVectors(rel.xzy(), kerbin.getRFrmVel(Vector3d(v.vesselTransform.position)).xzy(), &kerbin, ut);
        v.orbitDriver->orbit = o;
        v.orbitDriver->updateMode = OrbitDriver::UpdateMode::IDLE;
    }
    if (std::find(FlightGlobals::Vessels.begin(), FlightGlobals::Vessels.end(), &v) == FlightGlobals::Vessels.end()) FlightGlobals::AddVessel(&v);
    FlightGlobals::SortVessel(&v, true);
    StartVesselInFlight(v);
    fxHost->BeginParts(v);  // Part.cs:1783 runs after ModulesOnStart (:1727)
    fxHost->InitializeParts(v);
    v.UpdateResourceSets();
    v.CoMD = Vector3d(v.vesselTransform.position) + QuaternionD(v.vesselTransform.rotation) * Vector3d(v.localCoM);
    v.orbitDriver->Start();
    startedOrbits.insert(v.persistentId);
}

void GameHost::Impl::Flight::Awake() {
    CelestialBody& kerbin = im.Kerbin();
    LaunchSetup();
    // FlightDriver.Awake / Start (FlightDriver.cs:108 / :120)
    driver = std::make_unique<FlightDriver>();
    driver->owner = 1;
    FlightDriver::host = FlightDriver::Host{};
    FlightDriver::host.fileExists = [](const std::string& path) {
        std::error_code ec;
        return fs::exists(fs::path(path), ec);
    };
    FlightDriver::host.frameCount = [] { return Time::frameCount; };
    // C# FlightDriver.cs:415 (the engine half of SetPause: Time.timeScale, the "gamePause" lock, TimeWarp.SetRate on unpause)
    FlightDriver::host.setTimeScalePause = [](bool paused) {
        if (paused) {
            Time::timeScale = 0.0f;
            InputLockManager::SetControlLock(~(ControlTypes::UI | ControlTypes::PAUSE), "gamePause");
        } else if (Time::timeScale == 0.0f) {
            Time::timeScale = 1.0f;
            TimeWarp::SetRate(TimeWarp::CurrentRateIndex(), true, false);
            InputLockManager::RemoveControlLock("gamePause");
        }
    };
    // FlightDriver.cs:299 FloatingOrigin.SetOffset(spawn position): the spawn transform at the origin of Unity's world
    FlightDriver::host.placeAtSpawn = [](const Vector3d& spawn) { FloatingOrigin::SetOffset(spawn); };
    // FlightDriver.cs:366-369: PutShipToGround on the spawn transform (its Unity world pose after the offset), AssembleForLaunch
    FlightDriver::host.beginNewVessel = [this](ShipConstruct& ship) {
        for (Part* p : ship.liveParts) p->colliderBounds = ProxyBounds(*p, bubbleOptions.vessel.colliders(*p));
        Vector3d spawnPos;
        QuaternionD spawnRot;
        WorldPose(spawnIndex, spawnPos, spawnRot);
        SpawnPoint sp;
        sp.position = spawnPos.ToVector3f();
        sp.rotation = spawnRot.ToQuaternionf();
        ShipConstruction::PutShipToGround(ship, sp);
        Part* root = ship.liveParts[0]->localRoot();
        LaunchPlacement lp;
        lp.rootPosition = root->partTransform.position;
        lp.rootRotation = root->partTransform.rotation;
        // HighLogic.CurrentGame read live (ShipConstruction.cs:349): FlightDriver.Start's Game.Load (scene_drivers.cpp) has replaced and
        // freed the game the scene started with, so the pointer set before driver->Start() would dangle (launchID++ into freed memory)
        Game* game = HighLogic::CurrentGame();
        ShipConstruction::env.CurrentGame = game;
        owned.push_back(ShipConstruction::AssembleForLaunch(ship, FlightDriver::LaunchSiteName, spawnTitle, FlightDriver::newShipFlagURL, *game, im.launchManifest.get(), lp));
    };
    ShipConstruction::env.CurrentGame = HighLogic::CurrentGame();
    levelFrame0 = Time::frameCount;
    // OrbitPhysicsManager.Awake runs before FlightDriver.Start (both are the scene's MonoBehaviours): a resumed vessel's SetActiveVessel asks it
    // for the vessel's own body as the dominant one (FlightGlobals.cs:1040-1041), from a world no body holds (WP-FIX-10)
    opm = std::make_unique<OrbitPhysicsManager>();
    if (FlightDriver::StartupBehaviour == FlightDriver::StartupBehaviours::RESUME_SAVED_FILE ||
        FlightDriver::StartupBehaviour == FlightDriver::StartupBehaviours::RESUME_SAVED_CACHE)
        StartResumedFrame(im.planetarium, im.sys->Bodies());
    driver->Awake();
    driver->Start();
    ShipConstruction::env.CurrentGame = HighLogic::CurrentGame();  // after Game.Load: the live game, not the freed one
    // the new vessel(s) enter the scene; loaded ones (a resumed flight) enter through the bubble's own Vessel.Load
    for (std::unique_ptr<Vessel>& v : owned) EnterScene(*v);
    // Unity calls OrbitDriver.Start (OrbitDriver.cs:98) on the vessels of the loaded game too (a resumed flight, or saved craft beside a
    // new one). Without it their orbit is never tracked: orbit position and velocity stay zero, and the G force reads v / fixedDeltaTime
    for (Vessel* v : FlightGlobals::Vessels) {
        const bool launched = std::any_of(owned.begin(), owned.end(), [v](const std::unique_ptr<Vessel>& o) { return o.get() == v; });
        if (!launched && v->orbitDriver != nullptr) v->orbitDriver->Start();
        startedOrbits.insert(v->persistentId);
    }
    // StageManager (the flight scene's StageManager MonoBehaviour) and QuickSaveLoad
    ModuleDecouplerBase::forceSetActiveVessel = [](Vessel* v) { FlightGlobals::ForceSetActiveVessel(v); };  // FlightGlobals.cs:958
    stagingHost.play = [this](const char* cue) {
        const double d[1] = {1.0};  // AudioSource.PlayOneShot(clip): volume scale 1
        im.PostEvent(KSPCORE_EVENT_SOUND_CUE, 0, 0, 0, cue, d, 1);
    };
    stageManager = std::make_unique<StageManager>(&stagingHost);
    stageManager->Awake();
    quickSave = std::make_unique<QuickSaveLoad>();
    QuickSaveLoad::env.postScreenMessage = [this](const std::string& message, float duration) {
        const double d[1] = {static_cast<double>(duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, message.c_str(), d, 1);
    };
    quickSave->start();
    // DeltaVGlobals (InitDeltaVGlobal, DeltaVGlobals.cs:93-112, and Start :78): the home body the flight calculations read
    DeltaVGlobals::homeBody = &kerbin;
    DeltaVGlobals::_doStockSimulations = DeltaVGameSettings::DELTAV_CALCULATIONS_ENABLED;
    sasUi = std::make_unique<ksp::ui::VesselAutopilotUI>();
    // FlightDriver.Start's focus on a resumed vessel; a new launch: the spawned vessel is the active one
    Vessel* active = !owned.empty() ? owned.front().get() : (FlightGlobals::ActiveVessel != nullptr ? FlightGlobals::ActiveVessel : nullptr);
    if (active == nullptr && !FlightGlobals::Vessels.empty()) active = FlightGlobals::Vessels.front();
    if (active == nullptr) throw std::runtime_error("the flight scene has no vessel");
    // FlightDriver.cs:223 (BubbleScene::Start): the world origin moves to the active vessel, FlightGlobals.ready, OrbitPhysicsManager.Start
    if (owned.empty()) PlaceResumedVessels();
    FloatingOrigin::SetOffset(Vector3d(active->vesselTransform.position));
    FlightGlobals::ActiveVessel = active;
    FlightGlobals::currentMainBody = active->mainBody();
    FlightGlobals::ready = true;
    Vessel::env.frameCount += 1000;  // every vessel made so far is past its physics hold (Vessel.PhysicsHoldExpired)
    opm->Start();
    if (owned.empty()) CentrePhysicsOrigin(*bubble, *active->mainBody());
    // Vessel.MakeActive runs once, as under FlightDriver.Start (a loaded flight: FlightGlobals.SetActiveVessel, FlightDriver.cs:224; a new
    // launch: ShipConstruction.cs:420). The loaded flight's ran above, before this scene had a StageManager, so its ResumeStaging (the
    // staging stack at the vessel's current stage: Vessel.cs:2140, StageManager.cs:286) is what is left to run.
    if (active->state == Vessel::State::ACTIVE)
        active->ResumeStaging();
    else
        active->MakeActive();
    if (!owned.empty()) StageManager::BeginFlight();  // FlightDriver.cs:371: a new launch starts above its last stage
    AttachVesselComponents(*active);
    Vessel::env.timeSinceLevelLoad = 0.0f;  // Time.timeSinceLevelLoad
    StartCameras();
    StartSwitching();
}

// ---- WP-UE-03: the cameras --------------------------------------------------------------------------------------------------------

MapObject* GameHost::Impl::Flight::MapObjectOf(const Vessel* v) {
    for (const std::unique_ptr<MapObject>& m : mapObjects)
        if (m->vessel == v) return m.get();
    return nullptr;
}

MapObject* GameHost::Impl::Flight::MapObjectOf(const CelestialBody* b) {
    for (const std::unique_ptr<MapObject>& m : mapObjects)
        if (m->celestialBody == b) return m.get();
    return nullptr;
}

// The scene objects the cameras need, in the order KSP's flight scene starts them: FlightCamera (Awake / Start, then the Startup
// coroutine once FlightGlobals.ready: here right after FlightDriver.Start made the vessel active), CameraManager (Awake / Start:
// SetCameraFlight), PlanetariumCamera (Awake / Start on the active vessel's MapObject, inactive until the map is shown).
void GameHost::Impl::Flight::StartCameras() {
    FlightCameraEnvironment e;
    // target.GetComponentCached<Rigidbody>(): a loaded, unpacked vessel's root part Rigidbody (the reduced rigid-body model's cluster of
    // the root part); a part target reads its vessel's root cluster (the reduced model has no per-part Rigidbody)
    e.targetRigidbody = [this](const PartTransform* t, Vector3f& angularVelocity) {
        for (Vessel* v : FlightGlobals::Vessels) {
            if (v == nullptr || !v->loaded || v->packed) continue;
            bool mine = &v->vesselTransform == t;
            for (Part* p : v->parts)
                if (!mine && p != nullptr && &p->partTransform == t) mine = true;
            if (!mine) continue;
            const VesselPhysics* vp = bubble->Host().Find(*v);
            Vector3f pointVelocity;
            return vp != nullptr && vp->RootRigidbody(v->vesselTransform.position, pointVelocity, angularVelocity);
        }
        return false;
    };
    // Physics.Raycast(.., 32768 = "Local Scenery", Ignore triggers): the bubble's static colliders (terrain quads, KSC)
    e.raycastTerrain = [this](const Vector3f& origin, const Vector3f& direction, float maxDistance, Vector3f& hitPoint) {
        const PhysicsWorld::RayHit h = bubble->World().RayCast(bubble->StaticPhysicsFromWorld(Vector3d(origin)), Vector3d(direction),
                                                               static_cast<double>(maxDistance), PhysicsWorld::kLayerStatic);
        if (!h.hit) return false;
        hitPoint = origin + direction * static_cast<float>(h.distance);
        return true;
    };
    e.pointerOverUI = [this] { return im.uiHover; };
    e.unscaledDeltaTime = [this] { return im.unscaledDeltaTime; };
    e.postScreenMessage = [this](const std::string& message, float duration) {
        const double d[1] = {static_cast<double>(duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, message.c_str(), d, 1);  // ScreenMessageStyle.UPPER_CENTER
    };
    cameraFx = std::make_unique<cameras::CameraFX>();
    cameraFx->Awake();
    cameraFxClock = 0.0f;
    cameras::CameraFXCollection::realtimeSinceStartup = [this] { return cameraFxClock; };
    FlightCamera::env = e;
    camera = std::make_unique<FlightCamera>();
    camera->Awake();
    camera->Start();
    camera->Startup();
    flightCameraFx = std::make_unique<cameras::FlightCameraFX>();
    flightCameraFx->env.mapEnabled = [this] { return MapShown(); };
    flightCameraFx->Start();
    aeroCameraFx = std::make_unique<cameras::AerodynamicsFXCamera>();
    aeroCameraFx->mapEnabled = [this] { return MapShown(); };
    aeroCameraFx->Awake();
    aeroCameraFx->Start();
    {
        AirFxHost::Env air;
        air.airSurfaceRay = [this](const Vector3f& o, const Vector3f& d, float dist, fx_air::SurfaceRayHit& hit) { return SurfaceRay(o, d, dist, hit); };
        air.padPose = [this](int64_t receiver, Vector3f& position, Quaternionf& rotation) {
            const SceneryCity& ksc = *scenery.Find("Kerbin/KSC");
            for (size_t i = 0; i < ksc.objects.size() && i < poses.size(); ++i) {
                if (ksc.objects[i].srcPathId != receiver) continue;
                Vector3d p;
                QuaternionD r;
                WorldPose(static_cast<int>(i), p, r);
                position = p.ToVector3f();
                rotation = r.ToQuaternionf();
                return true;
            }
            return false;
        };
        airFx = std::make_unique<AirFxHost>(*transforms, std::move(air));
    }
    // Vessel.OnSaveFlightState reads FlightCamera.CamHdg / CamPitch / CamMode for the active vessel (Vessel.cs:3617)
    Vessel::env.flightCamera = [](float& camHdg, float& camPitch, int& camMode) {
        if (FlightCamera::fetch == nullptr) return;
        camHdg = FlightCamera::CamHdg();
        camPitch = FlightCamera::CamPitch();
        camMode = FlightCamera::CamMode();
    };
    // Vessel.MakeActive (Vessel.cs:2055-2065): the camera as the vessel last had it
    Vessel::env.restoreFlightCamera = [](int camMode, float camPitch, float camHdg, bool saved) {
        if (FlightCamera::fetch == nullptr) return;
        if (saved) FlightCamera::fetch->setModeImmediate(static_cast<FlightCamera::Modes>(camMode));
        FlightCamera::CamPitch(saved ? camPitch : 0.0f);
        FlightCamera::CamHdg(saved ? camHdg : 0.0f);
    };
    // FlightGlobals.SetActiveVessel: FlightCamera.SetTarget(vessel)
    FlightGlobals::env.flightCameraSetTarget = [](Vessel* v) {
        if (v != nullptr) FlightCamera::SetTarget(v);
    };
    CameraManager::env.canUseMap = [this] { return CanUseMap(); };
    CameraManager::env.postScreenMessage = [this](const std::string& message, float duration) {
        const double d[1] = {static_cast<double>(duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, message.c_str(), d, 1);
    };
    cameraManager.Awake();
    cameraManager.Start();
    CameraManager::env.canIVA = [] {  // CameraManager.cs:90
        Game* game = HighLogic::CurrentGame();
        return game == nullptr || game->Parameters->Flight.CanIVA;
    };
    interior = std::make_unique<InteriorHost>(ProcessGameData().database);
    // the map: one MapObject per body (CelestialBody.MapObject) and per vessel (Vessel.mapObject), PlanetariumCamera's target list
    PlanetariumCameraEnvironment pe;
    pe.universalTime = [] { return Planetarium::GetUniversalTime(); };
    pe.activeVesselMapObject = [this] { return MapObjectOf(FlightGlobals::ActiveVessel); };
    pe.homeBodyMapObject = [this] { return MapObjectOf(&im.Kerbin()); };
    pe.pointerOverUI = [this] { return im.uiHover; };
    PlanetariumCamera::env = pe;
    mapCamera = std::make_unique<PlanetariumCamera>();
    mapCamera->Awake();
    for (CelestialBody* b : im.sys->Bodies()) {
        auto m = std::make_unique<MapObject>();
        m->name = b->bodyName;
        m->celestialBody = b;
        m->bodyRadius = b->Radius;
        m->sphereOfInfluence = b->sphereOfInfluence;
        mapCamera->AddTarget(m.get());
        mapObjects.push_back(std::move(m));
    }
    SyncMapObjects();
    mapCamera->initialTarget = MapObjectOf(FlightGlobals::ActiveVessel);
    mapCamera->target = mapCamera->initialTarget;
    mapCamera->Start();
    mapCamera->Deactivate();  // MapView is not shown at flight start: the behaviour waits for MapView.EnterMapView
    // MapView.cs:296-304 (Start, flight scene)
    Vessel* av = FlightGlobals::ActiveVessel;
    mapCamDistance = mapCamera->startDistance;
    mapCamHdg = f32store((0.0f - (static_cast<float>(FlightGlobals::ship_longitude()) + 90.0f)) * (static_cast<float>(3.141592653589793) / 180.0f));
    mapCamPitch = 0.5f;
    mapCamFocus = static_cast<int>(std::find(mapCamera->targets.begin(), mapCamera->targets.end(), MapObjectOf(av)) - mapCamera->targets.begin());
    // the target readout (PlanetariumCamera.SetTarget) reaches the shell from here on (Start's focus on the active vessel is silent here)
    PlanetariumCamera::env.postScreenMessage = [this](const std::string& message, float duration) {
        const double d[1] = {static_cast<double>(duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, message.c_str(), d, 1);
    };
}

namespace {
constexpr int kDeltaVOwner = 0x44560001;  // the coroutine owner of the flight VesselDeltaV
}

// C# Vessel.cs:1767 / :1809 (VesselDeltaV.Create) and :2054 (MakeActive: AttachPatchedConicsSolver, :2280). KSP gives every vessel a
// VesselDeltaV; only the active vessel's computes (VesselDeltaV.cs:251), so the host makes that one.
void GameHost::Impl::Flight::AttachVesselComponents(Vessel& v) {
    componentVessel = &v;
    deltaV = VesselDeltaV::Create(&v);
    deltaV->StartFlight();
    ksp::ui::Sources().deltaV = deltaV.get();
    // Vessel.cs:2338 patchedConicsUnlocked
    const bool unlocked = ScenarioUpgradeableFacilities::Instance == nullptr ||
                          GameVariables::Instance->GetOrbitDisplayMode(ScenarioUpgradeableFacilities::GetFacilityLevel(
                              SpaceCenterFacility::TrackingStation)) == GameVariables::OrbitDisplayMode::PatchedConics;
    if (!unlocked || v.orbitDriver == nullptr) return;
    solver = std::make_unique<PatchedConicSolver>(*v.orbitDriver);
    v.patchedConicSolver = solver.get();
    v.set_PatchedConicsAttached(true);
    solver->Load(v.flightPlanNode);
}

void GameHost::Impl::Flight::DetachVesselComponents() {
    ksp::ui::Sources().deltaV = nullptr;
    ksp::ui::ReleaseFlightUi();  // WP-UE-04c: the target vessel's conic solver
    if (deltaV) HighLogic::Scheduler().StopAllCoroutines(kDeltaVOwner);
    deltaV.reset();
    bool alive = false;
    for (Vessel* v : FlightGlobals::Vessels) alive = alive || v == componentVessel;
    if (alive && solver) {
        componentVessel->patchedConicSolver = nullptr;
        componentVessel->set_PatchedConicsAttached(false);
    }
    solver.reset();
    componentVessel = nullptr;
}

// a vessel switch or the loss of the active vessel moves the components
void GameHost::Impl::Flight::SyncVesselComponents() {
    Vessel* active = FlightGlobals::ActiveVessel;
    if (active == componentVessel) return;
    DetachVesselComponents();
    if (active != nullptr && active->loaded) AttachVesselComponents(*active);
}

// The flight scene's VesselSwitching behaviour and the messages of a refused switch (FlightGlobals.cs:985-1012)
void GameHost::Impl::Flight::StartSwitching() {
    auto message = [this](const std::string& text) {
        const double d[1] = {5.0};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
    };
    FlightGlobals::env.postScreenMessage = message;
    // WP-FIX-20: a kerbal gained a level or is back on duty (ProtoCrewMember.cs), a crew that cannot be levelled up (ModuleExperienceManagement.cs)
    ProtoCrewMember::PostScreenMessage = [this](const std::string& text, float duration) {
        const double d[1] = {duration};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
    };
    ModuleExperienceManagement::postScreenMessage = ProtoCrewMember::PostScreenMessage;
    switching = std::make_unique<VesselSwitching>();
    switching->env.mapIsEnabled = [this] { return MapShown(); };
    switching->env.paused = [] { return FlightDriver::pause; };
    switching->env.focusPrevKeyDown = [] { return GameSettings::FOCUS_PREV_VESSEL->GetKeyDown(); };
    switching->env.focusNextKeyDown = [] { return GameSettings::FOCUS_NEXT_VESSEL->GetKeyDown(); };
    switching->env.modifierKeyHeld = [] { return GameSettings::MODIFIER_KEY->GetKey(); };
    switching->env.setCameraFlight = [this] { cameraManager.SetCameraFlight(); };
    switching->env.postScreenMessage = message;
}

// KSPCORE_CMD_SET_ACTIVE_VESSEL: the map's "Switch To" (KSP/UI/Screens/Mapview/MapContextMenuOptions/FocusObject.cs:41-60); the vessel
// switching lock as the map node's double click checks it (OrbitRendererBase.cs:581)
void GameHost::Impl::Flight::CommandSetActiveVessel(uint32_t id) {
    Vessel* target = nullptr;
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->persistentId == id) target = v;
    if (target == nullptr || InputLockManager::IsLocked(ControlTypes::VESSEL_SWITCHING)) return;
    if (target->GetDiscoveryInfo().Level() != DiscoveryLevels::Owned) return;  // UnownedVessel: KSP offers the tracking station
    Game* game = HighLogic::CurrentGame();
    if (game != nullptr && !game->Parameters->Flight.CanSwitchVesselsFar) {
        const double d[1] = {5.0};
        const std::string text = KSP::Localization::Localizer::Format("#autoLOC_465647");
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
        return;
    }
    if (!FlightGlobals::SetActiveVessel(target)) return;
    ExitMapView();
    FlightInputHandler::SetNeutralControls();
}

// What Unity does a frame after a vessel was made in flight (Part.decouple / Undock): its OrbitDriver.Start (OrbitDriver.cs:98)
void GameHost::Impl::Flight::StartNewVessels() {
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->orbitDriver != nullptr && startedOrbits.insert(v->persistentId).second) {
            // Vessel.Start (Vessel.cs:1597) of a space object the scenario just made (WP-38e): unloaded, on rails
            if (!v->loaded && v->lastBody == nullptr && v->vesselType == VesselType::SpaceObject) v->Start();
            v->orbitDriver->Start();
        }
}

bool GameHost::Impl::Flight::CanUseMap() const {
    Game* game = HighLogic::CurrentGame();
    return game == nullptr || game->Parameters->Flight.CanUseMap;
}

// C# MapView.cs:352-378 (Update): the key, its input lock and the game parameter
void GameHost::Impl::Flight::UpdateMapView() {
    if (!camera || !mapCamera) return;
    if (!GameSettings::MAP_VIEW_TOGGLE->GetKeyDown() || !InputLockManager::IsUnlocked(ControlTypes::MAP_TOGGLE)) return;
    if (HighLogic::CurrentGame() == nullptr) return;
    if (!CanUseMap()) {
        const double d[1] = {5.0};
        const std::string message = KSP::Localization::Localizer::Format("#autoLOC_7003264");
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, message.c_str(), d, 1);
        return;
    }
    if (!MapShown())
        EnterMapView();
    else
        ExitMapView();
}

// C# MapView.cs:530-585 (enterMapView), the camera and input-lock part; the orbit renderers are the views of kspcore_view.h
void GameHost::Impl::Flight::EnterMapView() {
    if (!camera || !mapCamera || MapShown()) return;
    cameraManager.SetCameraMap();  // refuses (with KSP's message) when the game parameters do not allow the map
    if (!MapShown()) return;
    mapCamera->Activate();
    InputLockManager::SetControlLock(ControlTypes::MAPVIEW, "MapView");
    mapCamera->camHdg = mapCamHdg;
    mapCamera->camPitch = mapCamPitch;
    mapCamera->SetTarget(mapCamFocus);
    mapCamera->SetDistance(mapCamDistance);
    camera->SetDistance(f32store(fx(mapCamDistance) * fx(6000.0f)));  // ScaledSpace.ScaleFactor
    events::GameEvents::OnMapEntered.Fire();
}

// C# MapView.cs:595-660 (exitMapView)
void GameHost::Impl::Flight::ExitMapView() {
    if (!camera || !mapCamera || !MapShown()) return;
    events::GameEvents::OnMapExited.Fire();
    mapCamera->Deactivate();
    mapCamDistance = mapCamera->Distance();
    mapCamHdg = mapCamera->camHdg;
    mapCamPitch = mapCamera->camPitch;
    mapCamFocus = static_cast<int>(std::find(mapCamera->targets.begin(), mapCamera->targets.end(), mapCamera->target) - mapCamera->targets.begin());
    cameraManager.SetCameraFlight();  // CameraManager.PreviousCameraMode: IVA is WP-34's, so the previous mode is the flight camera
    camera->setModeImmediate(camera->mode);
    camera->SetDistanceImmediate(camera->maxDistance);
    camera->SetDistance(camera->startDistance);
    camera->AdjustDistanceToFit(FlightGlobals::ActiveVessel);
    InputLockManager::RemoveControlLock("MapView");  // :651
}

void GameHost::Impl::Flight::StopCameras() {
    InputLockManager::RemoveControlLock("MapView");  // MapView.cs:443 (OnDestroy)
    if (mapCamera) mapCamera.reset();
    mapObjects.clear();
    interior.reset();  // WP-34a
    cameraManager.OnDestroy();
    camera.reset();
    airFx.reset();
    aeroCameraFx.reset();
    flightCameraFx.reset();
    cameraFx.reset();
    cameras::CameraFXCollection::realtimeSinceStartup = nullptr;
    CameraMouseLook::SetMouseLook(false);  // CameraMouseLook.OnLevelLoaded
    FlightCamera::env = FlightCameraEnvironment{};
    PlanetariumCamera::env = PlanetariumCameraEnvironment{};
    CameraManager::env = CameraManager::Environment{};
    Vessel::env.flightCamera = nullptr;
    Vessel::env.restoreFlightCamera = nullptr;
    FlightGlobals::env.flightCameraSetTarget = nullptr;
    Mouse::ResetStatics();
}

// The vessels' MapObjects follow FlightGlobals.Vessels (KSP adds and removes them with the vessels: PlanetariumCamera.AddTarget,
// OnVesselDestroy), and every MapObject's transform is its object's scaled-space pose (ScaledSpace.LocalToScaledSpace: world position x
// InverseScaleFactor; the host's ScaledSpace has no offset).
void GameHost::Impl::Flight::SyncMapObjects() {
    for (size_t i = 0; i < mapObjects.size();) {
        MapObject* m = mapObjects[i].get();
        const bool gone = m->vessel != nullptr && std::find(FlightGlobals::Vessels.begin(), FlightGlobals::Vessels.end(), m->vessel) == FlightGlobals::Vessels.end();
        if (gone) {
            mapCamera->OnVesselDestroy(m->vessel, m);
            mapObjects.erase(mapObjects.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || MapObjectOf(v) != nullptr) continue;
        auto m = std::make_unique<MapObject>();
        m->name = v->vesselName;
        m->vessel = v;
        mapCamera->AddTarget(m.get());
        mapObjects.push_back(std::move(m));
    }
    const double isf = static_cast<double>(PlanetariumCamera::InverseScaleFactor);
    for (const std::unique_ptr<MapObject>& m : mapObjects) {
        if (m->celestialBody != nullptr) {
            m->transform.position = (m->celestialBody->position * isf).ToVector3f();
            m->transform.rotation = m->celestialBody->rotation.ToQuaternionf();
        } else if (m->vessel != nullptr) {
            m->transform.position = (Vector3d(m->vessel->vesselTransform.position) * isf).ToVector3f();
            m->transform.rotation = m->vessel->vesselTransform.rotation;
            if (m->vessel->orbitDriver != nullptr && m->vessel->orbitDriver->orbit != nullptr) m->semiMajorAxis = m->vessel->orbit().semiMajorAxis;
        }
    }
}

// ---- PlayerLoop scripts ---------------------------------------------------------------------------------------------------------

// What TimeWarp reads of the input at the moment it runs (KeyBinding.GetKeyDown through the input device, InputLockManager.IsLocked): Update
// and the autoWarpTo coroutine both look at the keys of the frame they run in
void GameHost::Impl::Flight::ReadWarpInput() {
    twEnv.TIME_WARP_INCREASE_down = GameSettings::TIME_WARP_INCREASE->GetKeyDown();
    twEnv.TIME_WARP_DECREASE_down = GameSettings::TIME_WARP_DECREASE->GetKeyDown();
    twEnv.TIME_WARP_STOP_down = GameSettings::TIME_WARP_STOP->GetKeyDown();
    twEnv.MODIFIER_KEY_held = GameSettings::MODIFIER_KEY->GetKey();
    twEnv.timewarpInputLocked = InputLockManager::IsLocked(ControlTypes::TIMEWARP);  // TimeWarp.cs:266
}

// TimeWarp's messages as events (b = the ScreenMessage object's slot). A persistent object gives at most one event per frame (its last
// text); autoWarpTo rewrites warpMessage every step, so that one is repeated only when the text changed or half its duration passed.
void GameHost::Impl::Flight::PostWarpMessages() {
    std::vector<TimeWarpEnvironment::ScreenPost>& posts = twEnv.screenPosts;
    const float now = InputEnvironment::realtimeSinceStartup;
    for (size_t i = 0; i < posts.size(); ++i) {
        const TimeWarpEnvironment::ScreenPost& p = posts[i];
        bool superseded = false;
        for (size_t j = i + 1; j < posts.size() && p.slot != 0; ++j) superseded = superseded || posts[j].slot == p.slot;
        if (superseded) continue;
        if (p.slot == 2) {
            if (p.text == warpSlotText && now - warpSlotTime < 0.5f * p.duration) continue;
            warpSlotText = p.text;
            warpSlotTime = now;
        }
        const double d[1] = {static_cast<double>(p.duration)};
        im.PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, p.style, p.slot, 0, p.text.c_str(), d, 1);
    }
    posts.clear();
    twEnv.screenMessages.clear();
}

// FixedUpdate: Planetarium.FixedUpdate (seq 6) then the bubble's FixedUpdate (seq 7-291); the physics step is inside it
// (tests/physics_bubble_fixture.hpp BubbleScene::Tick)
void GameHost::Impl::Flight::FixedUpdateScript() {
    Vessel::env.frameCount = kFrameCountBase + 1000 + (Time::frameCount - levelFrame0);
    KSP_FRAME_LAP("loop: coroutines, phases");
    im.planetarium.FixedUpdate();
    tw.FixedUpdate();  // TimeWarp.FixedUpdate (:405), trace seq 19
    KSP_FRAME_LAP("fixed: planetarium, warp");
    im.processing.SetClocks();  // WP-28c
    bubble->FixedUpdate();
    if (fireworks) fireworks->FixedUpdate(TimeWarp::fixedDeltaTime());
    eva->AfterFixedUpdate();  // WP-32b: OnCollision* / OnTrigger* of the kerbals outside
    KSP_FRAME_LAP("fixed: physics bubble");
    if (deltaV) deltaV->FlightFixedUpdate(im.scheduler, kDeltaVOwner);  // VesselDeltaV.cs:234
    KSP_FRAME_LAP("fixed: delta-v");
    ReadWarpInput();
    tw.ResumeAfterFixedUpdate();  // Unity's WaitForFixedUpdate pass, after the physics step: autoWarpTo (TimeWarp.cs:760, :804)
    im.tutorial->FixedUpdate();  // WP-57a
    ++im.fixedSteps;
    ++im.fixedStepsLast;
}

// The PQS sphere follows the dominant body: the body's sphere is built when it first dominates (PQS.Start, two frames, as at the
// launch) and its ground is hosted for the contacts; the quads the shell holds of the sphere left behind are reported as removed.
void GameHost::Impl::Flight::SelectTerrain(CelestialBody& body) {
    if (&body == terrainBody) return;
    if (terrain != nullptr) {
        for (const auto& [id, set] : terrain->known) im.droppedQuads.push_back(kspcore_terrain_removed{terrainBody->flightGlobalsIndex, id});
        terrain->known.clear();
        if (terrain->ocean) {
            for (const auto& [id, set] : terrain->ocean->known) im.droppedOceanQuads.push_back(kspcore_terrain_removed{terrainBody->flightGlobalsIndex, id});
            terrain->ocean->known.clear();
        }
        bubble->Contacts().DropTerrain(*terrainBody);
    }
    terrain = nullptr;
    terrainBody = &body;
    if (&body == &im.Kerbin()) {
        terrain = sphere.get();
    } else if (terrain::FindStockPQS(body.bodyName) != nullptr) {
        std::unique_ptr<TerrainSphere>& s = otherSpheres[body.bodyName];
        if (!s) {
            s = std::make_unique<TerrainSphere>(body.bodyName, ProcessMaps(), GameProcess::Config().pqsHeightThreads, GameProcess::Config().extractionRoot);
            s->target.position = QuaternionD::Inverse(body.rotation) * (Vector3d(FlightGlobals::ActiveVessel->vesselTransform.position) - body.position);
            s->Start();
            for (int f = 0; f < 2; ++f) s->Update(1);
        }
        terrain = s.get();
    }
    if (terrain != nullptr) {
        body.pqsController = terrain->sphere.get();
        bubble->Contacts().HostTerrain(body, *terrain->sphere);
    }
}

void GameHost::Impl::Flight::UpdateTerrain() {
    // the PQS target is the active vessel's position in the body-fixed frame (PQS.SetTarget: the flight camera / active vessel)
    Vessel* av = FlightGlobals::ActiveVessel;
    if (av != nullptr && av->mainBody() != nullptr) SelectTerrain(*av->mainBody());
    if (terrain == nullptr) return;
    if (av != nullptr && av->mainBody() == terrainBody) {
        const Vector3d rel = Vector3d(av->vesselTransform.position) - terrainBody->position;
        terrain->target.position = QuaternionD::Inverse(terrainBody->rotation) * rel;
    }
    terrain->Update(1);
    ++sphereFrames;
}

void GameHost::Impl::Flight::UpdateScript() {
    // Mouse.Update (Mouse.cs:223, the Mouse MonoBehaviour): button states, taps and double clicks the cameras read
    KSP_FRAME_LAP("loop: coroutines, phases");
    Mouse::Update();
    cameraFxClock = f32store(fx(cameraFxClock) + fx(im.unscaledDeltaTime));
    // Time.timeSinceLevelLoad (Vessel.LateUpdate's bounce check at 5 s and updateSituation after 0.5 s read it)
    Vessel::env.timeSinceLevelLoad += Time::deltaTime;
    Vessel::env.deltaTime = Time::deltaTime;
    // the vessels made since the last frame, and what they and the others deferred by a frame (CallbackUtil.DelayedCallback(1, ...):
    // Part.decouple's ResumeStaging, ResumeTarget's wait)
    StartNewVessels();
    for (Vessel* v : std::vector<Vessel*>(FlightGlobals::Vessels))
        if (v != nullptr) v->RunDelayedFrameCalls();
    // the coroutines and LateUpdate of the decouplers (ModuleDecouple.OnDecouple applies the ejection force two frames after the decouple
    // and its WaitAndSwitchFocus moves the focus to the reference part's vessel), docking and grapple nodes: as Unity runs them
    ModuleDockingNode::UpdateAll(false);  // Unity's Update message: ModuleDockingNode.cs:1239, ModuleGrappleNode.cs:483
    ModuleGrappleNode::UpdateAll(false);
    ModuleDecouplerBase::TickAll();
    ModuleDockingNode::TickAll();
    ModuleGrappleNode::TickAll();
    ActiveJointPivot::TickAll();
    im.ApplyCommands();
    ReadWarpInput();
    tw.Update();  // TimeWarp.Update (:255)
    // FlightInputHandler.Update (:145: the key toggles); the bubble runs FixedUpdate itself
    fih.Update();
    if (uiMode) uiMode->Update();  // FlightUIModeController.Update (:424): the Insert and Delete keys
    if (switching) switching->Update();  // VesselSwitching.Update (VesselSwitching.cs:35)
    UpdateMapView();         // MapView.Update (MapView.cs:352): MAP_VIEW_TOGGLE
    cameraManager.Update();  // CameraManager.Update (CameraManager.cs:62): CAMERA_MODE / CAMERA_NEXT
    // PauseMenu.Update (PauseMenu.cs:123) reads the PAUSE key; the menu itself is the shell's
    // (:125: the key opens it only while PAUSE is not locked, a crew transfer locks it; it always closes it)
    if (GameSettings::PAUSE->GetKeyUp() && !panels.ActionEditorOpen() &&  // the open action editor takes the key (WP-43d)
        (FlightDriver::pause || InputLockManager::IsUnlocked(ControlTypes::PAUSE)))
        ++im.pauseKeySerial;
    if (quickSave) {
        quickSave->Update();
        quickSave->RunDelayedCalls(Time::time);
    }
    KSP_FRAME_LAP("update: input, commands, warp");
    im.processing.SetClocks();  // WP-28c
    bubble->Update();
    im.processing.Update([this](const std::string& text, float duration) { im.MissionScreenMessage(text, duration); });
    // Unity's Invoke, after Update (WP-FIX-12): OrbitDriver's unlockFrameSwitch (OrbitDriver.cs:332; without it a vessel on rails changes
    // its sphere of influence once and never again), the trip loggers' LogVesselSituation (ModuleTripLogger.cs:96)
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->orbitDriver != nullptr) v->orbitDriver->RunDelayedCalls();
    ModuleTripLogger::TickAll();
    eva->Update(im.unscaledDeltaTime);  // WP-32b: KerbalEVA.Update
    im.missions->Update();  // MissionSystem.Update (MissionSystem.cs:133): nothing without a mission
    im.tutorial->Update(Time::deltaTime);  // WP-57a: TutorialScenario.Update, nothing without one
    SyncVesselComponents();
    KSP_FRAME_LAP("update: physics bubble");
    if (solver) {
        solver->StartMoveNext();  // PatchedConicSolver.Start: one maneuver node of the loaded flight plan per frame
        solver->Update();         // PatchedConicSolver.cs:137
    }
    KSP_FRAME_LAP("update: patched conics");
    transfer.Frame(componentVessel, solver.get(), im.unscaledDeltaTime);  // WP-07b: ManeuverTool.Update
    panels.Update(im.unscaledDeltaTime);  // WP-43d
    mapExtras.Update();  // WP-UE-71: WaypointManager, OverlayGenerator
    if (!FlightDriver::pause) partTransfer.UpdateActiveWindows();  // WP-43b: UIPartActionController.UpdateFlight (UIPartActionController.cs:227)
    if (deltaV) deltaV->FlightUpdate(im.scheduler, kDeltaVOwner);  // VesselDeltaV.cs:239
    KSP_FRAME_LAP("update: delta-v");
    models->Update();
    KSP_FRAME_LAP("update: part models");
    if (interior) interior->Update(im.unscaledDeltaTime);  // WP-34a: Part.InternalOnUpdate, InternalCamera.Update
    fxHost->Update(Time::deltaTime, im.unscaledDeltaTime);  // WP-UE-16b: the effect components' Update
    KSP_FRAME_LAP("update: effects");
    UpdateTerrain();
    KSP_FRAME_LAP("update: terrain");
    Mouse::ResumeCoroutines();  // Unity's coroutine pass after every Update: the TapRoutines of Mouse.Left / Right / Middle
    // the same pass: StageManager's SortIconsSequence and cooldownSeparation (StageManager.cs:1150, :1308)
    if (stageManager) stageManager->Tick(static_cast<double>(Time::deltaTime));
    eva->ResumeAfterUpdate();  // the same pass: the kerbals' coroutines (WP-32b)
    tw.ResumeAfterUpdate();  // the same pass: autoWarpTo's `yield return null` (TimeWarp.cs:812), CancelAutoWarp's DelayedCallback (:729)
    KSP_FRAME_LAP("update: staging, mouse coroutines");
    if (aeroCameraFx) aeroCameraFx->Update();  // AerodynamicsFX.Update (AerodynamicsFX.cs:106)
    if (airFx) airFx->Update();  // ModuleSurfaceFX.Update
    models->UpdateAnimations(Time::deltaTime);  // Unity's animation update, between the coroutine pass and LateUpdate
}

void GameHost::Impl::Flight::LateUpdateScript() {
    KSP_FRAME_LAP("loop: animations, coroutines");
    bubble->LateUpdate();
    im.tutorial->LateUpdate();  // WP-57a
    eva->LateUpdate();  // WP-32b
    partTransfer.LateUpdate(InputEnvironment::Input().GetKeyUp(KeyCode::Escape));  // WP-43b: PartItemTransfer.LateUpdate
    ModuleDockingNode::UpdateAll(true);  // ModuleDockingNode.cs:1301, ModuleGrappleNode.cs:500
    ModuleGrappleNode::UpdateAll(true);
    KSP_FRAME_LAP("late: physics bubble");
    models->LateUpdate();
    KSP_FRAME_LAP("late: part models");
    if (sasUi && FlightGlobals::ActiveVessel != nullptr) sasUi->LateUpdate(*FlightGlobals::ActiveVessel);  // VesselAutopilotUI.cs:50
    // the camera controllers' LateUpdate (DESIGN 1.3: after pack / unpack): FlightCamera, then PlanetariumCamera on the map objects'
    // poses of this frame
    if (flightCameraFx) flightCameraFx->LateUpdate();
    if (aeroCameraFx) aeroCameraFx->LateUpdate();
    if (airFx && aeroCameraFx) airFx->LateUpdate(*aeroCameraFx, MapShown(), cameraFxClock);
    if (camera) camera->LateUpdate();
    if (cameraFx) cameraFx->FX.EndOfFrame();  // the fades' RemoveSelf (CameraFXModules/Fade.cs)
    if (mapCamera) {
        SyncMapObjects();
        mapCamera->LateUpdate();
    }
    PostWarpMessages();
    KSP_FRAME_LAP("late: SAS panel, cameras");
}

// ---- WP-54e: MissionHostScene ------------------------------------------------------------------------------------------------------

void GameHost::Impl::MissionScreenMessage(const std::string& text, float duration) {
    const double d[1] = {static_cast<double>(duration)};
    PostEvent(KSPCORE_EVENT_SCREEN_MESSAGE, 0, 0, 0, text.c_str(), d, 1);
}

PQSCity* GameHost::Impl::MissionKscCity() { return flight ? flight->city.get() : nullptr; }

// A spawn point of the space center (the pad's, the runway's) where the scene's colliders have it (FlightDriver's launch uses the
// same). WP-FIX-27: the runway's too. The sites away from the space center are not in the scene.
std::optional<Contracts::Lite::SpawnTransformPose> GameHost::Impl::MissionSpawnPose(const std::string& spawnPointName) {
    if (!flight) return std::nullopt;
    const int index = flight->SpawnObject(spawnPointName, nullptr);
    if (index < 0) return std::nullopt;
    Vector3d position;
    QuaternionD rotation;
    flight->WorldPose(index, position, rotation);
    Contracts::Lite::SpawnTransformPose pose;
    pose.position = position.ToVector3f();
    pose.rotation = rotation.ToQuaternionf();
    pose.localPosition = flight->poses[static_cast<size_t>(index)].position;
    return pose;
}

void GameHost::Impl::MissionColliderBounds(Part& part) {
    if (flight) part.colliderBounds = ProxyBounds(part, flight->bubbleOptions.vessel.colliders(part));
}

void GameHost::Impl::MissionSetActiveVessel(Vessel& vessel) {
    if (flight) flight->CommandSetActiveVessel(vessel.persistentId);
}

void GameHost::Impl::MissionLeaveScene() {
    if (!flight && !editor) return;
    EndScene();
    runner.reset();
    scene = -1;
}

// KSP keeps PSystemSetup, the KSC and the bodies' PQS for the whole game; this host builds them with the flight scene. So a flight
// scene without a FlightDriver is composed for the call and removed again.
void GameHost::Impl::MissionInLaunchWorld(const std::function<void()>& fn) {
    if (flight) throw std::logic_error("a flight scene is running");
    CoroutineScheduler frames;
    struct Restore {
        Impl& im;
        CoroutineScheduler* const was = HighLogic::scheduler;
        ~Restore() {
            im.flight.reset();
            HighLogic::scheduler = was;
            HighLogic::setLevelFlags(GameScenes::MAINMENU);
            SaveEnvironment::Current().loadedScene = GameScenes::MAINMENU;
        }
    } restore{*this};
    HighLogic::scheduler = &frames;
    flight = std::make_unique<Flight>(*this, GameProcess::Config());
    flight->Compose();
    flight->LaunchSetup();
    HighLogic::setLevelFlags(GameScenes::MAINMENU);
    SaveEnvironment::Current().loadedScene = GameScenes::MAINMENU;
    fn();
}

MissionHost& GameHost::Missions() { return *impl_->missions; }
SpaceCenterHost& GameHost::SpaceCenter() { return *impl_->spaceCenter; }
CommNetHost& GameHost::CommNet() { return impl_->commnet; }
CareerHost& GameHost::Career() { return impl_->career; }
const KSP::UI::Screens::MissionRecoveryDialog* GameHost::RecoveryDialog() const { return impl_->recovery.get(); }

InventoryHost& GameHost::Inventory() { return impl_->Inventory(); }

InventoryHost& GameHost::Impl::Inventory() {
    if (inventory) return *inventory;
    InventoryHostScene s;
    s.screenMessage = [this](const std::string& text, float duration) { MissionScreenMessage(text, duration); };
    if (editor) {
        s.editor = true;
        s.editorParts = [this] { return editor->ShipParts(); };
    } else if (flight && flight->bubble) {
        Flight* f = flight.get();
        s.bubble = f->bubble.get();
        s.partShapes = [f](Part& p) {
            const std::shared_ptr<mu::PartModelRig> rig = f->models->LiveRig(p);
            return rig && rig->Valid() ? rig->Colliders() : f->colliders->Shapes(p);
        };
        s.mapShown = [f] { return f->MapShown(); };
        // WP-33d: construction with the mouse
        s.partRig = [f](Part& p) -> const mu::PartModelRig* { return f->models->LiveRig(p).get(); };
        s.partFileShapes = [f](const Part& p) { return f->colliders->Shapes(p); };
        s.pointerOverUI = [this] { return uiHover; };
        s.soundCue = [this](const std::string& cue) {
            const double d[1] = {1.0};
            PostEvent(KSPCORE_EVENT_SOUND_CUE, 0, 0, 0, cue.c_str(), d, 1);
        };
        s.adoptVessel = [f](std::unique_ptr<Vessel> v, std::shared_ptr<ProtoVessel> p) {
            f->protos.push_back(std::move(p));
            f->owned.push_back(std::move(v));
        };
    } else {
        throw std::logic_error("no flight or editor scene is running");
    }
    inventory = std::make_unique<InventoryHost>(std::move(s));
    return *inventory;
}

void GameHost::Impl::InventoryFrame() {
    if (!inventory && flight && flight->eva && flight->eva->Active()) Inventory();
    if (inventory) inventory->Update(Time::deltaTime);
}

EvaHost& GameHost::Eva() {
    if (!impl_->flight || !impl_->flight->eva) throw std::logic_error("no flight is running");
    return *impl_->flight->eva;
}

TutorialHost& GameHost::Tutorial() { return *impl_->tutorial; }

// ScenarioLoadDialog is a main menu dialog: reading the saves clears the persistent ids, so no scene may be running
int GameHost::TrainingCount(int set) {
    try {
        if (impl_->flight || impl_->tracking || impl_->editor || impl_->spaceCenter->Active())
            throw std::runtime_error("the training list belongs to the main menu: a scene is running");
        return impl_->tutorial->List(set);
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_training_count: ") + e.what();
        return -1;
    }
}

// The dialog's save becomes the current game and is started (Game.Start), as in MainMenu.cs:622-668
bool GameHost::StartTraining(int set, const std::string& name, bool restart) {
    try {
        // from the main menu: a running scene ends first (and Game.Load / Start need a ScenarioRunner)
        if (!impl_->runner || impl_->flight || impl_->tracking || impl_->editor || impl_->spaceCenter->Active()) impl_->StartScene(GameScenes::MAINMENU);
        const std::shared_ptr<Game> game = impl_->tutorial->Load(set, name, restart);
        impl_->saveFolder = HighLogic::SaveFolder();
        game->Start();
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_training_start: ") + e.what();
        return false;
    }
}

bool GameHost::StartMission(const std::string& folder, int type, int flags) {
    try {
        std::string error;
        if (!impl_->missions->Start(folder, type, flags, error)) throw std::runtime_error(error);
        impl_->saveFolder = HighLogic::SaveFolder();
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_mission_start: ") + e.what();
        return false;
    }
}

// =================================================================================================================================
// Impl: scenes, commands, snapshot
// =================================================================================================================================

// WP-58a: what the debug console (debug_host.cpp) asks of the host
void GameHost::Impl::MakeDebugHost(GameHost* host) {
    DebugDeps d;
    d.inFlight = [this] { return flight != nullptr && sceneRunning; };
    d.exitMapView = [this] {
        if (flight) flight->ExitMapView();
    };
    d.screenMessage = [this](const std::string& message, float duration) { MissionScreenMessage(message, duration); };
    d.deltaV = [this] { return flight ? flight->deltaV.get() : nullptr; };
    d.switchVessel = [this](Vessel& v) {
        if (FlightGlobals::ForceSetActiveVessel(&v) && flight) flight->ExitMapView();
    };
    d.flyVessel = [host](const std::string& saveName, const Vessel& v) { return host->FlyVessel(saveName, v); };
    d.settings = [](bool save) {
        const std::string path = (fs::path(GameProcess::Config().savesDir).parent_path() / "settings.cfg").generic_string();
        return save ? SettingsSave(path) : SettingsLoad(path);
    };
    debug = std::make_unique<DebugHost>(std::move(d));
}

void GameHost::Impl::StartScene(GameScenes s) {
    EndScene();
    // what Unity does on a scene load: the old scene's objects are gone, a new scheduler (Time.time of the scene starts at 0), the scene's
    // flags are set (HighLogic.LoadScene set them already), the ScenarioRunner of the new scene starts
    scheduler = CoroutineScheduler();
    loop = std::make_unique<PlayerLoop>(scheduler);
    HighLogic::scheduler = &scheduler;
    HighLogic::setLevelFlags(s);
    SaveEnvironment::Current().loadedScene = s;
    runner = std::make_unique<ScenarioRunner>();
    scene = static_cast<int>(s);
    requestedScene = -1;
    frameCount = 0;
    fixedSteps = 0;
    processing.Prepare();  // WP-28c: ResourceScenario is one of the modules Game.Load makes in every scene but the main menu
    // WP-46b: before the scene's Game.Load makes the modules (the space center host does its own)
    if (s == GameScenes::FLIGHT || s == GameScenes::EDITOR) career.Prepare(scheduler, GameProcess::Config().gameRoot, Kerbin());
    if (s == GameScenes::FLIGHT) {
        LeaveHomeGround(false);  // WP-UE-64: the flight builds its own
        flight = std::make_unique<Flight>(*this, GameProcess::Config());
        flight->Compose();
        HighLogic::fetch->OnSceneLoaded(static_cast<int>(s), false);
        flight->Awake();
        Flight* f = flight.get();
        loop->AddScript("KspHost.Flight", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal), Delegate<void()>::Bind(f, &Flight::UpdateScript),
                        Delegate<void()>::Bind(f, &Flight::FixedUpdateScript), Delegate<void()>::Bind(f, &Flight::LateUpdateScript));
        AddInventoryScript();  // WP-33b
    } else if (s == GameScenes::EDITOR) {
        StartEditorScene();
    } else {
        if (s == GameScenes::MAINMENU) LeaveHomeGround(false);  // WP-UE-64: another game may follow
        HighLogic::fetch->OnSceneLoaded(static_cast<int>(s), false);
        if (s == GameScenes::TRACKSTATION) StartTrackingStation();  // WP-44c
        if (s == GameScenes::SPACECENTER && HighLogic::CurrentGame() != nullptr) {  // WP-46a: SpaceCenterMain.cs:22
            RailsVessels::World world;  // WP-FIX-12
            world.system = sys.get();
            world.planetarium = &planetarium;
            world.home = &Kerbin();
            world.homeHoldsWorld = true;
            world.attachHeightPqs = [this] { AttachHeightPqs(); };
            spaceCenter->Start(*HighLogic::CurrentGame(), scheduler, *loop, GameProcess::Config().gameRoot, world);
        }
    }
    if (s == GameScenes::FLIGHT || s == GameScenes::EDITOR) career.Start();
    processing.Start();
    StartSceneCamera();  // WP-47b
    StartHomeGround();   // WP-UE-64
    ReseedUnityRandom();  // WP-FIX-11: after the scene's PQS seeded it, as KSP's scene scripts do
    // FlightAutoSave.cs:36 (Start: CurrentGame.Parameters.Flight.CanAutoSave)
    if (s == GameScenes::FLIGHT && HighLogic::CurrentGame() != nullptr && HighLogic::CurrentGame()->Parameters->Flight.CanAutoSave)
        autoSave = scheduler.StartCoroutine(FlightAutoSave());
    sceneRunning = true;
    if (debug) debug->SceneStarted();  // WP-58a
    PostEvent(KSPCORE_EVENT_SCENE_LOADED, static_cast<int>(s));
}

// WP-44c: what the tracking station (tracking_station_host.cpp) gets of the host
void GameHost::Impl::StartTrackingStation() {
    TrackingStationDeps d;
    d.system = sys.get();
    d.planetarium = &planetarium;
    d.loop = loop.get();
    d.scheduler = &scheduler;
    d.saveFolder = saveFolder;
    d.career = &career;
    d.attachHeightPqs = [this] { AttachHeightPqs(); };
    d.applyCommands = [this] { ApplyCommands(); };
    d.screenMessage = [this](const std::string& message, float duration) { MissionScreenMessage(message, duration); };
    d.pointerOverUI = [this] { return uiHover; };
    tracking = std::make_unique<TrackingStationHost>(std::move(d));
}

// PauseMenu "Space Center" (PauseMenu.cs:265-268, :717) and, with `recover`, the altimeter's recovery button
// (AltimeterSliderButtons.cs:188-190, VesselRetrieval.cs:51-55): both save the flight before they leave it
void GameHost::Impl::LeaveForSpaceCenter(bool recover) {
    Game* g = HighLogic::CurrentGame();
    Vessel* v = FlightGlobals::ActiveVessel;
    if (g == nullptr || v == nullptr || !g->Parameters->Flight.CanLeaveToSpaceCenter) return;
    if (recover && !v->IsRecoverable()) return;  // Vessel.cs:679
    if (FlightGlobals::ClearToSave() != ClearToSaveStatus::CLEAR) return;
    if (recover) career.RequestRecovery(v->id.ToString());
    SaveEnvironment::Current().persistentIds.ClearpersistentIdDictionaries();  // PauseMenu.cs:720
    GamePersistence::SaveGame(g->Updated(), "persistent", saveFolder, SaveMode::OVERWRITE);
    HighLogic::LoadScene(GameScenes::SPACECENTER);
}

// KSP saves "persistent" on every way from the space center or the tracking station to another scene that reads it
// (TrackingStationBuilding.cs:17, KSCVesselMarkers.cs:70, SpaceTracking.cs:588): without it the next scene loads an older career
void GameHost::Impl::SaveBeforeLeaving() {
    if (tracking)
        tracking->Save("persistent", saveFolder);
    else
        spaceCenter->SavePersistent();
}

// PersistentSave (FlightAutoSave.cs:42)
Enumerator GameHost::Impl::FlightAutoSave() {
    bool lastSaveSuccessful = true;
    while (HighLogic::CurrentGame() != nullptr && HighLogic::CurrentGame()->Parameters->Flight.CanAutoSave) {
        co_yield YieldInstruction::WaitForSeconds(lastSaveSuccessful ? GameSettings::AUTOSAVE_INTERVAL : GameSettings::AUTOSAVE_SHORT_INTERVAL);
        lastSaveSuccessful = false;
        if (!autoSaveOn || FlightGlobals::ClearToSave() != ClearToSaveStatus::CLEAR || FlightGlobals::ActiveVessel == nullptr) continue;
        if (FlightGlobals::ActiveVessel->state == Vessel::State::DEAD) {
            MissionScreenMessage(KSP::Localization::Localizer::Format("#autoLOC_133393"), 2.0f);
            continue;
        }
        MissionScreenMessage(KSP::Localization::Localizer::Format("#autoLOC_133397"), 2.0f);
        career.Sync();
        // WP-FIX-23: a save that failed is tried again after the short interval (in the C# the exception ends the coroutine, FlightAutoSave.cs:64)
        if (GamePersistence::SaveGame(HighLogic::CurrentGame()->Updated(), "persistent", saveFolder, SaveMode::BACKUP).empty()) continue;
        lastSaveSuccessful = true;
        log::Info(GameSettings::SAVE_BACKUPS > 0 ? "[AutoSave]: Game Backed Up and Saved" : "[AutoSave]: Game Saved");
    }
}

void GameHost::Impl::CareerCommand(const kspcore_command& c) {
    ScienceDialog& d = career.Science();
    switch (c.kind) {
        case KSPCORE_CMD_SCIENCE_KEEP: return d.Keep();
        case KSPCORE_CMD_SCIENCE_DISCARD: return d.Discard();
        case KSPCORE_CMD_SCIENCE_TRANSMIT: return d.Transmit();
        case KSPCORE_CMD_SCIENCE_LAB: return d.SendToLab();
        case KSPCORE_CMD_SCIENCE_PAGE: return d.Turn(c.i0);
        case KSPCORE_CMD_SCIENCE_ANSWER: return d.Answer(c.i0 != 0, c.i1 != 0);
        case KSPCORE_CMD_SCIENCE_CLOSE: return d.Dismiss();
        case KSPCORE_CMD_RECOVERY_DISMISS: recovery.reset(); return;
        case KSPCORE_CMD_FLIGHT_AUTOSAVE: autoSaveOn = c.i0 != 0; return;
        default:
            try {
                if (editor) editor->Command(c);
            } catch (const std::exception& e) {
                log::Warning(std::string("[KspHost.Editor] command: ") + e.what());
            }
    }
}

// after a frame: the science messages reach the screen, and a recovery's mission summary is taken from VesselRecovery
void GameHost::Impl::UpdateCareerDialogs() {
    career.Science().Update([this](const std::string& text, float duration) { MissionScreenMessage(text, duration); });
    if (flight) ShowModuleMessages([this](const std::string& text, float seconds, int style, int slot) { ScreenLine(text, seconds, style, slot); });
    if (ScenarioRunner::Instance() == nullptr) return;
    for (const std::unique_ptr<ScenarioModule>& module : ScenarioRunner::GetLoadedModules())
        if (auto* v = dynamic_cast<VesselRecovery*>(module.get()))
            if (std::unique_ptr<KSP::UI::Screens::MissionRecoveryDialog> d = v->TakeDialog()) {
                // MissionRecoveryDialog.cs:203 Start: nothing to show, or only debris
                const bool any = d->ScienceModeAvailable || d->PartsModeAvailable || d->CrewModeAvailable;
                if (any && !d->MissionIsUninteresting()) recovery = std::move(d);
            }
}

// WP-39c: CommNetScenario's scenes (flight, tracking station, space center)
void GameHost::Impl::CommNetFrame(double dt) {
    const GameScenes s = static_cast<GameScenes>(scene);
    const bool has = HighLogic::CurrentGame() != nullptr &&
                     (s == GameScenes::FLIGHT || s == GameScenes::TRACKSTATION || s == GameScenes::SPACECENTER);
    commnet.Frame(sys->Bodies(), has, dt);
}

void GameHost::Impl::EndScene() {
    sceneRunning = false;
    if (autoSave) scheduler.StopCoroutine(autoSave);
    autoSave.reset();
    recovery.reset();
    LeaveHomeGround(true);  // WP-UE-64
    StopSceneCamera();  // WP-47b: before the editor and the scene's bodies
    if (missions) missions->OnSceneEnd();
    if (tutorial) tutorial->SceneEnd();  // WP-57a: while the scene's scenario modules exist
    commnet.SceneEnd();  // WP-39c: while the scene's vessels and scenario modules exist
    if (spaceCenter) spaceCenter->End();
    career.End();  // WP-46b: while the scene's vessels still exist
    processing.End();
    loop->RemoveScript("KspHost.Inventory");  // WP-33b
    inventory.reset();
    flight.reset();
    tracking.reset();  // before the runner: the scene's modules are the runner's
    editor.reset();
    runner.reset();
    vesselParts.clear();
    droppedQuads.clear();
    windowItems.clear();
    resourceRows.clear();
    // host glue: a scene left while the pause menu is open (revert, quickload, main menu) must not stay paused
    FlightDriver::pause = false;
    Time::timeScale = 1.0f;
    InputLockManager::RemoveControlLock("gamePause");
    KerbalInventory::ForgetUnreferenced();
}

// WP-39c: a command of the flight controls is refused when the vessel's control level has locked what its key needs
// (FlightInputHandler.cs). The commands are the shell's keys and buttons; with CommNet off nothing is locked, so nothing changes.
static bool CommNetAllows(const CommNetHost& net, const kspcore_command& c) {
    const auto free = [&net](ControlTypes t) { return net.Allows(t); };
    switch (c.kind) {
        case KSPCORE_CMD_STAGE: return free(ControlTypes::STAGING);
        case KSPCORE_CMD_THROTTLE: return free(c.d0 <= 0.0 || c.d0 >= 1.0 ? ControlTypes::THROTTLE_CUT_MAX : ControlTypes::THROTTLE);
        case KSPCORE_CMD_SAS_ENABLE:
        case KSPCORE_CMD_SAS_MODE: return free(ControlTypes::SAS);
        case KSPCORE_CMD_ACTION_GROUP:
            switch (static_cast<KSPActionGroup>(c.i0)) {
                case KSPActionGroup::Stage: return free(ControlTypes::STAGING);
                case KSPActionGroup::Gear: return free(ControlTypes::GROUP_GEARS);
                case KSPActionGroup::Light: return free(ControlTypes::GROUP_LIGHTS);
                case KSPActionGroup::RCS: return free(ControlTypes::RCS);
                case KSPActionGroup::SAS: return free(ControlTypes::SAS);
                case KSPActionGroup::Brakes: return free(ControlTypes::GROUP_BRAKES);
                case KSPActionGroup::Abort: return free(ControlTypes::GROUP_ABORT);
                default: return free(ControlTypes::CUSTOM_ACTION_GROUPS);
            }
        default: return true;
    }
}

void GameHost::Impl::ApplyCommands() {
    while (!commands.empty()) {
        const kspcore_command c = commands.front();
        commands.pop_front();
        if (tracking && tracking->Command(c)) continue;  // WP-44c
        if (tutorial->Command(c) || !tutorial->Allows(c)) continue;  // WP-57a: its window's button; its input locks
        Vessel* av = FlightGlobals::ActiveVessel;
        if (!CommNetAllows(commnet, c)) continue;  // WP-39c
        switch (c.kind) {
            case KSPCORE_CMD_STAGE:
                if (flight && flight->stageManager) StageManager::ActivateNextStage();
                break;
            case KSPCORE_CMD_THROTTLE:
                FlightInputHandler::state.mainThrottle = static_cast<float>(c.d0);
                break;
            case KSPCORE_CMD_SAS_ENABLE:
                if (av != nullptr) av->ActionGroups().SetGroup(KSPActionGroup::SAS, c.i0 != 0);
                break;
            case KSPCORE_CMD_ACTION_GROUP:
                if (av != nullptr) av->ActionGroups().ToggleGroup(static_cast<KSPActionGroup>(c.i0));
                break;
            case KSPCORE_CMD_TIME_WARP_INDEX:
                if (TimeWarp::fetch != nullptr) {
                    TimeWarp::fetch->Mode = c.i1 != 0 ? TimeWarp::Modes::LOW : TimeWarp::Modes::HIGH;
                    TimeWarp::SetRate(c.i0, false, true);  // the warp button (TimeWarp.cs:225 btnSetHighRate): setRate posts its line
                }
                break;
            case KSPCORE_CMD_PAUSE:
                FlightDriver::SetPause(c.i0 != 0, false);
                break;
            case KSPCORE_CMD_QUICKSAVE:
                if (flight && flight->quickSave) QuickSaveLoad::QuickSave();
                break;
            case KSPCORE_CMD_QUICKLOAD:
                if (flight && flight->quickSave) flight->quickSave->quickLoad("quicksave", HighLogic::SaveFolder());
                break;
            case KSPCORE_CMD_REVERT_TO_LAUNCH:
                if (flight) FlightDriver::RevertToLaunch();
                break;
            case KSPCORE_CMD_RECOVER_VESSEL:
            case KSPCORE_CMD_EXIT_TO_SPACE_CENTER:
                if (flight) LeaveForSpaceCenter(c.kind == KSPCORE_CMD_RECOVER_VESSEL);
                break;
            case KSPCORE_CMD_LOAD_SCENE:
                if (static_cast<GameScenes>(c.i0) != GameScenes::MAINMENU) SaveBeforeLeaving();
                HighLogic::LoadScene(static_cast<GameScenes>(c.i0));
                break;
            case KSPCORE_CMD_MAP_VIEW:
                // MapView.EnterMapView / ExitMapView (MapView.cs:507, :522); the MAP_VIEW_TOGGLE key is read by core (UpdateMapView)
                if (flight) c.i0 != 0 ? flight->EnterMapView() : flight->ExitMapView();
                break;
            case KSPCORE_CMD_CAMERA_SET_MODE:
                if (flight && flight->camera && c.i0 >= 0 && c.i0 <= 4) {
                    if (c.i1 != 0)
                        flight->camera->setModeImmediate(static_cast<FlightCamera::Modes>(c.i0));
                    else
                        flight->camera->setMode(static_cast<FlightCamera::Modes>(c.i0));
                }
                break;
            case KSPCORE_CMD_CAMERA_NEXT_MODE:
                if (flight && flight->camera) flight->camera->SetNextMode();
                break;
            case KSPCORE_CMD_CAMERA_SET_DISTANCE:
                if (flight && flight->camera) flight->camera->SetDistance(static_cast<float>(c.d0));
                break;
            case KSPCORE_CMD_CAMERA_SET_FOV:
                if (flight && flight->camera) {
                    if (c.d0 > 0.0)
                        flight->camera->SetFoV(static_cast<float>(c.d0));
                    else
                        flight->camera->SetDefaultFoV();
                }
                break;
            case KSPCORE_CMD_CAMERA_TARGET_ACTIVE:
                if (flight && flight->camera) flight->camera->TargetActiveVessel();
                break;
            case KSPCORE_CMD_CAMERA_SET_ANGLES:
                if (flight && flight->camera) {
                    FlightCamera::CamPitch(static_cast<float>(c.d0));
                    FlightCamera::CamHdg(static_cast<float>(c.d1));
                }
                break;
            case KSPCORE_CMD_CAMERA_TARGET_PART:
                if (flight && flight->camera) {
                    for (Vessel* v : FlightGlobals::Vessels)
                        if (v != nullptr && v->loaded)
                            for (Part* p : v->parts)
                                if (p != nullptr && p->fields.flightID == static_cast<uint32_t>(c.i0)) flight->camera->SetTargetPart(p);
                }
                break;
            case KSPCORE_CMD_MAP_SET_TARGET:
                if (flight && flight->mapCamera) {
                    if (c.text != nullptr)
                        flight->mapCamera->SetTarget(std::string(c.text));
                    else
                        flight->mapCamera->SetTarget(c.i0);
                }
                break;
            case KSPCORE_CMD_SET_ACTIVE_VESSEL:
                if (flight) flight->CommandSetActiveVessel(static_cast<uint32_t>(c.i0));
                break;
            case KSPCORE_CMD_PART_EVENT:
                if (Part* p = LoadedPart(static_cast<uint32_t>(c.i0)); p != nullptr && c.text != nullptr) PressPartEvent(*p, c.text, c.i1 - 1);
                break;
            case KSPCORE_CMD_FLIGHT_UI_MODE:  // WP-FIX-24
                if (flight && flight->uiMode && c.i1 == 1) {  // the button's press, with its own check of the lock
                    if (c.i0 == KSPCORE_FLIGHT_UI_STAGING) flight->uiMode->OnStagingPress();
                    else if (c.i0 == KSPCORE_FLIGHT_UI_DOCKING) flight->uiMode->OnDockingPress();
                    else if (c.i0 == KSPCORE_FLIGHT_UI_MANEUVER_INFO) flight->uiMode->OnManeuverPress();
                    break;
                }
                if (flight && flight->uiMode && InputLockManager::IsUnlocked(ControlTypes::FLIGHTUIMODE) &&
                    (c.i0 == KSPCORE_FLIGHT_UI_STAGING || c.i0 == KSPCORE_FLIGHT_UI_DOCKING || c.i0 == KSPCORE_FLIGHT_UI_MANEUVER_INFO))
                    flight->uiMode->SetMode(static_cast<FlightUIMode>(c.i0));
                break;
            case KSPCORE_CMD_DOCKING_ROTATION:
                if (flight) InputBinding::linRotState = c.i0 != 0;
                break;
            case KSPCORE_CMD_PART_FIELD:
                if (Part* p = LoadedPart(static_cast<uint32_t>(c.i0)); p != nullptr && c.text != nullptr) SetPartField(*p, c.i1, c.text, c.d0);
                break;
            case KSPCORE_CMD_PART_COLOR:  // WP-48a
                if (Part* p = LoadedPart(static_cast<uint32_t>(c.i0)); p != nullptr) SetPartColor(*p, c.i1, c.text);
                break;
            case KSPCORE_CMD_PART_RESOURCE_FLOW:
                if (Part* p = LoadedPart(static_cast<uint32_t>(c.i0)); p != nullptr && c.text != nullptr) SetPartResourceFlow(*p, c.text, c.i1 != 0);
                break;
            case KSPCORE_CMD_SAS_MODE:
                // the click on the mode button (VesselAutopilotUI.cs:158); a button the pointer cannot reach does nothing
                if (flight && flight->sasUi && av != nullptr && flight->sasUi->Clickable(c.i0)) flight->sasUi->OnClickButton(*av, c.i0);
                break;
            case KSPCORE_CMD_MANEUVER_ADD:
                if (flight && flight->solver) flight->solver->AddManeuverNode(c.d0);
                break;
            case KSPCORE_CMD_MANEUVER_SET_DV:
                if (flight && flight->solver && c.i0 >= 0 && c.i0 < static_cast<int>(flight->solver->maneuverNodes.size()) && c.i1 >= 0 && c.i1 < 3) {
                    const std::shared_ptr<ManeuverNode> node = flight->solver->maneuverNodes[static_cast<size_t>(c.i0)];
                    Vector3d dv = node->DeltaV;
                    (c.i1 == 0 ? dv.x : c.i1 == 1 ? dv.y : dv.z) = c.d0;
                    node->OnGizmoUpdated(dv, node->UT);
                }
                break;
            case KSPCORE_CMD_MANEUVER_REMOVE:
                if (flight && flight->solver && c.i0 >= 0 && c.i0 < static_cast<int>(flight->solver->maneuverNodes.size())) {
                    const std::shared_ptr<ManeuverNode> node = flight->solver->maneuverNodes[static_cast<size_t>(c.i0)];
                    node->RemoveSelf();
                }
                break;
            case KSPCORE_CMD_SCIENCE_KEEP:
            case KSPCORE_CMD_SCIENCE_DISCARD:
            case KSPCORE_CMD_SCIENCE_TRANSMIT:
            case KSPCORE_CMD_SCIENCE_LAB:
            case KSPCORE_CMD_SCIENCE_PAGE:
            case KSPCORE_CMD_SCIENCE_ANSWER:
            case KSPCORE_CMD_SCIENCE_CLOSE:
            case KSPCORE_CMD_FLIGHT_AUTOSAVE:
            case KSPCORE_CMD_RECOVERY_DISMISS:
            case KSPCORE_CMD_EDITOR_PURCHASE_PART:
                CareerCommand(c);
                break;
            default:
                if (spaceCenter->Command(c.kind, c.d0, c.text != nullptr ? c.text : "")) break;  // kspcore_space_center.h
                if (flight && flight->interior && flight->interior->Command(c)) break;          // kspcore_interior.h
                if (flight && flight->transfer.Command(c)) break;                               // kspcore_transfer.h (WP-07b)
                if (flight && flight->partTransfer.Command(c)) break;                           // kspcore_part_transfer.h (WP-43b)
                if (flight && flight->panels.Command(c)) break;                                 // kspcore_panels.h (WP-43d)
                if (flight && flight->mapExtras.Command(c)) break;                              // kspcore_map.h (WP-UE-71)
                if (c.kind >= KSPCORE_CMD_EDITOR_PART_ICON) {  // kspcore_editor.h (WP-41a); a refused command is only logged
                    try {
                        if (editor) editor->Command(c);
                    } catch (const std::exception& e) {
                        log::Warning(std::string("[KspHost.Editor] command: ") + e.what());
                    }
                    break;
                }
                ksp::ui::HostCommand(c.kind, c.i0);  // kspcore_view.h (WP-UE-04)
                break;
        }
    }
    commandText.clear();
}

// ---- snapshot -------------------------------------------------------------------------------------------------------------------

// WP-UE-10: the nodes of one part's model that differ from the default (kspcore_node_pose, kspcore_node_detail)
void GameHost::Impl::AddNodes(PartModel& model, uint32_t partId) {
    static_assert(offsetof(kspcore_node_pose, node) == 44 && sizeof(kspcore_node_pose) == 48, "`node` lies in the tail padding of the reserved struct");
    for (const PartModel::NodeState& n : model.Changes()) {
        const mu::RigNode& prefab = model.Rig().PrefabAt(n.node);
        kspcore_node_pose np{};
        np.struct_size = sizeof(kspcore_node_pose);
        np.part_id = partId;
        np.node_name = prefab.name.c_str();  // the part type's rig: lives as long as the process
        np.local_position[0] = n.position.x, np.local_position[1] = n.position.y, np.local_position[2] = n.position.z;
        np.local_rotation[0] = n.rotation.x, np.local_rotation[1] = n.rotation.y, np.local_rotation[2] = n.rotation.z, np.local_rotation[3] = n.rotation.w;
        np.node = static_cast<uint32_t>(n.node);
        if (n.hidden) np.node |= KSPCORE_NODE_HIDDEN;
        if (n.scale.x != prefab.ls.x || n.scale.y != prefab.ls.y || n.scale.z != prefab.ls.z) np.node |= KSPCORE_NODE_SCALED;
        if (n.parent != nullptr) np.node |= KSPCORE_NODE_REPARENTED;
        if ((np.node & (KSPCORE_NODE_SCALED | KSPCORE_NODE_REPARENTED)) != 0) {
            kspcore_node_detail d{};
            d.struct_size = sizeof(kspcore_node_detail);
            d.pose_index = static_cast<uint32_t>(nodes.size());
            d.local_scale[0] = n.scale.x, d.local_scale[1] = n.scale.y, d.local_scale[2] = n.scale.z;
            d.parent_part_id = n.parent != nullptr ? (editor ? n.parent->instanceID : n.parent->fields.flightID) : 0u;
            nodeDetails.push_back(d);
        }
        nodes.push_back(np);
    }
}

void GameHost::Impl::PostStructureChanges() {
    if (!flight) return;
    std::map<uint32_t, std::vector<uint32_t>> now;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr) continue;
        std::vector<uint32_t>& ids = now[v->persistentId];
        if (v->loaded)
            for (Part* p : v->parts)
                if (p != nullptr) ids.push_back(p->fields.flightID);
        std::sort(ids.begin(), ids.end());
        const auto was = vesselParts.find(v->persistentId);
        if (was != vesselParts.end() && was->second != ids) PostEvent(KSPCORE_EVENT_STRUCTURE_CHANGED, 0, 0, static_cast<int>(v->persistentId));
    }
    vesselParts = std::move(now);
}

Part* GameHost::Impl::LoadedPart(uint32_t flightId) const {
    if (editor) return editor->FindPart(flightId);  // an editor part has no flightID: its instance id (kspcore_editor.h)
    if (!flight) return nullptr;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || !v->loaded) continue;
        for (Part* p : v->parts)
            if (p != nullptr && p->fields.flightID == flightId) return p;
    }
    return nullptr;
}

// WP-UE-11c: the ocean quads added or rebuilt and removed since the last frame (kspcore_ocean), as BuildSnapshot does for the terrain
void GameHost::Impl::BuildOcean() {
    oceanAdded.clear();
    oceanRemoved = std::exchange(droppedOceanQuads, {});
    ocean = kspcore_ocean_view{};
    ocean.struct_size = sizeof(kspcore_ocean_view);
    ocean.planet_opacity = 1.0f;
    if (TerrainSphere* const shown = ShownTerrain(); shown != nullptr && shown->ocean) {
        TerrainSphere& t = *shown;
        OceanSphere& sea = *t.ocean;
        ocean.present = 1;
        ocean.body_id = ShownTerrainBody();
        ocean.active = sea.sphere->isActive ? 1 : 0;
        ocean.radius = sea.sphere->radius;
        if (sea.fade != nullptr) ocean.planet_opacity = sea.fade->a;
        std::map<int, int> now;
        for (PQ* q : sea.drawable) {
            now[q->id] = q->mesh.triangleSet;
            const auto was = sea.known.find(q->id);
            if (was != sea.known.end() && was->second == q->mesh.triangleSet) continue;
            const PQMesh& m = q->mesh;
            const std::vector<int>& idx = t.cache.meshCache.cacheIndices.at(static_cast<size_t>(m.triangleSet));
            auto fp = [](const auto& v) -> const float* { return v.empty() ? nullptr : reinterpret_cast<const float*>(v.data()); };
            kspcore_terrain_quad tq{};
            tq.quad.id = q->id;
            tq.quad.subdivision = q->subdivision;
            tq.quad.vertex_count = static_cast<int>(m.vertices.size());
            tq.quad.index_count = static_cast<int>(idx.size());
            tq.quad.origin[0] = q->meshOrigin.x;
            tq.quad.origin[1] = q->meshOrigin.y;
            tq.quad.origin[2] = q->meshOrigin.z;
            tq.quad.positions = fp(m.vertices);
            tq.quad.normals = fp(m.normals);
            tq.quad.tangents = fp(m.tangents);
            tq.quad.uv = fp(m.uv);
            tq.quad.uv2 = fp(m.uv2);
            tq.quad.uv3 = fp(m.uv3);
            tq.quad.uv4 = fp(m.uv4);
            tq.quad.colors = fp(m.colors);
            tq.quad.indices = idx.data();
            tq.build_serial = sea.nextSerial++;
            tq.body_id = ocean.body_id;
            oceanAdded.push_back(tq);
        }
        for (const auto& [id, set] : sea.known)
            if (now.count(id) == 0) oceanRemoved.push_back(kspcore_terrain_removed{ocean.body_id, id});
        sea.known = std::move(now);
    }
    ocean.quads_added = oceanAdded.data();
    ocean.quads_added_count = static_cast<uint32_t>(oceanAdded.size());
    ocean.quads_removed = oceanRemoved.data();
    ocean.quads_removed_count = static_cast<uint32_t>(oceanRemoved.size());
}

// The PQS_KSPBinder component of the PQSController object (PQS_KSPBinder.cs): PQS.Start takes the scatter switch and its density from
// GameSettings. In KSP every body's PQS.Start runs once, when the game starts; here a flight makes its spheres when a body first dominates,
// so all spheres of a flight get what the settings were when its scene started (a sphere set up without scatter has no list to fill).
void GameHost::Impl::BindTerrainSettings() {
    pqsBinder.Awake();
    PQS_GameBindings& b = PQS::GameBindings();
    b.GetUsePlanetScatter += Delegate<bool()>::Lambda(this, [this] { return flight ? flight->scatterOn : GameSettings::PLANET_SCATTER; });
    b.GetPlanetScatterFactor += Delegate<float()>::Lambda(this, [this] { return flight ? flight->scatterFactor : GameSettings::PLANET_SCATTER_FACTOR; });
}

// WP-UE-11d: the scatter quads that appeared and went since the last frame (kspcore_scatter)
void GameHost::Impl::BuildScatter() {
    const TerrainSphere* shown = ShownTerrain();
    scatter.Update(shown != nullptr ? shown->sphere.get() : nullptr, shown != nullptr ? ShownTerrainBody() : -1);
}

void GameHost::Impl::BuildSnapshot() {
    snapText.clear();
    bodies.clear();
    vessels.clear();
    parts.clear();
    nodes.clear();
    nodeDetails.clear();
    if (flight && flight->fxHost) flight->fxHost->Collect();
    KSP_FRAME_LAP("snapshot: effects");
    quadsAdded.clear();
    quadsRemoved.clear();

    kspcore_snapshot_view s{};
    s.struct_size = sizeof(kspcore_snapshot_view);
    kspcore_frame_state& f = s.frame;
    f.struct_size = sizeof(kspcore_frame_state);
    f.ut = Planetarium::fetch != nullptr ? Planetarium::GetUniversalTime() : 0.0;
    f.frame_count = frameCount;
    f.fixed_steps = fixedSteps;
    f.fixed_steps_last = fixedStepsLast;
    f.scene = scene;
    f.dominant_body_id = -1;
    f.frame_kind = lastFrameKind;
    f.frame_change_serial = frameChangeSerial;
    f.fixed_delta_time = Time::fixedDeltaTime;
    f.paused = FlightDriver::pause ? 1 : 0;
    CelestialBody* dominant = nullptr;
    if (flight) {
        dominant = OrbitPhysicsManager::DominantBody();
        if (dominant == nullptr) dominant = FlightGlobals::currentMainBody;
        f.warp_rate = TimeWarp::fetch != nullptr ? TimeWarp::CurrentRate() : 1.0f;
        f.warp_index = TimeWarp::fetch != nullptr ? TimeWarp::CurrentRateIndex() : 0;
        f.warp_mode = TimeWarp::fetch != nullptr && TimeWarp::WarpMode() == TimeWarp::Modes::LOW ? 1 : 0;
        if (dominant != nullptr) {
            f.dominant_body_id = dominant->flightGlobalsIndex;
            const int kind = dominant->inverseRotation ? KSPCORE_FRAME_ROTATING : KSPCORE_FRAME_INERTIAL;
            if (kind != lastFrameKind) {
                ++frameChangeSerial;
                const double d[7] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
                PostEvent(KSPCORE_EVENT_FRAME_CHANGE, lastFrameKind, kind, 0, nullptr, d, 7);
                lastFrameKind = kind;
            }
            f.frame_kind = kind;
            f.frame_change_serial = frameChangeSerial;
        }
        f.active_vessel_id = FlightGlobals::ActiveVessel != nullptr ? static_cast<int32_t>(FlightGlobals::ActiveVessel->persistentId) : 0;
    } else if (tracking) {  // WP-44c: everything is seen from the home world
        dominant = tracking->Home();
        f.dominant_body_id = dominant->flightGlobalsIndex;
        tracking->FillFrame(f);
    } else {
        f.warp_rate = 1.0f;
    }
    s.frame = f;
    PostStructureChanges();
    // the events of the frame; their texts live in eventText until the next snapshot (a deque swap keeps the element addresses)
    events = pendingEvents;
    pendingEvents.clear();
    snapEventText.clear();
    snapEventText.swap(eventText);
    const Vector3d centre = dominant != nullptr ? dominant->position : Vector3d();
    if (flight && flight->airFx && flight->aeroCameraFx) flight->airFx->Collect(*flight->aeroCameraFx, centre);  // WP-UE-65
    auto put3 = [](double* out, const Vector3d& v) {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    };
    // bodies
    if (sys && dominant != nullptr) {
        for (CelestialBody* b : sys->Bodies()) {
            kspcore_body_state bs{};
            bs.struct_size = sizeof(kspcore_body_state);
            bs.id = b->flightGlobalsIndex;
            snapText.push_back(b->bodyName);
            bs.name = snapText.back().c_str();
            bs.flags = (b == dominant ? KSPCORE_BODY_DOMINANT : 0u) | KSPCORE_BODY_SCALED_VISIBLE;
            const TerrainSphere* ts = flight && flight->terrainBody == b ? flight->terrain : nullptr;
            if (b == dominant && ts != nullptr && ts->started && ts->sphere->isActive) bs.flags |= KSPCORE_BODY_PQS_ACTIVE;
            bs.planet_fade = (b == dominant && ts != nullptr && ts->cbt != nullptr) ? ts->cbt->planetFade.a : 1.0f;
            put3(bs.position, b->position - centre);
            bs.rotation[0] = b->rotation.x;
            bs.rotation[1] = b->rotation.y;
            bs.rotation[2] = b->rotation.z;
            bs.rotation[3] = b->rotation.w;
            bs.radius = b->Radius;
            bodies.push_back(bs);
        }
        // sun and sky
        s.sun.struct_size = sizeof(kspcore_sun_state);
        if (planetarium.Sun != nullptr) {
            const Vector3d d = (planetarium.Sun->position - centre).normalized();
            put3(s.sun.direction, d);
        }
        const QuaternionD pr = Planetarium::Rotation();
        s.sun.planetarium_rotation[0] = pr.x;
        s.sun.planetarium_rotation[1] = pr.y;
        s.sun.planetarium_rotation[2] = pr.z;
        s.sun.planetarium_rotation[3] = pr.w;
    }
    // vessels and parts (loaded vessels only; an unloaded one has no part transforms)
    if (flight && dominant != nullptr) {
        KSP_FRAME_LAP("snapshot: frame, events, bodies");
        flight->models->Collect();
        KSP_FRAME_LAP("snapshot: part models");
        for (Vessel* v : FlightGlobals::Vessels) {
            if (v == nullptr) continue;
            kspcore_vessel_state vs{};
            vs.struct_size = sizeof(kspcore_vessel_state);
            vs.id = static_cast<int32_t>(v->persistentId);
            snapText.push_back(v->vesselName);
            vs.name = snapText.back().c_str();
            vs.flags = (v->loaded ? KSPCORE_VESSEL_LOADED : 0u) | (v->packed ? KSPCORE_VESSEL_PACKED : 0u) |
                       (v == FlightGlobals::ActiveVessel ? KSPCORE_VESSEL_ACTIVE : 0u) | (v->Landed ? KSPCORE_VESSEL_LANDED : 0u) |
                       (v->Splashed ? KSPCORE_VESSEL_SPLASHED : 0u);
            vs.situation = static_cast<int32_t>(v->situation);
            put3(vs.com, v->CoMD - centre);
            put3(vs.root_position, Vector3d(v->vesselTransform.position) - centre);
            vs.root_rotation[0] = v->vesselTransform.rotation.x;
            vs.root_rotation[1] = v->vesselTransform.rotation.y;
            vs.root_rotation[2] = v->vesselTransform.rotation.z;
            vs.root_rotation[3] = v->vesselTransform.rotation.w;
            vs.first_part = static_cast<uint32_t>(parts.size());
            vs.altitude = (Vector3d(v->vesselTransform.position) - centre).magnitude() - dominant->Radius;  // the root part's altitude (tests: PadScene::RootAltitude)
            vs.vertical_speed = static_cast<float>(v->verticalSpeed);
            vs.vessel_type = static_cast<int32_t>(v->vesselType);
            if (const FlightIntegrator* fi = flight->bubble->FlightIntegrators().Find(*v)) {
                vs.surface_speed = static_cast<float>(fi->atm.spd);
                vs.mach = static_cast<float>(fi->atm.mach);
            }
            if (v->loaded) {
                for (Part* p : v->parts) {
                    if (p == nullptr) continue;
                    kspcore_part_state ps{};
                    ps.struct_size = sizeof(kspcore_part_state);
                    ps.id = p->fields.flightID;
                    ps.vessel_id = vs.id;
                    ps.model_id = p->partInfo != nullptr ? GameProcess::ModelId(p->partInfo->name) : 0u;
                    put3(ps.position, Vector3d(p->partTransform.position) - centre);
                    ps.rotation[0] = p->partTransform.rotation.x;
                    ps.rotation[1] = p->partTransform.rotation.y;
                    ps.rotation[2] = p->partTransform.rotation.z;
                    ps.rotation[3] = p->partTransform.rotation.w;
                    ShadePart(*p, v == FlightGlobals::ActiveVessel && !flight->MapShown(), ps);
                    parts.push_back(ps);
                    if (p->model) AddNodes(*p->model, ps.id);
                }
            }
            vs.part_count = static_cast<uint32_t>(parts.size()) - vs.first_part;
            vessels.push_back(vs);
        }
    }
    if (editor) {  // WP-41a: the ship, the held part and the parts lying about, in the editor's world
        for (Part* p : editor->CollectParts()) {
            kspcore_part_state ps{};
            ps.struct_size = sizeof(kspcore_part_state);
            ps.id = p->instanceID;
            ps.model_id = p->partInfo != nullptr ? GameProcess::ModelId(p->partInfo->name) : 0u;
            put3(ps.position, Vector3d(p->partTransform.position));
            ps.rotation[0] = p->partTransform.rotation.x;
            ps.rotation[1] = p->partTransform.rotation.y;
            ps.rotation[2] = p->partTransform.rotation.z;
            ps.rotation[3] = p->partTransform.rotation.w;
            parts.push_back(ps);
            if (p->model) AddNodes(*p->model, ps.id);
        }
    }
    // terrain: the quads added or rebuilt and removed since the last frame
    KSP_FRAME_LAP("snapshot: vessels, parts, nodes");
    quadsRemoved = std::exchange(droppedQuads, {});
    if (TerrainSphere* const shown = ShownTerrain(); shown != nullptr && (!flight || dominant != nullptr) && shown->DrawableChanged()) {
        TerrainSphere& t = *shown;
        const int terrainBodyId = ShownTerrainBody();
        std::map<int, int> now;
        for (PQ* q : t.drawable) {
            now[q->id] = q->mesh.triangleSet;
            // new, or its edges were re-stitched to a neighbour of another level (the same id comes again with a new build_serial)
            const auto was = t.known.find(q->id);
            if (was != t.known.end() && was->second == q->mesh.triangleSet) continue;
            kspcore_terrain_quad tq{};
            kspcore_pqs_quad& out = tq.quad;
            const PQMesh& m = q->mesh;
            const std::vector<int>& idx = t.cache.meshCache.cacheIndices.at(static_cast<size_t>(m.triangleSet));
            auto fp = [](const auto& v) -> const float* { return v.empty() ? nullptr : reinterpret_cast<const float*>(v.data()); };
            out.id = q->id;
            out.subdivision = q->subdivision;
            out.vertex_count = static_cast<int>(m.vertices.size());
            out.index_count = static_cast<int>(idx.size());
            out.origin[0] = q->meshOrigin.x;
            out.origin[1] = q->meshOrigin.y;
            out.origin[2] = q->meshOrigin.z;
            out.positions = fp(m.vertices);
            out.normals = fp(m.normals);
            out.tangents = fp(m.tangents);
            out.uv = fp(m.uv);
            out.uv2 = fp(m.uv2);
            out.uv3 = fp(m.uv3);
            out.uv4 = fp(m.uv4);
            out.colors = fp(m.colors);
            out.indices = idx.data();
            out.collider = q->meshColliderEnabled ? 1 : 0;
            tq.build_serial = t.nextSerial++;
            tq.body_id = terrainBodyId;
            quadsAdded.push_back(tq);
        }
        for (const auto& [id, set] : t.known)
            if (now.count(id) == 0) quadsRemoved.push_back(kspcore_terrain_removed{terrainBodyId, id});
        t.known = std::move(now);
    }
    KSP_FRAME_LAP("snapshot: terrain");
    BuildOcean();
    KSP_FRAME_LAP("snapshot: ocean");
    BuildScatter();
    KSP_FRAME_LAP("snapshot: scatter");
    if (tracking) tracking->FillVessels(vessels, snapText, centre);  // WP-44c
    s.bodies = bodies.data();
    s.body_count = static_cast<uint32_t>(bodies.size());
    s.vessels = vessels.data();
    s.vessel_count = static_cast<uint32_t>(vessels.size());
    s.parts = parts.data();
    s.part_count = static_cast<uint32_t>(parts.size());
    s.nodes = nodes.data();
    s.node_count = static_cast<uint32_t>(nodes.size());
    s.quads_added = quadsAdded.data();
    s.quads_added_count = static_cast<uint32_t>(quadsAdded.size());
    s.quads_removed = quadsRemoved.data();
    s.quads_removed_count = static_cast<uint32_t>(quadsRemoved.size());
    s.events = events.data();
    s.event_count = static_cast<uint32_t>(events.size());
    s.camera.struct_size = sizeof(kspcore_camera_state);
    // WP-UE-03: the flight camera's pose (relative to the dominant body), the map camera's in scaled units
    if (flight && flight->camera && dominant != nullptr) {
        const FlightCamera& fc = *flight->camera;
        const Vector3f cp = fc.GetCameraTransform().position();
        const Quaternionf cr = fc.GetCameraTransform().rotation();
        s.camera.valid = 1;
        s.camera.mode = static_cast<int32_t>(fc.mode);
        put3(s.camera.position, Vector3d(cp) - centre);
        s.camera.rotation[0] = cr.x;
        s.camera.rotation[1] = cr.y;
        s.camera.rotation[2] = cr.z;
        s.camera.rotation[3] = cr.w;
        s.camera.field_of_view = fc.mainCameraFieldOfView;
        s.camera.near_clip = fc.camera00NearClipPlane;
        if (flight->mapCamera && flight->cameraManager.currentCameraMode == CameraManager::CameraMode::Map) {
            const Vector3f mp = flight->mapCamera->GetCameraTransform().position();
            const Quaternionf mr = flight->mapCamera->GetCameraTransform().rotation();
            s.camera.map_valid = 1;
            put3(s.camera.map_position, Vector3d(mp) - centre * static_cast<double>(PlanetariumCamera::InverseScaleFactor));
            s.camera.map_rotation[0] = mr.x;
            s.camera.map_rotation[1] = mr.y;
            s.camera.map_rotation[2] = mr.z;
            s.camera.map_rotation[3] = mr.w;
        }
    }
    if (tracking) {  // WP-44c
        tracking->FillCamera(s.camera, centre);
        tracking->Refresh();
    }
    snapshot = s;
    KSP_FRAME_LAP("snapshot: camera");
    ksp::ui::HostSnapshot(snapshot, flight != nullptr, tracking != nullptr);  // the view-models of kspcore_view.h (WP-UE-04)
}

uint64_t SnapshotHash(const kspcore_snapshot_view& s) {
    uint64_t h = 14695981039346656037ull;
    Hash1(h, &s.frame.ut, sizeof(double));
    Hash1(h, &s.frame.frame_count, sizeof(uint64_t));
    Hash1(h, &s.frame.fixed_steps, sizeof(uint64_t));
    for (uint32_t i = 0; i < s.body_count; ++i) {
        const kspcore_body_state& b = s.bodies[i];
        Hash1(h, &b.id, sizeof(b.id));
        Hash1(h, b.position, sizeof(b.position));
        Hash1(h, b.rotation, sizeof(b.rotation));
    }
    for (uint32_t i = 0; i < s.vessel_count; ++i) {
        const kspcore_vessel_state& v = s.vessels[i];
        Hash1(h, &v.flags, sizeof(v.flags));
        Hash1(h, &v.situation, sizeof(v.situation));
        Hash1(h, v.com, sizeof(v.com));
        Hash1(h, v.root_position, sizeof(v.root_position));
        Hash1(h, v.root_rotation, sizeof(v.root_rotation));
    }
    for (uint32_t i = 0; i < s.part_count; ++i) {
        const kspcore_part_state& p = s.parts[i];
        Hash1(h, &p.model_id, sizeof(p.model_id));
        Hash1(h, p.position, sizeof(p.position));
        Hash1(h, p.rotation, sizeof(p.rotation));
    }
    return h;
}

// =================================================================================================================================
// GameHost
// =================================================================================================================================

GameHost::GameHost() : impl_(std::make_unique<Impl>()) {
    impl_->MakeDebugHost(this);
    impl_->BuildSnapshot();
}
GameHost::~GameHost() = default;

int GameHost::CurrentScene() const { return impl_->scene; }

namespace {

std::string SaveDir(const std::string& saveName) { return (fs::path(GameProcess::Config().savesDir) / saveName).generic_string(); }

// The scene KSP makes a call in, for a host that may be asked for it in any scene. It decides what a kerbal carries: only in the main menu
// and in the editors does ProtoCrewMember.SetDefaultInventory put the chute and the jetpack in (ModuleInventoryPart.cs:750).
struct SceneOfCall {
    const GameScenes scene;
    explicit SceneOfCall(GameScenes s) : scene(std::exchange(SaveEnvironment::Current().loadedScene, s)) {}
    ~SceneOfCall() { SaveEnvironment::Current().loadedScene = scene; }
    SceneOfCall(const SceneOfCall&) = delete;
    SceneOfCall& operator=(const SceneOfCall&) = delete;
};
}  // namespace

bool GameHost::NewGame(int mode, const std::string& saveName) {
    try {
        if (saveName.empty()) throw std::invalid_argument("save name is empty");
        const Game_Modes m = static_cast<Game_Modes>(mode);
        std::string folder;
        // GamePersistence.CreateNewGame (GamePersistence.cs:304): saves/<name>/{Ships/VAB,Ships/SPH}, persistent.sfs
        std::shared_ptr<GameParameters> params = GameParameters::GetDefaultParameters(m, GameParameters::Preset::Normal);
        // WP-39c: the preset's CommNet setting (on) needs the ground stations, which are game data the shell loads
        // (kspcore_commnet_set_stations). Without them a new game has CommNet off: a probe could reach nothing.
        if (!impl_->commnet.HasStations()) params->Difficulty.EnableCommNet = false;
        const SceneOfCall mainMenu(GameScenes::MAINMENU);  // MainMenu.cs:461
        std::unique_ptr<Game> game = GamePersistence::CreateNewGame(
            saveName, m, params, "Squad/Flags/default", GameScenes::SPACECENTER,
            EditorFacility::None, KSPScenarioType::GetAllScenarioTypesInAssemblies(), folder);
        // a new game is started from the main menu: a scene still running ends (its vessels leave with it)
        if (impl_->flight || impl_->tracking || impl_->editor || impl_->spaceCenter->Active()) impl_->EndScene();
        HighLogic::SaveFolder(folder);
        impl_->saveFolder = folder;
        HighLogic::currentGameOwner = std::shared_ptr<Game>(std::move(game));
        HighLogic::CurrentGame(HighLogic::currentGameOwner.get());
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_new: ") + e.what();
        return false;
    }
}

// WP-FIX-23: why a save was not read: the damage with the backup to take, or `otherwise`
static std::string Unreadable(const std::string& file, const std::string& saveName, const char* otherwise) {
    const std::string damage = GamePersistence::DamageReport(file, saveName);
    return damage.empty() ? std::string(otherwise) + ": " + saveName + "/" + file : damage;
}

bool GameHost::LoadGame(const std::string& saveName, const std::string& file) {
    try {
        HighLogic::SaveFolder(saveName);
        std::unique_ptr<Game> game = GamePersistence::LoadGame(file, saveName, true, true);
        if (!game) throw std::runtime_error(Unreadable(file, saveName, "no such save or incompatible"));
        impl_->saveFolder = saveName;
        // a game is loaded in the main menu (MainMenu.cs:598): a scene still running ends there. Game.Load needs a ScenarioRunner, and with the
        // flags of a scene that has a planetarium it would make the vessels in a scene that is gone (WP-FIX-12)
        if (!impl_->runner || impl_->flight || impl_->tracking || impl_->editor || impl_->spaceCenter->Active()) impl_->StartScene(GameScenes::MAINMENU);
        HighLogic::currentGameOwner = std::shared_ptr<Game>(std::move(game));
        // HighLogic.CurrentGame = the loaded game (MainMenu.cs:598): without it the pointer stays on the game just freed
        HighLogic::CurrentGame(HighLogic::currentGameOwner.get());
        HighLogic::currentGameOwner->Load();  // Game.cs:539
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_load: ") + e.what();
        return false;
    }
}

// GamePersistence.SaveGame(saveFileName, saveFolder, saveMode) (GamePersistence.cs:8-22): the current game is Updated() first. Without a
// scene, or in one without a planetarium (the menu, the editor), the loaded FlightState is the current one: the game is written as it is.
bool GameHost::SaveGame(const std::string& saveName, const std::string& file) {
    try {
        Game* g = HighLogic::CurrentGame();
        if (g == nullptr) throw std::runtime_error("no current game");
        if (impl_->tracking) return impl_->tracking->Save(file, saveName);  // WP-44c
        impl_->career.Sync();  // WP-46a/b: what the space center's or the editor's modules hold
        if (impl_->inventory) impl_->inventory->ReturnHeld();  // WP-33b: a part on the cursor is in no inventory
        const bool live = impl_->flight || impl_->spaceCenter->Active();
        const std::string r = GamePersistence::SaveGame(live ? g->Updated(GameScenes::LOADING) : *g, file, saveName, SaveMode::OVERWRITE);
        if (r.empty()) throw std::runtime_error("the game was not saved as " + file + " (see the log)");
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_save: ") + e.what();
        return false;
    }
}

size_t GameHost::ListSaves(const std::string& saveName, char* buffer, size_t capacity) {
    std::string out;
    std::error_code ec;
    std::vector<std::string> names;
    for (const auto& e : fs::directory_iterator(fs::path(SaveDir(saveName)), ec))
        if (e.is_regular_file() && e.path().extension() == ".sfs") names.push_back(e.path().stem().generic_string());
    std::sort(names.begin(), names.end());
    for (size_t i = 0; i < names.size(); ++i) out += (i != 0 ? "\n" : "") + names[i];
    if (buffer != nullptr && capacity > 0) {
        const size_t n = std::min(out.size(), capacity - 1);
        std::memcpy(buffer, out.data(), n);
        buffer[n] = '\0';
    }
    return out.size();
}

bool GameHost::HasQuickSave() {
    std::error_code ec;
    return fs::exists(fs::path(SaveDir(impl_->saveFolder)) / "quicksave.sfs", ec);
}

bool GameHost::QuickSave() {
    try {
        if (!impl_->flight || !impl_->flight->quickSave) throw std::runtime_error("quicksave needs a running flight scene");
        std::string refusal;
        if (QuickSaveLoad::QuickSave(&refusal)) return true;  // QuickSaveLoad.cs:189
        throw std::runtime_error(refusal);  // KSP's message; a file of an earlier quicksave is still there (WP-FIX-14)
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_quicksave: ") + e.what();
        return false;
    }
}

bool GameHost::QuickLoad() {
    try {
        if (!impl_->flight || !impl_->flight->quickSave) throw std::runtime_error("quickload needs a running flight scene");
        if (!HasQuickSave()) throw std::runtime_error("no quicksave in " + impl_->saveFolder);
        const std::string damage = GamePersistence::DamageReport("quicksave", HighLogic::SaveFolder());  // WP-FIX-23
        if (!damage.empty()) throw std::runtime_error(damage);
        impl_->flight->quickSave->quickLoad("quicksave", HighLogic::SaveFolder());  // QuickSaveLoad.cs:252
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_quickload: ") + e.what();
        return false;
    }
}

// Resumes a saved flight from any scene (the main menu's "Resume quicksave"): QuickSaveLoad.quickLoad (QuickSaveLoad.cs:252), which
// ends in FlightDriver.StartAndFocusVessel and queues the FLIGHT scene load
bool GameHost::ResumeFlight(const std::string& saveName, const std::string& file) {
    try {
        if (!GamePersistence::LoadSFSFile(file, saveName)) throw std::runtime_error(Unreadable(file, saveName, "no such save"));
        HighLogic::SaveFolder(saveName);
        impl_->saveFolder = saveName;
        // Out of a flight there may be no game at all (a cold start): the save is loaded as the current game first, as the main menu's
        // load does before it starts it (MainMenu.cs:598)
        if (!impl_->flight) {
            std::unique_ptr<Game> game = GamePersistence::LoadGame(file, saveName, true, true);
            if (!game) throw std::runtime_error("incompatible save: " + saveName + "/" + file);
            HighLogic::currentGameOwner = std::shared_ptr<Game>(std::move(game));
            HighLogic::CurrentGame(HighLogic::currentGameOwner.get());
        }
        const int before = impl_->requestedScene;
        QuickSaveLoad* running = QuickSaveLoad::fetch;
        std::unique_ptr<QuickSaveLoad> own;
        if (running == nullptr) own = std::make_unique<QuickSaveLoad>();
        (running != nullptr ? running : own.get())->quickLoad(file, saveName);
        if (impl_->requestedScene < 0 || impl_->requestedScene == before) throw std::runtime_error("the save holds no flight to resume: " + saveName + "/" + file);
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_resume_flight: ") + e.what();
        return false;
    }
}

// the place of the vessel `pid` among the vessels of the save
static int IndexInSave(const std::string& file, const std::string& saveName, const std::string& pid) {
    const ConfigNode::NodePtr root = GamePersistence::LoadSFSFile(file, saveName);
    if (root && root->HasNode("GAME") && root->GetNode("GAME")->HasNode("FLIGHTSTATE")) {
        const std::vector<ConfigNode*> vessels = root->GetNode("GAME")->GetNode("FLIGHTSTATE")->GetNodes("VESSEL");
        const auto it = std::find_if(vessels.begin(), vessels.end(), [&pid](const ConfigNode* v) { return v->GetValue("pid").value_or("") == pid; });
        if (it != vessels.end()) return static_cast<int>(it - vessels.begin());
    }
    throw std::runtime_error("the vessel is not in " + saveName + "/" + file);
}

bool GameHost::FlyVessel(const std::string& saveName, const Vessel& vessel) {
    try {
        impl_->SaveBeforeLeaving();  // the vessel's place now, not in the save the scene began with
        return FlyVessel(saveName, "persistent", IndexInSave("persistent", saveName, vessel.id.ToString()));
    } catch (const std::exception& e) {
        error_ = std::string("fly vessel: ") + e.what();
        return false;
    }
}

// KSCVesselMarkers.cs:68 / SpaceTracking.cs:589: FlightDriver.StartAndFocusVessel(file, index) (FlightDriver.cs:509)
bool GameHost::FlyVessel(const std::string& saveName, const std::string& file, int vesselIndex) {
    try {
        const ConfigNode::NodePtr root = GamePersistence::LoadSFSFile(file, saveName);
        if (!root || !root->HasNode("GAME") || !root->GetNode("GAME")->HasNode("FLIGHTSTATE"))
            throw std::runtime_error(Unreadable(file, saveName, "no such save or no flight state"));
        const auto* state = root->GetNode("GAME")->GetNode("FLIGHTSTATE");
        const int count = static_cast<int>(state->GetNodes("VESSEL").size());
        int index = vesselIndex < 0 ? std::stoi(state->GetValue("activeVessel").value_or("0")) : vesselIndex;
        if (index < 0 || index >= count) throw std::runtime_error("no vessel " + std::to_string(index) + " in " + saveName + "/" + file);
        const std::string pid = state->GetNodes("VESSEL")[static_cast<size_t>(index)]->GetValue("pid").value_or("");
        // KSCVesselMarkers.cs:70: the file about to be loaded is first written from the running scene
        if (file == "persistent" && saveName == impl_->saveFolder) {
            impl_->SaveBeforeLeaving();
            // out of a flight that may be saved (AlarmClockUIFrame.cs:219)
            if (impl_->flight && HighLogic::CurrentGame() != nullptr && FlightGlobals::ClearToSave() == ClearToSaveStatus::CLEAR)
                GamePersistence::SaveGame(HighLogic::CurrentGame()->Updated(), "persistent", saveName, SaveMode::OVERWRITE);
            // the index counts the vessels as they were: one may be gone since (KSCVesselMarkers.cs:71 looks it up after the save)
            index = IndexInSave(file, saveName, pid);
        }
        HighLogic::SaveFolder(saveName);
        impl_->saveFolder = saveName;
        if (!impl_->flight) {
            std::unique_ptr<Game> game = GamePersistence::LoadGame(file, saveName, true, true);
            if (!game) throw std::runtime_error("incompatible save: " + saveName + "/" + file);
            HighLogic::currentGameOwner = std::shared_ptr<Game>(std::move(game));
            HighLogic::CurrentGame(HighLogic::currentGameOwner.get());
        }
        FlightDriver::StartAndFocusVessel(file, index);
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_fly_vessel: ") + e.what();
        return false;
    }
}

// PauseMenu.saveAndExit(GameScenes.MAINMENU, HighLogic.CurrentGame.Updated()) (PauseMenu.cs:717, its callers at :698)
bool GameHost::ExitToMainMenu() {
    try {
        Game* g = HighLogic::CurrentGame();
        if (g == nullptr) throw std::runtime_error("no current game");
        events::GameEvents::onSceneConfirmExit.Fire(g->startScene);
        SaveEnvironment::Current().persistentIds.ClearpersistentIdDictionaries();
        if (impl_->tracking)
            impl_->tracking->Save();  // WP-44c
        else {
            impl_->career.Sync();  // KSCPauseMenu.cs:325: Updated() before the save
            const bool live = impl_->flight || impl_->spaceCenter->Active();
            GamePersistence::SaveGame(live ? g->Updated() : *g, "persistent", impl_->saveFolder, SaveMode::OVERWRITE);
        }
        HighLogic::LoadScene(GameScenes::MAINMENU);
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_exit_to_main_menu: ") + e.what();
        return false;
    }
}

// What PauseMenu.draw and its sub dialogs test (PauseMenu.cs:157)
bool GameHost::PauseMenuState(kspcore_pause_menu& o) {
    try {
        Impl& im = *impl_;
        Game* g = HighLogic::CurrentGame();
        if (g == nullptr || !im.flight || FlightGlobals::ActiveVessel == nullptr) throw std::runtime_error("the pause menu needs a running flight scene");
        const GameParameters::FlightParams& f = g->Parameters->Flight;
        o.paused = FlightDriver::pause ? 1 : 0;
        o.pause_unlocked = InputLockManager::IsUnlocked(ControlTypes::PAUSE) ? 1 : 0;
        o.pause_key_serial = im.pauseKeySerial;
        o.revert_shown = (f.CanLeaveToEditor || f.CanRestart) ? 1 : 0;
        o.revert_enabled = FlightDriver::CanRevert() ? 1 : 0;
        o.revert_to_launch = (FlightDriver::CanRevertToPostInit && f.CanRestart && FlightDriver::PostInitState != nullptr) ? 1 : 0;
        im.revertAge = o.revert_to_launch ? KSPUtil::PrintTime(Planetarium::GetUniversalTime() - FlightDriver::PostInitState->UniversalTime, 3, false) : "";
        o.load_shown = f.CanQuickLoad ? 1 : 0;
        o.has_quicksave = HasQuickSave() ? 1 : 0;
        o.save_shown = (f.CanQuickSave && FlightGlobals::ActiveVessel->state != Vessel::State::DEAD) ? 1 : 0;
        o.save_enabled = QuickSaveLoad::QuickSaveClearToSave() ? 1 : 0;
        o.main_menu_shown = g->Mode != Game::Modes::SCENARIO_NON_RESUMABLE ? 1 : 0;
        o.clear_to_save = static_cast<int32_t>(FlightGlobals::ClearToSave(false));
        o.can_restart = f.CanRestart ? 1 : 0;
        im.exitAge = KSPUtil::PrintTime(Planetarium::GetUniversalTime() - g->UniversalTime(), 3, false);
        o.confirm_exit = GameSettings::SHOW_EXIT_TO_MENU_CONFIRMATION ? 1 : 0;
        // the title box (PauseMenu.cs:164)
        const std::string t = g->Title.value_or("");
        const size_t paren = t.rfind('(');
        using KSP::Localization::Localizer;
        im.title = paren != std::string::npos && paren > 0 ? Localizer::Format(t.substr(0, paren - 1)) + " " + t.substr(paren) : Localizer::Format(t);
        o.title = im.title.c_str();
        o.revert_age = im.revertAge.c_str();
        o.exit_age = im.exitAge.c_str();
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_pause_menu: ") + e.what();
        return false;
    }
}

const std::string& GameHost::SceneEvents() { return impl_->sceneLog->text; }

bool GameHost::LaunchCraft(const std::string& craftPath, const std::string& launchSite) {
    try {
        if (HighLogic::CurrentGame() == nullptr) throw std::runtime_error("no current game (kspcore_game_new / kspcore_game_load first)");
        std::error_code ec;
        if (!fs::exists(fs::path(craftPath), ec)) throw std::runtime_error("no such craft file: " + craftPath);
        // The VAB's crew assignment (EditorLogic.cs:5183 KerbalRoster.DefaultCrewForVessel; the dialog itself is UI): the seats of the
        // craft's first control source with crew capacity, a pilot first
        std::string launchPath = craftPath;
        {
            ConfigNode::NodePtr craft = ConfigNode::Load(craftPath);
            if (!craft) throw std::runtime_error("cannot read the craft file: " + craftPath);
            // The craft browser runs KSPUpgradePipeline over a craft before it enters the editor (EditorLogic.LoadShip: KSPUpgradePipeline.cs:35):
            // renamed parts and module data of older crafts (the stock Kerbal X has liquidEngine1-2). The upgraded craft is what the VAB would
            // hold; it is kept in the save's Ships/VAB (GamePersistence.CreateNewGame makes the folder) and launched from there.
            ConfigNode::NodePtr upgraded;
            KSPUpgradePipeline::Process(craft, fs::path(craftPath).stem().string(), SaveUpgradePipeline::LoadContext::Craft,
                                        [&](const ConfigNode::NodePtr& n) { upgraded = n; }, [&](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
            if (!upgraded) throw std::runtime_error("the craft failed the upgrade pipeline: " + craftPath);
            // no half ship may reach the pad. Parts not researched only disable the dialog's button (VesselSpawnDialog.cs:1320, `can_launch`);
            // ConfirmLaunch (:1398-1401) itself warns and goes on, and so does this call
            if (const std::string why = UnusablePartsMessage(*upgraded); !why.empty()) {
                log::Error(Localizer::Format("#autoLOC_6002426") + ": " + why);
                throw std::runtime_error(why);
            }
            const fs::path vab = fs::path(SaveDir(impl_->saveFolder)) / "Ships" / "VAB";
            fs::create_directories(vab, ec);
            const fs::path out = vab / (fs::path(craftPath).stem().string() + ".craft");
            if (!upgraded->Save(out.generic_string())) throw std::runtime_error("cannot write " + out.generic_string());
            launchPath = out.generic_string();
            craft = upgraded;
            Game* game = HighLogic::CurrentGame();
            const SceneOfCall editor(GameScenes::EDITOR);
            // ShipManifest gets the new one in the flight scene only (FlightDriver.cs:290), and not at all when the ship cannot be loaded there
            if (ShipConstruction::ShipManifest == impl_->launchManifest.get()) ShipConstruction::shipManifestOwner = impl_->launchManifest;
            impl_->launchManifest = game->CrewRoster ? game->CrewRoster->DefaultCrewForVessel(*craft) : VesselCrewManifest::FromConfigNode(*craft);
        }
        // FlightDriver.StartWithNewLaunch (FlightDriver.cs:461): saves the game as "persistent", then HighLogic.LoadScene(FLIGHT)
        FlightDriver::StartWithNewLaunch(launchPath, "Squad/Flags/default", launchSite, impl_->launchManifest.get());
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_launch_craft: ") + e.what();
        return false;
    }
}

bool GameHost::RevertToLaunch() {
    try {
        if (!impl_->flight || !FlightDriver::CanRevertToPostInit) throw std::runtime_error("nothing to revert to (the flight has not started yet)");
        FlightDriver::RevertToLaunch();  // FlightDriver.cs:475
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_revert_to_launch: ") + e.what();
        return false;
    }
}

bool GameHost::LoadScene(int scene) {
    try {
        // not to the main menu: leaving without a save is what a plain load of it is for (the pause menu's saving exit is ExitToMainMenu)
        if (static_cast<GameScenes>(scene) != GameScenes::MAINMENU) impl_->SaveBeforeLeaving();
        HighLogic::LoadScene(static_cast<GameScenes>(scene));  // HighLogic.cs:211
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_game_load_scene: ") + e.what();
        return false;
    }
}

bool GameHost::SceneLoaded(int scene) {
    try {
        impl_->StartScene(static_cast<GameScenes>(scene));
        impl_->BuildSnapshot();
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_scene_loaded: ") + e.what();
        impl_->EndScene();
        return false;
    }
}

void GameHost::SetInput(const kspcore_input_frame& in) {
    impl_->device.Set(in);
    impl_->hasFocus = in.has_focus != 0;
    impl_->uiHover = in.ui_hover_lock != 0;
    InputEnvironment::screenWidth = in.screen_width > 0 ? in.screen_width : InputEnvironment::screenWidth;
    InputEnvironment::screenHeight = in.screen_height > 0 ? in.screen_height : InputEnvironment::screenHeight;
    InputEnvironment::realtimeSinceStartup = in.real_time_since_startup;
    if (impl_->flight) {
        impl_->flight->fih.OnApplicationFocus(impl_->hasFocus);
        // ui_hover_lock sets no InputLockManager lock: no panel of KSP's flight UI locks controls while the pointer rests on it. It is
        // EventSystem.current.IsPointerOverGameObject(), which the cameras read (FlightCamera.cs:587, PlanetariumCamera.cs:212, :248)
    }
}

size_t GameHost::Submit(const kspcore_command* commands, size_t count) {
    size_t n = 0;
    for (size_t i = 0; commands != nullptr && i < count; ++i) {
        kspcore_command c = commands[i];
        if (c.text != nullptr) {
            impl_->commandText.emplace_back(c.text);
            c.text = impl_->commandText.back().c_str();
        }
        impl_->commands.push_back(c);
        ++n;
    }
    return n;
}

bool GameHost::Frame(double dtReal) {
    try {
        Impl& im = *impl_;
        // a scene load was requested during the previous frame: the old scene goes now (Unity destroys it at the level switch)
        if (im.requestedScene >= 0 && im.sceneRunning) {
            im.EndScene();
            im.scene = -1;
        }
        KSP_FRAME_LAP(nullptr);
        im.fixedStepsLast = 0;
        im.unscaledDeltaTime = static_cast<float>(dtReal);  // Time.unscaledDeltaTime
        if (im.sceneRunning) {
            if (im.spaceCenter->Active()) im.ApplyCommands();  // WP-46a: no flight scene applies them
            im.career.Update();  // WP-46b: ProgressTracking.Update, StrategySystem.Update
            // Planetarium.Update (Planetarium.cs:216)
            if (Game* g = HighLogic::CurrentGame(); g != nullptr && g->CrewRoster && HighLogic::LoadedSceneHasPlanetarium() && !im.planetarium.pause)
                g->CrewRoster->PCMUpdate(im.planetarium.time);
            im.debug->Frame();  // WP-58a
            im.CommNetFrame(Time::timeScale == 0.0f ? 0.0 : dtReal * static_cast<double>(Time::timeScale));  // WP-39c
            // Time.deltaTime = unscaled x timeScale: the pause menu's timeScale 0 stops physics and leaves Update running
            im.loop->Frame(Time::timeScale == 0.0f ? 0.0f : static_cast<float>(dtReal));
            if (!im.flight) im.tutorial->Update(static_cast<float>(dtReal));  // WP-57b: the lessons of the space center and the VAB
            im.UpdateHomeGround();  // WP-UE-64: after the camera's script
            im.UpdateCareerDialogs();
            Vessel::DestroyDead();  // Unity destroys what Object.Destroy was called on at the end of the frame
            ++im.frameCount;
        }
        im.device.EndFrame();
        KSP_FRAME_LAP("loop: coroutines, phases");
        im.BuildSnapshot();
        return true;
    } catch (const std::exception& e) {
        error_ = std::string("kspcore_frame: ") + e.what();
        return false;
    }
}

const kspcore_snapshot_view& GameHost::Snapshot() { return impl_->snapshot; }
TrackingStationHost* GameHost::Tracking() { return impl_->tracking.get(); }  // WP-44c
TransferHost* GameHost::Transfer() { return impl_->flight ? &impl_->flight->transfer : nullptr; }  // WP-07b
PartTransferHost* GameHost::PartTransfer() { return impl_->flight ? &impl_->flight->partTransfer : nullptr; }  // WP-43b
PanelsHost* GameHost::Panels() { return impl_->flight ? &impl_->flight->panels : nullptr; }  // WP-43d
MapHost* GameHost::Map() { return impl_->flight ? &impl_->flight->mapExtras : nullptr; }  // WP-UE-71
ActionPanelView* GameHost::FlightActionPanel() { return impl_->flight ? impl_->flight->panels.ActionEditor() : nullptr; }
DebugHost& GameHost::Debug() { return *impl_->debug; }                        // WP-58a

const kspcore_fx_view& GameHost::Fx() {
    static const kspcore_fx_view kNone{static_cast<uint32_t>(sizeof(kspcore_fx_view)), nullptr, 0, nullptr, 0, nullptr, 0};
    return impl_->flight && impl_->flight->fxHost ? impl_->flight->fxHost->View() : kNone;
}

const kspcore_fx_aero* GameHost::AirFx() {
    return impl_->flight && impl_->flight->airFx ? &impl_->flight->airFx->Aero() : nullptr;
}
const kspcore_fx_ground* GameHost::GroundFx() {
    return impl_->flight && impl_->flight->airFx ? &impl_->flight->airFx->Ground() : nullptr;
}

const kspcore_ocean_view& GameHost::Ocean() { return impl_->ocean; }

const kspcore_scatter_view& GameHost::Scatter() { return impl_->scatter.View(); }

size_t GameHost::NodeDetails(const kspcore_node_detail** out) {
    if (out != nullptr) *out = impl_->nodeDetails.empty() ? nullptr : impl_->nodeDetails.data();
    return impl_->nodeDetails.size();
}

void GameHost::Impl::ListLamps() {
    std::vector<LampPart> parts;
    PartModelHost* host = nullptr;
    if (editor) {
        host = &editor->Models();
        for (Part* p : editor->ShipParts()) parts.push_back({p, static_cast<uint32_t>(p->instanceID)});
    } else if (flight && flight->models) {
        host = flight->models.get();
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->loaded)
                for (Part* p : v->parts)
                    if (p != nullptr) parts.push_back({p, p->fields.flightID});
    }
    if (host != nullptr) host::ListLamps(parts, *host, lamps);
    else lamps = LampLists{};
}

// WP-UE-62: ModulePartVariants.GetCurrentVariantIndex (ModulePartVariants.cs:232) of every presented part that has the module
size_t GameHost::PartVariantsShown(const kspcore_part_variant_shown** out) {
    Impl& im = *impl_;
    std::vector<kspcore_part_variant_shown>& list = im.variantsShown;
    list.clear();
    const auto add = [&list](Part& p, uint32_t partId) {
        if (p.partInfo == nullptr) return;
        for (size_t i = 0; i < p.Modules().Count(); ++i)
            if (auto* v = dynamic_cast<ModulePartVariants*>(p.Modules().GetModule(i))) {
                if (v->variantListNull) return;
                kspcore_part_variant_shown e{};
                e.struct_size = sizeof(e);
                e.part_id = partId;
                e.model_id = GameProcess::ModelId(p.partInfo->name);
                e.variant = v->GetCurrentVariantIndex();
                list.push_back(e);
                return;
            }
    };
    if (im.editor) {
        for (Part* p : im.editor->CollectParts()) add(*p, static_cast<uint32_t>(p->instanceID));
    } else if (im.flight) {
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->loaded)
                for (Part* p : v->parts)
                    if (p != nullptr) add(*p, p->fields.flightID);
    }
    if (out != nullptr) *out = list.empty() ? nullptr : list.data();
    return list.size();
}

// WP-UE-62: the thrown-off and broken-off pieces in the frame the parts' positions are given in
size_t GameHost::DebrisPieces(const kspcore_debris_piece** out) {
    Impl& im = *impl_;
    im.debrisList.clear();
    im.debrisNodes.clear();
    ::ksp::host::DebrisPieces* debris = im.flight && im.flight->models ? im.flight->models->Debris() : nullptr;
    if (debris != nullptr && im.flight->bubble) {
        const CelestialBody* dominant = OrbitPhysicsManager::DominantBody();
        if (dominant == nullptr) dominant = FlightGlobals::currentMainBody;
        const Vector3d centre = dominant != nullptr ? dominant->position : Vector3d();
        const auto& pieces = debris->Pieces();
        size_t total = 0;
        for (const auto& p : pieces) total += p.nodes.size();
        im.debrisNodes.reserve(total);  // the pieces point into it
        for (const auto& p : pieces) {
            kspcore_debris_piece e{};
            e.struct_size = sizeof(e);
            e.serial = p.serial;
            e.model_id = p.modelId;
            e.variant = p.variant;
            const Quaternionf r = p.body->world->GetRotation(p.body->rb).ToQuaternionf();
            const Vector3d origin = Vector3d(im.flight->bubble->PhysicalObjectPosition(*p.body)) - centre - Vector3d(r * p.centerOfMass);
            e.position[0] = origin.x, e.position[1] = origin.y, e.position[2] = origin.z;
            e.rotation[0] = r.x, e.rotation[1] = r.y, e.rotation[2] = r.z, e.rotation[3] = r.w;
            e.node_count = static_cast<uint32_t>(p.nodes.size());
            e.nodes = im.debrisNodes.data() + im.debrisNodes.size();
            for (const auto& n : p.nodes) {
                kspcore_debris_node d{};
                d.struct_size = sizeof(d);
                d.node = n.node;
                d.position[0] = n.position.x, d.position[1] = n.position.y, d.position[2] = n.position.z;
                d.rotation[0] = n.rotation.x, d.rotation[1] = n.rotation.y, d.rotation[2] = n.rotation.z, d.rotation[3] = n.rotation.w;
                d.scale[0] = n.scale.x, d.scale[1] = n.scale.y, d.scale[2] = n.scale.z;
                im.debrisNodes.push_back(d);
            }
            im.debrisList.push_back(e);
        }
    }
    if (out != nullptr) *out = im.debrisList.empty() ? nullptr : im.debrisList.data();
    return im.debrisList.size();
}

size_t GameHost::Lamps(const kspcore_lamp** out) {
    impl_->ListLamps();
    if (out != nullptr) *out = impl_->lamps.lamps.empty() ? nullptr : impl_->lamps.lamps.data();
    return impl_->lamps.lamps.size();
}

size_t GameHost::MaterialColors(const kspcore_material_color** out) {
    impl_->ListLamps();
    if (out != nullptr) *out = impl_->lamps.colors.empty() ? nullptr : impl_->lamps.colors.data();
    return impl_->lamps.colors.size();
}

size_t GameHost::FairingPanels(const kspcore_fairing_panel** out) {
    Impl& im = *impl_;
    im.fairingPanels.Begin();
    if (im.editor) {
        for (Part* p : im.editor->ShipParts()) im.fairingPanels.AddPart(*p, static_cast<uint32_t>(p->instanceID));
    } else if (im.flight) {
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->loaded)
                for (Part* p : v->parts)
                    if (p != nullptr) im.fairingPanels.AddPart(*p, p->fields.flightID);
        if (im.flight->fairings && im.flight->bubble) {
            // the frame the parts' positions are given in (kspcore_frame: relative to the dominant body)
            const CelestialBody* dominant = OrbitPhysicsManager::DominantBody();
            if (dominant == nullptr) dominant = FlightGlobals::currentMainBody;
            const Vector3d centre = dominant != nullptr ? dominant->position : Vector3d();
            for (const FairingColliders::Flying& f : im.flight->fairings->Bodies())
                im.fairingPanels.AddBody(f, Vector3d(im.flight->bubble->PhysicalObjectPosition(*f.body)) - centre,
                                         f.body->world->GetRotation(f.body->rb).ToQuaternionf());
        }
    }
    const std::vector<kspcore_fairing_panel>& list = im.fairingPanels.End();
    if (out != nullptr) *out = list.empty() ? nullptr : list.data();
    return list.size();
}

size_t GameHost::FireworkList(const kspcore_firework** out) {
    Impl& im = *impl_;
    if (out != nullptr) *out = nullptr;
    if (!im.flight || !im.flight->fireworks) return 0;
    const CelestialBody* dominant = OrbitPhysicsManager::DominantBody();
    if (dominant == nullptr) dominant = FlightGlobals::currentMainBody;
    const std::vector<kspcore_firework>& list = im.flight->fireworks->List(dominant != nullptr ? dominant->position : Vector3d());
    if (out != nullptr) *out = list.empty() ? nullptr : list.data();
    return list.size();
}

size_t GameHost::PartWindow(uint32_t partId, kspcore_part_window_item* out, size_t capacity) {
    Part* p = impl_->LoadedPart(partId);
    if (p == nullptr) return 0;
    if (impl_->flight) impl_->processing.WindowRead(*p);  // WP-28c: UIPartActionController.ItemListContains(part)
    impl_->windowItems = ListPartWindow(*p);
    for (size_t i = 0; i < impl_->windowItems.size() && i < capacity; ++i) {
        const PartWindowItem& it = impl_->windowItems[i];
        kspcore_part_window_item o{};
        o.struct_size = sizeof(kspcore_part_window_item);
        o.kind = it.isEvent ? KSPCORE_PART_ITEM_EVENT : KSPCORE_PART_ITEM_FIELD;
        o.module_index = it.moduleIndex;
        o.flags = it.groupStartCollapsed ? KSPCORE_PART_ITEM_GROUP_COLLAPSED : 0u;
        o.module_name = it.moduleName.c_str();
        o.name = it.name.c_str();
        o.gui_name = it.guiName.c_str();
        o.group_name = it.groupName.c_str();
        o.group_title = it.groupDisplayName.c_str();
        o.value_text = it.valueText.c_str();
        o.control = it.control.c_str();
        out[i] = o;
    }
    return impl_->windowItems.size();
}

bool GameHost::PartField(uint32_t partId, int moduleIndex, const char* name, kspcore_part_field_control& out) {
    Part* p = impl_->LoadedPart(partId);
    PartFieldControl c;
    if (p == nullptr || !GetPartFieldControl(*p, moduleIndex, name, c)) return false;
    out.kind = c.color ? KSPCORE_PART_CONTROL_COLOR : c.toggle ? KSPCORE_PART_CONTROL_TOGGLE : c.cycle ? KSPCORE_PART_CONTROL_CYCLE : c.choose ? KSPCORE_PART_CONTROL_CHOOSE
                                                                                              : KSPCORE_PART_CONTROL_FLOAT_RANGE;
    out.value = c.value;
    out.min_value = c.minValue;
    out.max_value = c.maxValue;
    out.step = c.step;
    return true;
}

bool GameHost::FlightUiState(kspcore_flight_ui_state& out) {
    const auto& flight = impl_->flight;
    if (!flight || !flight->uiMode) return false;
    out.mode = static_cast<int32_t>(flight->uiMode->Mode());
    out.rotation = InputBinding::linRotState ? 1 : 0;
    out.hold_switch = flight->fih.linRotSwitchHold ? 1 : 0;
    out.stage_stack = flight->stageManager && flight->stageManager->Visible ? 1 : 0;
    return true;
}

// AvailablePart.title, the header of the part window (UIPartActionWindow.cs:322)
const char* GameHost::PartTitle(uint32_t partId) {
    impl_->partTitle.clear();
    if (Part* p = impl_->LoadedPart(partId); p != nullptr && p->partInfo != nullptr)
        impl_->partTitle = KSP::Localization::Localizer::Format(p->partInfo->title);
    return impl_->partTitle.c_str();
}

size_t GameHost::PartResources(uint32_t partId, kspcore_part_resource* out, size_t capacity) {
    Part* p = impl_->LoadedPart(partId);
    if (p == nullptr) return 0;
    impl_->resourceRows = ListPartResources(*p);
    for (size_t i = 0; i < impl_->resourceRows.size() && i < capacity; ++i) {
        const PartResourceRow& r = impl_->resourceRows[i];
        kspcore_part_resource o{};
        o.struct_size = sizeof o;
        o.resource_id = r.resourceId;
        o.flags = (r.flowState ? KSPCORE_PART_RESOURCE_FLOW_ON : 0u) | (r.flowButton ? KSPCORE_PART_RESOURCE_FLOW_BUTTON : 0u);
        o.amount = r.amount;
        o.max_amount = r.maxAmount;
        o.name = r.name.c_str();
        o.title = r.title.c_str();
        out[i] = o;
    }
    return impl_->resourceRows.size();
}

size_t GameHost::PartColliderProxies(uint32_t partId, kspcore_collider_proxy* out, size_t capacity) {
    static_assert(sizeof(Vector3f) == 3 * sizeof(float), "hull points are handed out as 3 floats per point");
    Impl::Flight* flight = impl_->flight.get();
    if (flight == nullptr || !flight->bubbleOptions.vessel.colliders) return 0;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || !v->loaded) continue;
        for (Part* p : v->parts) {
            if (p == nullptr || p->fields.flightID != partId) continue;
            std::vector<ColliderProxy>& proxies = flight->proxyView[partId];
            proxies = flight->bubbleOptions.vessel.colliders(*p);
            for (size_t i = 0; i < proxies.size() && i < capacity; ++i) {
                const ColliderProxy& c = proxies[i];
                kspcore_collider_proxy o{};
                o.struct_size = sizeof(kspcore_collider_proxy);
                switch (c.kind) {
                    case ShapeKind::Box: o.kind = KSPCORE_COLLIDER_BOX; break;
                    case ShapeKind::Sphere: o.kind = KSPCORE_COLLIDER_SPHERE; break;
                    case ShapeKind::Capsule: o.kind = KSPCORE_COLLIDER_CAPSULE; break;
                    case ShapeKind::ConvexHull: o.kind = KSPCORE_COLLIDER_CONVEX_HULL; break;
                }
                o.center[0] = c.center.x, o.center[1] = c.center.y, o.center[2] = c.center.z;
                o.rotation[0] = c.rotation.x, o.rotation[1] = c.rotation.y, o.rotation[2] = c.rotation.z, o.rotation[3] = c.rotation.w;
                o.half_extents[0] = c.halfExtents.x, o.half_extents[1] = c.halfExtents.y, o.half_extents[2] = c.halfExtents.z;
                o.radius = c.radius;
                o.half_height = c.halfHeight;
                if (c.kind == ShapeKind::ConvexHull && c.hull != nullptr && !c.hull->empty()) {
                    o.hull_point_count = static_cast<uint32_t>(c.hull->size());
                    o.hull_points = &c.hull->front().x;
                }
                out[i] = o;
            }
            return proxies.size();
        }
    }
    return 0;
}

// kspcore_camera_get (WP-UE-03)
void GameHost::CameraInfo(kspcore_camera_info& o) {
    std::memset(&o, 0, sizeof o);
    o.struct_size = sizeof(kspcore_camera_info);
    o.map_target_index = -1;
    Impl::Flight* f = impl_->flight.get();
    if (f == nullptr || !f->camera) return;
    const FlightCamera& fc = *f->camera;
    const CelestialBody* dominant = FlightGlobals::currentMainBody;
    const Vector3d centre = dominant != nullptr ? dominant->position : Vector3d();
    o.valid = 1;
    o.camera_manager_mode = static_cast<int32_t>(f->cameraManager.currentCameraMode);
    o.mode = static_cast<int32_t>(fc.mode);
    o.auto_mode = static_cast<int32_t>(fc.autoMode);
    o.target_mode = static_cast<int32_t>(fc.targetMode);
    o.frame_of_reference = static_cast<int32_t>(fc.FoRMode);
    o.target_vessel_id = fc.vesselTarget != nullptr ? static_cast<int32_t>(fc.vesselTarget->persistentId) : 0;
    o.target_part_id = fc.partTarget != nullptr ? fc.partTarget->fields.flightID : 0u;
    o.distance = fc.Distance();
    o.min_distance = fc.minDistance;
    o.max_distance = fc.maxDistance;
    o.pitch = fc.camPitch;
    o.heading = fc.camHdg;
    o.offset_pitch = fc.offsetPitch;
    o.offset_heading = fc.offsetHdg;
    o.field_of_view = fc.FieldOfView;
    o.field_of_view_default = fc.fovDefault;
    o.camera_altitude = fc.cameraAlt;
    o.mouse_look_locked = CameraMouseLook::MouseLocked() ? 1 : 0;
    const Vector3d pp = Vector3d(fc.GetPivot().position()) - centre;
    const Quaternionf pr = fc.GetPivot().rotation();
    o.pivot_position[0] = pp.x, o.pivot_position[1] = pp.y, o.pivot_position[2] = pp.z;
    o.pivot_rotation[0] = pr.x, o.pivot_rotation[1] = pr.y, o.pivot_rotation[2] = pr.z, o.pivot_rotation[3] = pr.w;
    const Quaternionf& fr = fc.frameOfReference;
    o.frame_of_reference_rotation[0] = fr.x, o.frame_of_reference_rotation[1] = fr.y;
    o.frame_of_reference_rotation[2] = fr.z, o.frame_of_reference_rotation[3] = fr.w;
    if (f->mapCamera) {
        const PlanetariumCamera& mc = *f->mapCamera;
        o.map_enabled = mc.enabled ? 1 : 0;
        for (size_t i = 0; i < mc.targets.size(); ++i)
            if (mc.targets[i] == mc.target) o.map_target_index = static_cast<int32_t>(i);
        if (mc.target != nullptr) {
            impl_->snapText.push_back(mc.target->name);
            o.map_target_name = impl_->snapText.back().c_str();
        }
        o.map_distance = mc.Distance();
        o.map_pitch = mc.camPitch;
        o.map_heading = mc.camHdg;
        o.map_min_distance = mc.minDistance > mc.minRadiusDistance ? mc.minDistance : mc.minRadiusDistance;
        o.map_max_distance = mc.maxDistance;
    }
}

void GameHost::EnableSceneCamera(bool enabled) {
    if (impl_->sceneCameraEnabled == enabled) return;
    impl_->sceneCameraEnabled = enabled;
    impl_->StartSceneCamera();
}

void GameHost::EnableSpaceCenterTerrain(bool enabled) {
    if (impl_->homeGroundOn == enabled) return;
    impl_->homeGroundOn = enabled;
    if (enabled) {
        if (impl_->sceneRunning) impl_->StartHomeGround();
        return;
    }
    if (TerrainSphere* const shown = impl_->ShownTerrain(); shown != nullptr && !impl_->flight) {  // the shell still holds its quads
        const int body = impl_->ShownTerrainBody();
        for (const auto& [id, set] : shown->known) impl_->droppedQuads.push_back(kspcore_terrain_removed{body, id});
        if (shown->ocean)
            for (const auto& [id, set] : shown->ocean->known) impl_->droppedOceanQuads.push_back(kspcore_terrain_removed{body, id});
    }
    impl_->LeaveHomeGround(false);
}

void GameHost::SceneCameraInfo(kspcore_scene_camera_info& out) {
    out = kspcore_scene_camera_info{};
    out.struct_size = sizeof out;
    if (impl_->sceneCamera) impl_->sceneCamera->Info(out);
}

size_t GameHost::CameraMapTargets(const char** names, size_t capacity) {
    Impl::Flight* f = impl_->flight.get();
    if (f == nullptr || !f->mapCamera) return 0;
    const std::vector<MapObject*>& t = f->mapCamera->targets;
    f->mapNames.clear();
    for (MapObject* m : t) f->mapNames.push_back(m != nullptr ? m->name : std::string());
    for (size_t i = 0; i < t.size() && i < capacity && names != nullptr; ++i) names[i] = f->mapNames[i].c_str();
    return t.size();
}

// =================================================================================================================================
// the editor scene (kspcore_editor.h, WP-41a); the work is in editor_host.cpp, editor_host_ui.cpp and editor_library.cpp
// =================================================================================================================================

void GameHost::Impl::StartEditorScene() {
    EditorServices sv;
    sv.config = &GameProcess::Config();
    sv.scheduler = &scheduler;
    sv.kerbin = &Kerbin();
    sv.bodies = sys->Bodies();
    sv.sun = planetarium.Sun;
    sv.uiHover = &uiHover;
    sv.manifest = &launchManifest;
    sv.applyCommands = [this] { ApplyCommands(); };
    sv.post = [this](int kind, int a, int b, int id, const char* text, const double* d, int nd) { PostEvent(kind, a, b, id, text, d, nd); };
    editor = std::make_unique<EditorHost>(std::move(sv), editorValues);
    editor->Compose();
    HighLogic::fetch->OnSceneLoaded(static_cast<int>(GameScenes::EDITOR), false);
    editor->Start();
    EditorHost* e = editor.get();
    loop->AddScript("KspHost.Editor", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal), Delegate<void()>::Bind(e, &EditorHost::UpdateScript),
                    Delegate<void()>::Bind(e, &EditorHost::FixedUpdateScript), Delegate<void()>::Bind(e, &EditorHost::LateUpdateScript));
    AddInventoryScript();  // WP-33b
}

// VehicleAssemblyBuilding.OnClicked / SpacePlaneHangarBuilding.OnClicked (VehicleAssemblyBuilding.cs:37)
void GameHost::Impl::EnterEditor(int facility, int startup, const std::string& craftPath) {
    Game* g = HighLogic::CurrentGame();
    if (g == nullptr) throw std::runtime_error("no current game (kspcore_game_new / kspcore_game_load first)");
    if (facility != KSPCORE_FACILITY_VAB && facility != KSPCORE_FACILITY_SPH) throw std::invalid_argument("unknown editor facility");
    if (flight) throw std::runtime_error("a flight runs: kspcore_editor_revert, or leave it first");
    const bool vab = facility == KSPCORE_FACILITY_VAB;
    if (g->Mode == Game::Modes::SCENARIO_NON_RESUMABLE || (g->Parameters && !(vab ? g->Parameters->SpaceCenter.CanGoInVAB : g->Parameters->SpaceCenter.CanGoInSPH)))
        throw std::runtime_error("the game does not let the player into this building");
    const EditorFacility f = static_cast<EditorFacility>(facility);
    if (startup == KSPCORE_EDITOR_START_BUILDING)
        startup = ShipConstruction::ShipConfig != nullptr && ShipConstruction::ShipType == f ? KSPCORE_EDITOR_START_RESTORE : KSPCORE_EDITOR_START_CLEAN;
    // the save of the game as it is now (GamePersistence.cs SaveGame(string, ...): Updated())
    if (tracking) {
        tracking->Save("persistent", saveFolder);
    } else {
        career.Sync();
        GamePersistence::SaveGame(spaceCenter->Active() ? g->Updated() : *g, "persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
    }
    if (startup == KSPCORE_EDITOR_START_FILE) {
        std::error_code ec;
        if (!fs::exists(fs::path(craftPath), ec)) throw std::runtime_error("no such craft file: " + craftPath);
        // In KSP every way to a craft file in the editor runs the upgrade pipeline first and rewrites the file (VesselSpawnDialog.cs:1460 for the
        // launch dialog's Edit, CraftBrowserDialog.cs:1389); the host hands the scene the upgraded node and leaves the file as it is
        ConfigNode::NodePtr craft = ConfigNode::Load(craftPath), upgraded;
        if (!craft) throw std::runtime_error("cannot read the craft file: " + craftPath);
        KSPUpgradePipeline::Process(craft, fs::path(craftPath).stem().string(), SaveUpgradePipeline::LoadContext::Craft,
                                    [&](const ConfigNode::NodePtr& n) { upgraded = n; }, [](KSPUpgradePipeline::UpgradeFailOption, const ConfigNode::NodePtr&) {});
        if (!upgraded) throw std::runtime_error("the craft failed the upgrade pipeline: " + craftPath);
        if (const std::string missing = UnusablePartsMessage(*upgraded); !missing.empty()) {
            log::Error(Localizer::Format("#autoLOC_6002426") + ": " + missing);
            throw std::runtime_error(missing);
        }
        EditorDriver::StartAndLoadVessel(craftPath, f, upgraded);  // EditorDriver.cs:265
        return;
    }
    if (startup != KSPCORE_EDITOR_START_CLEAN && startup != KSPCORE_EDITOR_START_RESTORE) throw std::invalid_argument("unknown start-up behaviour");
    EditorDriver::StartupBehaviour = static_cast<EditorDriver::StartupBehaviours>(startup);
    EditorDriver::StartEditor(f);                        // EditorDriver.cs:273
}

namespace {
// f() with its exceptions turned into the failure result `fail` and `error`
template <class R, class F>
R EditorCall(std::string& error, const char* where, R fail, F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        error = std::string(where) + ": " + e.what();
        return fail;
    }
}
EditorHost& RunningEditor(const std::unique_ptr<EditorHost>& e) {
    if (!e) throw std::runtime_error("no editor scene runs");
    return *e;
}
}  // namespace

int GameHost::EditorOpen(int facility, int startup, const std::string& craftPath) {
    return EditorCall(error_, "kspcore_editor_open", 0, [&] { return impl_->EnterEditor(facility, startup, craftPath), 1; });
}
int GameHost::EditorCanRevert(int& facility) {
    // PauseMenu.cs:482
    const Game* g = HighLogic::CurrentGame();
    facility = static_cast<int>(ShipConstruction::ShipType);
    return impl_->flight && g != nullptr && g->Parameters && g->Parameters->Flight.CanLeaveToEditor && FlightDriver::CanRevertToPrelaunch &&
                   ShipConstruction::ShipConfig != nullptr && ShipConstruction::ShipType != EditorFacility::None
               ? 1
               : 0;
}
int GameHost::EditorRevert() {
    return EditorCall(error_, "kspcore_editor_revert", 0, [&] {
        int facility = 0;
        if (EditorCanRevert(facility) == 0) throw std::runtime_error("this flight cannot be reverted to the editor");
        FlightDriver::RevertToPrelaunch(ShipConstruction::ShipType);  // FlightDriver.cs:487
        return 1;
    });
}
int GameHost::EditorExit(bool discard) {
    return EditorCall(error_, "kspcore_editor_exit", 0, [&] { return RunningEditor(impl_->editor).Exit(discard); });
}
int GameHost::EditorNewShip(bool discard) {
    return EditorCall(error_, "kspcore_editor_new_ship", 0, [&] { return RunningEditor(impl_->editor).NewShip(discard); });
}
int GameHost::EditorLoadCraft(const std::string& path, bool merge) {
    return EditorCall(error_, "kspcore_editor_load_craft", 0, [&] { return RunningEditor(impl_->editor).LoadCraft(path, merge), 1; });
}
int GameHost::EditorSave(bool overwrite) {
    return EditorCall(error_, "kspcore_editor_save", 0, [&] {
        if (impl_->inventory) impl_->inventory->ReturnHeld();  // WP-33c: a part on the cursor is in no inventory of the craft
        return RunningEditor(impl_->editor).Save(overwrite);
    });
}
const char* GameHost::EditorSavedPath() { return impl_->editor ? impl_->editor->SavedPath().c_str() : ""; }
int GameHost::EditorSetCamera(const double position[3], const float rotation[4], float fov, float nearClip) {
    return EditorCall(error_, "kspcore_editor_set_camera", 0, [&] { return RunningEditor(impl_->editor).SetCamera(position, rotation, fov, nearClip), 1; });
}
int GameHost::EditorSetSceneValues(const kspcore_editor_scene_values& v) {
    impl_->editorValues.Apply(v);
    if (impl_->editor) impl_->editor->SceneValuesChanged();
    return 1;
}
const kspcore_editor_view* GameHost::EditorView() { return impl_->editor ? impl_->editor->View() : nullptr; }
namespace {
EditorLibrary& Library(std::unique_ptr<EditorLibrary>& l) {
    if (!l) l = std::make_unique<EditorLibrary>();
    return *l;
}
}  // namespace
bool GameHost::EditorActionGroups(const kspcore_editor_action_group** out, size_t& n) {
    if (ActionPanelView* v = FlightActionPanel()) return n = v->Groups(out), true;  // WP-43d
    return EditorCall(error_, "kspcore_editor_action_groups", false, [&] { return n = RunningEditor(impl_->editor).ActionGroups(out), true; });
}
bool GameHost::EditorGroupActions(int set, const kspcore_editor_action_item** out, size_t& n) {
    if (ActionPanelView* v = FlightActionPanel()) return n = v->GroupActions(set, out), true;  // WP-43d
    return EditorCall(error_, "kspcore_editor_group_actions", false, [&] { return n = RunningEditor(impl_->editor).GroupActions(set, out), true; });
}
bool GameHost::EditorPartActions(const kspcore_editor_action_item** out, size_t& n) {
    if (ActionPanelView* v = FlightActionPanel()) return n = v->SelectedActions(out), true;  // WP-43d
    return EditorCall(error_, "kspcore_editor_part_actions", false, [&] { return n = RunningEditor(impl_->editor).PartActions(out), true; });
}
bool GameHost::EditorActionsOfPart(uint32_t partId, const kspcore_editor_action_item** out, size_t& n) {
    if (ActionPanelView* v = FlightActionPanel()) return n = v->ActionsOfPart(partId, out), true;  // WP-43d
    return EditorCall(error_, "kspcore_editor_actions_of_part", false, [&] { return n = RunningEditor(impl_->editor).ActionsOfPart(partId, out), true; });
}
bool GameHost::EditorPartVariants(uint32_t partId, const kspcore_editor_variant** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_part_variants", false, [&] { return n = RunningEditor(impl_->editor).PartVariants(partId, out), true; });
}
bool GameHost::EditorPartOptions(uint32_t partId, const kspcore_editor_part_option** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_part_options", false, [&] { return n = RunningEditor(impl_->editor).PartOptions(partId, out), true; });
}
bool GameHost::EditorActionPanel(kspcore_editor_action_panel& out) {
    if (ActionPanelView* v = FlightActionPanel()) return v->Panel(out);  // WP-43d
    return EditorCall(error_, "kspcore_editor_action_panel_get", false, [&] { return RunningEditor(impl_->editor).ActionPanel(out); });
}
bool GameHost::EditorSubassemblies(const kspcore_craft_file** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_subassemblies", false, [&] { return n = Library(impl_->library).Subassemblies(out), true; });
}
int GameHost::EditorSubassemblySave(const std::string& name, const std::string& description, bool overwrite) {
    return EditorCall(error_, "kspcore_editor_subassembly_save", 0, [&] { return RunningEditor(impl_->editor).SubassemblySave(name, description, overwrite); });
}
int GameHost::EditorSubassemblyLoad(const std::string& path) {
    return EditorCall(error_, "kspcore_editor_subassembly_load", 0, [&] { return RunningEditor(impl_->editor).SubassemblyLoad(path); });
}
int GameHost::EditorSubassemblyDelete(const std::string& path) {
    return EditorCall(error_, "kspcore_editor_subassembly_delete", 0, [&] { return Library(impl_->library).SubassemblyDelete(path), 1; });
}
bool GameHost::EditorCrafts(int facility, const kspcore_craft_file** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_crafts", false, [&] { return n = Library(impl_->library).Crafts(GameProcess::Config().gameRoot, facility, out), true; });
}
bool GameHost::EditorCategories(int group, const kspcore_editor_category** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_categories", false, [&] { return n = Library(impl_->library).Categories(group, out), true; });
}
bool GameHost::EditorParts(const kspcore_editor_part_query& q, const kspcore_editor_part_info** out, const kspcore_editor_part_resource_info** resources, size_t& n) {
    return EditorCall(error_, "kspcore_editor_parts", false,
                      [&] {
                          n = Library(impl_->library).Parts(q, impl_->editor && impl_->editor->SelectingRoot(), out, resources);
                          if (impl_->editor && q.group >= 0 && (q.search == nullptr || *q.search == '\0'))  // WP-57c
                              impl_->editor->ShownCategory(q.group, Library(impl_->library).CategoryName(q.group, q.category));
                          return true;
                      });
}
InteriorHost* GameHost::Interior() { return impl_->flight ? impl_->flight->interior.get() : nullptr; }

bool GameHost::EditorCrew(const kspcore_editor_seat** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_crew", false, [&] { return n = RunningEditor(impl_->editor).Crew(out), true; });
}
bool GameHost::EditorCrewAvailable(const kspcore_editor_kerbal** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_crew_available", false, [&] { return n = RunningEditor(impl_->editor).CrewAvailable(out), true; });
}
int GameHost::EditorCrewAssign(uint32_t partId, int seat, const std::string& kerbal) {
    return EditorCall(error_, "kspcore_editor_crew_assign", 0, [&] { return RunningEditor(impl_->editor).CrewAssign(partId, seat, kerbal), 1; });
}
int GameHost::EditorCrewAction(int action) {
    return EditorCall(error_, "kspcore_editor_crew_action", 0, [&] { return RunningEditor(impl_->editor).CrewAction(action), 1; });
}
bool GameHost::EditorReport(const kspcore_editor_concern** out, size_t& n) {
    return EditorCall(error_, "kspcore_editor_report", false, [&] { return n = RunningEditor(impl_->editor).Report(out), true; });
}
int GameHost::EditorLaunch(const std::string& site) {
    return EditorCall(error_, "kspcore_editor_launch", 0, [&] {
        if (impl_->inventory) impl_->inventory->ReturnHeld();  // WP-33c: the launch saves the craft
        return RunningEditor(impl_->editor).Launch(site);
    });
}
bool GameHost::EditorCheckGet(kspcore_editor_check& out) { return impl_->editor && impl_->editor->CheckGet(out); }
kspcore_part_purchase GameHost::EditorPartPurchase(const std::string& partName) { return RunningEditor(impl_->editor).PartPurchase(partName); }
int GameHost::EditorCheckAnswer(bool proceed) {
    return EditorCall(error_, "kspcore_editor_check_answer", 0, [&] { return RunningEditor(impl_->editor).CheckAnswer(proceed); });
}

}  // namespace ksp::host
