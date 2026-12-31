// WP-UE-02: the game host. The product-side composition of the flight scene that the test fixtures built by hand until now
// (tests/flight_integrator_fixture.hpp PadScene, physics_bubble_fixture.hpp BubbleScene, contact_fixture.hpp KerbinScene, the InputScene
// of tests/test_flight_input_feed.cpp, the VAB launch of tests/test_vab_launch.cpp), behind the C ABI v2 (kspcore/kspcore_game.h and
// kspcore_frame.h). There is no C# counterpart of the host as a whole: it is the Unity scene objects' wiring (FlightDriver, the flight
// scene's FlightInputHandler, TimeWarp, OrbitPhysicsManager, the PQS sphere, the KSC) done by code, in the order STATUS.md WP-20g
// "Host contract" lists. Every statement that stands for KSP code cites it in game_host.cpp.
//
// Two levels, as in the game:
//   * GameProcess: once per process (KSP's start-up scene): the game root, the GameDatabase and PartLoader data (GameData), the terrain
//     maps. Survives scenes and sims.
//   * GameHost: one per kspcore_sim. Owns everything a scene creates (the celestial system, the settings instance, HighLogic, the
//     scene composition) and puts every process-wide static it touched back when it goes (the way tests/test_hygiene.cpp does), so a
//     new GameHost can be made afterwards.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "kspcore/kspcore_fairing.h"
#include "kspcore/kspcore_firework.h"
#include "kspcore/kspcore_lamps.h"
#include "kspcore/kspcore_variants.h"
#include "kspcore/kspcore_debris.h"
#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_fx.h"
#include "kspcore/kspcore_fx_air.h"
#include "kspcore/kspcore_game.h"

namespace ksp {
class Part;
class Vessel;
struct PartModelPrototype;
}

namespace ksp::KSP::UI::Screens {
class MissionRecoveryDialog;
}

namespace ksp::host {

class TrackingStationHost;  // src/host/tracking_station_host.hpp (WP-44c)
class TransferHost;         // src/host/transfer_host.hpp (WP-07b)
class PartTransferHost;     // src/host/part_transfer_host.hpp (WP-43b)
class PanelsHost;       // src/host/panels_host.hpp (WP-43d)
class MapHost;          // src/host/map_host.hpp (WP-UE-71)
class ActionPanelView;  // src/host/action_panel.hpp (WP-43d)

class MissionHost;
class TutorialHost;  // src/host/tutorial_host.hpp (WP-57a)
class EvaHost;
class InventoryHost;  // src/host/inventory_host.hpp (WP-33b)
class SpaceCenterHost;
class CareerHost;
class DebugHost;  // src/host/debug_host.hpp (WP-58a)
class InteriorHost;  // src/host/interior_host.hpp (WP-34a)

struct GameConfig {
    std::string gameRoot;
    std::string dataDir;
    std::string extractionRoot;
    std::string savesDir;
    std::string physicsCfg;
    std::string reducedModelDir;
    int pqsHeightThreads = 0;
    int physicsThreads = 0;
    uint32_t guidSeed = 0;  // WP-FIX-11: 0 = random ids (a player), else a repeatable sequence from this seed (unique_ids_host.hpp)
};

using ProgressFn = std::function<void(float fraction, const char* stage)>;

class GameProcess {
public:
    // false (and `error`) when already initialised or the paths are unusable
    static bool Init(const GameConfig& config, std::string& error);
    static void Shutdown();
    static bool Initialised();
    static const GameConfig& Config();
    // GameDatabase + PartLoader + Physics.cfg + localisation
    static bool LoadDatabase(const ProgressFn& progress, std::string& error);
    static bool DatabaseLoaded();
    static int PartCount();
    static int ResourceCount();
    // model ids of snapshot parts (stable for the process)
    static uint32_t ModelId(const std::string& partName);
    static const char* ModelName(uint32_t id);
    static Part* Prefab(uint32_t modelId);       // WP-UE-62: the part type's prefab, null when unknown
    static std::vector<std::string> PartNames();  // WP-UE-62: the loaded part types

    // ---- part models (kspcore_game.h "part models", WP-UE-10): PartLoader.CompileModel's hierarchy of a part prefab ----
    struct PartRigFile {
        std::string path;       // the .mu file
        std::string parentUrl;  // GameDatabase url of its directory
        std::vector<std::pair<std::string, std::string>> textureReplacements;  // original texture name, new texture url
    };
    struct PartRigNode {
        std::string name;
        int parent = -1;
        float position[3] = {0.0f, 0.0f, 0.0f};
        float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float scale[3] = {1.0f, 1.0f, 1.0f};
        int file = -1;      // index into PartRig::files, -1 for the synthetic "model" object
        int fileNode = -1;  // preorder node id inside that .mu
        bool iconOnly = false, iconHidden = false;  // mu::RigNode
    };
    struct PartRig {
        std::vector<PartRigFile> files;
        std::vector<PartRigNode> nodes;
    };
    // The rig of the part with that model id, built at the first call and kept; empty (no nodes) when the part has no readable model.
    static const PartRig& Rig(uint32_t modelId);
    // The same hierarchy as the loaded parts of that type copy it (ksp/parts/part_model.hpp), with its colliders and Animation components; the node numbers are
    // Rig(modelId)'s. Built at the first call and kept; null when the part has no readable model.
    static std::shared_ptr<const PartModelPrototype> Prototype(uint32_t modelId);
    // The file of GameDatabase.GetTexture(url), nullptr when the database has no such texture (the string lives as long as the process)
    static const char* TextureFile(const std::string& url);
    static const char* ModelFile(const std::string& url);  // GameDatabase.GetModelFile (WP-UE-66: the interiors' meshes)
};

class CommNetHost;

class GameHost {
public:
    GameHost();
    ~GameHost();
    GameHost(const GameHost&) = delete;
    GameHost& operator=(const GameHost&) = delete;

    // ---- game (kspcore_game.h) ----
    bool NewGame(int mode, const std::string& saveName);
    bool LoadGame(const std::string& saveName, const std::string& file);
    bool SaveGame(const std::string& saveName, const std::string& file);
    size_t ListSaves(const std::string& saveName, char* buffer, size_t capacity);
    bool QuickSave();
    bool QuickLoad();
    bool HasQuickSave();
    bool LaunchCraft(const std::string& craftPath, const std::string& launchSite);
    bool RevertToLaunch();
    bool LoadScene(int scene);
    bool SceneLoaded(int scene);
    int CurrentScene() const;
    // scene flow for the shell's scene director and menus (WP-UE-17)
    bool ResumeFlight(const std::string& saveName, const std::string& file);
    bool ExitToMainMenu();
    bool FlyVessel(const std::string& saveName, const std::string& file, int vesselIndex);
    bool FlyVessel(const std::string& saveName, const Vessel& vessel);  // a vessel of the running scene, out of flight (WP-FIX-12)
    bool PauseMenuState(kspcore_pause_menu& out);
    const std::string& SceneEvents();
    // missions (WP-54e, src/host/mission_host.cpp)
    bool StartMission(const std::string& folder, int type, int flags);
    MissionHost& Missions();
    // the tutorials (WP-57a, src/host/tutorial_host.cpp)
    TutorialHost& Tutorial();
    int TrainingCount(int set);
    bool StartTraining(int set, const std::string& name, bool restart);
    // kerbals outside (WP-32b, src/host/eva_host.cpp); throws outside flight
    EvaHost& Eva();
    InventoryHost& Inventory();  // kspcore_inventory.h; throws outside a flight or editor scene
    SpaceCenterHost& SpaceCenter();  // WP-46a
    CareerHost& Career();            // WP-46c
    CommNetHost& CommNet();          // WP-39c (ksp/host/commnet_host.hpp)
    // WP-46c: the mission summary of the last recovery, until it is dismissed or the scene ends (nullptr: none)
    const KSP::UI::Screens::MissionRecoveryDialog* RecoveryDialog() const;
    // WP-46c: the editor's entry purchase offer for a part; throws without an editor scene
    kspcore_part_purchase EditorPartPurchase(const std::string& partName);
    DebugHost& Debug();              // WP-58a

    // ---- frame (kspcore_frame.h) ----
    void SetInput(const kspcore_input_frame& input);
    size_t Submit(const kspcore_command* commands, size_t count);
    bool Frame(double dtReal);
    const kspcore_snapshot_view& Snapshot();
    TrackingStationHost* Tracking();  // WP-44c: null outside the tracking station
    TransferHost* Transfer();         // WP-07b: null outside a flight
    PartTransferHost* PartTransfer();  // WP-43b: null outside a flight
    PanelsHost* Panels();              // WP-43d: null outside a flight
    MapHost* Map();                    // WP-UE-71: null outside a flight
    ActionPanelView* FlightActionPanel();  // WP-43d: the action editor open in flight, else null
    size_t NodeDetails(const kspcore_node_detail** out);  // of that snapshot (kspcore_node_details)
    size_t Lamps(const kspcore_lamp** out);                          // WP-48a (kspcore_lamps.h)
    size_t FairingPanels(const kspcore_fairing_panel** out);         // WP-UE-48 (kspcore_fairing.h)
    size_t FireworkList(const kspcore_firework** out);               // WP-FIX-27 (kspcore_firework.h)
    size_t MaterialColors(const kspcore_material_color** out);
    size_t PartVariantsShown(const kspcore_part_variant_shown** out);  // WP-UE-62 (kspcore_variants.h)
    size_t DebrisPieces(const kspcore_debris_piece** out);             // WP-UE-62 (kspcore_debris.h)
    const kspcore_ocean_view& Ocean();                    // of that snapshot (kspcore_ocean, WP-UE-11c)
    const kspcore_scatter_view& Scatter();                // of that snapshot (kspcore_scatter, WP-UE-11d)
    const kspcore_fx_view& Fx();                          // of that snapshot (kspcore_fx.h, WP-UE-16b)
    const kspcore_fx_aero* AirFx();                       // WP-UE-65 (kspcore_fx_air.h); null without a flight
    const kspcore_fx_ground* GroundFx();
    // the bubble's collider proxies of a loaded part (kspcore_part_collider_proxies)
    size_t PartColliderProxies(uint32_t partId, kspcore_collider_proxy* out, size_t capacity);
    size_t PartWindow(uint32_t partId, kspcore_part_window_item* out, size_t capacity);  // kspcore_part_window
    size_t PartResources(uint32_t partId, kspcore_part_resource* out, size_t capacity);  // kspcore_part_resources
    const char* PartTitle(uint32_t partId);                                              // kspcore_part_title
    bool PartField(uint32_t partId, int moduleIndex, const char* name, kspcore_part_field_control& out);  // kspcore_part_field
    bool FlightUiState(kspcore_flight_ui_state& out);  // kspcore_flight_ui

    // ---- camera (kspcore_camera.h, WP-UE-03) ----
    void CameraInfo(kspcore_camera_info& out);
    // WP-47b: the editor and space center cameras (kspcore_scene_camera_*)
    void EnableSceneCamera(bool enabled);
    void EnableSpaceCenterTerrain(bool enabled);  // WP-UE-64 (kspcore_space_center_terrain)
    void SceneCameraInfo(kspcore_scene_camera_info& out);
    size_t CameraMapTargets(const char** names, size_t capacity);

    // ---- editor (kspcore_editor.h, WP-41a); int results as that header states them, false = failed ----
    int EditorOpen(int facility, int startup, const std::string& craftPath);
    int EditorRevert();
    int EditorCanRevert(int& facility);
    int EditorExit(bool discard);
    int EditorNewShip(bool discard);
    int EditorLoadCraft(const std::string& path, bool merge);
    int EditorSave(bool overwrite);
    const char* EditorSavedPath();
    bool EditorCrafts(int facility, const kspcore_craft_file** out, size_t& count);
    // WP-40d (kspcore_editor.h)
    bool EditorActionGroups(const kspcore_editor_action_group** out, size_t& count);
    bool EditorActionPanel(kspcore_editor_action_panel& out);
    bool EditorGroupActions(int set, const kspcore_editor_action_item** out, size_t& count);
    bool EditorPartActions(const kspcore_editor_action_item** out, size_t& count);
    bool EditorActionsOfPart(uint32_t partId, const kspcore_editor_action_item** out, size_t& count);
    bool EditorPartVariants(uint32_t partId, const kspcore_editor_variant** out, size_t& count);
    bool EditorPartOptions(uint32_t partId, const kspcore_editor_part_option** out, size_t& count);
    bool EditorSubassemblies(const kspcore_craft_file** out, size_t& count);
    int EditorSubassemblySave(const std::string& name, const std::string& description, bool overwrite);
    int EditorSubassemblyLoad(const std::string& path);
    int EditorSubassemblyDelete(const std::string& path);
    int EditorSetCamera(const double position[3], const float rotation[4], float verticalFov, float nearClip);
    int EditorSetSceneValues(const kspcore_editor_scene_values& values);
    const kspcore_editor_view* EditorView();
    bool EditorCategories(int group, const kspcore_editor_category** out, size_t& count);
    bool EditorParts(const kspcore_editor_part_query& query, const kspcore_editor_part_info** out, const kspcore_editor_part_resource_info** resources, size_t& count);
    bool EditorCrew(const kspcore_editor_seat** out, size_t& count);
    bool EditorCrewAvailable(const kspcore_editor_kerbal** out, size_t& count);
    int EditorCrewAssign(uint32_t partId, int seat, const std::string& kerbal);
    InteriorHost* Interior();  // the flight scene's interiors (kspcore_interior.h), nullptr outside a flight scene
    int EditorCrewAction(int action);
    bool EditorReport(const kspcore_editor_concern** out, size_t& count);
    int EditorLaunch(const std::string& site);
    bool EditorCheckGet(kspcore_editor_check& out);
    int EditorCheckAnswer(bool proceed);

    const std::string& Error() const { return error_; }

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
    std::string error_;
};

// GameSettings by field name (kspcore_settings_*)
bool SettingsLoad(const std::string& path);
bool SettingsSave(const std::string& path);
bool SettingsGet(const std::string& name, std::string& value);
bool SettingsSet(const std::string& name, const std::string& value);
// the KeyCodes of a key binding ("" or another kind: false); 0 for none
bool SettingsKeyCodes(const std::string& name, int& primary, int& secondary);

// FNV-1a 64 over the snapshot as documented in kspcore_frame.h (kspcore_snapshot_hash)
uint64_t SnapshotHash(const kspcore_snapshot_view& snapshot);

}  // namespace ksp::host
