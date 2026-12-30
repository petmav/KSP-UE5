/*
 * kspcore C ABI v2, domain header "camera" (ue5/DESIGN.md 1.3 and 5.2): the camera controllers KSP's flight scene runs, ported into core
 * (WP-UE-03: FlightCamera, PlanetariumCamera, CameraManager, CameraMouseLook; core/include/ksp/cameras/).
 *
 * The pose the shell applies to its camera every frame is in the snapshot (kspcore_frame.h `kspcore_camera_state`, filled from this
 * package on: `valid` = 1 while a flight scene runs):
 *   - position[3] / rotation[4]: the flight camera's transform (FlightCamera's camera object, the child of "main camera pivot"), position
 *     relative to the dominant body's centre, rotation in core's world axes (x, y, z, w). It is valid also while the map is shown (the
 *     flight camera then keeps its last pose: KSP deactivates its GameObject).
 *   - field_of_view: the degrees KSP writes to every flight camera (Camera.fieldOfView); near_clip: "Camera 00".nearClipPlane (0.21, IVA 0.1).
 *     UE uses one camera with a reversed-Z infinite far plane: KSP's two stacked local cameras collapse into it (DESIGN 5.2).
 *   - mode: KSPCORE_CAMERA_MODE_* of the flight camera (FlightCamera.Modes).
 *   - map_valid = 1 while CameraManager shows the map (CameraManager.CameraMode.Map); map_position[3] / map_rotation[4] are then the
 *     PlanetariumCamera's transform in KSP's SCALED units (world metres / 6000, ScaledSpace.InverseScaleFactor) relative to the dominant
 *     body's scaled position, rotation in core's world axes (DESIGN D10: the shell switches its placement to scaled units in map view).
 *
 * Everything else about the cameras (distances, angles, targets, the frame of reference, the map target) is in kspcore_camera_info.
 * Commands below go through kspcore_commands_submit (kspcore_frame.h) and are applied at the start of the next frame's Update phase, where
 * KSP's input handlers would run. The keys KSP binds to the cameras (V, C, the arrow keys, keypad + / -, `, \, the mouse) need no
 * command: they reach the controllers through the input frame.
 *

 * The cameras of the other scenes (WP-47b): VABCamera / SPHCamera in the editor and SpaceCenterCamera2 at the space center run only
 * after kspcore_scene_camera_enable(sim, 1). In the editor they then set the editor's camera every frame (what
 * kspcore_editor_set_camera sets: a shell that enables them stops calling it). Their input is the input frame's keys, mouse and axes.
 * The camera shake (CameraFX) needs no call: it is in the flight camera's pose.
 *
 * Fields are only ever appended (struct_size rule of kspcore_frame.h).
 */
#ifndef KSPCORE_CAMERA_H
#define KSPCORE_CAMERA_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_CAMERA_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

/* FlightCamera.Modes (FlightCamera.cs:23) */
#define KSPCORE_CAMERA_MODE_AUTO 0
#define KSPCORE_CAMERA_MODE_FREE 1
#define KSPCORE_CAMERA_MODE_ORBITAL 2
#define KSPCORE_CAMERA_MODE_CHASE 3
#define KSPCORE_CAMERA_MODE_LOCKED 4

/* CameraManager.CameraMode (CameraManager.cs:9) */
#define KSPCORE_CAMERA_MANAGER_FLIGHT 0
#define KSPCORE_CAMERA_MANAGER_MAP 1
#define KSPCORE_CAMERA_MANAGER_IVA 3

/* FlightCamera.TargetMode (FlightCamera.cs:15) */
#define KSPCORE_CAMERA_TARGET_NONE 0
#define KSPCORE_CAMERA_TARGET_VESSEL 1
#define KSPCORE_CAMERA_TARGET_PART 2
#define KSPCORE_CAMERA_TARGET_TRANSFORM 3

/* Camera commands (kspcore_command.kind; the frame domain's kinds are 1..31) */
#define KSPCORE_CMD_CAMERA_SET_MODE 32          /* i0: KSPCORE_CAMERA_MODE_*, i1: 1 = immediate (FlightCamera.setModeImmediate) else setMode */
#define KSPCORE_CMD_CAMERA_NEXT_MODE 33         /* FlightCamera.SetNextMode (the V key's action) */
#define KSPCORE_CMD_CAMERA_SET_DISTANCE 34      /* d0: metres (FlightCamera.SetDistance; clamped to [min, max] distance) */
#define KSPCORE_CMD_CAMERA_SET_FOV 35           /* d0: degrees (FlightCamera.SetFoV); d0 <= 0: SetDefaultFoV */
#define KSPCORE_CMD_CAMERA_TARGET_ACTIVE 36     /* FlightCamera.TargetActiveVessel */
#define KSPCORE_CMD_CAMERA_SET_ANGLES 37        /* d0: pitch, d1: heading, radians (FlightCamera.CamPitch / CamHdg setters) */
#define KSPCORE_CMD_CAMERA_TARGET_PART 38       /* i0: part id of the snapshot (FlightCamera.SetTargetPart: "aim camera") */
#define KSPCORE_CMD_MAP_SET_TARGET 39           /* text: map object name (PlanetariumCamera.SetTarget(name)); NULL text: i0 = index */
/* KSPCORE_CMD_MAP_VIEW (kspcore_frame.h, kind 8) enters / leaves the map: CameraManager.SetCameraMap / SetCameraFlight and
 * PlanetariumCamera.Activate / Deactivate. */

typedef struct kspcore_camera_info {
    uint32_t struct_size;
    int32_t valid;                /* 1 while a flight scene runs */
    int32_t camera_manager_mode;  /* KSPCORE_CAMERA_MANAGER_* */
    int32_t mode;                 /* KSPCORE_CAMERA_MODE_* */
    int32_t auto_mode;            /* FlightCamera.autoMode (what AUTO resolved to: FREE or ORBITAL) */
    int32_t target_mode;          /* KSPCORE_CAMERA_TARGET_* */
    int32_t frame_of_reference;   /* FoRModes of the last frame (FlightCamera.FoRMode: 0 SRF_NORTH .. 7 SHP_REL) */
    int32_t target_vessel_id;     /* the snapshot id of FlightCamera.vesselTarget, 0 when none */
    uint32_t target_part_id;      /* the snapshot id of FlightCamera.partTarget, 0 when none */
    float distance;               /* FlightCamera.Distance (metres) */
    float min_distance;
    float max_distance;
    float pitch;                  /* FlightCamera.camPitch (radians) */
    float heading;                /* FlightCamera.camHdg (radians) */
    float offset_pitch;           /* the middle-button free look (radians) */
    float offset_heading;
    float field_of_view;          /* FlightCamera.FieldOfView (degrees) */
    float field_of_view_default;
    float camera_altitude;        /* FlightCamera.cameraAlt (metres above sea level) */
    int32_t mouse_look_locked;    /* CameraMouseLook.MouseLocked (the shell hides / locks the cursor) */
    double pivot_position[3];     /* "main camera pivot", relative to the dominant body's centre */
    double pivot_rotation[4];
    double frame_of_reference_rotation[4];  /* FlightCamera.frameOfReference (x, y, z, w) */
    /* the map camera (PlanetariumCamera) */
    int32_t map_enabled;          /* the behaviour runs (between MAP_VIEW enter and leave) */
    int32_t map_target_index;     /* index into the map object list, -1 */
    const char* map_target_name;  /* MapObject name (a body's or vessel's name); valid until the next kspcore_frame */
    float map_distance;           /* scaled units */
    float map_pitch;
    float map_heading;
    float map_min_distance;       /* max(minDistance, minRadiusDistance) */
    float map_max_distance;
} kspcore_camera_info;

/* Fills `out` (the caller sets out->struct_size) from the last frame. 1 on success, 0 without a sim or game (kspcore_last_error); a sim
 * without a flight scene answers valid = 0. */
int kspcore_camera_get(kspcore_sim* sim, kspcore_camera_info* out);

/* The map objects PlanetariumCamera can target, in its target list order (bodies by flightGlobalsIndex, then the loaded vessels). Returns
 * the count; writes at most `capacity` names (core-owned, valid until the next kspcore_frame). */
size_t kspcore_camera_map_targets(kspcore_sim* sim, const char** names, size_t capacity);

#define KSPCORE_SCENE_CAMERA_NONE 0
#define KSPCORE_SCENE_CAMERA_VAB 1
#define KSPCORE_SCENE_CAMERA_SPH 2
#define KSPCORE_SCENE_CAMERA_SPACE_CENTER 3

typedef struct kspcore_scene_camera_info {
    uint32_t struct_size;
    int32_t valid;          /* 1 while an enabled scene camera runs */
    int32_t kind;           /* KSPCORE_SCENE_CAMERA_* */
    int32_t reserved;
    double position[3];     /* editor: the hall's coordinates (Unity axes); space center: relative to Kerbin's centre, core's world axes */
    float rotation[4];      /* x, y, z, w, in the same axes */
    float field_of_view;    /* vertical degrees */
    float near_clip;        /* metres; 0 in the editor */
    float pitch_degrees;    /* editor: getPitch / getYaw; space center: FlightCamera's pivot angles */
    float heading_degrees;
    float distance;         /* editor: orbit distance; space center: zoom */
    /* appended (WP-UE-61) */
    int32_t mouse_look_locked;  /* CameraMouseLook.MouseLocked (the shell hides the cursor) */
    float body_rotation[4];     /* space center: Kerbin's rotation (x, y, z, w) in position's axes; identity in the editor */
} kspcore_scene_camera_info;

/* 1 = run the scene cameras, 0 = stop them. 1 on success, 0 without a game (kspcore_last_error). */
int kspcore_scene_camera_enable(kspcore_sim* sim, int enabled);
/* Fills `out` (the caller sets out->struct_size) from the last frame; valid = 0 when no scene camera runs. */
int kspcore_scene_camera_get(kspcore_sim* sim, kspcore_scene_camera_info* out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_CAMERA_H */
