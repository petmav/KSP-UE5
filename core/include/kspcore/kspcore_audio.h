/*
 * kspcore C ABI v2, domain header "audio" (WP-49b): the game's music, ambience and interface sounds (core/include/ksp/audio/).
 *
 * The core decides which clip plays, how loud, looped or not and where it is; the shell plays it. Once per frame, after
 * kspcore_frame, call kspcore_audio_update and then kspcore_audio_view: give each of the KSPCORE_AUDIO_SOURCE_* sources the
 * state shown (start the clip again when `plays` changes, follow volume, pitch, paused), play every one-shot once, and set the
 * master gain to listener_volume (0 while muted). A clip is the file GameAssets/sounds/<clip>.wav (extract_fx_sounds.py); the
 * alarm source carries its own file. Sounds of the parts are kspcore_fx.h's.
 * The interface sounds of the snapshot's KSPCORE_EVENT_SOUND_CUE events are taken up by kspcore_audio_update itself.
 * The music is part of the game's state: in space MusicLogic draws from UnityEngine.Random every frame (MusicLogic.cs:469), and so does the
 * spawning of asteroids. Two runs of a seeded game are equal only when both update the audio or neither does.
 *
 * Fields are only ever appended (struct_size rule of kspcore_frame.h).
 */
#ifndef KSPCORE_AUDIO_H
#define KSPCORE_AUDIO_H

#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_AUDIO_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_AUDIO_SOURCE_MUSIC1 0        /* MusicLogic.audio1 */
#define KSPCORE_AUDIO_SOURCE_MUSIC2 1        /* MusicLogic.audio2 (editor and night ambience) */
#define KSPCORE_AUDIO_SOURCE_EDITOR 2        /* AmbienceControl.editorAmbience */
#define KSPCORE_AUDIO_SOURCE_FLIGHT_HIGH 3
#define KSPCORE_AUDIO_SOURCE_FLIGHT_LOW 4
#define KSPCORE_AUDIO_SOURCE_AIRSPEED 5
#define KSPCORE_AUDIO_SOURCE_GFORCE 6
#define KSPCORE_AUDIO_SOURCE_ALARM 7
#define KSPCORE_AUDIO_SOURCES 8

/* MusicLogic.AdditionalThemes; NONE closes the screen */
#define KSPCORE_AUDIO_FACILITY_NONE (-1)
#define KSPCORE_AUDIO_FACILITY_ASTRONAUTS 0
#define KSPCORE_AUDIO_FACILITY_RESEARCH 1
#define KSPCORE_AUDIO_FACILITY_MISSION_CONTROL 2
#define KSPCORE_AUDIO_FACILITY_ADMINISTRATION 3

typedef struct kspcore_audio_frame {
    uint32_t struct_size;
    float unscaled_delta_time; /* real seconds since the last call */
    int32_t scene;             /* -1: the core's scene (kspcore_game_current_scene); else a scene the shell shows by itself
                                  (GameScenes: 2 main menu, 3 settings, 4 credits, 8 tracking station) */
    int32_t editor_facility;   /* 1 VAB, 2 SPH, 0 outside the editor */
    float output_peak;         /* largest |sample| of the mixed output since the last call, 0 when not measured */
} kspcore_audio_frame;

typedef struct kspcore_audio_source {
    const char* clip; /* "" = none */
    const char* file; /* the alarm source: the file to read; else "" */
    int32_t playing;  /* started and not stopped; still 1 while paused */
    int32_t paused;
    int32_t loop;
    float volume;
    float pitch;
    double position;  /* seconds into the clip */
    uint32_t plays;   /* Play() calls that started the clip */
} kspcore_audio_source;

typedef struct kspcore_audio_one_shot {
    const char* cue; /* "EditorLogic.attachClip", "StageManager.nextStageClip", ... */
    const char* clip;
    float volume;
    float pitch;
} kspcore_audio_one_shot;

typedef struct kspcore_audio_view {
    uint32_t struct_size;
    kspcore_audio_source sources[KSPCORE_AUDIO_SOURCES];
    const kspcore_audio_one_shot* one_shots; /* since the previous update */
    uint32_t one_shot_count;
    float listener_volume; /* AudioListener.volume: master volume and the normalizer */
    int32_t muted;         /* AudioMuter: 1 from a scene load request to the loaded scene */
    int32_t alarm_playing;
} kspcore_audio_view;

typedef struct kspcore_audio_volumes {
    uint32_t struct_size;
    float master, ship, ambience, music, ui, voice; /* GameSettings.*_VOLUME, 0..1 */
} kspcore_audio_volumes;

/* Reads audio_map.json (ue5/Tools/extract_audio_map.py). The volumes are the loaded settings (kspcore_settings_load).
 * 1 on success, else 0 with kspcore_last_error. A second load starts over. */
int kspcore_audio_load(kspcore_sim* sim, const char* audio_map_path);
int kspcore_audio_update(kspcore_sim* sim, const kspcore_audio_frame* frame);
/* Valid until the next call of this domain. NULL before kspcore_audio_load. */
const kspcore_audio_view* kspcore_audio_view_get(kspcore_sim* sim);
/* An interface sound of the shell's own screens ("KspUi.click", "UIPartActionControllerInventory.pickupPart"). 0: unknown. */
int kspcore_audio_cue(kspcore_sim* sim, const char* name);
/* A building screen of the space center opens (KSPCORE_AUDIO_FACILITY_*) or closes. */
int kspcore_audio_facility(kspcore_sim* sim, int theme);
int kspcore_audio_volumes_get(kspcore_sim* sim, kspcore_audio_volumes* out);
/* AudioFXSettings.ApplySettings: sets GameSettings and fires OnGameSettingsApplied. */
int kspcore_audio_volumes_set(kspcore_sim* sim, const kspcore_audio_volumes* in);
/* AlarmClockScenarioAudio.PlaySound: `name` is the alarm's sound ("Classic" or a GameData url), `file` what to play,
 * `length` its seconds, `repeats` the alarm's repeat count. kspcore_audio_alarm_stop ends it. */
int kspcore_audio_alarm(kspcore_sim* sim, const char* name, const char* file, float length, int repeats);
int kspcore_audio_alarm_stop(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif
#endif
