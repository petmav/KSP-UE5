/*
 * kspcore C ABI v2, domain header "frame": the per-frame bridge (ue5/DESIGN.md 1.3, decisions D3, D6, D12). WP-UE-02.
 *
 * One call sequence per rendered frame, on the game thread, before cameras and rendering:
 *
 *     kspcore_input_set_frame(sim, &input)      keys, mouse, axes, text, focus (Unity KeyCode numbers)
 *     kspcore_commands_submit(sim, cmds, n)     UI-originated actions, applied at the start of this frame's Update phase
 *     kspcore_frame(sim, dt_real)               core's PlayerLoop.Frame: n fixed steps (Time.fixedDeltaTime x warp, at most
 *                                               maximumDeltaTime per frame), then Update (commands), coroutines, LateUpdate
 *     snap = kspcore_snapshot(sim)              immutable view of the frame just run
 *
 * Snapshot rules:
 *   - Every position is a double RELATIVE TO THE CENTRE OF THE DOMINANT BODY (core's world position minus
 *     CelestialBody.position). That is invariant under core's own floating-origin rebases; the shell keeps its own render anchor.
 *   - The axes are core's world axes: Unity's left-handed Y-up axes, body-fixed while `frame_kind` is KSPCORE_FRAME_ROTATING and
 *     inertial otherwise. A frame change (rotating <-> inertial, SOI change) is an event carrying the old-to-new transform.
 *   - Rotations are quaternions (x, y, z, w) of Unity's convention.
 *   - Every array and `const char*` in the snapshot is owned by core and valid until the next kspcore_frame / kspcore_sim_destroy.
 *   - No callback from core into the shell happens during kspcore_frame.
 *
 * Every struct has a leading `uint32_t struct_size` (set by the producer to sizeof of its version); a consumer written against an
 * older header reads the fields it knows. Fields are only ever appended. Slots marked "reserved" are present and zero until the
 * package that owns them lands (view-models: WP-UE-04, model handles: WP-UE-05, FX: WP-UE-16; the camera block is WP-UE-03's, filled).
 */
#ifndef KSPCORE_FRAME_H
#define KSPCORE_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_FRAME_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

/* ---- input (D12: KSP's own bindings drive input; the shell reports raw device state) -------------------------------------- */

/* Mouse buttons: bit 0 left, bit 1 right, bit 2 middle, bits 3.. further buttons (Input.GetMouseButton index = bit index). */
typedef struct kspcore_axis_value {
    const char* name; /* Unity input-manager axis name: "Mouse X", "Mouse Y", "Mouse ScrollWheel", "Joystick1 Axis 1" ... */
    float value;
} kspcore_axis_value;

typedef struct kspcore_input_frame {
    uint32_t struct_size;
    /* UnityEngine.KeyCode numbers (326 values; mouse buttons and joystick buttons are KeyCodes too). */
    const int32_t* keys_down; /* went down since the last frame (Input.GetKeyDown) */
    uint32_t keys_down_count;
    const int32_t* keys_up; /* went up since the last frame (Input.GetKeyUp) */
    uint32_t keys_up_count;
    const int32_t* keys_held; /* currently down (Input.GetKey) */
    uint32_t keys_held_count;
    const kspcore_axis_value* axes; /* Input.GetAxis(name); an axis not listed reads 0 */
    uint32_t axis_count;
    double mouse_position[2]; /* pixels, origin bottom-left as Unity (Input.mousePosition) */
    float mouse_delta[2];
    uint32_t mouse_buttons_held;
    uint32_t mouse_buttons_down;
    uint32_t mouse_buttons_up;
    float mouse_wheel;
    const char* text_utf8; /* characters typed this frame (Input.inputString), NULL or "" for none */
    int32_t screen_width;
    int32_t screen_height;
    int32_t has_focus;      /* Application focus (FlightInputHandler.OnApplicationFocus) */
    /* The pointer is over shell UI (EventSystem.current.IsPointerOverGameObject()). As in KSP it only keeps the mouse wheel and the map's
     * double click away from the cameras (FlightCamera.cs:587, PlanetariumCamera.cs:212); keys and flight controls are not locked. */
    int32_t ui_hover_lock;
    float real_time_since_startup; /* Time.realtimeSinceStartup */
} kspcore_input_frame;

/* Stores the input for the next kspcore_frame. The pointers need only live until this call returns (core copies). 1 on success. */
int kspcore_input_set_frame(kspcore_sim* sim, const kspcore_input_frame* input);

/* ---- commands (UI actions; most controls are keys through the input device) ----------------------------------------------- */

#define KSPCORE_CMD_STAGE 1               /* StageManager.ActivateNextStage */
#define KSPCORE_CMD_SAS_ENABLE 2          /* i0: 0 off, 1 on (VesselAutopilot.SetMode / Enable) */
#define KSPCORE_CMD_SAS_MODE 3            /* i0: VesselAutopilot.AutopilotMode (0 StabilityAssist .. 9 Maneuver) */
#define KSPCORE_CMD_THROTTLE 4            /* d0: 0..1 (FlightInputHandler.state.mainThrottle) */
#define KSPCORE_CMD_TIME_WARP_INDEX 5     /* i0: rate index, i1: 0 = on-rails (high) / 1 = physics (low) mode */
#define KSPCORE_CMD_ACTION_GROUP 6        /* i0: KSPActionGroup bit value to toggle */
#define KSPCORE_CMD_SET_ACTIVE_VESSEL 7   /* i0: vessel id of the snapshot. KSP's "Switch To" of the map (FocusObject.cs:46): refused with a
                                             SCREEN_MESSAGE as FlightGlobals.SetActiveVessel refuses; an unloaded vessel restarts the flight
                                             scene (SCENE_LOAD_REQUESTED). The [ and ] keys of the input frame are read by core. */
#define KSPCORE_CMD_PART_RESOURCE_FLOW 15 /* i0: part id, text: resource name, i1: 0 closed / 1 open. The flow toggle of the part window
                                           * (UIPartActionResource.cs:96-108); nothing happens without that button or while TWEAKABLES_ANYCONTROL
                                           * is locked. Symmetry counterparts keep their own setting, as in KSP. */
#define KSPCORE_CMD_MAP_VIEW 8            /* i0: 1 enter, 0 leave (MapView.EnterMapView / ExitMapView; the cameras switch, WP-UE-03) */
#define KSPCORE_CMD_QUICKSAVE 9
#define KSPCORE_CMD_QUICKLOAD 10
#define KSPCORE_CMD_REVERT_TO_LAUNCH 11
#define KSPCORE_CMD_LOAD_SCENE 12         /* i0: GameScenes (quit to the main menu, space centre ...) */
#define KSPCORE_CMD_PAUSE 13              /* i0: 1 pause, 0 resume (FlightDriver.SetPause) */
#define KSPCORE_CMD_PART_EVENT 14         /* i0: part id, text: event name (Part Action Window buttons, kspcore_part_window), i1: the item's
                                             module_index + 1, or 0 for the first module that shows the event */

#define KSPCORE_CMD_RECOVER_VESSEL 16     /* "Recover" on the altimeter (AltimeterSliderButtons.cs:190, VesselRetrieval.cs:51): the active
                                             vessel, landed or splashed on the home world and clear to save. Saves "persistent" and
                                             requests the space center scene, which recovers it a few frames after it has loaded. */
#define KSPCORE_CMD_EXIT_TO_SPACE_CENTER 17 /* PauseMenu "Space Center" (PauseMenu.cs:268, :717): saves "persistent" and requests the
                                             space center; nothing while the game is not clear to save. A plain LOAD_SCENE does not save. */

typedef struct kspcore_command {
    uint32_t struct_size;
    int32_t kind; /* KSPCORE_CMD_* */
    int32_t i0;
    int32_t i1;
    double d0;
    double d1;
    const char* text; /* NULL when unused; copied by kspcore_commands_submit */
} kspcore_command;

/* Queues `count` commands; they are applied in order at the start of the next frame's Update phase. Returns the number queued. */
size_t kspcore_commands_submit(kspcore_sim* sim, const kspcore_command* commands, size_t count);

/* ---- the frame ------------------------------------------------------------------------------------------------------------ */

/* core's PlayerLoop.Frame (WP-00). `dt_real` = the frame's real delta in seconds (converted to the float Time.deltaTime inside).
 * Core owns the fixed-step accumulator and all of Time.*; the shell never steps physics. 1 on success, 0 on failure
 * (kspcore_last_error). Does nothing (returns 1) while no scene is running. */
int kspcore_frame(kspcore_sim* sim, double dt_real);

/* ---- snapshot ------------------------------------------------------------------------------------------------------------- */

#define KSPCORE_FRAME_ROTATING 0 /* world axes body-fixed (below the rotating-frame threshold) */
#define KSPCORE_FRAME_INERTIAL 1

typedef struct kspcore_frame_state {
    uint32_t struct_size;
    double ut;                    /* Planetarium.GetUniversalTime */
    uint64_t frame_count;         /* kspcore_frame calls since the scene started */
    uint64_t fixed_steps;         /* fixed steps run since the scene started */
    uint32_t fixed_steps_last;    /* fixed steps of the last frame (0, 1 or 2) */
    float warp_rate;              /* TimeWarp.CurrentRate */
    int32_t warp_index;           /* TimeWarp.CurrentRateIndex */
    int32_t warp_mode;            /* 0 = rails (high), 1 = physics (low) */
    int32_t paused;               /* FlightDriver.Pause */
    int32_t scene;                /* GameScenes of core's HighLogic.LoadedScene */
    int32_t frame_kind;           /* KSPCORE_FRAME_* */
    int32_t dominant_body_id;     /* CelestialBody.flightGlobalsIndex of the bubble's dominant body, -1 without a flight scene */
    uint32_t frame_change_serial; /* increments at every frame change event */
    int32_t active_vessel_id;     /* vessel id of the active vessel, 0 when none */
    float fixed_delta_time;       /* Time.fixedDeltaTime of the last frame */
    float reserved0;
} kspcore_frame_state;

#define KSPCORE_BODY_PQS_ACTIVE 1
#define KSPCORE_BODY_SCALED_VISIBLE 2
#define KSPCORE_BODY_DOMINANT 4

typedef struct kspcore_body_state {
    uint32_t struct_size;
    int32_t id;          /* CelestialBody.flightGlobalsIndex */
    const char* name;
    uint32_t flags;      /* KSPCORE_BODY_* */
    float planet_fade;   /* kspcore_pqs_planet_fade of the body's sphere (1 = scaled version fully faded in), 1 without a sphere */
    double position[3];  /* relative to the dominant body's centre (0 for the dominant body) */
    double rotation[4];  /* the body's rotation in core's world axes (x, y, z, w) */
    double radius;
} kspcore_body_state;

typedef struct kspcore_sun_state {
    uint32_t struct_size;
    double direction[3];              /* unit vector from the dominant body's centre to the sun, core's world axes */
    double planetarium_rotation[4];   /* Planetarium.Rotation: the skybox turns with it in the rotating frame (x, y, z, w) */
    float color[4];                   /* reserved: zero (the sun light colour is shell material data, not core state) */
} kspcore_sun_state;

#define KSPCORE_VESSEL_LOADED 1
#define KSPCORE_VESSEL_PACKED 2
#define KSPCORE_VESSEL_ACTIVE 4
#define KSPCORE_VESSEL_LANDED 8
#define KSPCORE_VESSEL_SPLASHED 16

/* VesselType (Vessel.vesselType), appended (WP-UE-04d): what the map's and the target's icon is chosen by */
#define KSPCORE_VESSELTYPE_DEBRIS 0
#define KSPCORE_VESSELTYPE_SPACE_OBJECT 1
#define KSPCORE_VESSELTYPE_UNKNOWN 2
#define KSPCORE_VESSELTYPE_PROBE 3
#define KSPCORE_VESSELTYPE_RELAY 4
#define KSPCORE_VESSELTYPE_ROVER 5
#define KSPCORE_VESSELTYPE_LANDER 6
#define KSPCORE_VESSELTYPE_SHIP 7
#define KSPCORE_VESSELTYPE_PLANE 8
#define KSPCORE_VESSELTYPE_STATION 9
#define KSPCORE_VESSELTYPE_BASE 10
#define KSPCORE_VESSELTYPE_EVA 11
#define KSPCORE_VESSELTYPE_FLAG 12
#define KSPCORE_VESSELTYPE_DEPLOYED_SCIENCE_CONTROLLER 13
#define KSPCORE_VESSELTYPE_DEPLOYED_SCIENCE_PART 14
#define KSPCORE_VESSELTYPE_DROPPED_PART 15
#define KSPCORE_VESSELTYPE_DEPLOYED_GROUND_PART 16

typedef struct kspcore_vessel_state {
    uint32_t struct_size;
    int32_t id;          /* Vessel.persistentId reinterpreted (stable across frames and quicksave / quickload) */
    const char* name;
    uint32_t flags;      /* KSPCORE_VESSEL_* */
    int32_t situation;   /* Vessel.Situations (LANDED 1, SPLASHED 2, PRELAUNCH 4, FLYING 8, SUB_ORBITAL 16, ORBITING 32, ESCAPING 64, DOCKED 128) */
    double com[3];       /* Vessel.CoMD relative to the dominant body */
    double root_position[3];
    float root_rotation[4];
    uint32_t first_part; /* index into parts[] of the vessel's first part */
    uint32_t part_count; /* parts[first_part .. first_part + part_count) belong to this vessel (loaded vessels only) */
    /* Appended after the header freeze (additive, WP-UE-02): the flight quantities the C10 parity gate and the HUD read; 0 for a vessel
     * without a FlightIntegrator (not loaded). */
    double altitude;       /* the root part's altitude above sea level: |root_position| - radius of the dominant body */
    float surface_speed;   /* FlightIntegrator atm.spd (m/s, relative to the rotating atmosphere) */
    float mach;            /* FlightIntegrator atm.mach */
    float vertical_speed;  /* Vessel.verticalSpeed (m/s) */
    float reserved1;
    int32_t vessel_type;   /* KSPCORE_VESSELTYPE_*, appended (WP-UE-04d) */
    int32_t reserved2;
} kspcore_vessel_state;

typedef struct kspcore_part_state {
    uint32_t struct_size;
    uint32_t id;          /* Part.flightID, the save's PART "uid" (stable across save and load) */
    int32_t vessel_id;
    uint32_t model_id;    /* kspcore_game_model_name(model_id) = the part's AvailablePart name; WP-UE-05 keys model handles by it */
    uint32_t flags;       /* bit 0: dead */
    double position[3];   /* relative to the dominant body's centre (the part transform's position) */
    float rotation[4];
    /* WP-UE-10d: the colours KSP's part shaders add, in KSP's gamma space, rgba. All zero outside flight. */
    float highlight[4];   /* _RimColor: the temperature gauge's edge highlight of an overheating part of the active vessel (else zero) */
    float thermal_glow;   /* the alpha of temperature_color: how strong the heat glow is */
    float reserved0;
    float temperature_color[4]; /* _TemperatureColor: PhysicsGlobals.GetBlackBodyRadiation of the skin temperature */
    float highlight_falloff;    /* _RimFalloff of the highlight; 0: not highlighted, the material's own value */
    float reserved2;
} kspcore_part_state;

/* The model state of the loaded parts (WP-UE-10): the transforms of a part's model whose state differs from the part type's default,
 * which is the rig of kspcore_game_part_rig_node(model_id, ...) with every node active. Rules:
 *   - The list is complete every frame. A node that is not in it is at its default pose and visible; so a node that left the list
 *     since the last frame goes back to the default. A part in its default state has no entry at all.
 *   - Entries are grouped by part (in the order of `parts`) and ascending by node inside a part.
 *   - `local_position` / `local_rotation` are the node's local transform (Unity's localPosition / localRotation: relative to the rig
 *     parent, node 0 relative to the part transform), ready to replace the default ones. The poses of the nodes below follow from the
 *     hierarchy: a child of a moved node is only listed when its own local transform changed too.
 *   - KSPCORE_NODE_HIDDEN: do not draw this node's own meshes. Every hidden node is listed, also the ones that are hidden because a
 *     GameObject above them is inactive, so the shell needs no walk up the tree. The transform is still valid (a visible effect may
 *     hang on it in KSP only when the object is active: nothing below a hidden node is ever visible).
 *   - KSPCORE_NODE_SCALED / KSPCORE_NODE_REPARENTED: the entry has a kspcore_node_detail (kspcore_node_details below) with the local
 *     scale, and the part the transform rides on now (an engine shroud belongs to the part below it once the vessel is in flight).
 * `node` holds the rig node number in its low 24 bits and the flags in the high 8. It lies in what was the struct's tail padding:
 * the size and the offsets of the older fields are unchanged. `node_name` is the rig node's name (not unique: use `node`). */
#define KSPCORE_NODE_HIDDEN 0x01000000u
#define KSPCORE_NODE_SCALED 0x02000000u
#define KSPCORE_NODE_REPARENTED 0x04000000u
#define KSPCORE_NODE_INDEX(node) ((int32_t)((node) & 0x00ffffffu))
typedef struct kspcore_node_pose {
    uint32_t struct_size;
    uint32_t part_id;
    const char* node_name;
    float local_position[3];
    float local_rotation[4];
    uint32_t node; /* KSPCORE_NODE_INDEX | KSPCORE_NODE_* */
} kspcore_node_pose;

/* The rest of a node's state, for the few entries that have the SCALED or the REPARENTED flag. In the order of `nodes`: a consumer that
 * walks `nodes` takes the next detail whenever one of the two flags is set. */
typedef struct kspcore_node_detail {
    uint32_t struct_size;
    uint32_t pose_index;     /* index into kspcore_snapshot_view.nodes */
    float local_scale[3];    /* Unity's localScale (the default scale when only REPARENTED is set) */
    uint32_t parent_part_id; /* REPARENTED: the pose is relative to the transform of this part (kspcore_part_state.id); else 0 */
} kspcore_node_detail;

/* Sparse FX parameter (engine power, throttle-driven scale / volume / pitch). Reserved until WP-UE-16: fx_count is 0 now. */
typedef struct kspcore_fx_param {
    uint32_t struct_size;
    uint32_t part_id;
    const char* name;
    float value;
} kspcore_fx_param;

/* Terrain changes of one sphere since the last frame. `added` quads are new or rebuilt (a rebuilt quad has the same id and a new
 * `build_serial`); positions are floats relative to the quad's double origin (body-fixed sphere axes). */
typedef struct kspcore_terrain_quad {
    kspcore_pqs_quad quad;     /* kspcore_c.h; pointers valid until the next kspcore_frame */
    uint32_t build_serial;
    int32_t body_id;
} kspcore_terrain_quad;

typedef struct kspcore_terrain_removed {
    int32_t body_id;
    int32_t quad_id;
} kspcore_terrain_removed;

/* WP-UE-11c: the ocean surface of the dominant body, the child sphere of its PQS (KerbinOcean, EveOcean, LaytheOcean). Same rules as the
 * snapshot's terrain quads, but the ids are the ocean sphere's own. `planet_opacity` is the _PlanetOpacity its material gets from
 * PQSMod_CelestialBodyTransform.secondaryFades (0 = the ocean is opaque, 1 = the scaled planet has taken over:
 * draw nothing then, quads of the far side may still be listed). `present` = 0 without
 * <extraction_root>/pqs/ocean_spheres.json, on a body without ocean and outside flight; the removed quads are then still listed. */
typedef struct kspcore_ocean_view {
    uint32_t struct_size;
    int32_t present;
    int32_t body_id;
    int32_t active;        /* PQS.isActive of the ocean sphere */
    float planet_opacity;
    double radius;
    const kspcore_terrain_quad* quads_added;
    uint32_t quads_added_count;
    const kspcore_terrain_removed* quads_removed;
    uint32_t quads_removed_count;
} kspcore_ocean_view;

/* Camera pose and mode (WP-UE-03: FlightCamera, PlanetariumCamera; the full rules are in kspcore_camera.h). `valid` = 1 while a flight
 * scene runs. */
typedef struct kspcore_camera_state {
    uint32_t struct_size;
    int32_t valid;
    int32_t mode;           /* KSPCORE_CAMERA_MODE_* (FlightCamera.Modes) */
    double position[3];     /* the flight camera, relative to the dominant body's centre */
    double rotation[4];
    float field_of_view;    /* degrees */
    float near_clip;        /* "Camera 00".nearClipPlane */
    int32_t map_valid;      /* 1 while the map is shown (CameraManager.CameraMode.Map) */
    double map_position[3]; /* the map camera in scaled units (metres / 6000), relative to the dominant body's scaled position */
    double map_rotation[4];
} kspcore_camera_state;

/* Events of the frame (since the previous kspcore_frame). a / b / id / d are the payload named per kind. */
#define KSPCORE_EVENT_SCENE_LOAD_REQUESTED 1 /* a = GameScenes requested (HighLogic.LoadScene: shell builds, then kspcore_scene_loaded) */
#define KSPCORE_EVENT_VESSEL_CREATED 2       /* id = vessel id */
#define KSPCORE_EVENT_VESSEL_DESTROYED 3     /* id = vessel id */
#define KSPCORE_EVENT_VESSEL_SWITCHED 4      /* id = new active vessel id, a = previous vessel id */
#define KSPCORE_EVENT_PART_DIED 5            /* id = part id, a = vessel id (FX, audio) */
#define KSPCORE_EVENT_PART_EXPLODED 6        /* id = part id, a = vessel id, d[0..2] = position relative to the dominant body */
#define KSPCORE_EVENT_STRUCTURE_CHANGED 7    /* id = vessel id: its parts differ from the last snapshot's (decouple, dock, part lost) */
#define KSPCORE_EVENT_FRAME_CHANGE 8         /* a = old kind, b = new kind, d[0..2] = old-to-new origin offset, d[3..6] = rotation (x y z w) */
#define KSPCORE_EVENT_FLOATING_ORIGIN_REBASE 9 /* informational, d[0..2] = the offset core moved its world by */
#define KSPCORE_EVENT_SCREEN_MESSAGE 10      /* text, d[0] = duration seconds, a = position (ScreenMessageStyle) */
                                             /* b != 0 (WP-UE-04d): a message object KSP posts again and again; it replaces the
                                              * earlier message with the same b (1 TimeWarp's rate / refusal line, 2 "warp to",
                                              * 3 to 5 an antenna's status, progress and error) */
#define KSPCORE_EVENT_SOUND_CUE 11           /* text = cue name, id = part id (0: none), d[0] = volume. Only the sounds of the UI: the parts'
                                                own sounds are kspcore_fx.h's. Cues: "nextStageClip", "cannotSeparateClip" (StageManager.cs) */
#define KSPCORE_EVENT_SCENE_LOADED 12        /* a = GameScenes core finished starting */

typedef struct kspcore_event {
    uint32_t struct_size;
    int32_t kind; /* KSPCORE_EVENT_* */
    int32_t a;
    int32_t b;
    int32_t id;
    double d[7];
    const char* text; /* NULL when unused */
} kspcore_event;

typedef struct kspcore_snapshot_view {
    uint32_t struct_size;
    kspcore_frame_state frame;
    kspcore_sun_state sun;
    kspcore_camera_state camera;
    const kspcore_body_state* bodies;
    uint32_t body_count;
    const kspcore_vessel_state* vessels;
    uint32_t vessel_count;
    const kspcore_part_state* parts;
    uint32_t part_count;
    const kspcore_node_pose* nodes;
    uint32_t node_count;
    const kspcore_fx_param* fx;
    uint32_t fx_count;
    const kspcore_terrain_quad* quads_added;
    uint32_t quads_added_count;
    const kspcore_terrain_removed* quads_removed;
    uint32_t quads_removed_count;
    const kspcore_event* events;
    uint32_t event_count;
} kspcore_snapshot_view;

/* The snapshot of the frame just run (the state before the first frame when no frame ran). NULL without a sim. Not a copy: valid
 * until the next kspcore_frame. */
const kspcore_snapshot_view* kspcore_snapshot(kspcore_sim* sim);

/* The ocean of the current snapshot (NULL without a sim). Same life time as the snapshot. */
const kspcore_ocean_view* kspcore_ocean(kspcore_sim* sim);

/* The kspcore_node_detail list of the current snapshot: returns the count and sets `*out` (NULL when there is none). Same life time as
 * the snapshot. */
size_t kspcore_node_details(kspcore_sim* sim, const kspcore_node_detail** out);

/* State hash for the parity gates (DESIGN 1.5): FNV-1a 64 over the bytes of the snapshot's frame (ut, frame_count, fixed_steps),
 * then every body (id, position, rotation), vessel (flags, situation, com, root pose) and part (model_id, position, rotation) in list
 * order. Vessel and part ids, pointers, names and quad / event data are not hashed (ids come from process-wide counters that differ
 * between two sims of one process). The shell and the headless ctest compute it the same way. [doc corrected after the freeze: the first
 * text listed the ids; see core/PROGRESS-wpue02.md] */
uint64_t kspcore_snapshot_hash(const kspcore_snapshot_view* snapshot);

/* ---- debug view (appended, WP-UE-07) -------------------------------------------------------------------------------------- */

/* The collider proxies of a loaded part as the physics bubble builds them (the part's own .mu colliders, or the box of its first drag
 * cube where no model is readable), in PART space: the snapshot part's position / rotation place them. The shell draws them until part
 * rendering exists and as a debug overlay afterwards. Reading them does not change the simulation state. */
#define KSPCORE_COLLIDER_BOX 0
#define KSPCORE_COLLIDER_SPHERE 1
#define KSPCORE_COLLIDER_CAPSULE 2     /* the cylinder runs along the collider frame's Y axis */
#define KSPCORE_COLLIDER_CONVEX_HULL 3

typedef struct kspcore_collider_proxy {
    uint32_t struct_size;
    int32_t kind;              /* KSPCORE_COLLIDER_* */
    float center[3];           /* origin of the collider frame in part space */
    float rotation[4];         /* rotation of the collider frame in part space (x, y, z, w) */
    float half_extents[3];     /* box */
    float radius;              /* sphere, capsule */
    float half_height;         /* capsule: half length of the cylinder part */
    uint32_t hull_point_count; /* convex hull */
    const float* hull_points;  /* 3 floats per point, collider frame; valid until the next call for the same part or the end of the scene */
} kspcore_collider_proxy;

/* Writes at most `capacity` proxies of the part with the snapshot id `part_id` and returns how many the part has (capacity 0 sizes the
 * buffer). 0 for an unknown or unloaded part and outside a flight scene. */
size_t kspcore_part_collider_proxies(kspcore_sim* sim, uint32_t part_id, kspcore_collider_proxy* out, size_t capacity);

/* ---- the part action window (view data only) ------------------------------------------------------------------------------ */

#define KSPCORE_PART_ITEM_EVENT 1 /* a button: press it with KSPCORE_CMD_PART_EVENT */
#define KSPCORE_PART_ITEM_FIELD 2 /* a value */

#define KSPCORE_PART_ITEM_GROUP_COLLAPSED 1u /* the group starts collapsed */

typedef struct kspcore_part_window_item {
    uint32_t struct_size;
    int32_t kind;         /* KSPCORE_PART_ITEM_* */
    int32_t module_index; /* index in the part's module list */
    uint32_t flags;       /* KSPCORE_PART_ITEM_GROUP_COLLAPSED */
    const char* module_name;
    const char* name;          /* KSPField / KSPEvent name */
    const char* gui_name;      /* localised */
    const char* group_name;    /* "" without a group */
    const char* group_title;   /* the group's localised title */
    const char* value_text;    /* fields: the value formatted as the window shows it, with its units; "" for events */
    const char* control;       /* "Button" for events, else KSP's UI_Control class ("UI_Label", "UI_Toggle", "UI_FloatRange", ...) */
} kspcore_part_window_item;

/* What KSP's flight window of the part with the snapshot id `part_id` lists now (UIPartActionWindow: the modules' fields, then their
 * events, under KSP's activity, range, control and lock rules). Writes at most `capacity` items, each with struct_size set by the library,
 * and returns how many there are (capacity 0 sizes the buffer). The strings are valid until the next call of this function or the end of
 * the scene. 0 for an unknown or unloaded part and outside a flight or editor scene (in the editor, WP-41a: the ids of kspcore_editor.h and
 * the editor's rules, UI_Scene.Editor). */
size_t kspcore_part_window(kspcore_sim* sim, uint32_t part_id, kspcore_part_window_item* out, size_t capacity);

/* ---- the part action window's resource rows (appended, WP-UE-02e) --------------------------------------------------------- */

#define KSPCORE_PART_RESOURCE_FLOW_ON 1u     /* PartResource.flowState */
#define KSPCORE_PART_RESOURCE_FLOW_BUTTON 2u /* the row has the flow toggle: KSPCORE_CMD_PART_RESOURCE_FLOW */

typedef struct kspcore_part_resource {
    uint32_t struct_size;
    int32_t resource_id; /* PartResourceDefinition.id */
    uint32_t flags;      /* KSPCORE_PART_RESOURCE_* */
    double amount, max_amount;
    const char* name;  /* the RESOURCE_DEFINITION name, what the command takes */
    const char* title; /* its localised display name */
} kspcore_part_resource;

/* The resource rows of the flight window of the part with the snapshot id `part_id`, in the part's resource order: a part of the active
 * vessel only, its visible resources with a non-zero maximum (UIPartActionWindow.cs:1025-1044). Same buffer protocol, string lifetime
 * and refusals as kspcore_part_window. */
size_t kspcore_part_resources(kspcore_sim* sim, uint32_t part_id, kspcore_part_resource* out, size_t capacity);

/* ---- the part action window's title and labels (appended, WP-UE-04d) ------------------------------------------------------ */

/* The localised title of the part with the snapshot id `part_id` (AvailablePart.title), which heads its window. "" for an unknown or
 * unloaded part and outside a flight or editor scene. Valid until the next call. */
const char* kspcore_part_title(kspcore_sim* sim, uint32_t part_id);

/* The label of a resource row when its title does not fit (UIPartActionResource.cs:26-28: titles over 14 characters other than
 * "Electric Charge" show the definition's abbreviation): that abbreviation, or "" when the row shows the title. `name` is
 * kspcore_part_resource.name. Valid until the next call. */
const char* kspcore_part_resource_label(const char* name);

/* ---- changing a field of the part window (appended, WP-UE-04d) ------------------------------------------------------------- */

#define KSPCORE_PART_CONTROL_TOGGLE 1      /* UI_Toggle: value 0 / 1 */
#define KSPCORE_PART_CONTROL_FLOAT_RANGE 2 /* UI_FloatRange: a slider from min_value to max_value in steps of `step` */
#define KSPCORE_PART_CONTROL_CYCLE 3       /* UI_Cycle: a button of named states; value = the state, 0 to max_value. The state's
                                            * name, localised, is the window item's value_text */
#define KSPCORE_PART_CONTROL_CHOOSE 4      /* UI_ChooseOption (WP-FIX-24: the firework launcher's trail and burst): value = the name's
                                            * number, 0 to max_value; the names are kspcore_editor_part_options' in the editor */

#define KSPCORE_PART_CONTROL_COLOR 5       /* UI_ColorPicker (WP-FIX-27: the firework launcher's colours): value = 0xRRGGBB, 0 to max_value
                                            * = 0xFFFFFF; the command takes the same number */

typedef struct kspcore_part_field_control {
    uint32_t struct_size; /* in: sizeof(kspcore_part_field_control) */
    int32_t kind;         /* KSPCORE_PART_CONTROL_* */
    double value, min_value, max_value, step;
} kspcore_part_field_control;

/* The control of the field item (kspcore_part_window_item.module_index, .name) of the part with the snapshot id `part_id`. 1 and *out
 * filled when the player can change it now; 0 otherwise: the window does not list it, it is not interactable, its control is
 * disabled, locked, or of another class than the four above (UI_FloatEdit, ... are not supported). */
int32_t kspcore_part_field(kspcore_sim* sim, uint32_t part_id, int32_t module_index, const char* name, kspcore_part_field_control* out);

/* The change itself is the command KSPCORE_CMD_PART_FIELD (kspcore_commands_submit), applied in the next frame under the same rules:
 * i0 = part id, i1 = module index, text = field name, d0 = where the toggle or slider is put or which name is chosen (a cycle
 * button takes one click to its next state, after the last the first, and ignores d0). A slider value snaps to the step; a
 * move of less than one step is ignored (UIPartActionFloatRange.cs:81). The symmetry counterparts follow where KSP's control does
 * (UI_Control.affectSymCounterparts). A refused change does nothing. In the editor (WP-41a) the control is BaseField.uiControlEditor. */
#define KSPCORE_CMD_PART_FIELD 63

/* ---- the mode of the flight screen (appended, WP-FIX-24) ------------------------------------------------------------------- */

#define KSPCORE_FLIGHT_UI_STAGING 0
#define KSPCORE_FLIGHT_UI_DOCKING 1
#define KSPCORE_FLIGHT_UI_MAP 2
#define KSPCORE_FLIGHT_UI_MANEUVER_EDIT 3
#define KSPCORE_FLIGHT_UI_MANEUVER_INFO 4

/* A mode button (FlightUIModeController.cs:307-386). i0: KSPCORE_FLIGHT_UI_STAGING, _DOCKING or _MANEUVER_INFO; the map is
 * KSPCORE_CMD_MAP_VIEW. i1 = 0: unlike the buttons it does not toggle, i0 is the mode wanted. i1 = 1: the press itself, as the handlers
 * above do it: docking and maneuver on / off, staging from the map mode, else hide or show the stage stack. Nothing while FLIGHTUIMODE is locked.
 * The keys Insert (staging; again: hide or show the stage stack) and Delete (docking on / off) are read by core. */
#define KSPCORE_CMD_FLIGHT_UI_MODE 405
/* i0: 0 translation, 1 rotation: what the keys W A S D steer in the docking mode (InputBinding.linRotState). The Space key is read by core. */
#define KSPCORE_CMD_DOCKING_ROTATION 406

typedef struct kspcore_flight_ui_state {
    uint32_t struct_size;  /* in: sizeof(kspcore_flight_ui_state) */
    int32_t mode;          /* KSPCORE_FLIGHT_UI_* (FlightUIModeController.Mode) */
    int32_t rotation;      /* 1: the docking mode's keys rotate (the RCS "Rot" lamp, LEDRot.cs:18), 0: they translate */
    int32_t hold_switch;   /* 1: Space rotates only while held (a double tap changes this, FlightInputHandler.cs:226) */
    int32_t stage_stack;   /* 1: the stage stack is shown (StageManager.Visible); hidden, staging is locked */
} kspcore_flight_ui_state;

/* 1 and *out filled in a flight scene, 0 otherwise. */
int32_t kspcore_flight_ui(kspcore_sim* sim, kspcore_flight_ui_state* out);

/* ---- terrain scatter (appended, WP-UE-11d) -------------------------------------------------------------------------------- */

/* The trees, grass clumps and rocks PQSLandControl puts on the ground quads of the dominant body. A scatter quad is what one ground quad
 * carries of one kind: up to `max_scatter` copies of the kind's mesh, each with its own place, turn and size. */

typedef struct kspcore_scatter_kind {
    uint32_t struct_size;
    int32_t kind;              /* its index in PQSLandControl.scatters of this body: what the quads below refer to */
    const char* name;          /* LandClassScatter.scatterName: with the body's name the key of <extraction_root>/pqs/scatter.json */
    const char* material_name; /* the asset names in the prefab */
    const char* mesh_name;     /* "": no base mesh, KSP builds a unit quad in x / y with both faces (PQSLandControl.cs:345) */
    int32_t cast_shadows;
    int32_t receive_shadows;
    int32_t max_scatter;       /* no scatter quad of the kind has more instances */
    float vertical_offset;     /* metres along the local up: already in the instances' positions */
    float min_scale, max_scale;
    double max_speed;          /* m/s of the PQS target: at or above it no new scatter quad of the kind is filled */
} kspcore_scatter_kind;

typedef struct kspcore_scatter_instance {
    float position[3]; /* relative to the scatter quad's origin (body-fixed sphere axes), as the vertices of the ground quad */
    float rotation[4]; /* x y z w: mesh axes to sphere axes */
    float scale;       /* uniform; applied to the mesh first */
} kspcore_scatter_instance;

typedef struct kspcore_scatter_quad {
    uint32_t id;       /* names this placement for the life of the sim, never used for another one */
    int32_t body_id;
    int32_t kind;
    int32_t quad_id;   /* the ground quad it stands on (kspcore_pqs_quad.id of the snapshot's terrain) */
    double origin[3];  /* the same as that quad's */
    const kspcore_scatter_instance* instances;
    uint32_t instance_count;
} kspcore_scatter_quad;

typedef struct kspcore_scatter_removed {
    uint32_t id;
    int32_t body_id;
    int32_t kind;
} kspcore_scatter_removed;

/* The scatter shown now is the sum of all added minus all removed. A placement that is hidden and shown again with its ground quad is
 * removed and comes again under the same id with the same instances. A removed id is always one that was added before; when the flight or
 * the dominant body ends, all of its ids are listed as removed. Take the removed ones first. kspcore_scene_loaded makes a snapshot too:
 * read this list there as well, as the terrain's.
 * `present` = 1 while the dominant body has scatter kinds and the game's setting was on when the flight scene started:
 * kspcore_settings_set("PLANET_SCATTER", "True"), density "PLANET_SCATTER_FACTOR" 0..1. KSP's defaults are False and 0.5
 * (GameSettings.cs:1203-1204) and PQS.Start reads both once (PQS.cs:615-620): a change counts from the next flight scene. */
typedef struct kspcore_scatter_view {
    uint32_t struct_size;
    int32_t present;
    int32_t body_id;
    const kspcore_scatter_kind* kinds;
    uint32_t kind_count;
    const kspcore_scatter_quad* quads_added;
    uint32_t quads_added_count;
    const kspcore_scatter_removed* quads_removed;
    uint32_t quads_removed_count;
} kspcore_scatter_view;

/* The scatter of the current snapshot (NULL without a sim or before it has a game). Same life time as the snapshot. */
const kspcore_scatter_view* kspcore_scatter(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_FRAME_H */
