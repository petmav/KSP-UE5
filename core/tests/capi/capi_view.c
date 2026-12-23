/*
 * WP-UE-04 ctest capi.view: the "view" domain of the C ABI (kspcore_view.h) from pure C. PhysProf-M2 is launched from the KSC pad with
 * KSP's keys (Z, T, Space); every frame every view is read through the ABI and compared with the C++ view-models bit for bit
 * (hud_probe.cpp). On the way the domain's commands are exercised (speed mode, altimeter mode), the map view is opened and closed, a
 * quicksave posts a screen message, and the views' contents are checked for the things a HUD needs.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hud_probe.h"
#include "kspcore/kspcore_c.h"

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                                \
        }                                                              \
    } while (0)

#define KEY_SPACE 32
#define KEY_T 116
#define KEY_Z 122

static void command(kspcore_sim* sim, int kind, int i0) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
}

static void frame(kspcore_sim* sim, int k, int stage_key, unsigned long long* compared, int* mismatches) {
    kspcore_input_frame in;
    int32_t down[3];
    int32_t held[1];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)k * 0.02f;
    if (stage_key) {
        down[0] = KEY_Z;
        down[1] = KEY_T;
        down[2] = KEY_SPACE;
        in.keys_down = down;
        in.keys_down_count = 3;
        held[0] = KEY_Z;
        in.keys_held = held;
        in.keys_held_count = 1;
    }
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, 0.02)) {
        printf("kspcore_frame failed at %d: %s\n", k, kspcore_last_error());
        ++failures;
    }
    *mismatches += hud_probe_check(sim, compared);
}

static float length3(const float* v) { return (float)sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]); }

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    const kspcore_navball_view* nb;
    const kspcore_readouts_view* ro;
    const kspcore_orbit_view* orbits = NULL;
    const kspcore_screen_message* messages = NULL;
    unsigned long long compared = 0;
    int mismatches = 0, k, saw_prograde = 0, saw_message = 0, max_orbits = 0, saw_drum_move = 0;
    uint32_t n, mode_before, speed_before;
    char title_before[64], title_after[64];

    if (argc < 6) {
        printf("usage: capi_view game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];

    CHECK(kspcore_view_navball(NULL) == NULL);
    CHECK(kspcore_view_readouts(NULL) == NULL);
    CHECK(kspcore_view_orbits(NULL, &orbits) == 0 && orbits == NULL);
    CHECK(kspcore_view_screen_messages(NULL, &messages) == 0 && messages == NULL);
    CHECK(strlen(kspcore_last_error()) > 0);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);

    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "view_gate") == 1);
    nb = kspcore_view_navball(sim);
    CHECK(nb != NULL && nb->valid == 0);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    nb = kspcore_view_navball(sim);
    CHECK(nb != NULL && nb->valid == 0); /* no flight frame yet */
    CHECK(kspcore_view_orbits(sim, &orbits) == 0);

    for (k = 0; k < 100; ++k) frame(sim, k, 0, &compared, &mismatches);
    nb = kspcore_view_navball(sim);
    ro = kspcore_view_readouts(sim);
    CHECK(nb->valid == 1 && ro->valid == 1);
    CHECK(nb == kspcore_view_navball(sim)); /* reading twice within a frame: the same storage */
    CHECK(strlen(nb->heading) == 5 && strcmp(nb->heading + 3, "\xC2\xB0") == 0); /* three digits and the degree sign */
    CHECK(ro->speed_mode == KSPCORE_SPEED_SURFACE);
    CHECK(strlen(ro->speed_title) > 0 && strstr(ro->speed_text, "m/s") != NULL);
    CHECK(ro->altitude_valid == 1 && ro->altitude_value > 60.0 && ro->altitude_value < 200.0); /* the pad, ASL */
    CHECK(ro->drum_count == 6 && ro->has_unit_drum == 1);
    n = kspcore_view_orbits(sim, &orbits);
    CHECK(n == 1 && orbits[0].body_id == -1 && orbits[0].vessel_id != 0 && orbits[0].point_count == 180);
    printf("pad: heading %s, %s %s, altitude %.2f m\n", nb->heading, ro->speed_title, ro->speed_text, ro->altitude_value);

    frame(sim, k++, 1, &compared, &mismatches);
    for (; k < 500; ++k) {
        frame(sim, k, 0, &compared, &mismatches);
        nb = kspcore_view_navball(sim);
        ro = kspcore_view_readouts(sim);
        if (nb->markers[KSPCORE_MARKER_PROGRADE].active) {
            saw_prograde = 1;
            CHECK(length3(nb->markers[KSPCORE_MARKER_PROGRADE].local_position) > 0.0f);
        }
        if (ro->drums[0].curr_rot != 0.0) saw_drum_move = 1;
    }
    CHECK(saw_prograde && saw_drum_move);
    nb = kspcore_view_navball(sim);
    ro = kspcore_view_readouts(sim);
    CHECK(ro->altitude_value > 200.0 && ro->vertical_speed > 10.0);
    printf("climb: heading %s, %s, altitude %.1f m, vertical %.1f m/s\n", nb->heading, ro->speed_text, ro->altitude_value, ro->vertical_speed);

    /* the speed readout's click */
    speed_before = ro->speed_mode;
    memcpy(title_before, ro->speed_title, sizeof title_before);
    command(sim, KSPCORE_CMD_CYCLE_SPEED_MODE, 0);
    frame(sim, k++, 0, &compared, &mismatches);
    ro = kspcore_view_readouts(sim);
    CHECK(ro->speed_mode != speed_before);
    memcpy(title_after, ro->speed_title, sizeof title_after);
    CHECK(strcmp(title_before, title_after) != 0);

    /* the altimeter's ASL / AGL switch */
    mode_before = ro->altimeter_mode;
    command(sim, KSPCORE_CMD_ALTIMETER_MODE, 0);
    frame(sim, k++, 0, &compared, &mismatches);
    ro = kspcore_view_readouts(sim);
    CHECK(ro->altimeter_mode != mode_before);
    printf("commands: speed mode %u '%s' -> %u '%s', altimeter %u -> %u\n", speed_before, title_before, ro->speed_mode, title_after,
           mode_before, ro->altimeter_mode);

    /* the map view: every orbiting body's line besides the vessel's */
    command(sim, KSPCORE_CMD_MAP_VIEW, 1);
    frame(sim, k++, 0, &compared, &mismatches);
    for (; k < 540; ++k) {
        frame(sim, k, 0, &compared, &mismatches);
        n = kspcore_view_orbits(sim, &orbits);
        if ((int)n > max_orbits) max_orbits = (int)n;
    }
    CHECK(max_orbits >= 17); /* the vessel and the 16 orbiting bodies of the stock system */
    command(sim, KSPCORE_CMD_MAP_VIEW, 0);
    frame(sim, k++, 0, &compared, &mismatches);
    CHECK(kspcore_view_orbits(sim, &orbits) == 1);
    printf("map view: %d orbit lines\n", max_orbits);

    /* a screen message: the quicksave's */
    command(sim, KSPCORE_CMD_QUICKSAVE, 0);
    for (; k < 700; ++k) {
        frame(sim, k, 0, &compared, &mismatches);
        n = kspcore_view_screen_messages(sim, &messages);
        if (n > 0 && !saw_message) {
            saw_message = 1;
            printf("screen message at frame %d: '%s' for %.1f s\n", k, messages[0].text, messages[0].duration);
            CHECK(messages[0].struct_size == sizeof(kspcore_screen_message) && strlen(messages[0].text) > 0 && messages[0].duration > 0.0f);
        }
    }
    CHECK(saw_message);

    /* the staging stack and the resource panel */
    {
        const kspcore_staging_view* sv = kspcore_view_staging(sim);
        const kspcore_resource_row* rows = NULL;
        uint32_t i, icons = 0, n_rows = kspcore_view_resources(sim, &rows), n_stage_rows;
        CHECK(sv != NULL && sv->valid == 1 && sv->stage_count > 1 && sv->icon_count > 0);
        for (i = 0; i < sv->stage_count; ++i) icons += sv->stages[i].icon_count;
        CHECK(icons == sv->icon_count);
        CHECK(sv->current_stage >= 0 && (uint32_t)sv->current_stage < sv->stage_count);
        printf("staging: %u stages, %u icons, current stage %d\n", sv->stage_count, sv->icon_count, sv->current_stage);
        CHECK(n_rows >= 2);
        for (i = 0; i < n_rows; ++i) {
            CHECK(rows[i].stage_mode == 0 && rows[i].max_amount > 0.0 && rows[i].amount >= 0.0 && rows[i].amount <= rows[i].max_amount);
            printf("resource %s: %.2f / %.2f, rate %.2f\n", rows[i].name, rows[i].amount, rows[i].max_amount, (double)rows[i].rate);
        }
        command(sim, KSPCORE_CMD_RESOURCE_MODE, 0);
        frame(sim, k++, 0, &compared, &mismatches);
        frame(sim, k++, 0, &compared, &mismatches);
        n_stage_rows = kspcore_view_resources(sim, &rows);
        CHECK(n_stage_rows >= 1 && rows[0].stage_mode == 1 && rows[0].max_amount > 0.0);
        for (i = 0; i < n_stage_rows; ++i) printf("stage resource %s: %.2f / %.2f\n", rows[i].name, rows[i].amount, rows[i].max_amount);
        command(sim, KSPCORE_CMD_RESOURCE_MODE, 0);
        frame(sim, k++, 0, &compared, &mismatches);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();

    printf("%llu view values compared with the C++ models, %d mismatches\n", compared, mismatches);
    CHECK(mismatches == 0);
    CHECK(compared > 1000000ull);
    if (failures) {
        printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("capi.view OK\n");
    return 0;
}
