/*
 * WP-FIX-14 ctest capi.save_twin_*: a flight with saves in it against the same flight without one, frame by frame, through the C ABI.
 * Two legs: the Kerbal X from the pad to orbit by the pilot of kerbalx_pilot.h (engines on, a coast, an orbit on rails, dropped stages), and
 * the rover Bug-E Buggy driving on the runway, braking and standing there (landed, loaded; then landed on rails).
 *
 * mode plain      the flight autosave off, no save; writes the trace: per frame one hash of the world (times, bodies, sun, camera, HUD, model
 *                 nodes), one of the events and one per vessel (state, pose and every part's pose and heat).
 *                 At the end of a leg the game is written to a file; its text goes into the trace too.
 * mode saves      DECLUTTER_KSC off, a save every 97 (37 on the runway) frames, in turn kspcore_game_save, kspcore_game_quicksave, the quicksave
 *                 command inside the frame, and the flight autosave on: every value of every frame is the one of the plain run, and so is every
 *                 line of the file at the end but the game's Seed (drawn from the clock when the game is made).
 * mode autosave   the game's defaults, which have the flight autosave on (this mode guards that). KSP's own save marks landed debris at the
 *                 KSC and Vessel.Update removes it once it is unloaded (FlightState.cs:57-67, Vessel.cs:3003): only such vessels may be
 *                 missing, everything else is the same.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 ships dir  6 mode  7 trace file (written by plain, read by the others)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kerbalx_pilot.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_career.h"

#define KEY_BRAKES 98   /* B */
#define KEY_FORWARD 119 /* W: the wheels' throttle (GameSettings.WHEEL_THROTTLE_UP) */
#define ROLL_FRAMES 2400
#define MAX_FRAMES 120000

enum { MODE_PLAIN, MODE_SAVES, MODE_AUTOSAVE };

typedef struct frame_rec {
    int32_t leg, frame;
    uint64_t world, events;
    uint32_t vessels, reserved;
} frame_rec;

typedef struct vessel_rec {
    int32_t id;
    uint32_t flags;
    int32_t situation, type;
    uint64_t hash;
} vessel_rec;

static int failures = 0, reported = 0, log_lines = 0, mode = MODE_PLAIN;
static FILE* trace;
static int missing[256], n_missing = 0, missing_ended = 0, frames_compared = 0;
static const char* saves_dir;
static int saves_by_kind[4], first_save_frame[2] = {-1, -1};

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                               \
        }                                                             \
    } while (0)

static void on_log(int level, const char* message, void* user) {
    (void)user;
    if ((level >= KSPCORE_LOG_ERROR || strstr(message, "Exception")) && log_lines < (getenv("TWIN_DUMP") ? 100000 : 20)) {
        ++log_lines;
        printf("[log %d] %s\n", level, message);
    }
}

static void add(uint64_t* h, const void* p, size_t n) {
    const unsigned char* b = (const unsigned char*)p;
    size_t i;
    for (i = 0; i < n; ++i) *h = (*h ^ b[i]) * 1099511628211ull;
}
#define ADD(h, field) add(h, &(field), sizeof(field))
#define FNV 14695981039346656037ull

static FILE* twin_dump;
#define PIECE(name) do { if (twin_dump) fprintf(twin_dump, " %s %016llx", name, (unsigned long long)h); h = FNV; } while (0)
static uint64_t world_hash(kspcore_sim* sim, const kspcore_snapshot_view* s) {
    const kspcore_flight_view* fl = kspcore_view_flight(sim);
    const kspcore_staging_view* st = kspcore_view_staging(sim);
    const kspcore_resource_row* rows = NULL;
    uint64_t h = FNV;
    uint32_t i, n;
    ADD(&h, s->frame.ut);
    ADD(&h, s->frame.frame_count);
    ADD(&h, s->frame.fixed_steps);
    ADD(&h, s->frame.warp_rate);
    ADD(&h, s->frame.frame_kind);
    ADD(&h, s->frame.dominant_body_id);
    ADD(&h, s->frame.active_vessel_id);
    ADD(&h, s->sun.direction);
    ADD(&h, s->sun.planetarium_rotation);
    PIECE("frame");
    ADD(&h, s->camera.mode);
    ADD(&h, s->camera.position);
    ADD(&h, s->camera.rotation);
    ADD(&h, s->camera.map_position);
    ADD(&h, s->camera.map_rotation);
    PIECE("camera");
    for (i = 0; i < s->body_count; ++i) {
        ADD(&h, s->bodies[i].id);
        ADD(&h, s->bodies[i].position);
        ADD(&h, s->bodies[i].rotation);
    }
    PIECE("bodies");
    for (i = 0; i < s->node_count; ++i) {
        ADD(&h, s->nodes[i].part_id);
        ADD(&h, s->nodes[i].node);
        ADD(&h, s->nodes[i].local_position);
        ADD(&h, s->nodes[i].local_rotation);
    }
    PIECE("nodes");
    if (twin_dump && fl) fprintf(twin_dump, " thr %a g %a sas %d %d", (double)fl->throttle, (double)fl->g_force, (int)fl->sas_enabled, (int)fl->sas_mode);
    if (fl && fl->valid) {
        ADD(&h, fl->throttle);
        ADD(&h, fl->g_force);
        ADD(&h, fl->sas_enabled);
        ADD(&h, fl->sas_mode);
    }
    PIECE("flight");
    if (st && st->valid) {
        ADD(&h, st->current_stage);
        ADD(&h, st->total_dv_actual);
        for (i = 0; i < st->stage_count; ++i) {
            ADD(&h, st->stages[i].dv_actual);
            ADD(&h, st->stages[i].start_mass);
            ADD(&h, st->stages[i].end_mass);
        }
    }
    PIECE("staging");
    n = kspcore_view_resources(sim, &rows);
    for (i = 0; i < n; ++i) {
        if (twin_dump) fprintf(twin_dump, " r%d %a %a", (int)rows[i].resource_id, (double)rows[i].amount, (double)rows[i].rate);
        ADD(&h, rows[i].resource_id);
        ADD(&h, rows[i].amount);
        ADD(&h, rows[i].rate);
    }
    return h;
}

static int is_missing(int id) {
    int i;
    for (i = 0; i < n_missing; ++i)
        if (missing[i] == id) return 1;
    return 0;
}

/* without the screen messages (a quicksave posts one, as in KSP) and the end of the vessels that the decluttering removed (GameEvents.onVesselDestroy) */
static uint64_t event_hash(const kspcore_snapshot_view* s) {
    uint64_t h = FNV;
    uint32_t i;
    for (i = 0; i < s->event_count; ++i) {
        const kspcore_event* e = &s->events[i];
        if (e->kind == KSPCORE_EVENT_SCREEN_MESSAGE) continue;
        if (e->kind == KSPCORE_EVENT_VESSEL_DESTROYED && is_missing(e->id)) {
            ++missing_ended;
            continue;
        }
        ADD(&h, e->kind);
        ADD(&h, e->a);
        ADD(&h, e->b);
        ADD(&h, e->id);
        ADD(&h, e->d);
    }
    return h;
}

static uint64_t vessel_hash(const kspcore_snapshot_view* s, const kspcore_vessel_state* v) {
    uint64_t h = FNV;
    uint32_t i;
    ADD(&h, v->flags);
    ADD(&h, v->situation);
    ADD(&h, v->vessel_type);
    ADD(&h, v->com);
    ADD(&h, v->root_position);
    ADD(&h, v->root_rotation);
    ADD(&h, v->altitude);
    ADD(&h, v->surface_speed);
    ADD(&h, v->vertical_speed);
    ADD(&h, v->mach);
    for (i = v->first_part; i < v->first_part + v->part_count; ++i) {
        const kspcore_part_state* p = &s->parts[i];
        ADD(&h, p->id);
        ADD(&h, p->flags);
        ADD(&h, p->position);
        ADD(&h, p->rotation);
        ADD(&h, p->thermal_glow);
        ADD(&h, p->temperature_color);
    }
    return h;
}

static void differ(int leg, int frame, const char* what, int id) {
    if (reported++ < 10) printf("DIFFERS leg %d frame %d: %s %d\n", leg, frame, what, id);
}

/* plain: writes the frame. The others: reads the plain run's frame and compares */
static void record(kspcore_sim* sim, int leg, int frame) {
    if (leg == 1 && getenv("TWIN_DUMP") && !twin_dump) twin_dump = fopen(getenv("TWIN_DUMP"), "wb");
    if (twin_dump) fprintf(twin_dump, "\n%d", frame);
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    static vessel_rec own[512], ref[512];
    frame_rec f, r;
    uint32_t i, j;
    memset(&f, 0, sizeof f);
    f.leg = leg;
    f.frame = frame;
    f.world = world_hash(sim, s);
    f.vessels = s->vessel_count < 512 ? s->vessel_count : 512;
    for (i = 0; i < f.vessels; ++i) {
        own[i].id = s->vessels[i].id;
        own[i].flags = s->vessels[i].flags;
        own[i].situation = s->vessels[i].situation;
        own[i].type = s->vessels[i].vessel_type;
        own[i].hash = vessel_hash(s, &s->vessels[i]); if (twin_dump) fprintf(twin_dump, " v%d %016llx", (int)own[i].id, (unsigned long long)own[i].hash);
    }
    if (mode == MODE_PLAIN) {
        f.events = event_hash(s);
        fwrite(&f, sizeof f, 1, trace);
        fwrite(own, sizeof own[0], f.vessels, trace);
        return;
    }
    if (fread(&r, sizeof r, 1, trace) != 1 || r.vessels > 512 || fread(ref, sizeof ref[0], r.vessels, trace) != r.vessels) {
        differ(leg, frame, "the plain run has no such frame", 0);
        return;
    }
    ++frames_compared;
    if (r.leg != leg || r.frame != frame) differ(leg, frame, "the plain run is at frame", r.frame);
    if (r.world != f.world) differ(leg, frame, "the world: times, bodies, camera, HUD or model nodes", 0);
    for (i = 0; i < f.vessels; ++i) {
        for (j = 0; j < r.vessels && ref[j].id != own[i].id; ++j) {}
        if (j == r.vessels) differ(leg, frame, "a vessel the plain run does not have:", own[i].id);
        else if (ref[j].hash != own[i].hash) differ(leg, frame, "vessel", own[i].id);
    }
    for (j = 0; j < r.vessels; ++j) {
        for (i = 0; i < f.vessels && ref[j].id != own[i].id; ++i) {}
        if (i < f.vessels) {
            if (is_missing(ref[j].id)) differ(leg, frame, "a removed vessel is back:", ref[j].id);
            continue;
        }
        if (is_missing(ref[j].id)) continue;
        /* FlightState.cs:57-67 and Vessel.cs:3003: debris, landed (at the KSC), not loaded, after a save */
        if (mode == MODE_AUTOSAVE && first_save_frame[leg] >= 0 && frame > first_save_frame[leg] && ref[j].type == KSPCORE_VESSELTYPE_DEBRIS && ref[j].situation == 1 &&
            !(ref[j].flags & KSPCORE_VESSEL_LOADED) && n_missing < 256) {
            printf("leg %d frame %d: the landed debris %d is gone (KSP's DECLUTTER_KSC)\n", leg, frame, ref[j].id);
            missing[n_missing++] = ref[j].id;
        } else {
            differ(leg, frame, "a vessel is missing:", ref[j].id);
        }
    }
    f.events = event_hash(s); /* after the vessels: it leaves out the end of those that are missing since this frame */
    if (r.events != f.events) differ(leg, frame, "the events", 0);
}

/* the size and a hash of the quicksave file; 0 when there is none */
static uint64_t quicksave_hash(const char* save) {
    char path[1024], buffer[4096];
    uint64_t h = FNV;
    size_t n;
    FILE* f;
    snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save);
    f = fopen(path, "rb");
    if (!f) return 0;
    while ((n = fread(buffer, 1, sizeof buffer, f)) > 0) add(&h, buffer, n);
    fclose(f);
    return h;
}

/* QuickSaveLoad.cs:226: no quicksave while the ship moves over the ground. An older file is there: the answer is no, with KSP's reason, and it stays */
static void refused_quicksave(kspcore_sim* sim, const char* save) {
    const uint64_t before = quicksave_hash(save);
    CHECK(before != 0);
    CHECK(kspcore_game_quicksave(sim) == 0);
    printf("a quicksave while driving: %s\n", kspcore_last_error());
    CHECK(strstr(kspcore_last_error(), "moving over the surface") != NULL);
    CHECK(quicksave_hash(save) == before);
}

static void command(kspcore_sim* sim, int kind, int i0) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
}

static void saves(kspcore_sim* sim, const char* save, int leg, int frame, int every) {
    static int turn = 0;
    int kind;
    if (mode != MODE_SAVES || frame == 0 || frame % every != 0) return;
    kind = turn++ % 3;
    if (kind == 0) CHECK(kspcore_game_save(sim, save, "twin") == 1);
    if (kind == 1) CHECK(kspcore_game_quicksave(sim) == 1);
    if (kind == 2) command(sim, KSPCORE_CMD_QUICKSAVE, 0);
    ++saves_by_kind[kind];
    if (first_save_frame[leg] < 0) first_save_frame[leg] = frame;
}

static int run_frame(kspcore_sim* sim, const kx_keys* keys, int k) {
    kspcore_input_frame in;
    int32_t down[8], held[8], up[8];
    int i;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)k * 0.02f;
    for (i = 0; i < keys->down_count; ++i) down[i] = keys->down[i];
    for (i = 0; i < keys->held_count; ++i) held[i] = keys->held[i];
    for (i = 0; i < keys->up_count; ++i) up[i] = keys->up[i];
    in.keys_down = down;
    in.keys_down_count = (uint32_t)keys->down_count;
    in.keys_held = held;
    in.keys_held_count = (uint32_t)keys->held_count;
    in.keys_up = up;
    in.keys_up_count = (uint32_t)keys->up_count;
    if (kspcore_input_set_frame(sim, &in) == 1 && kspcore_frame(sim, KX_DT) == 1) return 1;
    printf("frame %d: %s\n", k, kspcore_last_error());
    ++failures;
    return 0;
}

static const kspcore_vessel_state* active(const kspcore_snapshot_view* s) {
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) return &s->vessels[i];
    return NULL;
}

/* what the pilot looks at (capi_kerbalx_orbit.c observe) */
static void observe(kspcore_sim* sim, const kspcore_snapshot_view* s, kx_obs* o) {
    const kspcore_vessel_state* v = active(s);
    const kspcore_staging_view* st = kspcore_view_staging(sim);
    const kspcore_flight_view* fl = kspcore_view_flight(sim);
    const kspcore_patch_view* patches = NULL;
    const kspcore_resource_row* rows = NULL;
    uint32_t i, n;
    memset(o, 0, sizeof *o);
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
    n = kspcore_view_resources(sim, &rows);
    for (i = 0; i < n; ++i)
        if (strcmp(rows[i].name, "Liquid Fuel") == 0) o->fuel_rate = rows[i].rate;
    n = kspcore_view_patches(sim, &patches);
    for (i = 0; i < n; ++i) {
        const kspcore_patch_view* p = &patches[i];
        if (p->flight_plan || p->index != 0) continue;
        o->apsides = 1;
        o->ap_alt = sqrt(kx_dot(p->ap, p->ap)) - o->body_radius;
        o->pe_alt = sqrt(kx_dot(p->pe, p->pe)) - o->body_radius;
    }
}

/* The whole game as text, after the last frame of the leg: what no snapshot shows (fuel, temperatures, module fields, crew, scenarios) */
static char* game_text(kspcore_sim* sim, const char* save, uint32_t* length) {
    char path[1024], line[8192];
    char* text = (char*)malloc(1 << 24);
    size_t n = 0;
    FILE* f;
    CHECK(kspcore_game_save(sim, save, "end") == 1);
    snprintf(path, sizeof path, "%s/%s/end.sfs", saves_dir, save);
    f = fopen(path, "rb");
    CHECK(f != NULL && text != NULL);
    while (f && text && fgets(line, sizeof line, f)) {
        const size_t l = strlen(line);
        if (strstr(line, "\tSeed = ")) continue;
        if (n + l + 1 >= (1u << 24)) break;
        memcpy(text + n, line, l);
        n += l;
    }
    if (f) fclose(f);
    if (text) text[n] = 0;
    *length = (uint32_t)n;
    return text;
}

static void end_of_leg(kspcore_sim* sim, const char* save, int leg) {
    uint32_t n = 0, m = 0;
    char* own = game_text(sim, save, &n);
    CHECK(n > 10000);
    if (mode == MODE_PLAIN) {
        fwrite(&n, sizeof n, 1, trace);
        fwrite(own, 1, n, trace);
    } else if (fread(&m, sizeof m, 1, trace) == 1 && m < (1u << 24)) {
        char* ref = (char*)calloc(1, (size_t)m + 1);
        CHECK(ref != NULL && fread(ref, 1, m, trace) == m);
        /* with the decluttering on the removed vessels are missing in the text as well: compared in mode saves only */
        if (ref && own && mode == MODE_SAVES && (n != m || memcmp(own, ref, n) != 0)) {
            const char *a = own, *b = ref, *la = own, *lb = ref;
            for (; *a && *a == *b; ++a, ++b)
                if (*a == '\n') {
                    la = a + 1;
                    lb = b + 1;
                }
            differ(leg, -1, "the game's text at the end, line at byte", (int)(la - own));
            printf("  with saves: %.120s\n  without:    %.120s\n", la, lb);
        }
        free(ref);
    } else {
        differ(leg, -1, "the plain run has no game text", 0);
    }
    free(own);
}

static kspcore_sim* start(const char* save, const char* ships, const char* craft, const char* site) {
    char path[1024];
    kspcore_sim* sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (!sim) return NULL;
    snprintf(path, sizeof path, "%s/%s", ships, craft);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save) == 1);
    CHECK(kspcore_game_launch_craft(sim, path, site) == 1);
    CHECK(kspcore_frame(sim, KX_DT) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(kspcore_settings_set("DECLUTTER_KSC", mode == MODE_SAVES ? "False" : "True") == 1);
    /* else a quicksave while the ship moves over the ground or falls is refused (QuickSaveLoad.cs:229) */
    if (mode == MODE_SAVES) CHECK(kspcore_settings_set("CAN_ALWAYS_QUICKSAVE", "True") == 1);
    if (mode != MODE_AUTOSAVE) command(sim, KSPCORE_CMD_FLIGHT_AUTOSAVE, mode == MODE_SAVES); /* mode autosave says nothing: on is the default */
    if (failures) printf("last error: %s\n", kspcore_last_error());
    return sim;
}

/* leg 0: the Kerbal X to orbit */
static void ascent(const char* ships) {
    kspcore_sim* sim = start("save_twin_orbit", ships, "VAB/Kerbal X.craft", "LaunchPad");
    kx_pilot pilot;
    kx_keys keys;
    kx_obs obs;
    int k, i, phase_frames[KX_PHASES];
    if (!sim) return;
    memset(phase_frames, 0, sizeof phase_frames);
    memset(&keys, 0, sizeof keys);
    kx_pilot_init(&pilot);
    for (k = 0; k < MAX_FRAMES && pilot.phase != KX_DONE && pilot.phase != KX_FAILED && !failures; ++k) {
        if (!run_frame(sim, &keys, k)) break;
        record(sim, 0, k);
        observe(sim, kspcore_snapshot(sim), &obs);
        ++phase_frames[pilot.phase];
        saves(sim, "save_twin_orbit", 0, k, 97);
        kx_pilot_step(&pilot, &obs, &keys);
        if (mode == MODE_AUTOSAVE && first_save_frame[0] < 0 && k == 14999) first_save_frame[0] = k; /* FlightAutoSave.cs: 300 s after the start */
    }
    CHECK(pilot.phase == KX_DONE);
    printf("leg 0: %d frames, state %016llx;", k, (unsigned long long)kspcore_snapshot_hash(kspcore_snapshot(sim)));
    for (i = 0; i < KX_DONE; ++i) printf(" %s %d", kx_phase_name[i], phase_frames[i]);
    printf("\n");
    /* every kind of stretch is long enough for a save in it */
    CHECK(phase_frames[KX_ASCENT] > 1000 && phase_frames[KX_COAST] > 1000 && phase_frames[KX_WARP_HOLD] > 100);
    end_of_leg(sim, "save_twin_orbit", 0);
    kspcore_sim_destroy(sim);
}

/* leg 1: the rover Bug-E Buggy on the runway: drives, brakes, stands, stands on rails */
static void runway(const char* ships) {
    kspcore_sim* sim = start("save_twin_runway", ships, "SPH/Bug-E Buggy.craft", "Runway");
    int k, landed = 0, standing = 0, rails = 0;
    double top = 0.0;
    if (!sim) return;
    for (k = 0; k < ROLL_FRAMES && !failures; ++k) {
        const kspcore_vessel_state* v;
        kx_keys keys;
        memset(&keys, 0, sizeof keys);
        if (k == 100) keys.down[keys.down_count++] = KEY_FORWARD;
        if (k >= 100 && k < 500) keys.held[keys.held_count++] = KEY_FORWARD;
        if (k == 500) keys.up[keys.up_count++] = KEY_FORWARD;
        if (k == 510) keys.down[keys.down_count++] = KEY_BRAKES;
        if (k >= 510 && k < 1700) keys.held[keys.held_count++] = KEY_BRAKES;
        if (k == 1700) keys.up[keys.up_count++] = KEY_BRAKES;
        if (k == 1800 || k == 1810) keys.down[keys.down_count++] = keys.held[keys.held_count++] = KX_KEY_PERIOD;
        if (k == 1801 || k == 1811) keys.up[keys.up_count++] = KX_KEY_PERIOD;
        if (k == 2200 || k == 2210) keys.down[keys.down_count++] = keys.held[keys.held_count++] = KX_KEY_COMMA;
        if (k == 2201 || k == 2211) keys.up[keys.up_count++] = KX_KEY_COMMA;
        if (!run_frame(sim, &keys, k)) break;
        record(sim, 1, k);
        saves(sim, "save_twin_runway", 1, k, 37);
        if (mode == MODE_AUTOSAVE && k == 450) refused_quicksave(sim, "save_twin_runway");
        if (mode == MODE_AUTOSAVE && (k == 90 || k == 700 || k == 1500 || k == 2000)) {
            CHECK(kspcore_game_quicksave(sim) == 1);
            ++saves_by_kind[1];
            if (first_save_frame[1] < 0) first_save_frame[1] = k;
        }
        v = active(kspcore_snapshot(sim));
        if (!v) {
            printf("no active vessel at frame %d of the runway\n", k);
            ++failures;
            break;
        }
        if (v->surface_speed > top) top = v->surface_speed;
        if (v->situation == 1) {
            ++landed;
            if (v->surface_speed < 0.1f) ++standing;
            if (v->flags & KSPCORE_VESSEL_PACKED) ++rails;
        }
    }
    printf("leg 1: %d frames, state %016llx; landed %d, standing %d, landed on rails %d, top speed %.1f m/s\n", k,
           (unsigned long long)kspcore_snapshot_hash(kspcore_snapshot(sim)), landed, standing, rails, top);
    CHECK(top > 5.0);
    CHECK(landed > 2000);
    CHECK(standing > 1000);
    CHECK(rails > 400);
    end_of_leg(sim, "save_twin_runway", 1);
    kspcore_sim_destroy(sim);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 8) {
        printf("usage: capi_save_twin game_root data_dir reduced_model_dir saves_dir ships_dir plain|saves|autosave trace\n");
        return 2;
    }
    mode = strcmp(argv[6], "saves") == 0 ? MODE_SAVES : strcmp(argv[6], "autosave") == 0 ? MODE_AUTOSAVE : MODE_PLAIN;
    trace = fopen(argv[7], mode == MODE_PLAIN ? "wb" : "rb");
    CHECK(trace != NULL);
    if (!trace) return 1;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u; /* the same ids in every run (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    kspcore_set_log_callback(on_log, NULL);
    if (!getenv("TWIN_LEG1")) ascent(argv[5]);
    runway(argv[5]);
    if (mode != MODE_PLAIN) {
        CHECK(reported == 0);
        CHECK(fgetc(trace) == EOF); /* no frame of the plain run is left over */
        printf("%d frames compared, %d differences; saves: %d files, %d quicksaves, %d quicksave commands; first at frames %d and %d; vessels gone: %d\n",
               frames_compared, reported, saves_by_kind[0], saves_by_kind[1], saves_by_kind[2], first_save_frame[0], first_save_frame[1], n_missing);
    }
    if (mode == MODE_SAVES) CHECK(saves_by_kind[0] >= 40 && saves_by_kind[1] >= 40 && saves_by_kind[2] >= 40);
    if (mode == MODE_AUTOSAVE) CHECK(n_missing == 3 && missing_ended == 3); /* the Kerbal X's launch clamps, each with one onVesselDestroy */
    fclose(trace);
    kspcore_game_shutdown();
    if (failures) {
        printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("capi.save_twin %s OK\n", argv[6]);
    return 0;
}
