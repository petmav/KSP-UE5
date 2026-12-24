/*
 * WP-UE-58: the debug console and the sounds in the order the Unreal shell calls them (ue5/Source/KspShell), which capi.debug and
 * capi.audio do not use:
 *   a sim with no game yet (the main menu): the console and the debug rows answer "unavailable" or nothing, the sounds load and play the
 *   menu theme for a scene the shell names, and an interface sound is heard once;
 *   then a launch and the space center in the same sim: one kspcore_audio_update per kspcore_frame, the debug rows and console there.
 *
 *   capi_ue_shell <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <audio_map>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_audio.h"
#include "kspcore/kspcore_debug.h"

static kspcore_audio_frame af;

static const kspcore_audio_view* update(int32_t scene) {
    const kspcore_audio_view* v;
    af.scene = scene;
    CHECK(kspcore_audio_update(sim, &af) == 1);
    v = kspcore_audio_view_get(sim);
    CHECK(v != NULL);
    return v;
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    const kspcore_audio_view* v;
    const char* text;
    static kspcore_debug_value values[128];
    static kspcore_debug_kerbal kerbals[64];
    size_t n;
    int i;

    CHECK(argc >= 7);
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    save_folder = "ue_shell";

    /* no game yet */
    CHECK(kspcore_game_current_scene(sim) == -1);
    text = NULL;
    CHECK(kspcore_console_execute(sim, "/help", &text) == KSPCORE_CONSOLE_UNAVAILABLE && text != NULL);
    CHECK(kspcore_console_commands(sim, NULL, 0) > 0);
    CHECK(kspcore_audio_view_get(sim) == NULL);
    CHECK(kspcore_audio_load(sim, argv[6]) == 1);
    memset(&af, 0, sizeof af);
    af.struct_size = sizeof af;
    af.unscaled_delta_time = 0.02f;
    for (i = 0; i < 5; ++i) {
        CHECK(kspcore_frame(sim, 0.02) == 1 || kspcore_game_current_scene(sim) == -1);
        v = update(2);
    }
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_menuTheme") == 0);
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].playing == 1 && v->muted == 0);
    CHECK(kspcore_audio_cue(sim, "KspUi.click") == 1);
    v = update(2);
    CHECK(v->one_shot_count == 1);
    v = update(2);
    CHECK(v->one_shot_count == 0);

    /* a launch in the same sim */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    for (i = 0; i < 30; ++i) {
        frames(1);
        v = update(-1);
    }
    CHECK(v->sources[KSPCORE_AUDIO_SOURCE_FLIGHT_LOW].playing == 1 && v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].playing == 0);
    CHECK(kspcore_console_execute(sim, "/cheat infinitepropellant on", &text) == KSPCORE_CONSOLE_OK);
    CHECK((kspcore_cheats(sim) & KSPCORE_CHEAT_INFINITE_PROPELLANT) != 0);
    CHECK(kspcore_debug_set_value(sim, "cheat", "infinitepropellant", 0.0) == KSPCORE_CONSOLE_OK && kspcore_cheats(sim) == 0);

    /* the space center */
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    for (i = 0; i < 10; ++i) {
        frames(1);
        v = update(-1);
    }
    CHECK(strcmp(v->sources[KSPCORE_AUDIO_SOURCE_MUSIC1].clip, "synthetic_spaceCenterAmbienceDay") == 0 && v->muted == 0);
    n = kspcore_debug_values(sim, values, 128);
    CHECK(n > 13 && n <= 128);
    CHECK(kspcore_debug_set_value(sim, "gravity", "factor", 0.5) == KSPCORE_CONSOLE_OK);
    CHECK(kspcore_console_execute(sim, "/cheat", &text) == KSPCORE_CONSOLE_OK);
    n = kspcore_debug_kerbals(sim, kerbals, 64);
    CHECK(n > 0 && n <= 64);
    CHECK(kspcore_debug_contracts(sim, NULL, 0) == 0);
    CHECK(kspcore_console_execute(sim, "/contracts", &text) == KSPCORE_CONSOLE_UNAVAILABLE && strlen(text) > 0);
    CHECK(kspcore_console_execute(sim, "/funds 10", &text) == KSPCORE_CONSOLE_UNAVAILABLE);

    printf("capi_ue_shell: ok\n");
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
