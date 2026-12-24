/*
 * WP-PERF-1: per-frame timing of the flight host through the C ABI, on the script of tests/capi/capi_flight_slice.c (PhysProf-M2 on the
 * LaunchPad, 100 settle frames, then Z / T / Space). Developer tool, no gate: frame_bench.py runs it in interleaved pairs.
 *
 * capi_flight_slice prints "CPU time" from clock(), which is wall time with the MSVC runtime, and its loop also contains the test's own
 * HUD probe. Here every call is timed alone with the time stamp counter on one pinned core. The simulation is deterministic, so frame k
 * does the same work in every run: the script takes, per frame, the minimum over the runs, which removes preemption and most of the
 * load of other processes.
 *
 * argv: game_root data_dir reduced_model_dir saves_dir craft frames out.bin [core=N] [map=FRAME] [noviews] [probe] [digest] [rest] [toggle=N]
 * out.bin: float64 nanoseconds, COLUMNS per frame: kspcore_frame, the view getters, kspcore_fx, the HUD probe,
 * then the stages of a KSPCORE_FRAME_PROFILE build (zero otherwise).
 * digest: also hashes everything the C ABI publishes, over a flight with three more stagings and the map on and off (frame_digest.h);
 * equal digests of two builds = the same values in every frame.
 * rest: no throttle, SAS or staging, the craft stays on the pad. toggle=N: presses "Toggle" (cargo and service bays) of every part every N frames (WP-FIX-17).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#else
#include <time.h>
#endif

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_career.h"
#if __has_include("kspcore/kspcore_view.h")
#include "kspcore/kspcore_view.h"
#endif
#if __has_include("kspcore/kspcore_fx.h")
#include "kspcore/kspcore_fx.h"
#endif
#ifdef KSP_BENCH_HUD_PROBE
#include "hud_probe.h"
#endif
#ifdef KSPCORE_FX_H
#include "frame_digest.h"
#endif
#ifdef KSPCORE_FRAME_PROFILE
#include "ksp/core/frame_profile.h"
#endif

#define FIXED_COLUMNS 4
#define STAGE_COLUMNS 40
#define COLUMNS (FIXED_COLUMNS + STAGE_COLUMNS)

#ifdef _WIN32
static double ns_per_tick;
static uint64_t ticks(void) { return __rdtsc(); }
static void clock_init(int core) {
    LARGE_INTEGER f, a, b;
    uint64_t t0, t1;
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR)1 << core);
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    t0 = ticks();
    do QueryPerformanceCounter(&b);
    while ((double)(b.QuadPart - a.QuadPart) / (double)f.QuadPart < 0.2);
    t1 = ticks();
    ns_per_tick = 1e9 * (double)(b.QuadPart - a.QuadPart) / (double)f.QuadPart / (double)(t1 - t0);
}
static uint64_t thread_ticks(void) { /* cycles this thread ran, without the time it was switched out */
    ULONG64 c = 0;
    QueryThreadCycleTime(GetCurrentThread(), &c);
    return c;
}
#else
static double ns_per_tick = 1.0;
static uint64_t ticks(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void clock_init(int core) { (void)core; } /* pin with taskset */
static uint64_t thread_ticks(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
#endif

static uint64_t touched; /* keeps the reads of the views alive */

static void read_views(const kspcore_sim* sim) {
#ifdef KSPCORE_VIEW_ABI
    const kspcore_navball_view* nv = kspcore_view_navball(sim);
    const kspcore_readouts_view* rv = kspcore_view_readouts(sim);
    const kspcore_staging_view* sv = kspcore_view_staging(sim);
    const kspcore_screen_message* mv = NULL;
    const kspcore_resource_row* res = NULL;
    touched += nv != NULL ? nv->valid : 0u;
    touched += rv != NULL ? rv->valid : 0u;
    touched += sv != NULL ? sv->stage_count : 0u;
    touched += kspcore_view_screen_messages(sim, &mv);
    touched += kspcore_view_resources(sim, &res);
#ifdef KSPCORE_TARGET_ASCENDING_NODE
    touched += kspcore_view_burn(sim) != NULL && kspcore_view_target(sim) != NULL ? 1u : 0u;
#endif
#else
    (void)sim;
#endif
}

static void read_fx(kspcore_sim* sim) {
#ifdef KSPCORE_FX_H
    const kspcore_fx_view* fx = kspcore_fx(sim);
    touched += fx != NULL ? 1u : 0u;
#else
    (void)sim;
#endif
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    const kspcore_snapshot_view* snap = NULL;
    double *out, sum = 0.0;
    FILE* f;
    int frames, k, i, core = 8, map_frame = -1, views = 1, probe = 0, digest = 0, rest = 0, toggle = 0;
    uint64_t cpu = 0;
    if (argc < 8) {
        printf("usage: frame_bench game_root data_dir reduced_model_dir saves_dir craft frames out.bin [core=N] [map=FRAME] [noviews] [probe] [digest] [rest] [toggle=N]\n");
        return 2;
    }
    frames = atoi(argv[6]);
    for (i = 8; i < argc; ++i) {
        if (strncmp(argv[i], "core=", 5) == 0) core = atoi(argv[i] + 5);
        if (strncmp(argv[i], "map=", 4) == 0) map_frame = atoi(argv[i] + 4);
        if (strcmp(argv[i], "noviews") == 0) views = 0;
        if (strcmp(argv[i], "probe") == 0) probe = 1;
        if (strcmp(argv[i], "digest") == 0) digest = 1;
        if (strcmp(argv[i], "rest") == 0) rest = 1;
        if (strncmp(argv[i], "toggle=", 7) == 0) toggle = atoi(argv[i] + 7);
    }
    clock_init(core);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    if (kspcore_game_init(&cfg) != 1 || kspcore_game_load_database(NULL, NULL) != 1) {
        printf("init failed: %s\n", kspcore_last_error());
        return 1;
    }
    sim = kspcore_sim_create();
    if (sim == NULL || kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "frame_bench") != 1 || kspcore_game_launch_craft(sim, argv[5], "LaunchPad") != 1 ||
        kspcore_frame(sim, 0.02) != 1 || kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) != 1) {
        printf("launch failed: %s\n", kspcore_last_error());
        return 1;
    }
    {   /* digests are compared between builds: without the flight autosave (WP-FIX-20: on by default), whose save lets landed debris vanish */
        kspcore_command c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        c.kind = KSPCORE_CMD_FLIGHT_AUTOSAVE;
        kspcore_commands_submit(sim, &c, 1);
    }
    out = (double*)calloc((size_t)frames * COLUMNS, sizeof(double));
    if (out == NULL) return 1;
    for (k = 0; k < frames; ++k) {
        kspcore_input_frame in;
        int32_t down[3], held[1];
        double* row = out + (size_t)k * COLUMNS;
        uint64_t t0, t1, t2, t3, c0;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        in.real_time_since_startup = (float)k * 0.02f;
        if (k == 100 && !rest) {
            down[0] = 122, down[1] = 116, down[2] = 32; /* Z full throttle, T SAS, Space stage */
            in.keys_down = down;
            in.keys_down_count = 3;
            held[0] = 122;
            in.keys_held = held;
            in.keys_held_count = 1;
        }
        if (toggle > 0 && k >= 50 && k % toggle == 0) {
            const kspcore_snapshot_view* s = kspcore_snapshot(sim);
            uint32_t p;
            for (p = 0; p < s->part_count; ++p) {
                kspcore_command c;
                memset(&c, 0, sizeof c);
                c.struct_size = sizeof c;
                c.kind = KSPCORE_CMD_PART_EVENT;
                c.i0 = (int32_t)s->parts[p].id;
                c.text = "Toggle";
                kspcore_commands_submit(sim, &c, 1);
            }
        }
        if (k == map_frame) {
            kspcore_command c;
            memset(&c, 0, sizeof c);
            c.struct_size = sizeof c;
            c.kind = KSPCORE_CMD_MAP_VIEW;
            c.i0 = 1;
            kspcore_commands_submit(sim, &c, 1);
        }
        if (digest && k > 100 && k % 400 == 0) { /* more of the views: a stage, the resource panel's other mode, the map on and off */
            kspcore_command c[2];
            memset(c, 0, sizeof c);
            c[0].struct_size = c[1].struct_size = sizeof c[0];
            c[0].kind = KSPCORE_CMD_MAP_VIEW;
            c[0].i0 = k / 400 % 2;
#ifdef KSPCORE_CMD_RESOURCE_MODE
            c[1].kind = KSPCORE_CMD_RESOURCE_MODE;
            kspcore_commands_submit(sim, c, 2);
#else
            kspcore_commands_submit(sim, c, 1);
#endif
#ifdef KSPCORE_CMD_SET_TARGET_BODY
            { /* a target (the Mun, Minmus) and maneuver nodes, for the burn and target views; every fourth time both go */
                kspcore_command t[3];
                const int all_off = k % 1600 == 0;
                memset(t, 0, sizeof t);
                for (i = 0; i < 3; ++i) t[i].struct_size = sizeof t[i];
                t[0].kind = all_off ? KSPCORE_CMD_CLEAR_TARGET : KSPCORE_CMD_SET_TARGET_BODY;
                t[0].i0 = 2 + k / 800 % 2;
                t[1].kind = all_off ? KSPCORE_CMD_MANEUVER_REMOVE : KSPCORE_CMD_MANEUVER_ADD;
                t[1].d0 = kspcore_snapshot(sim)->frame.ut + 300.0;
                t[2].kind = KSPCORE_CMD_MANEUVER_SET_DV;
                t[2].i1 = 2;
                t[2].d0 = 900.0;
                kspcore_commands_submit(sim, t, all_off ? 2 : 3);
            }
#endif
            down[0] = 32;
            in.keys_down = down;
            in.keys_down_count = 1;
        }
        kspcore_input_set_frame(sim, &in);
        c0 = thread_ticks();
        t0 = ticks();
        if (kspcore_frame(sim, 0.02) != 1) {
            printf("frame %d failed: %s\n", k, kspcore_last_error());
            return 1;
        }
        t1 = ticks();
        if (views) read_views(sim);
        t2 = ticks();
        read_fx(sim);
        t3 = ticks();
        cpu += thread_ticks() - c0;
        row[0] = (double)(t1 - t0) * ns_per_tick;
        row[1] = (double)(t2 - t1) * ns_per_tick;
        row[2] = (double)(t3 - t2) * ns_per_tick;
#ifdef KSP_BENCH_HUD_PROBE
        if (probe) {
            unsigned long long n = 0;
            t0 = ticks();
            touched += (uint64_t)hud_probe_check(sim, &n);
            row[3] = (double)(ticks() - t0) * ns_per_tick;
        }
#else
        (void)probe;
#endif
#ifdef KSPCORE_FRAME_PROFILE
        {
            uint64_t c[STAGE_COLUMNS];
            const int n = kspcore_frame_profile_take(c, STAGE_COLUMNS);
            for (i = 0; i < n; ++i) row[FIXED_COLUMNS + i] = (double)c[i] * ns_per_tick;
        }
#endif
        sum += row[0];
#ifdef KSPCORE_FX_H
        if (digest) digest_frame(sim);
#endif
    }
    snap = kspcore_snapshot(sim);
    printf("HASH %016llx parts %u vessels %u alt %.1f CPU_MS_PER_FRAME %.4f WALL_MS_PER_FRAME %.4f TOUCHED %llu\n",
           (unsigned long long)kspcore_snapshot_hash(snap), snap->part_count, snap->vessel_count, snap->vessel_count > 0 ? snap->vessels[0].altitude : 0.0,
           (double)cpu * ns_per_tick / 1e6 / frames, sum / 1e6 / frames, (unsigned long long)touched);
#ifdef KSPCORE_FX_H
    for (i = 0; digest && i < DIGEST_COUNT; ++i) printf("DIGEST %-9s %016llx over %llu bytes\n", digest_names[i], (unsigned long long)digests[i], (unsigned long long)digest_bytes[i]);
#endif
#ifdef KSPCORE_FRAME_PROFILE
    for (i = 0; i < STAGE_COLUMNS && kspcore_frame_profile_name(i) != NULL; ++i) printf("STAGE %d %s\n", i, kspcore_frame_profile_name(i));
#endif
    f = fopen(argv[7], "wb");
    if (f == NULL) return 1;
    fwrite(out, sizeof(double) * COLUMNS, (size_t)frames, f);
    fclose(f);
    free(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
