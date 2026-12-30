/*
 * WP-FIX-26: where the panels of a stock craft's fairing go after the deploy, frame by frame. NOT a test.
 *
 *   fairing_dump <game root> <core/data> <reduced models or -> <work dir> <craft> [pad|orbit] [frames] [every]
 *
 * With an install as the game root the parts have their own colliders; with core/testdata/GameData-mirror and tests/data/... the ones the tests have.
 */
#include "../../tests/capi/capi_followups_common.h"
#include "../../tests/capi/capi_craft.h"
#include "kspcore/kspcore_fairing.h"

#include <math.h>

static uint32_t base_part;
static double before[256][3];
static uint32_t ids[256];

static const kspcore_part_state* part_state(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    return NULL;
}

static void turn(const float* q, const double* v, int back, double* out) {
    const double s = back ? -1.0 : 1.0, x = s * q[0], y = s * q[1], z = s * q[2], w = q[3];
    const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = v[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = v[2] + w * t[2] + x * t[1] - y * t[0];
}

static void dump(int frame, int print) {
    const kspcore_fairing_panel* p;
    const size_t n = kspcore_fairing_panels(sim, &p);
    const kspcore_part_state* b = part_state(base_part);
    size_t i;
    CHECK(b != NULL);
    if (print) printf("frame %3d: %u vessels, %u parts, speed %.4f, alt %.3f\n", frame, craft_in(snap()), snap()->part_count, (double)active()->surface_speed, active()->altitude);
    for (i = 0; i < n; ++i) {
        double d[3], r[3], v = 0.0;
        int k;
        if ((p[i].flags & KSPCORE_FAIRING_FLYING) == 0) {
            memcpy(r, p[i].position, sizeof r);
        } else {
            for (k = 0; k < 3; ++k) d[k] = p[i].position[k] - b->position[k];
            turn(b->rotation, d, 1, r);
        }
        for (k = 0; k < 256 && ids[k] != 0 && ids[k] != p[i].id; ++k) {}
        if (ids[k] == p[i].id) v = dist3(r, before[k]) / 0.02;
        ids[k] = p[i].id;
        memcpy(before[k], r, sizeof r);
        if (print) printf("    panel %2u %s%s  part frame %9.3f %9.3f %9.3f   moved %8.2f m/s\n", p[i].id, (p[i].flags & KSPCORE_FAIRING_CAP) ? "cap" : "   ", (p[i].flags & KSPCORE_FAIRING_FLYING) ? " fly" : "    ", r[0], r[1], r[2], v);
    }
}

int main(int argc, char** argv) {
    char* args[6];
    static char saves[1024];
    const int count = argc > 7 ? atoi(argv[7]) : 60, every = argc > 8 ? atoi(argv[8]) : 1;
    const int orbit = argc > 6 && strcmp(argv[6], "orbit") == 0;
    int i;
    if (argc < 6) return 2;
    snprintf(saves, sizeof saves, "%s/saves", argv[4]);
    args[0] = argv[0], args[1] = argv[1], args[2] = argv[2], args[3] = strcmp(argv[3], "-") == 0 ? NULL : argv[3], args[4] = saves, args[5] = argv[5];
    start_game(6, args, "fairing_dump");
    if (orbit) {
        make_orbit_save(argv[5]);
        fly("orbit", 0);
    } else {
        CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
        enter_flight();
    }
    frames(150);
    base_part = part_with_button(active()->id, "DeployFairing", 0);
    CHECK(base_part != 0);
    {
        const kspcore_snapshot_view* s = snap();
        uint32_t k;
        const kspcore_part_state* b = part_state(base_part);
        for (k = 0; k < s->part_count; ++k) {
            double d[3], r[3];
            for (i = 0; i < 3; ++i) d[i] = s->parts[k].position[i] - b->position[i];
            turn(b->rotation, d, 1, r);
            if (r[1] > -3.0) printf("part %u at %.3f %.3f %.3f in the fairing's frame\n", s->parts[k].id, r[0], r[1], r[2]);
        }
    }
    {
        const double y[3] = {0.0, 1.0, 0.0}, *at = active()->root_position;
        double up[3];
        turn(active()->root_rotation, y, 0, up);
        printf("the craft leans by %.3f degrees\n", acos((up[0] * at[0] + up[1] * at[1] + up[2] * at[2]) / sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2])) * 57.29577951308232);
    }
    dump(-1, 1);
    command(KSPCORE_CMD_PART_EVENT, (int)base_part, 0, 0.0, 0.0, "DeployFairing");
    dump(0, 1);
    for (i = 1; i <= count; ++i) {
        frames(1);
        dump(i, i <= 8 || i % every == 0);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
