/*
 * WP-FIX-16: the simulation is destroyed in the middle of every scene, the game shut down and started again in the same process, twice.
 *
 *   capi_lifetime <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> [rounds] [only this case]
 *
 * Each case starts the process-level game (kspcore_game_init, load_database, kspcore_sim_create, a new game), plays into its scene, leaves
 * work of the scene unfinished (engines on, debris, coroutines, a kerbal on a ladder, a part at the cursor, an unanswered scene load) and
 * calls kspcore_sim_destroy and kspcore_game_shutdown there. What must hold:
 *   - no crash; under AddressSanitizer (preset linux-asan) no use of freed memory
 *   - a restarted game is a new game: every round of a case reaches the state of its first round, bit for bit (kspcore_snapshot_hash).
 *     The compared values come from separate runs of the same inputs, the first in a process that has not run the case before
 *   - no process-wide pointer or list of kspcore's headers is left with an object of the sim (generated lifetime_probe.cpp, tools/wpfix16/
 *     static_probe.py; not on MSVC): it would point to freed memory
 * With 0 rounds the program plays one case and ends without destroying anything (against kspcore_game.h, but a shell may do it).
 * The kerbals' data is SYNTHETIC (tests/data/wp32b), as in capi.eva.
 */
#include "capi_followups_common.h"
#include "capi_craft.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_eva.h"

#define KEY_Z 122

#ifdef KSP_LIFETIME_PROBE
void lifetime_probe(FILE* out);

/* pointers that may stay set: what they point to is no object of a simulation and lives as long as the process */
static const char* const of_the_process[] = {
    "ksp::SpaceNavigator::instance_", /* the 3D mouse, or the stand-in for none: unique_ptr in space_navigator.cpp, SpaceNavigatorNoDevice.cs:13 */
};

/* the pointers and lists that still hold something. Hooks (std::function) are printed with KSP_LIFETIME_HOOKS set */
static int left_behind(void) {
    char line[256], *kind, *name, *value;
    size_t i;
    int n = 0;
    FILE* f = tmpfile();
    CHECK(f != NULL);
    lifetime_probe(f);
    rewind(f);
    while (fgets(line, sizeof line, f) != NULL) {
        kind = strtok(line, "\t");
        name = strtok(NULL, "\t");
        value = strtok(NULL, "\n");
        CHECK(kind != NULL && name != NULL && value != NULL);
        if (strcmp(value, "null") == 0 || strcmp(value, "0") == 0 || strcmp(value, "empty") == 0) continue;
        if (strcmp(kind, "hook") == 0) {
            if (getenv("KSP_LIFETIME_HOOKS") != NULL) printf("    hook left: %s\n", name);
            continue;
        }
        for (i = 0; i < sizeof of_the_process / sizeof of_the_process[0] && strcmp(name, of_the_process[i]) != 0; ++i) {}
        if (i < sizeof of_the_process / sizeof of_the_process[0]) continue;
        printf("    LEFT BEHIND: %s %s = %s\n", kind, name, value);
        ++n;
    }
    fclose(f);
    return n;
}
#else
static int left_behind(void) { return 0; }
#endif

static void go(int scene) {
    frames(1);
    CHECK(requested_scene() == scene);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    CHECK(kspcore_game_current_scene(sim) == scene);
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(20);
}

/* off the pad: engines, exhaust, launch clamps left behind as vessels of their own */
static void fly_away(const char* craft) {
    launch(craft);
    tap(KEY_Z);
    tap(KEY_SPACE);
    frames(150);
    CHECK(craft_in(snap()) > 1);
}

static uint32_t kerbal_outside(void) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i, id = 0;
    kspcore_eva_state e;
    for (i = 0; i < s->part_count && id == 0; ++i)
        if (strcmp(kspcore_game_model_name(s->parts[i].model_id), "mk1-3pod") == 0) id = s->parts[i].id;
    CHECK(id != 0);
    id = kspcore_eva_start(sim, id, 0, KSPCORE_EVA_ANY_HATCH);
    CHECK(id != 0);
    frames(30);
    memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    CHECK(kspcore_eva_get_state(sim, id, &e) == 1);
    CHECK((e.flags & KSPCORE_EVA_READY) != 0);
    printf("    the kerbal is in \"%s\"\n", e.fsm_state);
    return id;
}

/* ---- the cases: each returns in its scene, in the middle of something ------------------------------------------------------------ */

static void in_no_scene(const char* craft) {
    (void)craft;
    frames(2);
}

static void in_flight(const char* craft) { fly_away(craft); }

/* the player has pressed F9: the load is queued, the shell has not answered it */
static void in_flight_load_queued(const char* craft) {
    launch(craft);
    CHECK(kspcore_game_quicksave(sim) == 1);
    n_seen = 0;
    CHECK(kspcore_game_quickload(sim) == 1);
    frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_FLIGHT);
}

static void in_flight_map(const char* craft) {
    fly_away(craft);
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0, 0.0, NULL);
    frames(5);
    command(KSPCORE_CMD_PAUSE, 1, 0, 0.0, 0.0, NULL);
}

/* on the ladder of a pod: the kerbal holds a reference to a part of another vessel */
static void in_eva(const char* craft) {
    launch(craft);
    kerbal_outside();
}

/* the kerbal has let go and falls beside the ship; the ship is the active vessel again */
static void in_eva_falling(const char* craft) {
    int32_t ship;
    const int32_t space = KEY_SPACE;
    launch(craft);
    ship = active()->id;
    kerbal_outside();
    frame_keys(&space, 1);
    frames(20);
    CHECK(vessel(ship) != NULL && active()->id != ship);
}

static void in_editor(const char* craft) {
    const kspcore_editor_part_info* parts;
    kspcore_editor_part_query q;
    kspcore_editor_view v;
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    go(KSPCORE_SCENE_EDITOR);
    frames(3);
    /* through the craft browser, which renames the retired parts of an old craft (KSPCORE_EDITOR_START_FILE does not, as in KSP) */
    CHECK(kspcore_editor_load_craft(sim, craft, 0) == 1);
    frames(10);
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_editor_get(sim, &v) == 1);
    printf("    %u parts, \"%s\", state %s\n", (unsigned)v.part_count, v.ship_name, v.state);
    CHECK(v.part_count > 10);
    /* a new part at the cursor */
    memset(&q, 0, sizeof q);
    q.struct_size = sizeof q;
    q.group = -1;
    q.search = "mk1pod";
    CHECK(kspcore_editor_parts(sim, &q, &parts, NULL) > 0);
    command(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, 0.0, parts[0].name);
    frames(5);
}

/* after a flight, whose vessels the space center then holds on rails */
static void in_space_center(const char* craft) {
    fly_away(craft);
    CHECK(kspcore_game_save(sim, save_folder, "persistent") == 1);
    n_seen = 0;
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    go(KSPCORE_SCENE_SPACECENTER);
    frames(20);
}

static void in_tracking_station(const char* craft) {
    in_space_center(craft);
    n_seen = 0;
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_TRACKSTATION) == 1);
    go(KSPCORE_SCENE_TRACKSTATION);
    frames(20);
}

static const struct {
    const char* name;
    void (*play)(const char*);
} cases[] = {
    {"no scene", in_no_scene},
    {"flight", in_flight},
    {"flight, a quickload queued", in_flight_load_queued},
    {"flight, map view, paused", in_flight_map},
    {"flight, a kerbal on the ladder", in_eva},
    {"flight, a kerbal falling", in_eva_falling},
    {"editor, a part at the cursor", in_editor},
    {"space center", in_space_center},
    {"tracking station", in_tracking_station},
};
#define CASES ((int)(sizeof cases / sizeof cases[0]))

int main(int argc, char** argv) {
    uint64_t first[CASES];
    const int rounds = argc > 6 ? atoi(argv[6]) : 3;
    const int only = argc > 7 ? atoi(argv[7]) : -1;
    int round, c, differ = 0, left = 0;
    if (argc > 3) extraction_root = argv[3];
    if (rounds == 0) { /* what a program does that just ends: exit() runs the destructors of the statics with the simulation alive */
        CHECK(only >= 0 && only < CASES);
        start_game(argc, argv, "lifetime");
        cases[only].play(argv[5]);
        printf("capi.lifetime: %s, the process ends\n", cases[only].name);
        return 0;
    }
    for (round = 0; round < rounds; ++round) {
        for (c = 0; c < CASES; ++c) {
            uint64_t h;
            if (only >= 0 && c != only) continue;
            printf("round %d, %s\n", round + 1, cases[c].name);
            real_time = 0.0f;
            n_seen = 0;
            start_game(argc, argv, "lifetime");
            cases[c].play(argv[5]);
            h = kspcore_snapshot_hash(kspcore_snapshot(sim));
            kspcore_sim_destroy(sim);
            sim = NULL;
            kspcore_game_shutdown();
            left += left_behind();
            printf("    state %016llx\n", (unsigned long long)h);
            if (round == 0) first[c] = h;
            else if (h != first[c]) {
                printf("    differs from round 1: %016llx\n", (unsigned long long)first[c]);
                ++differ;
            }
        }
    }
    if (differ != 0) {
        printf("FAIL: %d restarted games did not reach the state of the first\n", differ);
        return 1;
    }
    if (left != 0) {
        printf("FAIL: %d pointers or lists still held something after kspcore_sim_destroy\n", left);
        return 1;
    }
    printf("capi.lifetime: ok\n");
    return 0;
}
