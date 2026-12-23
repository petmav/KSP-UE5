/*
 * WP-UE-02e: what capi.flight_followups and capi.docking share: frames and keys through the C ABI, the events of a run, the snapshot's
 * vessels, and save files read and edited with kspcore's ConfigNode calls (the parser is gated on its own, C3).
 */
#ifndef CAPI_FOLLOWUPS_COMMON_H
#define CAPI_FOLLOWUPS_COMMON_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_camera.h"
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
#define KEY_SPACE 32

#define MAX_EVENTS 512

static kspcore_sim* sim;
static float real_time;
static const char* saves_dir;
static const char* save_folder;
static const char* extraction_root; /* kspcore_game_config.extraction_root of start_game: set before it, or none */

static struct seen_event {
    int32_t kind, a, id;
    char text[200];
    int32_t b;
    double duration; /* d[0] */
} seen[MAX_EVENTS];
static int n_seen;

static void collect(void) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->event_count && n_seen < MAX_EVENTS; ++i) {
        const kspcore_event* e = &s->events[i];
        if (e->kind == KSPCORE_EVENT_FLOATING_ORIGIN_REBASE) continue;
        seen[n_seen].kind = e->kind;
        seen[n_seen].a = e->a;
        seen[n_seen].id = (int32_t)e->id;
        seen[n_seen].b = e->b;
        seen[n_seen].duration = e->d[0];
        snprintf(seen[n_seen].text, sizeof seen[n_seen].text, "%s", e->text != NULL ? e->text : "");
        ++n_seen;
    }
}

static void frame_keys(const int32_t* down, int32_t n_down) {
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
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
}

static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) frame_keys(NULL, 0);
}

static void tap(int32_t key) {
    frame_keys(&key, 1);
    frames(1);
}

/* submits one command and runs the frame that applies it */
static void command(int kind, int i0, int i1, double d0, double d1, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
    c.d1 = d1;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    frames(1);
}

static int requested_scene(void) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCENE_LOAD_REQUESTED) return seen[i].a;
    return -1;
}

static int has_message(const char* key) {
    const char* text = kspcore_game_localize(key, NULL);
    int i;
    CHECK(text != NULL && text[0] != '#' && text[0] != '\0');
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strcmp(seen[i].text, text) == 0) return 1;
    return 0;
}

static void enter_flight(void) {
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(kspcore_game_current_scene(sim) == KSPCORE_SCENE_FLIGHT);
}

static void fly(const char* file, int index) {
    CHECK(kspcore_game_fly_vessel(sim, save_folder, file, index) == 1);
    enter_flight();
}

static void save(const char* file) { CHECK(kspcore_game_save(sim, save_folder, file) == 1); }

static void start_game(int argc, char** argv, const char* folder) {
    kspcore_game_config cfg;
    if (argc < 6) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft\n", argv[0]);
        exit(2);
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    cfg.extraction_root = extraction_root;
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    save_folder = folder;
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, folder) == 1);
}

/* ---- the snapshot ----------------------------------------------------------------------------------------------------------- */

static const kspcore_snapshot_view* snap(void) { return kspcore_snapshot(sim); }

static const kspcore_vessel_state* vessel(int32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == id) return &s->vessels[i];
    return NULL;
}

static const kspcore_vessel_state* active(void) {
    const kspcore_vessel_state* v = vessel(snap()->frame.active_vessel_id);
    CHECK(v != NULL);
    return v;
}

/* a position in the dominant body's own axes (conj(rotation) v rotation): the same in two flights of one save at the same UT */
static void body_fixed(const double* world, double* out) {
    const kspcore_snapshot_view* s = snap();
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

static double dist3(const double* a, const double* b) {
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

/* ---- the part window ---------------------------------------------------------------------------------------------------------- */

/* the first part of vessel `vessel_id` whose window has the button `name` (after `skip` such parts); 0 when there is none */
static uint32_t part_with_button(int32_t vessel_id, const char* name, int skip) {
    static uint32_t ids[512];
    kspcore_part_window_item items[64];
    const kspcore_snapshot_view* s = snap();
    uint32_t n = 0, i;
    size_t k, count;
    for (i = 0; i < s->part_count && n < 512; ++i)
        if (vessel_id == 0 || s->parts[i].vessel_id == vessel_id) ids[n++] = s->parts[i].id;
    for (i = 0; i < n; ++i) {
        count = kspcore_part_window(sim, ids[i], items, 64);
        for (k = 0; k < count && k < 64; ++k)
            if (items[k].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[k].name, name) == 0) {
                if (skip-- == 0) return ids[i];
                break;
            }
    }
    return 0;
}

/* ---- save files --------------------------------------------------------------------------------------------------------------- */

static kspcore_confignode* load_save(const char* file) {
    char path[1024];
    kspcore_confignode* root;
    snprintf(path, sizeof path, "%s/%s/%s.sfs", saves_dir, save_folder, file);
    root = kspcore_confignode_load(path);
    CHECK(root != NULL);
    return root;
}

static void store_save(const kspcore_confignode* root, const char* file) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s/%s.sfs", saves_dir, save_folder, file);
    CHECK(kspcore_confignode_save(root, path) == 1);
}

static kspcore_confignode* child(const kspcore_confignode* n, const char* name, int index) {
    kspcore_confignode* c = kspcore_confignode_get_node(n, name, index);
    CHECK(c != NULL);
    return c;
}

static const char* text_of(const kspcore_confignode* n, const char* name) {
    const char* v = kspcore_confignode_get_value(n, name, 0);
    CHECK(v != NULL);
    return v;
}

static double number(const kspcore_confignode* n, const char* name) { return atof(text_of(n, name)); }

static void set_value(kspcore_confignode* n, const char* name, const char* value) {
    CHECK(kspcore_confignode_set_value(n, name, value, 0) == 1);
}

static void set_number(kspcore_confignode* n, const char* name, double value) {
    char text[64];
    snprintf(text, sizeof text, "%.17g", value);
    set_value(n, name, text);
}

static kspcore_confignode* flight_state(const kspcore_confignode* root) { return child(child(root, "GAME", 0), "FLIGHTSTATE", 0); }

/* the VESSEL node of the save whose persistentId is the snapshot id `id`; `index` (may be NULL) its place in the flight state */
static kspcore_confignode* vessel_node(const kspcore_confignode* root, int32_t id, int* index) {
    const kspcore_confignode* state = flight_state(root);
    kspcore_confignode* v;
    int i;
    for (i = 0; (v = kspcore_confignode_get_node(state, "VESSEL", i)) != NULL; ++i)
        if ((uint32_t)strtoul(text_of(v, "persistentId"), NULL, 10) == (uint32_t)id) {
            if (index != NULL) *index = i;
            return v;
        }
    return NULL;
}

static int part_nodes(const kspcore_confignode* v) {
    int n = 0;
    while (kspcore_confignode_get_node(v, "PART", n) != NULL) ++n;
    return n;
}

/* the units of resource `name` over the vessel's parts */
static double resource_total(const kspcore_confignode* v, const char* name) {
    const kspcore_confignode *p, *r;
    double total = 0.0;
    int i, j;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
        for (j = 0; (r = kspcore_confignode_get_node(p, "RESOURCE", j)) != NULL; ++j)
            if (strcmp(text_of(r, "name"), name) == 0) total += number(r, "amount");
    return total;
}

/* the RESOURCE node `name` of the part with the snapshot id `part_id` (Part.flightID, the save's uid), or NULL */
static const kspcore_confignode* part_resource_node(const kspcore_confignode* v, uint32_t part_id, const char* name) {
    const kspcore_confignode *p, *r;
    int i, j;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i) {
        if ((uint32_t)strtoul(text_of(p, "uid"), NULL, 10) != part_id) continue;
        for (j = 0; (r = kspcore_confignode_get_node(p, "RESOURCE", j)) != NULL; ++j)
            if (strcmp(text_of(r, "name"), name) == 0) return r;
    }
    return NULL;
}

/* puts the vessel node into a circular equatorial orbit of body `ref` with radius `sma` at mean anomaly `mna`, the epoch kept */
static void put_into_orbit(kspcore_confignode* v, int ref, double sma, double mna) {
    kspcore_confignode* o = child(v, "ORBIT", 0);
    set_number(o, "SMA", sma);
    set_number(o, "ECC", 0.0);
    set_number(o, "INC", 0.0);
    set_number(o, "LPE", 0.0);
    set_number(o, "LAN", 0.0);
    set_number(o, "MNA", mna);
    set_number(o, "REF", ref);
    set_value(v, "sit", "ORBITING");
    set_value(v, "landed", "False");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
}

/* launches the craft, quicksaves on the pad and writes "orbit": the same craft in a circular 200 km orbit of Kerbin */
static void make_orbit_save(const char* craft) {
    kspcore_confignode* root;
    int32_t id;
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    CHECK(kspcore_game_quicksave(sim) == 1);
    id = active()->id;
    root = load_save("quicksave");
    put_into_orbit(vessel_node(root, id, NULL), 1, 800000.0, 0.0);
    store_save(root, "orbit");
    kspcore_confignode_release(root);
}

#endif
