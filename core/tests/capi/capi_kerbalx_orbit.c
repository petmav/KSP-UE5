/*
 * WP-UE-18 ctest capi.kerbalx_orbit: the Kerbal X of harness/inputs/Ships/VAB flown from the KSC LaunchPad to orbit through the C ABI, by the
 * scripted pilot of kerbalx_pilot.h: it reads the snapshot and the HUD view-models and acts only through keys in the input frame.
 *
 * Gates: orbit with periapsis above 70 km; parts are lost only in a frame run of a staging press; the orbit's Ap / Pe stay put over one orbit
 * of rails warp. Prints the per-phase table of CPU cost per frame and writes the final state hash for the Unreal twin.
 *
 * The game's music runs with it, one update per frame as the shell makes: above 70 km MusicLogic draws from UnityEngine.Random every frame,
 * playing or not (MusicLogic.cs:469), and ScenarioDiscoverableObjects spawns its asteroids from the same generator. Without the music the
 * ship flies the same and the asteroids of the last quarter of the flight are others.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path  6 hash output file  7 audio map  [8: -v]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "capi_autosave_off.h"
#include "kerbalx_pilot.h"
#include "kspcore/kspcore_audio.h"
#include "kspcore/kspcore_c.h"

#define MAX_FRAMES 120000

static int failures = 0;
static int log_lines = 0;
/* warnings and errors of the host and of KSP's own code paths after the database load, the first few */
static void on_log(int level, const char* message, void* user) {
    (void)user;
    if ((level >= KSPCORE_LOG_ERROR || strstr(message, "Exception")) && log_lines < 40) {
        ++log_lines;
        printf("[log %d] %s\n", level, message);
    }
}
#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                               \
        }                                                             \
    } while (0)

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

static int by_value(const void* a, const void* b) {
    const double x = *(const double*)a, y = *(const double*)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static void observe(kspcore_sim* sim, const kspcore_snapshot_view* s, kx_obs* o) {
    const kspcore_vessel_state* v = NULL;
    const kspcore_staging_view* st = kspcore_view_staging(sim);
    const kspcore_flight_view* fl = kspcore_view_flight(sim);
    const kspcore_patch_view* patches = NULL;
    uint32_t i, n;
    memset(o, 0, sizeof *o);
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) v = &s->vessels[i];
    if (!v) return;
    o->ut = s->frame.ut;
    o->warp_index = s->frame.warp_index;
    o->part_count = (int)v->part_count;
    for (i = 0; i < 3; ++i) o->com[i] = v->com[i];
    for (i = 0; i < 4; ++i) o->rotation[i] = v->root_rotation[i];
    for (i = 0; i < s->body_count; ++i)
        if (s->bodies[i].id == s->frame.dominant_body_id) o->body_radius = s->bodies[i].radius;
    o->altitude = v->altitude;
    o->surface_speed = v->surface_speed;
    o->vertical_speed = v->vertical_speed;
    if (st && st->valid) {
        o->current_stage = st->current_stage;
        o->stage_burn = 1.0e9;
        if (st->delta_v_ready && st->current_stage >= 0 && (uint32_t)st->current_stage < st->stage_count) {
            const kspcore_staging_stage* g = &st->stages[st->current_stage];
            o->stage_dv = g->has_delta_v ? g->dv_actual : 0.0;
            o->stage_burn = g->has_delta_v ? g->burn_time : 0.0;
        }
        o->total_dv_vac = st->total_dv_vac;
    }
    if (fl && fl->valid) {
        o->throttle = fl->throttle;
        o->sas = fl->sas_enabled;
    }
    {
        const kspcore_resource_row* rows = NULL;
        n = kspcore_view_resources(sim, &rows);
        for (i = 0; i < n; ++i)
            if (strcmp(rows[i].name, "Liquid Fuel") == 0) o->fuel_rate = rows[i].rate;
    }
    n = kspcore_view_patches(sim, &patches);
    for (i = 0; i < n; ++i) {
        const kspcore_patch_view* p = &patches[i];
        if (p->flight_plan || p->index != 0) continue;
        o->apsides = 1;
        o->ap_alt = sqrt(kx_dot(p->ap, p->ap)) - o->body_radius;
        o->pe_alt = sqrt(kx_dot(p->pe, p->pe)) - o->body_radius;
    }
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    kx_pilot pilot;
    kx_keys keys;
    kx_obs obs;
    kspcore_audio_frame music;
    double* ms;
    int* phase_of;
    double *phase_ms;
    int k, i, n_frames = 0, prev_parts = 0, last_press = -1000000, verbose = argc > 8;
    int parts_min[KX_PHASES], parts_max[KX_PHASES];
    int rails_frames = 0;
    double pad_dv = 0.0, ap_min = 1e30, ap_max = -1e30, pe_min = 1e30, pe_max = -1e30, t_start;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 8) {
        printf("usage: capi_kerbalx_orbit game_root data_dir reduced_model_dir saves_dir craft hash_out audio_map [-v]\n");
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    kspcore_set_log_callback(on_log, NULL);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (!sim) return 1;
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "kerbalx_orbit") == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, KX_DT) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(autosave_off(sim));
    CHECK(kspcore_audio_load(sim, argv[7]) == 1);
    memset(&music, 0, sizeof music);
    music.struct_size = sizeof music;
    music.unscaled_delta_time = (float)KX_DT;
    music.scene = -1;
    if (failures) {
        printf("last error: %s\n", kspcore_last_error());
        return 1;
    }

    ms = (double*)malloc(MAX_FRAMES * sizeof *ms);
    phase_of = (int*)malloc(MAX_FRAMES * sizeof *phase_of);
    phase_ms = (double*)malloc(MAX_FRAMES * sizeof *phase_ms);
    for (i = 0; i < KX_PHASES; ++i) {
        parts_min[i] = 1 << 30;
        parts_max[i] = 0;
    }
    kx_pilot_init(&pilot);
    memset(&keys, 0, sizeof keys);
    t_start = now_ms();
    for (k = 0; k < MAX_FRAMES && pilot.phase != KX_DONE && pilot.phase != KX_FAILED; ++k) {
        kspcore_input_frame in;
        int32_t down[8], held[8], up[8];
        const kspcore_snapshot_view* s;
        double t0;
        int phase;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        in.real_time_since_startup = (float)k * 0.02f;
        for (i = 0; i < keys.down_count; ++i) down[i] = keys.down[i];
        for (i = 0; i < keys.held_count; ++i) held[i] = keys.held[i];
        for (i = 0; i < keys.up_count; ++i) up[i] = keys.up[i];
        for (i = 0; i < keys.down_count; ++i)
            if (keys.down[i] == KX_KEY_SPACE) last_press = k;
        in.keys_down = down;
        in.keys_down_count = (uint32_t)keys.down_count;
        in.keys_held = held;
        in.keys_held_count = (uint32_t)keys.held_count;
        in.keys_up = up;
        in.keys_up_count = (uint32_t)keys.up_count;
        t0 = now_ms();
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        if (!kspcore_frame(sim, KX_DT)) {
            printf("kspcore_frame failed at %d: %s\n", k, kspcore_last_error());
            ++failures;
            break;
        }
        s = kspcore_snapshot(sim);
        ms[k] = now_ms() - t0;
        CHECK(kspcore_audio_update(sim, &music) == 1);
        observe(sim, s, &obs);
        if (obs.part_count == 0) {
            printf("no active vessel at frame %d\n", k);
            ++failures;
            break;
        }
        phase = pilot.phase;
        phase_of[k] = phase;
        if (obs.part_count < parts_min[phase]) parts_min[phase] = obs.part_count;
        if (obs.part_count > parts_max[phase]) parts_max[phase] = obs.part_count;
        if (prev_parts && obs.part_count != prev_parts) {
            printf("frame %d (%s): parts %d -> %d, alt %.0f m, %d frames after a Space press, stage %d\n", k, kx_phase_name[phase], prev_parts, obs.part_count,
                   obs.altitude, k - last_press, obs.current_stage);
            CHECK(k - last_press <= 5); /* lost by staging only */
        }
        prev_parts = obs.part_count;
        for (i = 0; i < (int)s->event_count; ++i)
            if (s->events[i].kind == KSPCORE_EVENT_PART_EXPLODED) {
                /* debris colliding after a separation is reported; the flown vessel may lose nothing that way */
                const int flown = s->events[i].a == s->frame.active_vessel_id;
                printf("frame %d: a part of %s exploded\n", k, flown ? "the flown vessel" : "dropped debris");
                CHECK(!flown);
            }
        if (k == KX_SETTLE - 1) pad_dv = obs.total_dv_vac;
        if (phase == KX_WARP_HOLD && obs.apsides && obs.warp_index > 0) {
            ++rails_frames;
            if (obs.ap_alt < ap_min) ap_min = obs.ap_alt;
            if (obs.ap_alt > ap_max) ap_max = obs.ap_alt;
            if (obs.pe_alt < pe_min) pe_min = obs.pe_alt;
            if (obs.pe_alt > pe_max) pe_max = obs.pe_alt;
        }
        kx_pilot_step(&pilot, &obs, &keys);
        if (pilot.phase != phase || k % (verbose ? 250 : 2500) == 0)
            printf("frame %6d %-12s ut %8.1f alt %9.1f spd %7.1f vs %7.1f ap %9.0f pe %10.0f stage %d dv %6.1f burn %6.1f total %6.0f thr %.2f sas %d warp %d parts %d\n",
                   k, kx_phase_name[phase], obs.ut, obs.altitude, obs.surface_speed, obs.vertical_speed, obs.ap_alt, obs.pe_alt, obs.current_stage, obs.stage_dv,
                   obs.stage_burn > 1e8 ? -1.0 : obs.stage_burn, obs.total_dv_vac, obs.throttle, obs.sas, obs.warp_index, obs.part_count);
    }
    n_frames = k;

    printf("\n%d frames, %.1f s wall, stage presses %d\n", n_frames, (now_ms() - t_start) / 1000.0, pilot.stage_presses);
    printf("| phase | frames | parts | ms/frame mean | worst 1 %% from | max |\n|---|---|---|---|---|---|\n");
    for (i = 0; i < KX_PHASES; ++i) {
        int n = 0;
        double sum = 0.0;
        for (k = 0; k < n_frames; ++k)
            if (phase_of[k] == i) {
                phase_ms[n++] = ms[k];
                sum += ms[k];
            }
        if (!n) continue;
        qsort(phase_ms, (size_t)n, sizeof *phase_ms, by_value);
        printf("| %s | %d | %d..%d | %.3f | %.3f | %.3f |\n", kx_phase_name[i], n, parts_min[i], parts_max[i], sum / n, phase_ms[n - 1 - n / 100], phase_ms[n - 1]);
    }

    CHECK(pilot.phase == KX_DONE);
    printf("delta-v: %.0f m/s (vacuum) on the pad, %.0f left, %.0f spent\n", pad_dv, obs.total_dv_vac, pad_dv - obs.total_dv_vac);
    printf("orbit at the end: Ap %.1f m, Pe %.1f m\n", obs.ap_alt, obs.pe_alt);
    CHECK(obs.pe_alt > 70000.0);
    printf("on rails: Ap %.3f .. %.3f m (spread %.3f), Pe %.3f .. %.3f m (spread %.3f)\n", ap_min, ap_max, ap_max - ap_min, pe_min, pe_max, pe_max - pe_min);
    CHECK(rails_frames > 100); /* warp did engage: the orbit was watched on rails */
    CHECK(rails_frames > 0 && ap_max - ap_min < 10.0 && pe_max - pe_min < 10.0);

    {
        const uint64_t h = kspcore_snapshot_hash(kspcore_snapshot(sim));
        FILE* f = fopen(argv[6], "w");
        printf("STATE_HASH %016llx\n", (unsigned long long)h);
        CHECK(f != NULL);
        if (f) {
            fprintf(f, "%016llx\n%d\n", (unsigned long long)h, n_frames);
            fclose(f);
        }
    }
    free(ms);
    free(phase_of);
    free(phase_ms);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures) {
        printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("capi.kerbalx_orbit OK\n");
    return 0;
}
