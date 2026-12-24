/*
 * WP-FIX-13: a stock craft on the launch pad, through the C ABI: launched, 10 s, quicksaved, loaded again, 10 s. The craft must not lose a
 * part or a vessel, must stand upright and must come to rest where it rested before the save. The limits are not derived from the run: a
 * craft stands on a level pad, so its root may not lean (MAX_TILT). A craft still PRELAUNCH is set down anew by a load (Vessel.cs:2403), so
 * it may hop and fall again (legs saved compressed): only where it comes to rest is compared (MAX_SHIFT).
 *
 *   capi_pad_reload <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> [report|whole [launch site]]
 *
 * With `report` nothing is judged: the run prints its row (also when the save is refused because the craft still moves, or the launch fails),
 * which is how the table of all stock craft in STATUS.md (WP-FIX-13) was made. With `whole` (WP-FIX-18) only the parts are judged: none may
 * break off, explode or die, before the save and after the load; a plane's root does not stand upright and may roll a little on its wheels.
 */
#include "capi_followups_common.h"

#define FRAMES 500   /* 10 s at 50 Hz */
#define MAX_TILT 2.0 /* degrees from the local vertical; the pad is level */
#define MAX_SHIFT 0.05 /* m between the places of rest before the save and after the load */

typedef struct run_stats {
    uint32_t parts;
    double tilt, move, speed, end[3]; /* end: body-fixed, after the last frame */
    int exploded, died, created;
} run_stats;

/* the angle between the root part's up axis and the local vertical, degrees */
static double tilt_of(const kspcore_vessel_state* v) {
    const double x = v->root_rotation[0], y = v->root_rotation[1], z = v->root_rotation[2], w = v->root_rotation[3];
    const double up[3] = {2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)};
    const double* p = v->root_position;
    const double r = sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    double c = (up[0] * p[0] + up[1] * p[1] + up[2] * p[2]) / r;
    if (c > 1.0) c = 1.0;
    return acos(c) * 57.29577951308232;
}

static run_stats run(void) {
    run_stats s;
    double start[3], now[3], before[3];
    int i, k;
    memset(&s, 0, sizeof s);
    body_fixed(active()->root_position, start);
    memcpy(before, start, sizeof before);
    for (i = 1; i <= FRAMES; ++i) {
        n_seen = 0;
        frames(1);
        for (k = 0; k < n_seen; ++k) {
            if (seen[k].kind == KSPCORE_EVENT_PART_EXPLODED) ++s.exploded;
            if (seen[k].kind == KSPCORE_EVENT_PART_DIED) ++s.died;
            if (seen[k].kind == KSPCORE_EVENT_VESSEL_CREATED) ++s.created;
        }
        body_fixed(active()->root_position, now);
        if (dist3(start, now) > s.move) s.move = dist3(start, now);
        if (i == FRAMES) s.speed = dist3(before, now) / 0.02;
        memcpy(before, now, sizeof before);
    }
    memcpy(s.end, now, sizeof s.end);
    s.parts = active()->part_count;
    s.tilt = tilt_of(active());
    return s;
}

static void print(const char* phase, const run_stats* s, uint32_t parts_at_start) {
    printf("%s: parts %u of %u, exploded %d, died %d, new vessels %d, tilt %.2f deg, largest move %.3f m, speed at the end %.3f m/s\n", phase, s->parts,
           parts_at_start, s->exploded, s->died, s->created, s->tilt, s->move, s->speed);
}

int main(int argc, char** argv) {
    const int report = argc > 6 && strcmp(argv[6], "report") == 0;
    const int whole = argc > 6 && strcmp(argv[6], "whole") == 0;
    run_stats a, b;
    uint32_t launched;
    int quicksaved;
    start_game(argc, argv, "pad");
    n_seen = 0;
    CHECK(kspcore_game_launch_craft(sim, argv[5], argc > 7 ? argv[7] : "LaunchPad") == 1);
    frames(1);
    if (kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) != 1) {
        printf("launch failed: %s\n", kspcore_last_error());
        kspcore_game_shutdown();
        return report ? 0 : 1;
    }
    frames(1);
    launched = active()->part_count;
    printf("spawn: parts %u\n", launched);
    a = run();
    print("before", &a, launched);
    quicksaved = kspcore_game_quicksave(sim) == 1;
    printf("quicksave: %s\n", quicksaved ? "taken" : "refused");
    if (quicksaved) {
        frames(1);
        CHECK(kspcore_game_quickload(sim) == 1);
        enter_flight();
    } else {
        save("moving");
        fly("moving", -1);
    }
    printf("loaded: parts %u\n", active()->part_count);
    b = run();
    print("after", &b, a.parts);
    printf("place of rest after the load: %.3f m from the one before the save\n", dist3(a.end, b.end));
    if (whole) {
        CHECK(a.parts == launched && b.parts == launched);
        CHECK(a.exploded + a.died + a.created + b.exploded + b.died + b.created == 0);
    } else if (!report) {
        CHECK(quicksaved); /* a craft that stands on the pad may be quicksaved (QuickSaveLoad.cs:189: not while moving) */
        CHECK(a.parts == launched && b.parts == launched);
        CHECK(a.exploded + a.died + a.created + b.exploded + b.died + b.created == 0);
        CHECK(a.tilt < MAX_TILT && b.tilt < MAX_TILT);
        CHECK(dist3(a.end, b.end) < MAX_SHIFT);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
