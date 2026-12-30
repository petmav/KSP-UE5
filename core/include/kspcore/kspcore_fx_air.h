/*
 * kspcore C ABI v2, domain header "fx air": reentry flames, transonic vapour and the engines' ground effect (WP-UE-65).
 *
 * The state of AerodynamicsFX, ModuleSurfaceFX, SurfaceFX and LaunchPadFX (ksp/fx/air_fx.hpp), built in the frame's LateUpdate. Valid
 * until the next kspcore_frame / kspcore_sim_destroy. Positions and directions are Unity world axes (metres, left-handed, Y up);
 * positions are relative to the dominant body's centre, as the snapshot's. The core draws and mixes nothing.
 */
#ifndef KSPCORE_FX_AIR_H
#define KSPCORE_FX_AIR_H

#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_FX_AERO_FLAMES 1u  /* FXCamera enabled: the ship is drawn again with the replacement shader */
#define KSPCORE_FX_AERO_LIGHT 2u   /* the reentry glow light */
#define KSPCORE_FX_AERO_NOISE 4u   /* airspeedNoise (clip "reentry_burn", looped) */

typedef struct kspcore_fx_aero {
    uint32_t struct_size;
    uint32_t flags;        /* KSPCORE_FX_AERO_*; 0: nothing shows */
    float fx_scalar;       /* AerodynamicsFX.FxScalar */
    float state;           /* 0 vapour .. 1 reentry heat */
    int32_t shader_lod;    /* 0: 19 copies of the ship, 1: 9, 2: 4 (AERO_FX_QUALITY) */
    float direction[3];    /* _LightDirection0: the way the air streams past the ship (-velocity) */
    float color[4];
    float length, edge_fade, falloff1, falloff2, falloff3;
    float intensity;       /* _FXColor.a: AerodynamicsFX's intensity times (shader_lod + 1) */
    float wobble;
    float obliqueness, texture_speed, texture_scale; /* FXCamera's serialized values */
    float light_color[4];
    float light_intensity; /* Unity light intensity; may be negative */
    float volume, pitch;   /* AudioSource */
} kspcore_fx_aero;

#define KSPCORE_FX_SURFACE_TERRAIN 1 /* prefab "SurfaceFX" */
#define KSPCORE_FX_SURFACE_WATER 2   /* prefab "WaterFX" */
#define KSPCORE_FX_SURFACE_PLAYING 1u
#define KSPCORE_FX_SURFACE_EMITTING 2u
#define KSPCORE_FX_SURFACE_ATMOSPHERE 4u /* the cloud system plays only with an atmosphere */

/* One SurfaceFX object: srfCloud, srfDust, srfWake at `position`, rotation LookRotation(forward, up). Its cloud and dust particles
 * get `push` * (remaining life / start lifetime) ^ pushThreshold added to their velocity each frame (SurfaceFX.UpdateParticle);
 * `start_alpha` is the start colour's alpha. */
typedef struct kspcore_fx_surface {
    uint32_t struct_size;
    uint32_t id;
    int32_t kind;
    uint32_t flags;
    float fx_scale, start_alpha;
    double position[3];    /* relative to the dominant body's centre, as the snapshot's */
    float forward[3];
    float up[3];
    float push[3];
} kspcore_fx_surface;

/* One launch pad smoke receiver (LaunchPadFX); `receiver` is the path id of its GameObject in sharedassets9. */
typedef struct kspcore_fx_pad {
    uint32_t struct_size;
    int32_t receiver;
    uint32_t flags;        /* KSPCORE_FX_SURFACE_PLAYING / EMITTING */
    float fx_scale, start_alpha;
    double position[3];    /* as above */
    float rotation[4];
} kspcore_fx_pad;

typedef struct kspcore_fx_ground {
    uint32_t struct_size;
    const kspcore_fx_surface* surfaces;
    uint32_t surface_count;
    const kspcore_fx_pad* pads;
    uint32_t pad_count;
} kspcore_fx_ground;

/* NULL without a flight. */
const kspcore_fx_aero* kspcore_fx_air(kspcore_sim* sim);
const kspcore_fx_ground* kspcore_fx_surface_view(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_FX_AIR_H */
