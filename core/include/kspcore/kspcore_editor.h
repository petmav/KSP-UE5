/*
 * kspcore C ABI v2, domain header "editor": the VAB and the SPH (EditorDriver.cs, EditorLogic.cs, EditorPartList.cs, PartCategorizer.cs,
 * EngineersReport.cs, CrewAssignmentDialog.cs). WP-41a. The guide for a shell (what to do per frame, what to draw from which call) is
 * core/STATUS.md, section "WP-41a".
 *
 * Rules as in kspcore_game.h: failures return 0 / NULL and set kspcore_last_error; structs start with struct_size and only grow at the end;
 * UTF-8 strings. Pointers and strings handed out are core-owned and stay valid until the next kspcore_frame, kspcore_scene_loaded or
 * kspcore_sim_destroy, unless a call says otherwise.
 *
 * The scene is KSPCORE_SCENE_EDITOR. The editor has no celestial bodies: positions are Unity world metres of the editor building (left-handed,
 * y up, the building's floor at y = 0), rotations quaternions x, y, z, w.
 *
 * What the existing calls give in the editor:
 *   kspcore_snapshot        the parts of the ship, of the held part and of the parts lying about: `id` is the editor part id used below
 *                           (unique in the process), `vessel_id` 0, `model_id`, `position`, `rotation`; the node poses of their models
 *   kspcore_view_staging    the staging stack with the editor's delta-v (part ids as above)
 *   kspcore_view_screen_messages, the snapshot's events (sounds: KSPCORE_EVENT_SOUND_CUE, text = the clip field of EditorLogic:
 *                           attachClip, deletePartClip, partGrabClip, partReleaseClip, cannotPlaceClip, tweakGrabClip, tweakReleaseClip, reRootClip)
 *   kspcore_part_window, kspcore_part_resources   the part action window of an editor part
 *   kspcore_input_set_frame the mouse and every key binding of the editor (GameSettings.Editor_*), from kspcore_editor_set_camera's pose
 */
#ifndef KSPCORE_EDITOR_H
#define KSPCORE_EDITOR_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_EDITOR_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

/* EditorFacility */
#define KSPCORE_FACILITY_VAB 1
#define KSPCORE_FACILITY_SPH 2

/* ConstructionMode (the four tool buttons, keys 1-4) */
#define KSPCORE_EDITOR_MODE_PLACE 0
#define KSPCORE_EDITOR_MODE_OFFSET 1
#define KSPCORE_EDITOR_MODE_ROTATE 2
#define KSPCORE_EDITOR_MODE_ROOT 3

/* EditorScreen (the tabs) */
#define KSPCORE_EDITOR_SCREEN_PARTS 0
#define KSPCORE_EDITOR_SCREEN_ACTIONS 1
#define KSPCORE_EDITOR_SCREEN_CREW 2
#define KSPCORE_EDITOR_SCREEN_CARGO 3

/* ---- commands (kspcore_commands_submit), this domain's kinds start at 128 ---------------------------------------------------------- */

#define KSPCORE_CMD_EDITOR_PART_ICON 128    /* text: a part name: the click on its icon in the part list (spawns it, or drops the held one) */
#define KSPCORE_CMD_EDITOR_LIST_CLICK 129   /* the click on the part list's background: the held part is deleted */
#define KSPCORE_CMD_EDITOR_MODE 130         /* i0: KSPCORE_EDITOR_MODE_* (EditorToolsUI.SetMode) */
#define KSPCORE_CMD_EDITOR_SYMMETRY 131     /* i0: 0 left click (next count), 1 right click (previous), 2 middle click (radial <-> mirror) */
#define KSPCORE_CMD_EDITOR_SYMMETRY_SPACE 132 /* symmetry about the parent (Self) <-> about the vessel (World) */
#define KSPCORE_CMD_EDITOR_ANGLE_SNAP 133   /* the snap button */
#define KSPCORE_CMD_EDITOR_UNDO 134
#define KSPCORE_CMD_EDITOR_REDO 135
#define KSPCORE_CMD_EDITOR_SHIP_NAME 136    /* text: the ship name field */
#define KSPCORE_CMD_EDITOR_DESCRIPTION 137  /* text */
#define KSPCORE_CMD_EDITOR_FLAG 138         /* text: flag url (FlagBrowser) */
#define KSPCORE_CMD_EDITOR_SCREEN 139       /* i0: KSPCORE_EDITOR_SCREEN_* */
#define KSPCORE_CMD_EDITOR_LAUNCH_SITE 140  /* text: a launch site name of kspcore_editor_view.launch_sites (EditorDriver.setLaunchSite) */
#define KSPCORE_CMD_EDITOR_TEXT_FOCUS 141   /* i0: 1 while a text field of the shell has the keyboard: no editor key acts */
#define KSPCORE_CMD_EDITOR_STAGE_ADD 142    /* i0: stage number after which an empty stage is added (StageManager.AddStageAt) */
#define KSPCORE_CMD_EDITOR_STAGE_REMOVE 143 /* i0: an empty stage (StageManager.RemoveStageAt) */
#define KSPCORE_CMD_EDITOR_STAGE_MOVE_PART 144 /* i0: part id, i1: stage number: its stage icon is dropped on that stage */
#define KSPCORE_CMD_EDITOR_COM_MARKER 184  /* WP-57c: the centre of mass overlay button (needs a part) */

/* ---- scene ------------------------------------------------------------------------------------------------------------------------- */

#define KSPCORE_EDITOR_START_CLEAN 0      /* EditorDriver.StartupBehaviours */
#define KSPCORE_EDITOR_START_RESTORE 1    /* the ship the editor (or the last launch) left: ShipConstruction.ShipConfig */
#define KSPCORE_EDITOR_START_FILE 2       /* `craft_path` */
#define KSPCORE_EDITOR_START_BUILDING (-1) /* what the click on the building does: restore when the last ship is of this facility, else clean */

/* Leaves the space centre (or the main menu) for the editor: SpaceCenterBuilding's enterBuilding, EditorDriver.StartEditor / StartAndLoadVessel
 * (EditorDriver.cs:273, :265). Queues the EDITOR scene load; answer the event with kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR). */
int kspcore_editor_open(kspcore_sim* sim, int facility, int startup, const char* craft_path);
/* The flight's "Revert to VAB / SPH" (FlightDriver.RevertToPrelaunch, FlightDriver.cs:487). Queues the EDITOR scene load. */
int kspcore_editor_revert(kspcore_sim* sim);
/* 1 when the flight can be reverted to the editor (FlightDriver.CanRevertToPrelaunch) and to which facility. */
int kspcore_editor_can_revert(kspcore_sim* sim, int* facility);

/* EditorLogic.exitEditor (EditorLogic.cs:4639). `discard` 0: returns 2 and stays when there are unsaved changes (the shell asks: save, discard
 * or cancel); 1: leaves. Returns 1 when the scene load is queued: the space centre, or the main menu for a game that has no space centre. */
int kspcore_editor_exit(kspcore_sim* sim, int discard);
/* EditorLogic.NewShip. Return values as kspcore_editor_exit. */
int kspcore_editor_new_ship(kspcore_sim* sim, int discard);
/* EditorLogic.ShipToLoadSelected (EditorLogic.cs:4768) of the craft browser: replaces the ship, or with `merge` puts the craft in the hand. The
 * craft goes through the upgrade pipeline first. 1 on success. */
int kspcore_editor_load_craft(kspcore_sim* sim, const char* craft_path, int merge);
/* EditorLogic.saveShip: writes <saves>/<save>/Ships/<VAB|SPH>/<name>.craft. 2: a craft of that name exists and was not made by the last save
 * (the shell asks, then calls again with `overwrite` 1). 1: saved. */
int kspcore_editor_save(kspcore_sim* sim, int overwrite);
/* The file the last kspcore_editor_save wrote ("" before the first). */
const char* kspcore_editor_saved_path(kspcore_sim* sim);

typedef struct kspcore_craft_file {
    uint32_t struct_size;
    const char* path;
    const char* name;          /* `ship =` of the file */
    const char* description;
    int32_t part_count;
    int32_t stage_count;
    int32_t facility;          /* KSPCORE_FACILITY_* (`type =`) */
    uint8_t stock;             /* from <game root>/Ships, else the save's own */
    uint8_t compatible;        /* every part is known and unlocked */
    const char* error;         /* why not */
    /* WP-FIX-22 (CraftProfileInfo.cs:76, read from the file without loading a part; old part names count as their replacements) */
    float total_cost;          /* with resources and modules; unknown parts add nothing */
    float total_mass;          /* t */
    float size[3];             /* the file's `size =` (x, y height, z); 0 when it has none */
    uint8_t experimental;      /* has experimental parts */
    uint8_t can_load;          /* the editor's Load and Merge can be pressed (KSP: always; unknown parts then give "Loading Failed") */
    uint8_t can_launch;        /* the launch dialog's Launch can be pressed (VesselSpawnDialog.cs:1320): every part known and researched */
    const char* warning;       /* the craft browser row's message (CraftEntry.cs:336-360), "" without one, no rich text tags */
    const char* launch_warning;/* the launch dialog row's (VesselSpawnDialog.cs:1180-1203) */
    const char* details;       /* CraftProfileInfo.GetErrorMessage (:375): one line per missing part or module, "" without one */
} kspcore_craft_file;
/* The craft browser's list for a facility: the save's crafts, then the stock ones when the game allows them. Works in every scene with a game.
 * Valid until the next call. */
size_t kspcore_editor_crafts(kspcore_sim* sim, int facility, const kspcore_craft_file** out);

/* ---- per frame --------------------------------------------------------------------------------------------------------------------- */

/* The editor camera for the next kspcore_frame: every ray KSP casts is cast from it. `vertical_fov` in degrees; the screen size is the input
 * frame's. The ray starts on the near plane (Camera.ScreenPointToRay); near_clip 0: at the camera. */
int kspcore_editor_set_camera(kspcore_sim* sim, const double position[3], const float rotation[4], float vertical_fov, float near_clip);

/* Values the Unity editor scenes and prefabs hold and the decompiled code does not (core/STATUS.md "WP-41a" lists what stands in for them).
 * A field keeps the host's own value unless its bit is set in `mask`. */
#define KSPCORE_EDITOR_SCENE_BOUNDS 0x1u        /* EditorBounds.constructionBounds: outside it the held part does not follow the cursor */
#define KSPCORE_EDITOR_SCENE_SPAWN 0x2u         /* EditorBounds.rootPartSpawnPoint */
#define KSPCORE_EDITOR_SCENE_DRAG 0x4u          /* EditorLogic.dragSharpness, per second */
#define KSPCORE_EDITOR_SCENE_NODE_MARKER 0x8u   /* half size of the attach node marker mesh at scale 1 */
#define KSPCORE_EDITOR_SCENE_GIZMO 0x10u        /* gizmo handle distance and size, as fractions of the distance camera - gizmo */
typedef struct kspcore_editor_scene_values {
    uint32_t struct_size;
    uint32_t mask;
    float bounds_center[3], bounds_size[3];
    float spawn_point[3];
    float drag_sharpness;
    float node_marker_half_size;
    float gizmo_handle_distance, gizmo_handle_radius;
} kspcore_editor_scene_values;
/* Kept for the process: may be called before the scene starts. */
int kspcore_editor_set_scene_values(kspcore_sim* sim, const kspcore_editor_scene_values* values);

#define KSPCORE_EDITOR_PART_IN_SHIP 0x1u
#define KSPCORE_EDITOR_PART_ROOT 0x2u
#define KSPCORE_EDITOR_PART_HELD 0x4u          /* the part at the cursor, its children and its symmetry copies */
#define KSPCORE_EDITOR_PART_SELECTED 0x8u      /* EditorLogic.SelectedPart itself (the held part, or the one the gizmo works on) */
#define KSPCORE_EDITOR_PART_DETACHED 0x10u     /* lies about, not in the ship (Part.frozen): drawn translucent */
#define KSPCORE_EDITOR_PART_SYMMETRY_COPY 0x20u
#define KSPCORE_EDITOR_PART_ROOT_CANDIDATE 0x40u /* a click makes it the root (root tool) */
#define KSPCORE_EDITOR_PART_HOVERED 0x80u
#define KSPCORE_EDITOR_PART_FIXTURE_COLLIDER 0x100u /* its model is not readable: picked by its drag-cube box */

typedef struct kspcore_editor_part {
    uint32_t struct_size;
    uint32_t id;               /* = the snapshot part at the same index */
    uint32_t parent_id;        /* 0: none */
    uint32_t flags;            /* KSPCORE_EDITOR_PART_* */
    const char* name;          /* the part's name (kspcore_editor_part_info.name) */
    float highlight[4];        /* r, g, b, a of the part's highlighter; a = 0: none */
    float opacity;             /* the part's opacity (EditorLogic.highlightSelected: 0.6 attachable, 0.4 not; 1 otherwise) */
    int32_t stage;             /* Part.inverseStage */
    float mass;                /* t, with its resources */
    float cost;                /* funds, with its resources and module costs */
    uint32_t symmetry_count;   /* counterparts */
    int32_t variant;           /* ModulePartVariants' selected variant, -1 without variants */
} kspcore_editor_part;

#define KSPCORE_EDITOR_NODE_STACK 0
#define KSPCORE_EDITOR_NODE_SURFACE 1
#define KSPCORE_EDITOR_NODE_DOCK 2
/* The attach node markers (the green spheres): EditorLogicBase.displayAttachNodeIcons */
typedef struct kspcore_editor_node {
    uint32_t struct_size;
    uint32_t part_id;
    const char* node_id;       /* "top", "bottom", ... */
    int32_t kind;              /* KSPCORE_EDITOR_NODE_* */
    float position[3];
    float direction[3];        /* its local y axis */
    float scale;               /* localScale of the marker mesh: node radius x size factor (EditorLogicBase.cs:157) */
    float color[4];
} kspcore_editor_node;

#define KSPCORE_EDITOR_GIZMO_NONE 0
#define KSPCORE_EDITOR_GIZMO_OFFSET 1
#define KSPCORE_EDITOR_GIZMO_ROTATE 2
typedef struct kspcore_editor_gizmo_handle {
    uint32_t struct_size;
    int32_t axis;              /* offset: 0..5 = +x -x +y -y +z -z; rotate: 0..2 = the ring about x, y, z */
    float direction[3];        /* world: the arrow's direction, or the ring's axis */
    float position[3];         /* centre of the pickable arrow head; the ring's centre */
    float radius;              /* the pick radius of the arrow head; the ring's radius */
    uint8_t visible;           /* arrows facing away from the camera are hidden (GizmoOffset.LateUpdate) */
    uint8_t hovered;
    uint8_t dragged;
} kspcore_editor_gizmo_handle;

#define KSPCORE_EDITOR_SPACE_WORLD 0
#define KSPCORE_EDITOR_SPACE_SELF 1

typedef struct kspcore_editor_launch_site {
    uint32_t struct_size;
    const char* name;
    const char* title;
} kspcore_editor_launch_site;

typedef struct kspcore_editor_view {
    uint32_t struct_size;
    uint8_t valid;             /* the editor scene runs */
    int32_t facility;          /* KSPCORE_FACILITY_* */
    int32_t screen;            /* KSPCORE_EDITOR_SCREEN_* */
    int32_t mode;              /* KSPCORE_EDITOR_MODE_*: the tool button that is down */
    const char* state;         /* EditorLogic.fsm.currentStateName: st_podSelect, st_idle, st_place, st_offset_select, st_offset_tweak ... */

    const char* ship_name;
    const char* ship_description;
    const char* flag_url;
    uint32_t part_count;       /* parts of the ship */
    uint32_t root_id;
    uint32_t selected_id;      /* 0: none */
    uint32_t hovered_id;       /* the part under the mouse */

    /* the held part's attachment (EditorLogic.attachment) */
    uint8_t held;              /* a part is at the cursor (st_place) */
    uint8_t attach_possible;   /* a click attaches it */
    uint32_t attach_parent_id;
    int32_t attach_mode;       /* 0 stack, 1 surface (AttachModes) */

    int32_t symmetry_count;    /* parts placed at once, 1..8 (radial), 1..2 (mirror) */
    int32_t symmetry_method;   /* 0 radial, 1 mirror */
    int32_t symmetry_space;    /* KSPCORE_EDITOR_SPACE_* */
    uint8_t angle_snap;
    float snap_angle;          /* degrees, with the fine key considered */

    uint8_t can_undo, can_redo;
    int32_t undo_level, undo_count;
    uint8_t unsaved_changes;
    /* the buttons' interactable state */
    uint8_t can_save, can_launch, can_new, can_load, can_exit;

    double mass, mass_dry, mass_fuel, mass_limit;      /* t (limit: 1.8e308 = none) */
    double cost, cost_dry, cost_fuel;                  /* funds */
    double funds;                                      /* < 0: the game has no funding */
    int32_t part_limit;                                /* 2147483647 = none */
    float size[3], size_limit[3];                      /* m, x width, y height, z length */
    uint8_t limits_ok;                                 /* EngineersReport.allGood */

    uint32_t editor_part_count;
    const kspcore_editor_part* parts;                  /* one per snapshot part, same order */
    uint32_t node_count;
    const kspcore_editor_node* nodes;

    int32_t gizmo;             /* KSPCORE_EDITOR_GIZMO_* */
    int32_t gizmo_space;       /* KSPCORE_EDITOR_SPACE_* */
    float gizmo_position[3];
    float gizmo_rotation[4];
    uint32_t gizmo_handle_count;
    const kspcore_editor_gizmo_handle* gizmo_handles;

    const char* launch_site;
    uint32_t launch_site_count;
    const kspcore_editor_launch_site* launch_sites;

    /* EditorVesselOverlays' markers (computed for the ship and the held part when it is attachable) */
    uint8_t com_valid, cot_valid, col_valid;
    float com[3];
    float cot[3], cot_direction[3];
    float col[3], col_direction[3];

    float spawn_point[3];      /* where the root part appears: the camera's first target */
    uint8_t com_shown;         /* WP-57c: the centre of mass marker is on (KSPCORE_CMD_EDITOR_COM_MARKER) */
} kspcore_editor_view;
/* 1 in an editor scene (after its first frame), 0 otherwise. */
int kspcore_editor_get(kspcore_sim* sim, kspcore_editor_view* out);

/* ---- part list (PartCategorizer.cs, EditorPartList.cs, EditorPartIcon.cs) ---------------------------------------------------------- */

#define KSPCORE_EDITOR_GROUP_FUNCTION 0      /* "Filter by Function" */
#define KSPCORE_EDITOR_GROUP_PROFILE 1       /* "Filter by Cross-Section Profile" */
#define KSPCORE_EDITOR_GROUP_RESOURCE 2      /* "Filter by Resource" */
#define KSPCORE_EDITOR_GROUP_MANUFACTURER 3  /* "Filter by Manufacturer" */

typedef struct kspcore_editor_category {
    uint32_t struct_size;
    int32_t group;             /* KSPCORE_EDITOR_GROUP_* */
    int32_t index;             /* its place in the group */
    const char* name;          /* "Pods", "Fuel Tanks", ... ; the profile / resource / manufacturer */
    const char* title;         /* localised */
    const char* icon;          /* the icon's name in the game ("stockIcon_pods"); "" when the game derives it from a prefab */
    int32_t part_count;        /* parts it shows now */
} kspcore_editor_category;
/* The categories of a group in the game's order. Valid until the next call. */
size_t kspcore_editor_categories(kspcore_sim* sim, int group, const kspcore_editor_category** out);

#define KSPCORE_EDITOR_SORT_NAME 0
#define KSPCORE_EDITOR_SORT_MASS 1
#define KSPCORE_EDITOR_SORT_COST 2
#define KSPCORE_EDITOR_SORT_SIZE 3

typedef struct kspcore_editor_part_query {
    uint32_t struct_size;
    int32_t group;             /* KSPCORE_EDITOR_GROUP_*; -1: every part that has a category */
    int32_t category;          /* kspcore_editor_category.index */
    const char* search;        /* not empty: the search field; it replaces the category (PartCategorizer.SearchFilterResult) */
    int32_t sort;              /* KSPCORE_EDITOR_SORT_* */
    uint8_t descending;
} kspcore_editor_part_query;

typedef struct kspcore_editor_part_info {
    uint32_t struct_size;
    uint32_t model_id;         /* the snapshot's model id: the icon's model */
    const char* name;          /* for KSPCORE_CMD_EDITOR_PART_ICON */
    const char* title;
    const char* manufacturer;
    const char* description;
    const char* module_info;   /* PartLoader's module text */
    const char* tags;          /* what the search reads (cfg tags and the generated ones) */
    const char* tech_required;
    const char* bulkhead_profiles;
    int32_t category;          /* PartCategories */
    float cost;                /* with resources and module costs */
    float mass;                /* t, with resources */
    float mass_dry;
    int32_t crew_capacity;
    float max_temperature, crash_tolerance;
    int32_t amount_available;
    uint8_t surface_attach;    /* it can be attached by its surface node */
    uint8_t greyed;            /* the icon does not react (first part must be able to be the root, ...) */
    const char* greyed_reason;
    uint32_t resource_count;
    uint32_t first_resource;   /* range into kspcore_editor_part_resources */
} kspcore_editor_part_info;
typedef struct kspcore_editor_part_resource_info {
    uint32_t struct_size;
    const char* name;
    const char* title;
    double amount, max_amount;
} kspcore_editor_part_resource_info;
/* The parts the list shows for a query, in display order. `resources` may be NULL. Works in every scene with a game. Valid until the next
 * call. */
size_t kspcore_editor_parts(kspcore_sim* sim, const kspcore_editor_part_query* query, const kspcore_editor_part_info** out,
                            const kspcore_editor_part_resource_info** resources);

/* ---- crew (CrewAssignmentDialog.cs) ------------------------------------------------------------------------------------------------ */

typedef struct kspcore_editor_seat {
    uint32_t struct_size;
    uint32_t part_id;
    const char* part_title;
    int32_t seat;              /* index in the part */
    const char* kerbal;        /* "" = empty */
    const char* trait;
    uint8_t attached;          /* 0: the part is not in the ship ("[DETACHED]") */
} kspcore_editor_seat;
typedef struct kspcore_editor_kerbal {
    uint32_t struct_size;
    const char* name;
    const char* trait;
    int32_t experience_level;
    float courage, stupidity;
    uint8_t veteran;
    uint8_t female;
} kspcore_editor_kerbal;
/* Every seat of the ship's (and the held part's) manifest. */
size_t kspcore_editor_crew(kspcore_sim* sim, const kspcore_editor_seat** out);
/* The available kerbals that have no seat. */
size_t kspcore_editor_crew_available(kspcore_sim* sim, const kspcore_editor_kerbal** out);
/* Puts a kerbal into a seat (it leaves its old one; whoever sat there takes that place, BaseCrewAssignmentDialog's drop), "" or NULL empties it. */
int kspcore_editor_crew_assign(kspcore_sim* sim, uint32_t part_id, int seat, const char* kerbal);
/* The dialog's "Fill" / "Clear" / "Reset" buttons. */
#define KSPCORE_EDITOR_CREW_DEFAULT 0
#define KSPCORE_EDITOR_CREW_FILL 1
#define KSPCORE_EDITOR_CREW_CLEAR 2
int kspcore_editor_crew_action(kspcore_sim* sim, int action);

/* ---- engineer's report (EngineersReport.cs) ------------------------------------------------------------------------------------------ */

#define KSPCORE_CONCERN_NOTICE 0
#define KSPCORE_CONCERN_WARNING 1
#define KSPCORE_CONCERN_CRITICAL 2
typedef struct kspcore_editor_concern {
    uint32_t struct_size;
    const char* type;          /* the test's class name */
    int32_t severity;          /* KSPCORE_CONCERN_* */
    const char* title;
    const char* description;
    uint32_t part_count;
    const uint32_t* part_ids;  /* highlighted while the mouse is over the entry */
} kspcore_editor_concern;
/* The failed tests, in the report's order (it runs two frames after every change of the ship). */
size_t kspcore_editor_report(kspcore_sim* sim, const kspcore_editor_concern** out);

/* ---- launch ------------------------------------------------------------------------------------------------------------------------ */

typedef struct kspcore_editor_check {
    uint32_t struct_size;
    const char* type;          /* the failed test's class name */
    const char* title;
    const char* description;
    const char* proceed;       /* the text of the proceed button; NULL: the launch cannot go on */
    const char* abort;
} kspcore_editor_check;
/* EditorLogic.launchVessel(site) (EditorLogic.cs:4855): saves the auto-saved ship, assigns the crew, runs the stock pre-flight checks. `site` NULL
 * or "": the selected one. Returns 1: launching (the FLIGHT scene load is queued in the next frame), 2: a check asks (kspcore_editor_check_get,
 * then kspcore_editor_check_answer), 0: failed. */
int kspcore_editor_launch(kspcore_sim* sim, const char* site);
/* 1 while a check waits for an answer. */
int kspcore_editor_check_get(kspcore_sim* sim, kspcore_editor_check* out);
/* The dialog's answer; return values as kspcore_editor_launch (an abort returns 1). */
int kspcore_editor_check_answer(kspcore_sim* sim, int proceed);

/* ======== appended, WP-40d ================================================================================================================
 * Commands are applied in the next kspcore_frame; a refused one does nothing and is logged. Every list is valid until the next call of the
 * same function, the next kspcore_frame or scene load.
 */

/* ---- action groups (EditorActionGroups.cs): only on KSPCORE_EDITOR_SCREEN_ACTIONS, which needs kspcore_editor_action_panel.unlocked --- */

#define KSPCORE_CMD_EDITOR_ACTION_PART 170       /* i0: part id of the ship, 0: clear the selection; i1: 1 keeps the old one (modifier key) */
#define KSPCORE_CMD_EDITOR_ACTION_GROUP 171      /* i0: KSPCORE_ACTION_TYPE_*, i1: the group's flag (kspcore_editor_action_group.group) */
#define KSPCORE_CMD_EDITOR_ACTION_ADD 172        /* i0: part id (selected, or a counterpart), i1: module_index, text: name */
#define KSPCORE_CMD_EDITOR_ACTION_REMOVE 173     /* the same, of a row of the group's column */
#define KSPCORE_CMD_EDITOR_ACTION_RESET 174      /* i0: part id, 0: every selected part: back to the defaults (of the selected type) */
#define KSPCORE_CMD_EDITOR_ACTION_SET 175        /* i0: the action set 0..4 that the columns edit (> 0 needs `additional`) */
#define KSPCORE_CMD_EDITOR_ACTION_SET_OVERRIDE 176 /* i0: set 1..4, i1: 1 the set's groups replace the default set's */
#define KSPCORE_CMD_EDITOR_ACTION_SET_CONTROL 177  /* i0: set 1..4, i1: 1 the set overrides the selected control group (`control_offered`) */
#define KSPCORE_CMD_EDITOR_ACTION_SET_NAME 178   /* i0: set 1..4, text: its name, "" the default one */
#define KSPCORE_CMD_EDITOR_ACTION_ADDITIONAL 179 /* i0: the "additional action groups" switch */
#define KSPCORE_CMD_EDITOR_AXIS_OPTION 180       /* i0: part id, i1: module_index, text: axis name, d0: KSPCORE_AXIS_OPTION_*, d1: value */

#define KSPCORE_ACTION_TYPE_ACTION 0 /* EditorActionGroupType */
#define KSPCORE_ACTION_TYPE_AXIS 1

#define KSPCORE_AXIS_OPTION_INVERT 0      /* d1: 0 / 1 */
#define KSPCORE_AXIS_OPTION_INCREMENTAL 1 /* d1: 0 / 1 (not for the main throttle) */
#define KSPCORE_AXIS_OPTION_SPEED 2       /* d1: index into GameSettings.AXIS_INCREMENTAL_SPEED_MULTIPLIER_VALUES */

typedef struct kspcore_editor_action_group {
    uint32_t struct_size;
    int32_t type;          /* KSPCORE_ACTION_TYPE_* */
    int32_t group;         /* the KSPActionGroup / KSPAxisGroup flag */
    const char* name;      /* "Stage", "Custom01", "Pitch", ... */
    const char* title;     /* localised */
    uint8_t used;          /* something of the selected parts is in it (in the current set) */
    uint8_t selected;
} kspcore_editor_action_group;
/* The group list: the action groups, then the axis groups. */
size_t kspcore_editor_action_groups(kspcore_sim* sim, const kspcore_editor_action_group** out);

typedef struct kspcore_editor_action_panel {
    uint32_t struct_size;
    uint8_t unlocked;          /* the building's level allows action groups: the tab button exists */
    uint8_t additional;        /* GameSettings.ADDITIONAL_ACTION_GROUPS */
    uint8_t control_offered;   /* the selected group has the "override control" toggle in sets 1..4 */
    int32_t type, group, set;
    uint8_t override_default[4];   /* per set 1..4 */
    int32_t override_control[4];   /* per set: the control groups it overrides, of the selected type */
    const char* set_names[4];      /* the set's name, or the localised default one */
    uint32_t selected_count;
    const uint32_t* selected_ids;  /* the selected parts, without their counterparts */
} kspcore_editor_action_panel;
int kspcore_editor_action_panel_get(kspcore_sim* sim, kspcore_editor_action_panel* out);

#define KSPCORE_ACTION_ITEM_TITLE 0  /* a part's heading */
#define KSPCORE_ACTION_ITEM_ACTION 1
#define KSPCORE_ACTION_ITEM_AXIS 2
#define KSPCORE_ACTION_ITEM_RESET 3  /* "reset part" (part_id) / "reset all" (part_id 0) */
typedef struct kspcore_editor_action_item {
    uint32_t struct_size;
    int32_t kind;          /* KSPCORE_ACTION_ITEM_* */
    uint32_t part_id;
    int32_t module_index;  /* -1: the part itself */
    const char* name;      /* what the commands take */
    const char* label;     /* the part's title / the action's name, localised */
    int32_t groups;        /* the groups it is in, in the asked set */
    int32_t default_groups;
    uint8_t inverted, incremental; /* axes: for the selected group */
    float speed;                   /* axes: incrementalSpeedMultiplier (0: the setting's default) */
} kspcore_editor_action_item;
/* The middle column: the content of the selected group, in set `set` (0..4; 0 while `additional` is off). */
size_t kspcore_editor_group_actions(kspcore_sim* sim, int set, const kspcore_editor_action_item** out);
/* The right column: what of the selected parts is not in the selected group, with the reset rows. */
size_t kspcore_editor_part_actions(kspcore_sim* sim, const kspcore_editor_action_item** out);
/* Every action and axis of one part, whatever is selected (`groups` of the current set; no title, no reset rows). */
size_t kspcore_editor_actions_of_part(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_action_item** out);

/* ---- resource amounts, variants and switches of the part window ----------------------------------------------------------------------- */

/* i0: part id, i1: 0 the slider (d0 = its position 0..1, snaps to tenths) / 1 the number field (d0 = units), text: resource name. The rows
 * are kspcore_part_resources; the counterparts follow (also for KSPCORE_CMD_PART_RESOURCE_FLOW in the editor). No undo step. */
#define KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT 181
#define KSPCORE_CMD_EDITOR_VARIANT 182     /* i0: part id, i1: kspcore_editor_variant.index */
#define KSPCORE_CMD_EDITOR_PART_OPTION 183 /* i0: part id, i1: module_index, text: field name, d0: the option's index */

typedef struct kspcore_editor_variant {
    uint32_t struct_size;
    int32_t index;
    const char* name;
    const char* title;           /* localised */
    const char* primary_color;   /* "#rrggbb" of the selector's button */
    const char* secondary_color;
    float mass, cost;            /* what the variant adds */
    uint8_t selected;
} kspcore_editor_variant;
/* The selector of a part with ModulePartVariants; 0 when it has none or the window does not offer it. */
size_t kspcore_editor_part_variants(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_variant** out);

typedef struct kspcore_editor_part_option {
    uint32_t struct_size;
    int32_t module_index;
    const char* name;
    const char* label;      /* localised */
    int32_t index;
    uint32_t count;
    const char* options;    /* `count` localised names, one per line */
} kspcore_editor_part_option;
/* The buttons that step through named states (UI_Cycle): reaction wheel mode, parachute safety, engine plate nodes. */
size_t kspcore_editor_part_options(kspcore_sim* sim, uint32_t part_id, const kspcore_editor_part_option** out);

/* ---- subassemblies (SubassemblyDropZone.cs, EditorSubassemblyItem.cs, EditorPartList.cs:415) ------------------------------------------ */

/* The save's subassemblies with parts that are all known and unlocked, sorted by name then cost. Works in every scene with a game. */
size_t kspcore_editor_subassemblies(kspcore_sim* sim, const kspcore_craft_file** out);
/* Saves the branch of the selected (held) part under <saves>/<save>/Subassemblies. 2: the name exists (ask, then `overwrite` 1). */
int kspcore_editor_subassembly_save(kspcore_sim* sim, const char* name, const char* description, int overwrite);
/* A click on a list entry: it comes into the hand (the first part of an empty ship becomes its root). 2: a part is selected, and KSP
 * then offers to overwrite this entry with it (kspcore_editor_subassembly_save with its name and description, overwrite 1). */
int kspcore_editor_subassembly_load(kspcore_sim* sim, const char* path);
int kspcore_editor_subassembly_delete(kspcore_sim* sim, const char* path);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_EDITOR_H */
