/*
 * kspcore C ABI v2, domain header "light" (WP-UE-11e): the light of the scene as the game computes it, DynamicAmbientLight.cs (the
 * ambient colour) and Sun.cs (the sunlight's intensity as the sun goes below the horizon). All colours and intensities are the game's
 * own numbers in gamma space: the game's shaders give a surface albedo * (ambient + intensity * colour * N.L) on the screen.
 *
 * What the game keeps in its scene files (vacuumAmbientColor, the scenes' RenderSettings, the Sun's Light and fade values) is not in
 * core: the shell reads it from its extraction (ue5/Tools/extract_scene_light.py) and passes it with every call.
 * Structs follow the struct_size rule of kspcore_frame.h.
 */
#ifndef KSPCORE_LIGHT_H
#define KSPCORE_LIGHT_H

#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_LIGHT_SCENES 9 /* GameScenes 0..8 */

typedef struct kspcore_light_config {
    uint32_t struct_size;
    float vacuum_ambient[3];      /* DynamicAmbientLight.vacuumAmbientColor */
    int32_t disable_dynamic_ambient;
    uint32_t scene_ambient_mask;  /* bit n: scene_ambient[n] is present */
    float scene_ambient[KSPCORE_LIGHT_SCENES][3]; /* RenderSettings.ambientLight of GameScenes n */
    float sun_intensity;          /* the Sun prefab's Light.intensity */
    float sun_colour[3];
    float sun_fade_start;         /* Sun.fadeStart */
    float sun_fade_end;           /* Sun.fadeEnd */
    float sun_shadow_strength;    /* the Sun light's shadow strength */
} kspcore_light_config;

#define KSPCORE_LIGHT_SOURCE_SCENE 0   /* the loaded scene's ambient, unchanged */
#define KSPCORE_LIGHT_SOURCE_DYNAMIC 1 /* vacuum ambient towards the body's by the static pressure */
#define KSPCORE_LIGHT_SOURCE_MAP 2     /* the vacuum ambient */

typedef struct kspcore_scene_light {
    uint32_t struct_size;
    int32_t source;              /* KSPCORE_LIGHT_SOURCE_* */
    float ambient[3];            /* RenderSettings.ambientLight */
    float pressure_fraction;     /* 0 vacuum .. 1 sea level pressure or more */
    float sun_colour[3];
    float sun_intensity;         /* the light on the vessels and the ground, after the horizon fade */
    float sun_scaled_intensity;  /* the light on the scaled-space planets (no fade) */
    float sun_local_time;        /* Sun.localTime: dot(up, towards the sun); 1 without a main body */
    float sun_fade;              /* 0 night .. 1 day */
    float sun_shadow_strength;
} kspcore_scene_light;

/* The light of the current scene. Needs a game. Returns 0 on error (kspcore_last_error). Reads the frame's snapshot; changes nothing
 * of the simulation. A scene whose ambient the config lacks gives 0. */
int kspcore_scene_light_get(kspcore_sim* sim, const kspcore_light_config* config, kspcore_scene_light* out);

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_LIGHT_H */
