/*
 * WP-UE-17: the scene flow of the Unreal shell through the C ABI, on the repository's GameData mirror: menu -> flight -> F5 -> F9 ->
 * pause menu -> revert -> main menu -> resume quicksave -> main menu -> second launch. Checks the HighLogic event order of WP-42 (request,
 * switch, loaded, gui per scene load), that the pause stops time, and that a quickload restores the quicksaved state.
 *
 * "The quicksaved state" is what KSP persists: a save written right after the load equals quicksave.sfs, line for line, except
 * ModuleReactionWheel's stateString (a status text that OnStart rewrites before the first FixedUpdate, ModuleReactionWheel.cs:79).
 * The snapshot hash is not the same: its positions are in core's world axes, whose turn against the rotating planet is not part of a
 * save. The craft's position in the planet's own axes is compared instead: the root part's right after the load, the centre of mass
 * one frame later (before the first fixed step core's CoMD is not yet the loaded vessel's).
 *
 *   capi_scene_flow <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_view.h"

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            printf("FAIL %s:%d: %s (last error: %s)\n", __FILE__, __LINE__, #cond, kspcore_last_error()); \
            kspcore_game_shutdown();                                                                    \
            exit(1);                                                                                    \
        }                                                                                               \
    } while (0)

/* UnityEngine.KeyCode */
#define KEY_ESCAPE 27
#define KEY_SPACE 32
#define KEY_F5 286
#define KEY_F9 290
#define KEY_Z 122

static kspcore_sim* sim;
static float real_time;
static const char* saves_dir;

static void frame_keys(const int32_t* down, int32_t n_down, const int32_t* up, int32_t n_up) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_down = down;
    in.keys_down_count = n_down;
    in.keys_held = down;
    in.keys_held_count = n_down;
    in.keys_up = up;
    in.keys_up_count = n_up;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
}

static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) frame_keys(NULL, 0, NULL, 0);
}

static void tap(int32_t key) {
    frame_keys(&key, 1, NULL, 0);
    frame_keys(NULL, 0, &key, 1);
}

/* the scene load requested by the frames so far (the event of the current snapshot), -1 when there is none */
static int requested_scene(void) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    int r = -1;
    for (i = 0; i < s->event_count; ++i)
        if (s->events[i].kind == KSPCORE_EVENT_SCENE_LOAD_REQUESTED) r = s->events[i].a;
    return r;
}

/* the director's part: one frame ends the old scene, then the new one is loaded and runs its first frames */
static void load_requested(int scene) {
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    CHECK(kspcore_game_current_scene(sim) == scene);
}

static double ut(void) { return kspcore_snapshot(sim)->frame.ut; }

static kspcore_pause_menu pause_menu(void) {
    kspcore_pause_menu m;
    memset(&m, 0, sizeof m);
    m.struct_size = sizeof m;
    CHECK(kspcore_game_pause_menu(sim, &m) == 1);
    return m;
}

static void set_pause(int on) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = KSPCORE_CMD_PAUSE;
    c.i0 = on;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    frames(1);
}

/* the staging stack as text: the current stage, then each stage's number and icons */
static void staging_text(char* out, size_t size) {
    const kspcore_staging_view* v = kspcore_view_staging(sim);
    size_t at = 0;
    uint32_t s, i;
    CHECK(v != NULL);
    at += (size_t)snprintf(out, size, "current %d, %u stages:", v->current_stage, v->stage_count);
    for (s = 0; s < v->stage_count; ++s) {
        at += (size_t)snprintf(out + at, size - at, " [%d:", v->stages[s].inverse_stage);
        for (i = 0; i < v->stages[s].icon_count; ++i) {
            const kspcore_staging_icon* k = &v->icons[v->stages[s].first_icon + i];
            at += (size_t)snprintf(out + at, size - at, " %s%s", k->icon, k->grouped ? "+" : "");
        }
        at += (size_t)snprintf(out + at, size - at, "]");
        CHECK(at < size);
    }
}

static char direct_staging[4096]; /* of the first launch */

/* the staging of this flight equals the direct launch's (a flight without it has no stages and Space does nothing) */
static void check_staging(const char* label) {
    static char now[4096];
    staging_text(now, sizeof now);
    printf("staging %s: %s\n", label, now);
    printf("G force %s: %.3f\n", label, kspcore_view_flight(sim)->g_force);
    CHECK(kspcore_view_flight(sim)->g_force < 2.0); /* a craft standing on the pad */
    CHECK(strcmp(now, direct_staging) == 0);
}

/* Space activates the next stage */
static void space_activates(const char* label) {
    const int32_t before = kspcore_view_staging(sim)->current_stage;
    CHECK(before > 0);
    frames(100); /* the keys do nothing until the loaded craft is off rails */
    tap(KEY_SPACE);
    frames(20);
    printf("Space %s: current stage %d -> %d\n", label, before, kspcore_view_staging(sim)->current_stage);
    CHECK(kspcore_view_staging(sim)->current_stage == before - 1);
}

typedef struct state {
    double ut;
    uint32_t parts;
    double altitude, com[3];
    double fixed[3]; /* the centre of mass in the dominant body's own axes */
    double root[3];  /* the root part's transform, same axes */
    int32_t situation;
    uint64_t hash;
} state;

/* conj(rotation) * (world - position) * rotation of the dominant body */
static void body_fixed(const kspcore_snapshot_view* s, const double* world, double* out) {
    uint32_t i;
    for (i = 0; i < s->body_count; ++i) {
        const kspcore_body_state* b = &s->bodies[i];
        if ((b->flags & KSPCORE_BODY_DOMINANT) == 0) continue;
        {
            const double x = -b->rotation[0], y = -b->rotation[1], z = -b->rotation[2], w = b->rotation[3];
            const double v[3] = {world[0] - b->position[0], world[1] - b->position[1], world[2] - b->position[2]};
            const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
            out[0] = v[0] + w * t[0] + y * t[2] - z * t[1];
            out[1] = v[1] + w * t[1] + z * t[0] - x * t[2];
            out[2] = v[2] + w * t[2] + x * t[1] - y * t[0];
        }
        return;
    }
    CHECK(0 && "no dominant body");
}

/* metres between two body-fixed positions */
static double metres(const double* a, const double* b) {
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}
static double apart(state a, state b) { return metres(a.root, b.root); }

static state read_state(void) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    state st;
    CHECK(s->vessel_count >= 1);
    st.ut = s->frame.ut;
    st.parts = s->part_count;
    st.altitude = s->vessels[0].altitude;
    memcpy(st.com, s->vessels[0].com, sizeof st.com);
    body_fixed(s, s->vessels[0].com, st.fixed);
    body_fixed(s, s->vessels[0].root_position, st.root);
    st.situation = s->vessels[0].situation;
    st.hash = kspcore_snapshot_hash(s);
    return st;
}

/* lines of two saves of folder "flow" that differ, not counting stateString. With `flight_save` the second file was written by
 * kspcore_game_save in the flight scene, which re-captures the live vessels (GamePersistence.SaveGame, GamePersistence.cs:8-22):
 * then these lines may differ too, each checked for what it may become, and every other line is still compared exactly:
 *   scene      Game.Updated(LOADING) (Game.cs:381) makes it SPACECENTER (5) from the quicksave's FLIGHT (7);
 *   ctrl, mass values of the loaded vessel that its first FixedUpdate has not set yet (the save is taken before any frame): ctrl
 *              False, the pod's mass without its three kerbals (PartLoader takes their seat mass off the prefab);
 *   SMA .. MNA the orbit of the landed vessel, recomputed from the loaded position (1e-3 relative). */
static int save_differences(const char* a, const char* b, int flight_save) {
    static const char* orbit_keys[] = {"SMA", "ECC", "INC", "LPE", "LAN", "MNA"};
    char path[1024], line_a[4096], line_b[4096];
    FILE *fa, *fb;
    int differ = 0, lines = 0, scene_changed = 0;
    snprintf(path, sizeof path, "%s/flow/%s.sfs", saves_dir, a);
    fa = fopen(path, "r");
    snprintf(path, sizeof path, "%s/flow/%s.sfs", saves_dir, b);
    fb = fopen(path, "r");
    CHECK(fa != NULL && fb != NULL);
    for (;;) {
        const char* ra = fgets(line_a, sizeof line_a, fa);
        const char* rb = fgets(line_b, sizeof line_b, fb);
        char ka[64] = "", kb[64] = "", va[256] = "", vb[256] = "";
        int k, allowed = 0;
        if (ra == NULL && rb == NULL) break;
        CHECK(ra != NULL && rb != NULL);
        ++lines;
        if (strcmp(line_a, line_b) == 0 || strstr(line_a, "stateString = ") != NULL) continue;
        sscanf(line_a, " %63s = %255s", ka, va);
        sscanf(line_b, " %63s = %255s", kb, vb);
        if (flight_save && strcmp(ka, kb) == 0) {
            if (strcmp(ka, "scene") == 0) allowed = strcmp(va, "7") == 0 && strcmp(vb, "5") == 0, scene_changed += allowed;
            if (strcmp(ka, "ctrl") == 0) allowed = strcmp(va, "True") == 0 && strcmp(vb, "False") == 0;
            if (strcmp(ka, "mass") == 0) allowed = fabs(atof(va) - 3 * 0.094 - atof(vb)) < 1e-5;
            for (k = 0; k < 6; ++k)
                if (strcmp(ka, orbit_keys[k]) == 0) allowed = fabs(atof(va) - atof(vb)) <= 1e-3 * (1.0 + fabs(atof(va)));
        }
        if (!allowed) {
            printf("line %d: %s  vs  %s", lines, line_a, line_b);
            ++differ;
        }
    }
    fclose(fa);
    fclose(fb);
    CHECK(lines > 1000);
    CHECK(scene_changed == flight_save);
    return differ;
}

static void print_state(const char* label, state s) {
    printf("%s: ut %.17g parts %u alt %.17g com %.17g %.17g %.17g sit %d hash %016llx\n", label, s.ut, s.parts, s.altitude, s.com[0],
           s.com[1], s.com[2], s.situation, (unsigned long long)s.hash);
}

static void launch(const char* save, const char* craft) {
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save) == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    state saved, loaded, loaded_again, reverted, resumed, launched;
    kspcore_pause_menu m;
    uint32_t serial;
    double t;
    char expected[2048];
    const char* events;

    if (argc < 6) {
        printf("usage: capi_scene_flow game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(strcmp(kspcore_game_localize("#autoLOC_360539", NULL), "Resume Flight") == 0);

    /* the quicksave of an earlier run of this test */
    {
        char path[1024];
        snprintf(path, sizeof path, "%s/flow/quicksave.sfs", saves_dir);
        remove(path);
    }

    /* menu -> flight */
    launch("flow", argv[5]);
    frames(100);
    launched = read_state();
    print_state("launched", launched);
    CHECK(launched.parts == 73);
    staging_text(direct_staging, sizeof direct_staging);
    printf("staging of the direct launch: %s\n", direct_staging);
    CHECK(kspcore_view_staging(sim)->stage_count > 1 && kspcore_view_staging(sim)->current_stage == (int32_t)kspcore_view_staging(sim)->stage_count);
    m = pause_menu();
    printf("pause menu: title '%s' revert %d/%d/%d load %d/%d save %d/%d menu %d clear %d confirm %d age '%s'\n", m.title, m.revert_shown,
           m.revert_enabled, m.revert_to_launch, m.load_shown, m.has_quicksave, m.save_shown, m.save_enabled, m.main_menu_shown,
           m.clear_to_save, m.confirm_exit, m.revert_age);
    CHECK(m.paused == 0 && m.pause_unlocked == 1);
    CHECK(m.revert_shown == 1 && m.revert_enabled == 1 && m.revert_to_launch == 1);
    CHECK(m.load_shown == 1 && m.has_quicksave == 0 && m.save_shown == 1 && m.save_enabled == 1 && m.main_menu_shown == 1);

    /* F5: the state of the frame that saved */
    {
        const int32_t f5 = KEY_F5;
        frame_keys(&f5, 1, NULL, 0);
        saved = read_state();
        frame_keys(NULL, 0, &f5, 1);
    }
    CHECK(kspcore_game_has_quicksave(sim) == 1);
    print_state("saved", saved);
    frames(200);
    CHECK(ut() > saved.ut + 3.0);

    /* F9 (QuickSaveLoad.Update): the quickload queues the FLIGHT scene */
    {
        const int32_t f9 = KEY_F9;
        int i;
        frame_keys(&f9, 1, NULL, 0);
        for (i = 0; i < 200 && requested_scene() < 0; ++i) frame_keys(&f9, 1, NULL, 0);
        CHECK(requested_scene() == KSPCORE_SCENE_FLIGHT);
    }
    load_requested(KSPCORE_SCENE_FLIGHT);
    loaded = read_state();
    print_state("loaded", loaded);
    CHECK(kspcore_game_save(sim, "flow", "after_load") == 1);
    CHECK(save_differences("quicksave", "after_load", 1) == 0);
    printf("quicksaved -> loaded: %.6f m in the planet's axes, altitude %+.9f m\n", apart(saved, loaded), loaded.altitude - saved.altitude);
    CHECK(apart(saved, loaded) < 0.01 && fabs(loaded.altitude - saved.altitude) < 0.01);
    frames(1);
    {
        const state one = read_state();
        printf("centre of mass one frame after the load: %.6f m from the quicksaved one\n", metres(saved.fixed, one.fixed));
        CHECK(metres(saved.fixed, one.fixed) < 0.01);
    }
    frames(100);
    check_staging("after the quickload");
    space_activates("after the quickload");

    /* the same quickload twice gives the same state */
    CHECK(kspcore_game_quickload(sim) == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    loaded_again = read_state();
    print_state("loaded again", loaded_again);
    printf("loaded -> loaded again: %.6f m\n", apart(loaded, loaded_again));
    CHECK(loaded_again.ut == loaded.ut && apart(loaded, loaded_again) < 0.01);
    CHECK(loaded.ut == saved.ut);
    CHECK(loaded.parts == saved.parts && loaded.situation == saved.situation);
    frames(50);
    check_staging("after the second quickload");

    /* the PAUSE key is core's to read, the menu the shell's */
    serial = pause_menu().pause_key_serial;
    tap(KEY_ESCAPE);
    CHECK(pause_menu().pause_key_serial == serial + 1);
    set_pause(1);
    m = pause_menu();
    CHECK(m.paused == 1);
    t = ut();
    frames(100);
    CHECK(ut() == t);
    tap(KEY_ESCAPE);
    CHECK(pause_menu().pause_key_serial == serial + 2);
    set_pause(0);
    frames(10);
    CHECK(pause_menu().paused == 0);
    CHECK(ut() > t + 0.1);

    /* revert to launch from the paused menu */
    set_pause(1);
    CHECK(kspcore_game_revert_to_launch(sim) == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    reverted = read_state();
    print_state("reverted", reverted);
    frames(10);
    CHECK(pause_menu().paused == 0);
    CHECK(ut() > reverted.ut + 0.1);
    check_staging("after the revert");
    space_activates("after the revert");
    /* every flight scene takes its own launch state (FlightDriver.PostInit, FlightDriver.cs:376, a few frames after it starts): after a
     * quickload on the pad "Revert to Launch" goes back to the loaded flight, not to the first roll-out */
    CHECK(reverted.parts == 73 && reverted.ut >= loaded_again.ut && reverted.ut < loaded_again.ut + 0.5);

    /* quit to the main menu, resume the quicksave from it */
    set_pause(1);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    load_requested(KSPCORE_SCENE_MAINMENU);
    frames(5);
    CHECK(kspcore_snapshot(sim)->part_count == 0);
    /* the loader and writer alone: out of a flight nothing is re-captured, so the loaded quicksave is written back line for line */
    CHECK(kspcore_game_load(sim, "flow", "quicksave") == 1);
    CHECK(kspcore_game_save(sim, "flow", "round_trip") == 1);
    CHECK(save_differences("quicksave", "round_trip", 0) == 0);
    CHECK(kspcore_game_resume_flight(sim, "flow", "quicksave") == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    resumed = read_state();
    print_state("resumed", resumed);
    CHECK(kspcore_game_save(sim, "flow", "after_resume") == 1);
    CHECK(save_differences("quicksave", "after_resume", 1) == 0);
    CHECK(resumed.ut == loaded.ut && apart(loaded, resumed) < 0.01);
    frames(20);
    check_staging("resumed from the main menu");

    /* a second launch in the same sim */
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    load_requested(KSPCORE_SCENE_MAINMENU);
    frames(2);
    launch("flow2", argv[5]);
    frames(20);
    CHECK(read_state().parts == 73);
    check_staging("of the second launch");
    space_activates("after a launch");
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    load_requested(KSPCORE_SCENE_MAINMENU);
    frames(2);

    /* HighLogic's events: request, switch, loaded, gui for every load (WP-42's order), nothing else */
    events = kspcore_game_scene_events(sim);
    {
        static const int to[] = {7, 7, 7, 7, 2, 7, 2, 7, 2};
        int from = 2, i;
        size_t at = 0;
        for (i = 0; i < (int)(sizeof to / sizeof to[0]); ++i) {
            at += (size_t)snprintf(expected + at, sizeof expected - at, "request:%d\nswitch:%d>%d\nloaded:%d\ngui:%d\n", to[i], from, to[i],
                                   to[i], to[i]);
            from = to[i];
        }
    }
    printf("events:\n%s", events);
    CHECK(strcmp(events, expected) == 0);
    kspcore_sim_destroy(sim);

    /* a new sim (a cold start of the shell): the quicksave resumes without a game having been started */
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_game_resume_flight(sim, "flow", "quicksave") == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    resumed = read_state();
    print_state("resumed in a new sim", resumed);
    CHECK(resumed.parts == 73 && resumed.ut == loaded.ut);
    frames(20);
    check_staging("resumed in a new sim");
    space_activates("in a flight resumed at a cold start");
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_scene_flow: ok\n");
    return 0;
}
