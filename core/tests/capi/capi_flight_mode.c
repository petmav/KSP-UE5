/*
 * WP-FIX-24: the mode of the flight screen through the C ABI, in a hosted flight: the Delete and Insert keys, the two mode commands, what
 * Space and left Shift do in each mode, the hidden stage stack, and the map view.
 * Expected values come from the key table (GameSettings.cs:1235-1270) and FlightUIModeController.cs / FlightInputHandler.cs:226-245.
 *
 *   capi_flight_mode <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_view.h"

#define KEY_LSHIFT 304
#define KEY_INSERT 277
#define KEY_DELETE 127

static kspcore_flight_ui_state ui(void) {
    kspcore_flight_ui_state s;
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_flight_ui(sim, &s) == 1);
    return s;
}

static float throttle(void) {
    const kspcore_flight_view* v = kspcore_view_flight(sim);
    CHECK(v != NULL);
    return v->throttle;
}

static void hold(int32_t key, int n) {
    int i;
    for (i = 0; i < n; ++i) frame_keys(&key, 1);
}

/* the current stage of the first vessel, as a save writes it */
static int stage_of_save(void) {
    kspcore_confignode* root;
    int stage;
    save("mode");
    root = load_save("mode");
    stage = (int)number(child(flight_state(root), "VESSEL", 0), "stg");
    kspcore_confignode_release(root);
    return stage;
}

/* a key tap that is not the second of a double tap (KeyBinding.doubleTapInterval 0.2 s) */
static void press(int32_t key) {
    frames(20);
    tap(key);
}

int main(int argc, char** argv) {
    int stage;
    float before;

    start_game(argc, argv, "mode24");
    {
        kspcore_flight_ui_state s;
        memset(&s, 0, sizeof s);
        s.struct_size = sizeof s;
        CHECK(kspcore_flight_ui(sim, &s) == 0); /* no flight scene */
    }
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(100);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING && ui().stage_stack == 1 && ui().rotation == 0 && ui().hold_switch == 0);
    stage = stage_of_save();
    /* the gauges (WP-UE-72): on the pad the air is nearly that of sea level, nothing is steered */
    CHECK(kspcore_view_flight(sim)->atmosphere > 0.9f && kspcore_view_flight(sim)->atmosphere <= 1.0f);
    CHECK(kspcore_view_flight(sim)->ctrl_pitch == 0.0f && kspcore_view_flight(sim)->ctrl_z == 0.0f && !kspcore_view_flight(sim)->precision_mode);

    /* Space in the staging mode does not touch the rotation switch (its binding is the docking modes') */
    command(KSPCORE_CMD_DOCKING_ROTATION, 0, 0, 0.0, 0.0, NULL);

    press(KEY_DELETE);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING);
    /* Space: rotation / translation, and no staging */
    press(KEY_SPACE);
    CHECK(ui().rotation == 1);
    press(KEY_SPACE);
    CHECK(ui().rotation == 0);
    CHECK(stage_of_save() == stage);
    /* left Shift translates forward here: the throttle stays */
    before = throttle();
    hold(KEY_LSHIFT, 30);
    CHECK(throttle() == before);
    CHECK(kspcore_view_flight(sim)->ctrl_z != 0.0f); /* and the translation gauge moves */

    /* a double tap: Space then rotates only while held */
    press(KEY_SPACE);
    tap(KEY_SPACE);
    CHECK(ui().hold_switch == 1);
    frames(20);
    command(KSPCORE_CMD_DOCKING_ROTATION, 0, 0, 0.0, 0.0, NULL);
    hold(KEY_SPACE, 3);
    CHECK(ui().rotation == 1);
    {
        /* release */
        kspcore_input_frame in;
        const int32_t key = KEY_SPACE;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_up = &key;
        in.keys_up_count = 1;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
    }
    CHECK(ui().rotation == 0);
    press(KEY_SPACE);
    tap(KEY_SPACE);
    CHECK(ui().hold_switch == 0);

    /* Delete again: back to staging; left Shift opens the throttle */
    press(KEY_DELETE);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING);
    before = throttle();
    hold(KEY_LSHIFT, 30);
    CHECK(throttle() > before);

    /* Insert in the staging mode hides the stage stack, and staging is locked */
    press(KEY_INSERT);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING && ui().stage_stack == 0);
    press(KEY_SPACE);
    frames(50);
    CHECK(stage_of_save() == stage);
    press(KEY_INSERT);
    CHECK(ui().stage_stack == 1);

    /* the commands */
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_DOCKING, 0, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_MAP, 0, 0.0, 0.0, NULL); /* the map is KSPCORE_CMD_MAP_VIEW */
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING);
    command(KSPCORE_CMD_DOCKING_ROTATION, 1, 0, 0.0, 0.0, NULL);
    CHECK(ui().rotation == 1);

    /* i1 = 1, the press of a button: on, off, from one mode to another; staging hides and shows the stack (:307-386) */
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_DOCKING, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_MANEUVER_INFO, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_MANEUVER_INFO);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_MANEUVER_INFO, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_STAGING, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING && ui().stage_stack == 0);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_MANEUVER_INFO, 1, 0.0, 0.0, NULL);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_DOCKING, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING && ui().stage_stack == 0);
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_STAGING, 1, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING && ui().stage_stack == 1);

    /* the map view keeps the mode it was opened in (FlightUIModeController.cs:387) */
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_DOCKING);
    press(KEY_DELETE);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING);
    command(KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0, 0.0, NULL);
    CHECK(ui().mode == KSPCORE_FLIGHT_UI_STAGING);

    /* Insert from the docking mode hides the stack as well: only the map mode makes it a mode button (OnStagingPress, :307) */
    command(KSPCORE_CMD_FLIGHT_UI_MODE, KSPCORE_FLIGHT_UI_STAGING, 0, 0.0, 0.0, NULL);
    press(KEY_SPACE);
    frames(50);
    CHECK(stage_of_save() < stage); /* and Space stages again */

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.flight_mode ok\n");
    return 0;
}
