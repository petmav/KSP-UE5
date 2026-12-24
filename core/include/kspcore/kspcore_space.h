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

#ifdef __cplusplus
}
#endif

#endif
