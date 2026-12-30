/*
 * kspcore C ABI v2, domain header "game": process initialisation, game data load, new game / load / save / quicksave, scene
 * flow, settings (ue5/DESIGN.md 1.3, 2). WP-UE-02.
 *
 * Same rules as kspcore_c.h: plain C types only, no exception crosses the boundary (failures return 0 / NULL and set
 * kspcore_last_error), UTF-8 NUL-terminated strings, returned `const char*` stay valid until the object they came from changes.
 * Every struct that crosses the boundary starts with `uint32_t struct_size` (the caller sets it to sizeof of ITS version of the
 * struct; kspcore reads only that many bytes and leaves the rest of its own defaults). Later versions only append fields.
 *
 * Lifetime: ONE game per process (core has process-wide singletons: FlightGlobals, InputLockManager, GameSettings, GameEvents ...).
 *
 *     kspcore_game_init(&cfg)                      once per process
 *     kspcore_game_load_database(progress, user)   GameDatabase + PartLoader data side + Physics.cfg + celestial system
 *     sim = kspcore_sim_create()                   the simulation context that owns the game and its scene
 *       kspcore_game_new(sim, mode, name)          or kspcore_game_load(sim, name, "persistent")
 *       kspcore_game_launch_craft(sim, ...)        FlightDriver.StartWithNewLaunch: queues a "scene load requested" event
 *       (shell builds the scene's actors) kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT)
 *       per rendered frame: kspcore_input_set_frame, kspcore_commands_submit, kspcore_frame, kspcore_snapshot   (kspcore_frame.h)
 *     kspcore_sim_destroy(sim)                     resets every process-wide singleton the sim touched; a new sim can be created
 *     kspcore_game_shutdown()
 *
 * The functions below take the sim handle (DESIGN 1.3 lists them without it: one sim per process, so it only names the owner).
 */
#ifndef KSPCORE_GAME_H
#define KSPCORE_GAME_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_GAME_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

/* ---- process init ---------------------------------------------------------------------------------------------------- */

typedef struct kspcore_game_config {
    uint32_t struct_size;
    /* The game root: the folder holding GameData/ (decompiled/KSP-dev at runtime; the mirror in tests). KSPUtil.ApplicationRootPath. */
    const char* game_root;
    /* kspcore's own derived data (the repository's core/data: terrain maps, scenery colliders, engine thrust transforms). */
    const char* data_dir;
    /* Local extraction of the Unity-serialised game files (ue5/GameAssets). May be NULL: kspcore only passes the path on. */
    const char* extraction_root;
    /* Saves root: a save is <saves_dir>/<save name>/<file>.sfs (ue5/Saved/ksp/saves). Created when missing. The folder must be called
     * "saves", as KSP's is; its parent is KSP's root folder (settings.cfg, Missions). One running game per saves folder. */
    const char* saves_dir;
    /* Physics.cfg to load (PhysicsGlobals.physicsDatabaseFilename). NULL: <game_root>/Physics.cfg. */
    const char* physics_cfg;
    /* Optional directory of reduced model data (collider reference files: mucollider_reference.json and the .mu files it lists) used
     * for a part whose own .mu in the game root is a zero-byte stub (the repository's GameData mirror). NULL: none. */
    const char* reduced_model_dir;
    /* PQS height-pass worker threads (bit-identical results; 0 = none, 1..16). */
    int32_t pqs_height_threads;
    /* Jolt worker threads of the physics world (0 = the calling thread; DESIGN 1.4: 0 or 1). */
    int32_t physics_threads;
    /* (Appended, WP-FIX-11.) Where the ids come from that KSP makes with Guid.NewGuid() (vessel ids, persistent and flight ids,
     * mission ids, stored-part ids). 0, and a struct_size that ends before this field: from the operating system, so that they
     * stay unique over play sessions; a player's shell leaves it 0. Any other value: every sim draws the same sequence from this
     * seed, and UnityEngine.Random is not reseeded: for tests and hashes that must repeat (never for a save that is kept). Contract
     * guids, and the asteroid pids made from the same call, are random in both cases. */
    uint32_t guid_seed;
} kspcore_game_config;

/* Process init. Returns 1 on success. A second call before kspcore_game_shutdown fails. */
int kspcore_game_init(const kspcore_game_config* config);
/* Releases the game database and every process-level object kspcore_game_init made. All sims must be destroyed first. */
void kspcore_game_shutdown(void);

/* Load progress: `fraction` 0..1 over the whole load, `stage` names the step ("GameDatabase", "PartLoader", ...). Called on the
 * calling thread, between steps. May be NULL. */
typedef void (*kspcore_progress_fn)(float fraction, const char* stage, void* user);

/* GameDatabase (cfg files), PartLoader's data side (part prefabs without models), localisation, Physics.cfg, the celestial
 * system prefab. Returns 1 on success. Part and resource counts are available afterwards. */
int kspcore_game_load_database(kspcore_progress_fn progress, void* user);
int kspcore_game_part_count(void);
int kspcore_game_resource_count(void);
/* The model id of a part name (WP-UE-63: the part pictures of inventory slots and the ghost of a ground part), 0 for "". */
uint32_t kspcore_game_model_id(const char* part_name);
/* Part name of a model id (a snapshot part's `model_id`), "" when unknown. Valid for the process lifetime. */
const char* kspcore_game_model_name(uint32_t model_id);

/* ---- part models (appended, WP-UE-10) -------------------------------------------------------------------------------- */

/* The model hierarchy PartLoader.CompileModel builds below a part's transform (PartLoader.cs:1765): the "model" object scaled by
 * rescaleFactor, below it the root of every MODEL node's .mu (or the part directory's .mu, which then IS "model") and their transform
 * trees. The shell mirrors it with one scene component per node and draws the renderers of the .mu nodes (kspcore_model.h).
 *
 * `model_id` is a snapshot part's model id. The rig is built at the first call and kept for the process. Units and axes are Unity's
 * (kspcore_model.h). A part whose .mu files are missing or unreadable (the repository's GameData mirror keeps zero-byte stubs) has no
 * rig: the counts are 0. */
typedef struct kspcore_part_model_file {
    uint32_t struct_size;
    const char* path;       /* the .mu file (absolute path): kspcore_model_load_file(path, parent_url) */
    const char* parent_url; /* GameDatabase url of its directory */
    int32_t texture_replacement_count; /* MODEL texture = <original> , <url> entries the loader accepted (PartLoader.cs:1932 ReplaceTextures) */
} kspcore_part_model_file;

typedef struct kspcore_part_rig_node {
    uint32_t struct_size;
    const char* name;
    int32_t parent;      /* rig node index, -1 for node 0 ("model"), whose parent is the part transform */
    float position[3];   /* local */
    float rotation[4];   /* local, x y z w */
    float scale[3];      /* local */
    int32_t file;        /* index of the part's model file this node comes from, -1 for the synthetic "model" object */
    int32_t file_node;   /* the node's id inside that .mu (kspcore_model_get_node), -1 for the synthetic "model" object */
    int32_t icon_only;   /* the node or one above it is tagged Icon_Only: drawn in the part's icon, never on a part (PartLoader.cs:934-935) */
    int32_t icon_hidden; /* Icon_Hidden: drawn on a part, not in the icon (PartLoader.cs:1426-1428) */
} kspcore_part_rig_node;

/* Number of rig nodes (node 0 is "model"), 0 when the part has no readable model. */
int kspcore_game_part_rig_node_count(uint32_t model_id);
int kspcore_game_part_rig_node(uint32_t model_id, int node, kspcore_part_rig_node* out);
/* The model instances of the part in instantiation order (the same .mu may appear more than once). */
int kspcore_game_part_model_file_count(uint32_t model_id);
int kspcore_game_part_model_file(uint32_t model_id, int file, kspcore_part_model_file* out);
/* Replacement `index` of a model file: the texture name it replaces (without directory) and the url of the new texture. 1 on success. */
int kspcore_game_part_texture_replacement(uint32_t model_id, int file, int index, const char** original, const char** url);
/* The file GameDatabase.GetTexture(url) reads (absolute path; a url has no extension), NULL when the database has no such texture.
 * Valid for the process lifetime. */
const char* kspcore_game_texture_file(const char* url);
/* The .mu of GameDatabase.GetModelFile(url), as above (WP-UE-66: the url of a kspcore_interior_mesh). */
const char* kspcore_game_model_file(const char* url);

/* ---- game ------------------------------------------------------------------------------------------------------------ */

/* Game_Modes */
#define KSPCORE_MODE_SANDBOX 0
#define KSPCORE_MODE_CAREER 1
#define KSPCORE_MODE_SCIENCE_SANDBOX 4

/* GameScenes */
#define KSPCORE_SCENE_LOADING 0
#define KSPCORE_SCENE_MAINMENU 2
#define KSPCORE_SCENE_SETTINGS 3
#define KSPCORE_SCENE_SPACECENTER 5
#define KSPCORE_SCENE_EDITOR 6
#define KSPCORE_SCENE_FLIGHT 7
#define KSPCORE_SCENE_TRACKSTATION 8

/* New game: GameParameters at the mode's Normal preset, sandbox facility levels, saved as <save>/persistent.sfs. 1 on success. */
int kspcore_game_new(kspcore_sim* sim, int mode, const char* save_name);
/* Loads <saves_dir>/<save_name>/<file>.sfs (file without extension; "persistent" for the main save), through the upgrade pipeline. */
int kspcore_game_load(kspcore_sim* sim, const char* save_name, const char* file);
/* GamePersistence.SaveGame of the current game as <saves_dir>/<save_name>/<file>.sfs. 1 on success. */
int kspcore_game_save(kspcore_sim* sim, const char* save_name, const char* file);
/* Number of .sfs files of a save folder and their names (without extension), '\n' separated, same buffer protocol as
 * kspcore_confignode_save_to_buffer: the save dialog's list. */
size_t kspcore_game_list_saves(kspcore_sim* sim, const char* save_name, char* buffer, size_t capacity);

/* QuickSaveLoad.QuickSave / quickLoad (QuickSaveLoad.cs:189 / :252) of the current game: file "quicksave". 1 on success. A quicksave that
 * KSP's rules refuse (falling, on a ladder, moving over the ground; :226) gives 0, KSP's message in kspcore_last_error, and leaves an older file
 * as it is. A quickload queues the FLIGHT scene load like the game (event KSPCORE_EVENT_SCENE_LOAD_REQUESTED). F5 / F9 also reach
 * QuickSaveLoad through the input device. */
int kspcore_game_quicksave(kspcore_sim* sim);
int kspcore_game_quickload(kspcore_sim* sim);
int kspcore_game_has_quicksave(kspcore_sim* sim);

/* FlightDriver.StartWithNewLaunch (FlightDriver.cs:461): launch the craft file (.craft, KSP's own format) from `launch_site`
 * ("LaunchPad", "Runway") in the current game. Queues the FLIGHT scene load. 1 on success. */
int kspcore_game_launch_craft(kspcore_sim* sim, const char* craft_path, const char* launch_site);
/* FlightDriver.RevertToLaunch (FlightDriver.cs:475): back to the pre-launch state. Queues the FLIGHT scene load. */
int kspcore_game_revert_to_launch(kspcore_sim* sim);
/* HighLogic.LoadScene(scene): queues a scene load (the main menu, the space centre ...). 1 if accepted. */
int kspcore_game_load_scene(kspcore_sim* sim, int scene);

/* The shell has built the actors of `scene`: core calls HighLogic.OnSceneLoaded and starts the scene's drivers (for FLIGHT:
 * the flight scene is composed here, the vessels are spawned; the first frame follows). 1 on success. */
int kspcore_scene_loaded(kspcore_sim* sim, int scene);
/* The scene core is in (HighLogic.LoadedScene); -1 without a sim. */
int kspcore_game_current_scene(kspcore_sim* sim);

/* ---- scene flow, main menu and pause menu (appended, WP-UE-17) --------------------------------------------------------- */

/* While KSPCORE_CMD_PAUSE is on (FlightDriver.SetPause, FlightDriver.cs:415) kspcore_frame runs no fixed step and passes a zero delta
 * time: UT stands still, the PAUSE key and the UI commands still work, every other control is locked. */

/* Resumes a saved flight from any scene: QuickSaveLoad.quickLoad (QuickSaveLoad.cs:252) of <save_name>/<file>. Queues the FLIGHT scene
 * load. 1 on success. */
int kspcore_game_resume_flight(kspcore_sim* sim, const char* save_name, const char* file);
/* PauseMenu.saveAndExit to the main menu (PauseMenu.cs:717): saves "persistent", queues the MAINMENU scene load. 1 on success. */
int kspcore_game_exit_to_main_menu(kspcore_sim* sim);
/* (Appended, WP-UE-02e.) The "Fly" button of the space centre's vessel markers and the tracking station (KSCVesselMarkers.cs:71,
 * SpaceTracking.cs:589: FlightDriver.StartAndFocusVessel) on <save_name>/<file>.sfs. `vessel_index` counts the VESSEL nodes of the
 * file's FLIGHTSTATE from 0; negative: the file's activeVessel. Unlike kspcore_game_resume_flight it flies the vessel whatever scene
 * the file was saved in (a flight's kspcore_game_save writes SPACECENTER, as GamePersistence.SaveGame does). Queues the FLIGHT scene
 * load. 1 on success. */
int kspcore_game_fly_vessel(kspcore_sim* sim, const char* save_name, const char* file, int vessel_index);

/* What PauseMenu.draw and its sub dialogs test (PauseMenu.cs:157). The texts are valid until the next call. */
typedef struct kspcore_pause_menu {
    uint32_t struct_size;
    int32_t paused;            /* FlightDriver.Pause */
    int32_t pause_unlocked;    /* InputLockManager.IsUnlocked(ControlTypes.PAUSE): the PAUSE key may open the menu */
    uint32_t pause_key_serial; /* counts the frames in which GameSettings.PAUSE went up and may open or close the menu: not while ControlTypes.PAUSE
                                * is locked, unless the game is paused (PauseMenu.cs:125; Escape also ends a crew transfer, which holds the lock) */
    int32_t revert_shown, revert_enabled; /* "Revert Flight": parameters, FlightDriver.CanRevert */
    int32_t revert_to_launch;  /* its "Revert to Launch" option (PauseMenu.cs:473) */
    int32_t load_shown, has_quicksave;
    int32_t save_shown, save_enabled; /* save_enabled: QuickSaveLoad.QuickSaveClearToSave */
    int32_t main_menu_shown;
    int32_t clear_to_save;     /* ClearToSaveStatus, 0 = CLEAR */
    int32_t can_restart;       /* GameParameters.Flight.CanRestart */
    int32_t confirm_exit;      /* GameSettings.SHOW_EXIT_TO_MENU_CONFIRMATION */
    const char* title;         /* the game title box */
    const char* revert_age;    /* KSPUtil.PrintTime since the launch state */
    const char* exit_age;      /* KSPUtil.PrintTime since the last save of the current game */
} kspcore_pause_menu;
/* 1 in a flight scene, 0 otherwise. */
int kspcore_game_pause_menu(kspcore_sim* sim, kspcore_pause_menu* out);

/* HighLogic's scene events since the sim was made, one line each in firing order: "request:<scene>" (onGameSceneLoadRequested),
 * "switch:<from>><to>" (onGameSceneSwitchRequested), "loaded:<scene>" (onLevelWasLoaded), "gui:<scene>" (onLevelWasLoadedGUIReady).
 * Valid until the next call into the sim. */
const char* kspcore_game_scene_events(kspcore_sim* sim);

/* Localizer.Format(tag) or, with `arg` not NULL, Format(tag, arg) over the loaded game database. Valid until the next call. */
const char* kspcore_game_localize(const char* tag, const char* arg);
/* (Appended, WP-UE-46.) The date of universal time `ut` as KSP's screens print it: KSPUtil.PrintDateCompact(ut, true) (KSPUtil.cs:605,
 * the Kerbin or Earth calendar by the KERBIN_TIME setting). Valid until the next call. */
const char* kspcore_game_date(double ut);

/* ---- settings -------------------------------------------------------------------------------------------------------- */

/* GameSettings (settings.cfg, GameSettings.cs:1506 Awake / SetDefaultValues / SaveSettings). Names are the C# field names
 * ("MASTER_VOLUME", "CAMERA_FOV" ...). Values are strings in the cfg's own format. */
int kspcore_settings_load(const char* settings_cfg_path);
int kspcore_settings_save(const char* settings_cfg_path);
/* The value as text, NULL for an unknown name. */
const char* kspcore_settings_get(const char* name);
/* 1 if the name is a known setting and the text parsed. */
/* the UnityEngine.KeyCode numbers of a key binding by its GameSettings name ("THROTTLE_FULL"), 0 for none; 0 returned: no such
 * binding, or no game is up. For the keys a shell reads itself. */
int kspcore_settings_key_codes(const char* name, int32_t* primary, int32_t* secondary);
int kspcore_settings_set(const char* name, const char* value);

/* ---- missions (appended, WP-54e) ------------------------------------------------------------------------------------- */

/* The Making History mission system in the hosted game: MissionSystem (the ScenarioModule of every mission game,
 * MissionSystem.cs) is created by the flight scene's scenario runner, saved with the game and updated once per frame. A mission game
 * is saved and loaded with the ordinary calls; its save folder is "missions/<folder>" ("test_missions/<folder>" in test mode):
 * kspcore_game_save / kspcore_game_resume_flight / F5 / F9. It is left with kspcore_game_exit_to_main_menu.
 *
 * Mission folders hold persistent.mission (and Ships/VAB, Ships/SPH): */
#define KSPCORE_MISSION_STOCK 0 /* <game_root>/GameData/SquadExpansion/MakingHistory/Missions/<folder> */
#define KSPCORE_MISSION_USER 1  /* <saves_dir>/../Missions/<folder> (saves_dir is <root>/saves) */
#define KSPCORE_MISSION_BASE 3  /* <game_root>/GameData/Squad/Missions/<folder> */

/* The mission builder's "test" play (MissionEditorLogic.cs:909): no score is recorded, automatic checkpoints follow
 * the MISSION_TEST_AUTOMATIC_CHECKPOINTS setting. */
#define KSPCORE_MISSION_START_TEST 1

/* 1 = Making History counts as installed. Default: whether <game_root>/GameData/SquadExpansion/MakingHistory exists. */
int kspcore_mission_set_expansion_installed(kspcore_sim* sim, int installed);

/* The mission dialog's Play (MissionPlayDialog.cs:622): from the main menu; a running flight ends. Sets the mission's game up (or
 * resumes its save) and starts it, which queues the scene load (event KSPCORE_EVENT_SCENE_LOAD_REQUESTED). 1 on success. */
int kspcore_mission_start(kspcore_sim* sim, const char* folder, int type, int flags);

#define KSPCORE_MISSION_NOT_STARTED 0
#define KSPCORE_MISSION_RUNNING 1
#define KSPCORE_MISSION_SUCCEEDED 2
#define KSPCORE_MISSION_FAILED 3

typedef struct kspcore_mission_state {
    uint32_t struct_size;
    int32_t state; /* KSPCORE_MISSION_NOT_STARTED ... _FAILED */
    const char* title;
    const char* briefing;
    const char* active_node_id;
    const char* active_node_title;
    const char* active_node_description;
    int32_t score_enabled;
    int32_t objective_count;
    double score, max_score;
    /* what the end dialog shows (MissionEndDialog.cs:146-151); "" until the mission has ended */
    const char* end_message;
    const char* end_score_text;
    uint32_t end_serial; /* counts the times the end dialog was asked for */
    /* message dialogs (the briefing, dialog nodes): the oldest open one. The mission does not advance while the briefing is open. */
    int32_t dialog_count;
    const char* dialog_heading;
    const char* dialog_message;
    const char* dialog_button;
} kspcore_mission_state;

typedef struct kspcore_mission_objective {
    uint32_t struct_size;
    const char* node_id;
    const char* title;
    const char* description;
    int32_t reached; /* the node has been activated */
    int32_t active;  /* it is the active node */
    int32_t next;    /* it is one of the next objectives */
} kspcore_mission_objective;

/* 1 while a scene with a running mission is up, else 0 (kspcore_last_error). Strings are valid until the next call. */
int kspcore_mission_get_state(kspcore_sim* sim, kspcore_mission_state* out);
int kspcore_mission_get_objective(kspcore_sim* sim, int index, kspcore_mission_objective* out);
/* Mission.PrintObjectives (Mission.cs:1027): the objective tree as KSP prints it, rich text. "" without a mission. */
const char* kspcore_mission_objectives_text(kspcore_sim* sim);
/* Presses the button of the oldest open dialog. 1 on success. */
int kspcore_mission_close_dialog(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_GAME_H */
