/* probe (scratch): craft on the pad, 10 s, quicksave, quickload, 10 s; prints what changes */
#include "capi_followups_common.h"

typedef struct rel { uint32_t id; double p[3]; } rel;

static void to_body(const double* world, double* out) { body_fixed(world, out); }

static void qrot_inv(const float* q, const double* v, double* out) {
    const double x = -q[0], y = -q[1], z = -q[2], w = q[3];
    const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = v[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = v[2] + w * t[2] + x * t[1] - y * t[0];
}

static int capture(rel* r, int cap, const kspcore_vessel_state* v) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    int n = 0, k;
    for (i = 0; i < s->part_count && n < cap; ++i) {
        const kspcore_part_state* p = &s->parts[i];
        double d[3];
        if (p->vessel_id != v->id) continue;
        for (k = 0; k < 3; ++k) d[k] = p->position[k] - v->root_position[k];
        qrot_inv(v->root_rotation, d, r[n].p);
        r[n].id = p->id;
        ++n;
    }
    return n;
}

static rel base_rel[1024];
static int n_base;
static double base_root[3];
static int32_t main_id;
static int exploded, died, created, every;

static void phase(const char* name, int nframes) {
    int i, k, j;
    double maxmove = 0.0, maxdef = 0.0;
    for (i = 0; i <= nframes; ++i) {
        if (i) {
            n_seen = 0;
            frames(1);
            for (k = 0; k < n_seen; ++k) {
                if (seen[k].kind == KSPCORE_EVENT_PART_EXPLODED) ++exploded;
                if (seen[k].kind == KSPCORE_EVENT_PART_DIED) ++died;
                if (seen[k].kind == KSPCORE_EVENT_VESSEL_CREATED) ++created;
            }
        }
        const kspcore_vessel_state* v = vessel(main_id);
        if (v == NULL) v = active();
        {
            static rel now[1024];
            const int n = capture(now, 1024, v);
            double pos[3], move, def = 0.0;
            uint32_t worst = 0;
            to_body(v->root_position, pos);
            move = dist3(pos, base_root);
            for (k = 0; k < n; ++k)
                for (j = 0; j < n_base; ++j)
                    if (base_rel[j].id == now[k].id) {
                        const double d = dist3(base_rel[j].p, now[k].p);
                        if (d > def) { def = d; worst = now[k].id; }
                        break;
                    }
            if (move > maxmove) maxmove = move;
            if (def > maxdef) maxdef = def;
            if (every && i % every == 0)
                printf("  %s f%4d parts %4u vessels %u sit %d flags %u alt %.3f vs %.3f vv %.3f move %.4f deform %.4f (part %u) expl %d died %d\n", name, i,
                       v->part_count, snap()->vessel_count, v->situation, v->flags, v->altitude, v->surface_speed, v->vertical_speed, move, def, worst,
                       exploded, died);
        }
    }
    printf("RESULT %s parts %u vessels %u expl %d died %d created %d maxmove %.4f maxdeform %.4f\n", name, active()->part_count, snap()->vessel_count,
           exploded, died, created, maxmove, maxdef);
}

int main(int argc, char** argv) {
    /* root data reduced saves craft [every] [nframes] [reload-count] */
    const int nframes = argc > 7 ? atoi(argv[7]) : 500;
    const int reloads = argc > 8 ? atoi(argv[8]) : 1;
    int r;
    every = argc > 6 ? atoi(argv[6]) : 0;
    start_game(argc, argv, "probe");
    n_seen = 0;
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(1);
    main_id = snap()->frame.active_vessel_id;
    n_base = capture(base_rel, 1024, active());
    to_body(active()->root_position, base_root);
    printf("LAUNCH parts %u\n", active()->part_count);
    phase("before", nframes);
    for (r = 0; r < reloads; ++r) {
        CHECK(kspcore_game_quicksave(sim) == 1);
        frames(1);
        CHECK(kspcore_game_quickload(sim) == 1);
        enter_flight();
        main_id = snap()->frame.active_vessel_id;
        exploded = died = created = 0;
        n_base = capture(base_rel, 1024, active());
        to_body(active()->root_position, base_root);
        printf("LOADED parts %u\n", active()->part_count);
        phase("after", nframes);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
