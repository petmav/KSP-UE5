/*
 * kspcore C ABI v2, domain header "fx": engine plumes, particle effects and sounds of the loaded parts (WP-UE-16b).
 *
 * The view is KSP's EFFECTS system and legacy FXGroups (ksp/fx) as plain data, built with the snapshot: kspcore_fx() answers for the
 * frame just run, and everything it points to lives until the next kspcore_frame / kspcore_sim_destroy (the kspcore_frame.h rules).
 * `node` is the rig node of the part's model (kspcore_game_part_rig_node, the same index as kspcore_node_pose) the object hangs on;
 * -1 is the part transform. Lengths are metres, angles and axes Unity's (left-handed, Y up). The core draws and mixes nothing.
 * The reserved kspcore_snapshot_view.fx list stays empty: these typed lists replace it.
 */
#ifndef KSPCORE_FX_H
#define KSPCORE_FX_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_FX_EMIT 1u          /* KSPParticleEmitter.emit */
#define KSPCORE_FX_PLAYING 2u       /* ParticleSystem.isPlaying (PREFAB effects) */
#define KSPCORE_FX_BURST 4u         /* PREFAB: the prefab's emission module uses bursts */
#define KSPCORE_FX_RESOLVED 8u      /* the model's emitter values were read: emission / energy / velocity below are final */
#define KSPCORE_FX_PREFAB 16u       /* `model` names a Unity prefab (Resources "Effects/<name>"), not a GameData model */
#define KSPCORE_FX_NODE_HIDDEN 32u  /* the node's GameObject is inactive: nothing on it is drawn or emits */

/* One emitter of a MODEL_PARTICLE / MODEL_MULTI_PARTICLE / PREFAB_(MULTI_)PARTICLE effect instance. The effect model (GameData url
 * `model`, file `model_file`) is nested on the node at local_position / local_rotation / local_scale (replacing the model root's own
 * position and rotation, multiplying its scale: ModelMultiParticleFX.OnInitialize). min / max emission, energy and the local velocity
 * are what core wrote into the emitter; size, colour, world or local space and the rest are the model's own (kspcore_model.h). */
typedef struct kspcore_fx_emitter {
    uint32_t struct_size;
    uint32_t part_id;
    uint32_t emitter_id;      /* stable while the part lives */
    int32_t node;
    int32_t emitter_index;    /* the i-th transform of that name */
    uint32_t flags;           /* KSPCORE_FX_* */
    const char* effect_name;  /* the EFFECTS child node: running, power, flameout ... */
    const char* class_name;
    const char* model;        /* modelName / prefabName */
    const char* model_file;   /* "" when the database has no such model (prefabs: always) */
    const char* transform_name;
    int32_t min_emission, max_emission;
    float min_energy, max_energy;
    float velocity[3];
    float emission_power, energy_power, speed_power;
    float local_position[3];
    float local_rotation[4];
    float local_scale[3];
} kspcore_fx_emitter;

#define KSPCORE_FX_AUDIO_LOOP 1u
#define KSPCORE_FX_AUDIO_PLAYING 2u  /* AudioSource.isPlaying */
#define KSPCORE_FX_AUDIO_PAUSED 4u
#define KSPCORE_FX_AUDIO_LEGACY 8u   /* the part's own AudioSource (sound_* lines, FXGroup) */

/* One AudioSource. KSP sets on all of them: logarithmic rolloff (min / max distance below), spatialBlend as given; `volume` already
 * includes the channel setting (GameSettings.SHIP_VOLUME ...). `plays` counts Play() calls: a change means the clip restarted. */
typedef struct kspcore_fx_audio {
    uint32_t struct_size;
    uint32_t part_id;
    uint32_t source_id;       /* stable while the source lives */
    int32_t node;
    uint32_t flags;           /* KSPCORE_FX_AUDIO_* */
    const char* clip;         /* GameDatabase url */
    const char* clip_file;    /* "" when the database has no such clip */
    const char* effect_name;  /* "" for the part's own source */
    float volume, pitch, spatial_blend, min_distance, max_distance;
    uint32_t plays;
} kspcore_fx_audio;

#define KSPCORE_FX_EVENT_AUDIO_PLAY 1  /* AudioSource.Play (source_id is in `audio` unless the clip already ended) */
#define KSPCORE_FX_EVENT_AUDIO_STOP 2
#define KSPCORE_FX_EVENT_EMIT 3        /* KSPParticleEmitter.Emit() of an event without power */
#define KSPCORE_FX_EVENT_PARTICLE_PLAY 4
#define KSPCORE_FX_EVENT_BURST 5       /* FXGroup.Burst: AudioSource.PlayOneShot(clip) on the part's source */

/* One-shot calls of the frame, in call order. */
typedef struct kspcore_fx_event {
    uint32_t struct_size;
    uint32_t part_id;
    int32_t kind;             /* KSPCORE_FX_EVENT_* */
    int32_t emitter_index;    /* EMIT / PARTICLE_PLAY: -1 = all */
    uint32_t source_id;
    const char* effect_name;
    const char* clip;
    const char* clip_file;
    float volume, pitch, min_distance, max_distance;
    float power;
} kspcore_fx_event;

typedef struct kspcore_fx_view {
    uint32_t struct_size;
    const kspcore_fx_emitter* emitters;
    uint32_t emitter_count;
    const kspcore_fx_audio* audio;
    uint32_t audio_count;
    const kspcore_fx_event* events;
    uint32_t event_count;
} kspcore_fx_view;

/* The effects of the current snapshot. NULL without a sim. */
const kspcore_fx_view* kspcore_fx(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_FX_H */
