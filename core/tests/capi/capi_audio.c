/*
 * WP-49b: kspcore_audio.h in the game host, with the gate's synthetic audio map. Kerbal 1 on the launch pad:
 *   the flight ambience plays with the volumes AmbienceControl computes for the pad (AmbienceControl.cs:147-192), no music below
 *   flightMusicSpaceAltitude, staging brings the stage list's sound, the pause stops the ambience, the space center plays its day and
 *   night loops by the local time of the KSC, the shell's main menu plays the theme.
 *
 *   capi_audio <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <audio_map>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_audio.h"

static kspcore_audio_frame af;

static const kspcore_audio_view* hear(int n) {
    const kspcore_audio_view* v;
    int i;
    for (i = 0; i < n; ++i) {
        frames(1);
        CHECK(kspcore_audio_update(sim, &af) == 1);
    }
    v = kspcore_audio_view_get(sim);
    CHECK(v != NULL);
    return v;
}

int main(int argc, char** argv) {
    const kspcore_audio_view* v;
    kspcore_audio_volumes vol;
    int i, k, stage_sounds = 0;
    double local;

    CHECK(argc >= 7);
    start_game(argc, argv, "audio");
    CHECK(kspcore_audio_view_get(sim) == NULL);
    CHECK(kspcore_audio_load(sim, "no such file") == 0);
    CHECK(kspcore_audio_load(sim, argv[6]) == 1);
    memset(&af, 0, sizeof af);
    af.struct_size = sizeof af;
    af.unscaled_delta_time = 0.02f;
    af.scene = -1;
    vol.struct_size = sizeof vol;
    CHECK(kspcore_audio_volumes_get(sim, &vol) == 1);

    CHECK(kspcore_game_new(sim, 0, save_folder) == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    v = hear(200);
    for (k = KSPCORE_AUDIO_SOURCE_FLIGHT_HIGH; k <= KSPCORE_AUDIO_SOURCE_GFORCE; ++k)
        CHECK(v->sources[k].playing == 1 && v->sources[k].loop == 1);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].playing == 0);
    /* at the pad: the low-altitude loop is near full (curve ~1, about one atmosphere, gain 5, clamped) x the ambience setting */
    printf("pad: low %.4f high %.4f airspeed %.4f pitch %.3f, ambience setting %.3f\n",
           v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].volume, v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_HIGH].volume,
           v->sources[KSPCORE_AUDIO_SOURCE_AIRSPEED].volume, v->sources[KSPCORE_AUDIO_SOURCE_AIRSPEED].pitch, vol.ambience);
    CHECK(fabs(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].volume - vol.ambience) < 0.02 * vol.ambience);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_HIGH].volume < 0.05 * vol.ambience);
    CHECK(fabs(v->sources[KSPCORE_AUDIO_SOURCE_AIRSPEED].pitch - 0.3) < 0.01);
    CHECK(fabs(v->listener_volume - vol.master) < 1e-3 && v->muted == 0);

    /* staging: the event of the same frame becomes the one-shot */
    {
        const int32_t space = KEY_SPACE;
        for (i = 0; i < 60; ++i) {
            frame_keys(i == 0 ? &space : NULL, i == 0 ? 1 : 0);
            CHECK(kspcore_audio_update(sim, &af) == 1);
            v = kspcore_audio_view_get(sim);
            for (k = 0; k < (int)v->one_shot_count; ++k)
                if (strcmp(v->one_shots[k].cue, "StageManager.nextStageClip") == 0) {
                    CHECK(strcmp(v->one_shots[k].clip, "synthetic_nextStageClip") == 0 && v->one_shots[k].volume == 1.0f);
                    ++stage_sounds;
                }
        }
    }
    CHECK(stage_sounds == 1);

    command(KSPCORE_CMD_PAUSE, 1, 0, 0.0, 0.0, NULL);
    v = hear(2);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].playing == 0);
    command(KSPCORE_CMD_PAUSE, 0, 0, 0.0, 0.0, NULL);
    v = hear(2);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].playing == 1);

    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    v = hear(5);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].playing == 0);
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_spaceCenterAmbienceDay") == 0);
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC2].clip, "synthetic_spaceCenterAmbienceNight") == 0);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].playing == 1 && v->sources[KSPCORE_AUDIO_SOURCE_MUSIC2].playing == 1);
    /* the day curve is 1 from 0.375 to 0.625: a new game starts just after noon at the KSC (Kerbin's epoch anomaly 3.14 rad puts the
     * Sun at inertial longitude ~0, the KSC is at -74.56 + 90 degrees: local time 0.543, a few seconds on) */
    local = v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].volume / vol.ambience;
    printf("space center: day %.4f night %.4f of the ambience setting\n", local,
           v->sources[KSPCORE_AUDIO_SOURCE_MUSIC2].volume / vol.ambience);
    CHECK(fabs(local - 1.0) < 1e-5 && v->sources[KSPCORE_AUDIO_SOURCE_MUSIC2].volume < 1e-5);

    CHECK(kspcore_audio_facility(sim, KSPCORE_AUDIO_FACILITY_RESEARCH) == 1);
    v = hear(60);
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_researchComplexAmbience") == 0);
    CHECK(fabs(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].volume - vol.music) < 1e-6);
    CHECK(kspcore_audio_facility(sim, KSPCORE_AUDIO_FACILITY_NONE) == 1);
    v = hear(60);
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_spaceCenterAmbienceDay") == 0);

    CHECK(kspcore_audio_cue(sim, "KspUi.click") == 1 && kspcore_audio_cue(sim, "noSuchClip") == 0);
    CHECK(kspcore_audio_alarm(sim, "Classic", "classic.ogg", 1.0f, 2) == 1);
    v = hear(1);
    CHECK(v->alarm_playing == 1 && strcmp(v->sources[KSPCORE_AUDIO_SOURCE_ALARM].file, "classic.ogg") == 0);
    CHECK(kspcore_audio_alarm_stop(sim) == 1);
    vol.music = 0.25f;
    CHECK(kspcore_audio_volumes_set(sim, &vol) == 1);

    af.scene = 2;
    v = hear(5);
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_menuTheme") == 0 && v->alarm_playing == 0);
    CHECK(fabs(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].volume - 0.25f) < 1e-6);

    printf("capi_audio: ok\n");
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
