/*
 * kspcore C ABI v2, domain header "interior" (WP-34a): the cockpit interiors (IVA) of the flight scene: PartLoader's PROP / INTERNAL
 * prefabs, InternalModel, InternalSeat, the stock InternalModule instruments and InternalCamera / CameraManager's IVA half
 * (core/include/ksp/interior/).
 *
 * Nothing exists and nothing runs until the shell (or the player's C key) asks: KSPCORE_CMD_IVA_OPEN, KSPCORE_CMD_IVA_CAMERA, or the
 * camera-mode key. From then on the active vessel's crewed parts have interiors (KSP builds them for every unpacked vessel).
 *
 * Frames. "Vessel frame" is the vessel transform's local frame (InternalSpace with the active vessel's pose taken out): world =
 * vessel_position + vessel_rotation * p, with the vessel pose of the frame snapshot. Unity axes and units (left-handed Y-up, metres,
 * quaternions x, y, z, w), nothing converted.
 *
 * Models. Core knows the .mu files by url; the shell loads them with kspcore_model.h and places them with kspcore_interior_models_get /
 * _props_get / _meshes_get. Outputs and buttons name TRANSFORMS inside the model of their prop (or of the space, when the prop has
 * none: has_model = 0, then any transform of the whole interior).
 *
 * Arrays returned by the getters stay valid until the next call of the same getter on the same sim. Fields are only ever appended
 * (struct_size rule of kspcore_frame.h: the getters fill struct_size with core's size; index with it).
 */
#ifndef KSPCORE_INTERIOR_H
#define KSPCORE_INTERIOR_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_INTERIOR_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

/* commands (kspcore_commands_submit); 230 .. 249 belong to this header */
#define KSPCORE_CMD_IVA_OPEN 230     /* build the interiors of the active vessel (Vessel.SpawnCrew) */
#define KSPCORE_CMD_IVA_CLOSE 231    /* back to the flight camera and destroy the interiors */
#define KSPCORE_CMD_IVA_CAMERA 232   /* CameraManager.SetCameraIVA: text = kerbal name, NULL = the current / first kerbal */
#define KSPCORE_CMD_IVA_NEXT 233     /* CameraManager.NextCameraIVA (the camera-next key in IVA) */
#define KSPCORE_CMD_IVA_EXIT 234     /* CameraManager.SetCameraFlight */
#define KSPCORE_CMD_IVA_BUTTON 235   /* i0: kspcore_interior_button.id, i1: KSPCORE_IVA_BUTTON_*, d0 / d1: mouse X / Y for DRAG */
#define KSPCORE_CMD_IVA_EYE 236      /* text "x,y,z": the eye transform of the kerbal IVA model relative to the kerbal */
/* (WP-UE-66) i0 1: the eye of the female prefab only; i0 0 sets both */
#define KSPCORE_CMD_IVA_CAMERA_LIMITS 238 /* text: "minZoom,baseZoom,maxZoom,modZoom,minPitch,maxPitch,maxRot,initialZoom", the
                                          InternalCamera prefab's serialized values (WP-UE-66); they are not in the repo */
#define KSPCORE_CMD_IVA_CAMERA_FOV 237 /* d0: InternalCamera.SetFOV (degrees) */

#define KSPCORE_IVA_BUTTON_DOWN 0
#define KSPCORE_IVA_BUTTON_UP 1
#define KSPCORE_IVA_BUTTON_DRAG 2

/* kspcore_interior_output.kind (ksp::interior::OutputKind) */
#define KSPCORE_IVA_OUTPUT_ROTATE_FROM_INITIAL 1 /* localRotation = initial local rotation of `base` in the model * v; value = degrees */
#define KSPCORE_IVA_OUTPUT_LOCAL_ROTATION 2      /* localRotation = v */
#define KSPCORE_IVA_OUTPUT_LOCAL_POSITION 3      /* localPosition = v.xyz */
#define KSPCORE_IVA_OUTPUT_ACTIVE 4              /* transform active / hidden */
#define KSPCORE_IVA_OUTPUT_EMISSIVE 5            /* _EmissiveColor of the renderer = v; active = lit */
#define KSPCORE_IVA_OUTPUT_LIGHT 6               /* Light.enabled = active, color = v, intensity = value (< 0: the model's own) */
#define KSPCORE_IVA_OUTPUT_TEXT 7                /* text under the transform: text, font, value = size, v = colour, align, wrapping */
#define KSPCORE_IVA_OUTPUT_ANIMATION 8           /* clip `text` at normalizedTime = value, speed 0 */
#define KSPCORE_IVA_OUTPUT_TEXTURE 9             /* main texture of the renderer = GameDatabase texture url `text` */

typedef struct kspcore_interior_state {
    uint32_t struct_size;
    int32_t requested;        /* interiors exist for the active vessel */
    int32_t camera_mode;      /* CameraManager.CameraMode: 0 flight, 1 map, 3 IVA, 4 internal (a window / docking camera) */
    uint32_t active_part_id;  /* the part whose interior is shown (snapshot part id), 0 outside */
    const char* kerbal;       /* IVA: the kerbal looked through ("" outside) */
    int32_t kerbal_index;     /* in Vessel.GetVesselCrew, -1 outside */
    int32_t camera_valid;     /* 1 in IVA / internal */
    float camera_position[3]; /* vessel frame */
    float camera_rotation[4];
    float camera_fov;         /* degrees (also in kspcore_camera_state.field_of_view) */
    float near_clip;          /* 0.1 in IVA */
} kspcore_interior_state;

/* one interior (InternalModel) */
typedef struct kspcore_interior_model {
    uint32_t struct_size;
    uint32_t part_id;
    const char* name;      /* the INTERNAL config name */
    float position[3];     /* of the interior's root in the vessel frame */
    float rotation[4];
    float scale[3];
    float model_position[3]; /* the `model` child the MODEL meshes hang under (InternalModel.Load offset / scale) */
    float model_scale[3];
    int32_t visible;       /* Vessel.SetActiveInternalSpace */
    int32_t has_model_data; /* core could read the space's .mu; 0: transform lookups were not verified */
} kspcore_interior_model;

/* one .mu to draw: a MODEL entry of the space (prop = -1, under the model transform) or of a prop (under the prop's `model` transform) */
typedef struct kspcore_interior_mesh {
    uint32_t struct_size;
    int32_t model, prop;
    const char* url;    /* GameDatabase model url */
    const char* parent; /* "" or the sibling transform it hangs under (MODEL parent =) */
    float position[3];
    float rotation[4];
    float scale[3];
    const char* textures; /* the MODEL's texture swaps "old,url;old,url" (PartLoader.cs:1840), WP-UE-66 */
} kspcore_interior_mesh;

typedef struct kspcore_interior_prop {
    uint32_t struct_size;
    int32_t model, prop;  /* prop = InternalProp.propID */
    const char* name;
    int32_t has_model;    /* 0: a MODULE node of the space; its transforms are the space's */
    float position[3];    /* in the interior root's frame */
    float rotation[4];
    float scale[3];
    int32_t has_model_data;
} kspcore_interior_prop;

typedef struct kspcore_interior_seat {
    uint32_t struct_size;
    int32_t model, seat; /* seat = ProtoCrewMember.seatIdx */
    int32_t prop;        /* the prop that carries the InternalSeat */
    const char* transform;
    const char* display_name;
    const char* portrait_camera;
    const char* crew;    /* "" when free */
    int32_t spawned;     /* the IVA kerbal sits here */
    int32_t allow_helmet;
    float kerbal_offset[3];
    float kerbal_scale[3];
    float kerbal_eye_offset[3];
    /* of the crew member (WP-UE-66): which IVA prefab sits here; 0 when free */
    int32_t female, veteran;
    int32_t suit; /* ProtoCrewMember.KerbalSuit: 0 default, 1 vintage, 2 future, 3 slim */
    float portrait_offset[3]; /* added to the portrait camera's local position (InternalSeat.cs:120) */
} kspcore_interior_seat;

typedef struct kspcore_interior_output {
    uint32_t struct_size;
    int32_t model, prop;
    int32_t kind; /* KSPCORE_IVA_OUTPUT_* */
    const char* target;
    const char* base;
    float v[4];
    float value;
    int32_t active;
    const char* text;
    const char* font;
    const char* align;
    int32_t wrapping;
} kspcore_interior_output;

typedef struct kspcore_interior_button {
    uint32_t struct_size;
    int32_t id; /* for KSPCORE_CMD_IVA_BUTTON; stable while the interiors are not rebuilt */
    int32_t model, prop;
    const char* target; /* the collider's transform */
    int32_t taps, double_taps, drags; /* which gestures do something */
    /* WP-UE-66: the box around the first collider of the target, in the target's local frame */
    int32_t has_box;
    float box_center[3];
    float box_size[3];
} kspcore_interior_button;

/* 1 on success (0: kspcore_last_error; no flight scene is a failure) */
int kspcore_interior_get_state(kspcore_sim* sim, kspcore_interior_state* out);
size_t kspcore_interior_models_get(kspcore_sim* sim, const kspcore_interior_model** out);
size_t kspcore_interior_meshes_get(kspcore_sim* sim, const kspcore_interior_mesh** out);
size_t kspcore_interior_props_get(kspcore_sim* sim, const kspcore_interior_prop** out);
size_t kspcore_interior_seats_get(kspcore_sim* sim, const kspcore_interior_seat** out);
size_t kspcore_interior_outputs_get(kspcore_sim* sim, const kspcore_interior_output** out);
size_t kspcore_interior_buttons_get(kspcore_sim* sim, const kspcore_interior_button** out);

#ifdef __cplusplus
}
#endif
#endif
