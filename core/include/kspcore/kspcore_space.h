/*
 * kspcore C ABI v2, domain header "space" (WP-38e): what the shell needs to draw comets, and the career's messages. Additions only; no
 * commands. Comets and asteroids are vessels of the snapshot (type SpaceObject) like every other.
 */
#ifndef KSPCORE_SPACE_H
#define KSPCORE_SPACE_H

#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A comet's coma and tails (CometVessel.UpdateVFXDimensions, CometVFXController). Sizes in metres. The tails point along tail_direction
 * (away from the Sun, world axes), with tail_up their roll axis (Quaternion.LookRotation(tail_direction, tail_up)). vfx_ratio is 0 and the
 * sizes are 0 while the comet is too far from the Sun to have either. */
typedef struct kspcore_comet_state {
    uint32_t struct_size;
    int32_t vessel_id;        /* kspcore_vessel_state.id */
    int32_t known;            /* 1: its state vectors are known (it is tracked or has been visited) */
    float radius;             /* of the nucleus */
    float vfx_ratio;
    float coma_width, tail_width, tail_length, ion_tail_width;
    double tail_direction[3]; /* unit vector */
    double tail_up[3];        /* not normalised */
} kspcore_comet_state;

/* Writes up to `capacity` comets of the running scene and returns how many there are (0 outside flight, space center and tracking
 * station). out may be NULL with capacity 0. */
int kspcore_space_comets(const kspcore_sim* sim, kspcore_comet_state* out, int capacity);

/* MessageSystem: contracts completed, failed, expired and offered, and the rest the career tells the player. The newest 100 are kept
 * over the scenes, oldest first; serial counts up, so a shell shows the ones above the last it has seen. */
typedef struct kspcore_space_message {
    uint32_t struct_size;
    uint32_t serial;
    const char* title; /* valid until the next kspcore_frame or kspcore_sim_destroy */
    const char* text;
} kspcore_space_message;

int kspcore_space_message_count(const kspcore_sim* sim);
/* 1 and fills out; 0 when there is no message of that index */
int kspcore_space_message_get(const kspcore_sim* sim, int index, kspcore_space_message* out);

/* ---- the procedural body of an asteroid or comet part (appended, WP-09b) -------------------------------------------------------- */

/* The body ModuleAsteroid / ModuleComet build for a loaded part, in PART space (the snapshot part's position / rotation place it; no
 * scale). It replaces the part model's "potatoroid" mesh: a shell must not draw that one for such a part. `indices` hold 3 per triangle in
 * Unity's (left handed, clockwise front) winding. Vertex colours are white. Pointers live as long as the part is loaded. */
typedef struct kspcore_space_object_mesh {
    uint32_t struct_size;
    int32_t comet;                  /* 1: ModuleComet, 0: ModuleAsteroid */
    int32_t seed;
    int32_t secondary;              /* 1: currentState 2, the secondary material with `emissive` as its _emissiveColor */
    float radius, volume, highest_point;
    float emissive[4];
    uint32_t vertex_count, triangle_count;
    const float* positions;         /* 3 per vertex */
    const float* normals;           /* 3 per vertex */
    const float* uv;                /* 2 per vertex */
    const int32_t* indices;         /* 3 per triangle */
    const char* material;           /* UnityEngine.Material of the game (KSP_x64_Data/resources.assets) */
    const char* shader;
    uint32_t texture_count, value_count;
    uint32_t collider_count;        /* convex colliders, kspcore_space_object_collider_get */
} kspcore_space_object_mesh;

/* One convex MeshCollider of the body (SpaceObjectCollider "solid<i>"): the hull of its vertices is what collides. */
typedef struct kspcore_space_object_collider {
    uint32_t struct_size;
    uint32_t vertex_count, triangle_count;
    const float* positions;
    const float* normals;
    const int32_t* indices;         /* the C#'s triangle list, which may hold degenerate entries */
} kspcore_space_object_collider;

/* A texture of the material (a Texture2D of resources.assets) */
typedef struct kspcore_space_object_texture {
    uint32_t struct_size;
    const char* property;           /* the shader's, e.g. "_lowTex" */
    const char* texture;            /* Texture2D.name */
    float scale[2], offset[2];
} kspcore_space_object_texture;

/* A float or colour of the material */
typedef struct kspcore_space_object_value {
    uint32_t struct_size;
    int32_t is_color;               /* 0: value[0] */
    const char* name;
    float value[4];
} kspcore_space_object_value;

/* Each returns 1 and fills `out`, or 0: not a flight scene, no loaded part with this snapshot id, no body (no
 * <extraction>/space_objects/prefabs.cfg with sphere triangles), or no entry of that index. */
int kspcore_space_object_mesh_get(kspcore_sim* sim, uint32_t part_id, kspcore_space_object_mesh* out);
int kspcore_space_object_collider_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_collider* out);
int kspcore_space_object_texture_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_texture* out);
int kspcore_space_object_value_get(kspcore_sim* sim, uint32_t part_id, uint32_t index, kspcore_space_object_value* out);

#ifdef __cplusplus
}
#endif

#endif
