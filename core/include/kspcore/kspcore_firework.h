/* kspcore C ABI v2, domain header "firework" (WP-FIX-27): the shells of the firework launchers (ModulePartFirework.LaunchShell) and their bursts
 * (KSP.FX.Fireworks.FireworkFX), for a shell to draw. Read in a flight; the list is complete whenever it is read and a shell that is not in it is
 * gone. Additions only: KSPCORE_ABI_VERSION stays 2. */
#ifndef KSPCORE_FIREWORK_H
#define KSPCORE_FIREWORK_H

#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_FIREWORK_FLYING 1u /* a rigid body on its way: the trail effect goes with it */
#define KSPCORE_FIREWORK_BURST 2u  /* the burst, at the place the shell reached; listed for burst_duration seconds */
#define KSPCORE_FIREWORK_ATMOSPHERE 4u /* launched inside the atmosphere: only then does it sound (ModulePartFirework.cs:497) */
#define KSPCORE_FIREWORK_RANDOM_ORIENTATION 8u /* FireworkFXDefinition.randomizeBurstOrientation of the burst */

typedef struct kspcore_firework {
    uint32_t struct_size;
    uint32_t id;             /* a shell keeps it when it bursts */
    uint32_t flags;          /* KSPCORE_FIREWORK_* */
    uint32_t part_id;        /* the launcher, kspcore_part_state.id */
    double position[3];      /* metres, as kspcore_part_state.position; a burst: where it was set off */
    double velocity[3];      /* m/s: the body's velocity plus the frame's (Krakensbane); a burst: what the shell had */
    float age;               /* s since the launch */
    float burst_time;        /* age at which it bursts: the launcher's "Flight Duration" */
    float burst_age;         /* s since the burst, 0 while flying */
    float burst_duration;    /* FireworkFX.Setup: "Burst Duration", "Burst Spread", "Flare Size" */
    float burst_spread;
    float burst_flare_size;
    float burst_color[3][4]; /* r g b a of the primary, secondary and tertiary burst colour */
    float trail_color[2][4]; /* primary, secondary */
    const char* burst_effect; /* the prefab names of the two effects (FIREWORKFX_DEFINITION prefabName), "" none */
    const char* trail_effect;
    /* appended (WP-UE-72) */
    float min_trail_life, max_trail_life; /* FireworkFXDefinition of the trail: the trail particles live burst_time, clamped to these; -1: not given */
    float gravity[3];          /* m/s^2, the frame of `position`: the force on the burst's particles (FireworkFXComponent.setParticlesCBGravity) */
    const char* crackle_clip;  /* game database names (GameData path without extension), "" none */
    const char* whistle_clip;  /* plays from the launch to the burst, FLYING and ATMOSPHERE */
    const char* explosion_clip; /* plays at the burst */
} kspcore_firework;

/* The count, and in *out the array (NULL when empty), valid with everything it points to until the next call or the next kspcore_frame. */
size_t kspcore_fireworks(kspcore_sim* sim, const kspcore_firework** out);

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_FIREWORK_H */
