/*
 * WP-UE-02d: a second loaded vessel through the C ABI, on the repository's GameData mirror. The craft is put into a 200 km orbit by
 * rewriting the ORBIT node of its own quicksave (Kerbal 1: a stock craft without launch clamps, whose PermanentGroundContact would
 * keep an orbiting vessel "landed"), then:
 *   - a control flight of the undivided craft records its centre of mass frame by frame;
 *   - the same save flown again is split with the part action window's "Decouple" button. The two vessels' centres of mass, weighted
 *     with the masses their own save holds (PART mass + RESOURCE amount x the density of ResourcesGeneric.cfg, both read here from the
 *     files), must stay on the control flight's track (the ejection force is internal), and parts and mass must add up;
 *   - KSP's two ways of switching (the map's "Switch To" command and the [ ] keys) with their refusals, and what follows the active
 *     vessel: SAS, staging stack, camera;
 *   - the part action window's lists and buttons; the STRUCTURE_CHANGED and SOUND_CUE events;
 *   - the same craft put into an orbit of the Mun: the terrain follows the dominant body.
 *
 *   capi_vessel_switch <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_frame.h"
#include "capi_craft.h"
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
#define KEY_LEFT_BRACKET 91
#define KEY_RIGHT_BRACKET 93
#define KEY_F5 286
#define KEY_LEFT_ALT 308

#define MAX_EVENTS 512
#define TRACK 200

static kspcore_sim* sim;
static float real_time;
static const char* saves_dir;

typedef struct seen_event {
    int32_t kind, a, b, id;
    char text[160];
} seen_event;

static seen_event seen[MAX_EVENTS];
static int n_seen;

static void collect(void) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->event_count && n_seen < MAX_EVENTS; ++i) {
        const kspcore_event* e = &s->events[i];
        if (e->kind == KSPCORE_EVENT_FLOATING_ORIGIN_REBASE) continue;
        seen[n_seen].kind = e->kind;
        seen[n_seen].a = e->a;
        seen[n_seen].b = e->b;
        seen[n_seen].id = e->id;
        snprintf(seen[n_seen].text, sizeof seen[n_seen].text, "%s", e->text != NULL ? e->text : "");
        ++n_seen;
    }
}

static void frame_keys(const int32_t* down, int32_t n_down, const int32_t* held, int32_t n_held) {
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
    in.keys_held = held;
    in.keys_held_count = n_held;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
}

static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) frame_keys(NULL, 0, NULL, 0);
}

static void tap(int32_t key) {
    frame_keys(&key, 1, &key, 1);
    frames(1);
}

/* the key with KSP's MODIFIER_KEY held */
static void tap_modified(int32_t key) {
    int32_t held[2] = {KEY_LEFT_ALT, 0};
    held[1] = key;
    frame_keys(&key, 1, held, 2);
    frames(1);
}

static int count_events(int kind) {
    int i, n = 0;
    for (i = 0; i < n_seen; ++i) n += seen[i].kind == kind;
    return n;
}

static int has_text(int kind, const char* text) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == kind && strcmp(seen[i].text, text) == 0) return 1;
    return 0;
}

static void command(int kind, int i0, int i1, double d0, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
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

static void enter_flight(void) {
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(kspcore_game_current_scene(sim) == KSPCORE_SCENE_FLIGHT);
}

static void resume(const char* file) {
    CHECK(kspcore_game_resume_flight(sim, "switch", file) == 1);
    enter_flight();
}

/* ---- the snapshot ----------------------------------------------------------------------------------------------------------- */

static const kspcore_vessel_state* vessel(int32_t id) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == id) return &s->vessels[i];
    CHECK(0 && "no such vessel");
    return NULL;
}

static int32_t active_id(void) { return kspcore_snapshot(sim)->frame.active_vessel_id; }

static int vessel_of_part(uint32_t part_id) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == part_id) return s->parts[i].vessel_id;
    return 0;
}

static double dist3(const double* a, const double* b) {
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

/* a position in the dominant body's own axes (conj(rotation) v rotation): the same in two flights of one save at the same UT, which
 * core's world axes need not be (their turn against the planet is not part of a save) */
static void body_fixed(const double* world, double* out) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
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

/* cosine of the angle between the flight camera's view direction and the direction from it to `point` */
static double camera_aim(const double* point) {
    const kspcore_camera_state* c = &kspcore_snapshot(sim)->camera;
    const double x = c->rotation[0], y = c->rotation[1], z = c->rotation[2], w = c->rotation[3];
    const double f[3] = {2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)};
    const double d[3] = {point[0] - c->position[0], point[1] - c->position[1], point[2] - c->position[2]};
    CHECK(c->valid == 1);
    return (f[0] * d[0] + f[1] * d[1] + f[2] * d[2]) / sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/* every icon of the staging view belongs to a part of `vessel_id`; returns how many there are */
static uint32_t staging_of(int32_t vessel_id) {
    const kspcore_staging_view* v = kspcore_view_staging(sim);
    uint32_t i;
    CHECK(v != NULL);
    for (i = 0; i < v->icon_count; ++i) CHECK(vessel_of_part(v->icons[i].part_id) == vessel_id);
    return v->icon_count;
}

/* ---- the part action window -------------------------------------------------------------------------------------------------- */

static kspcore_part_window_item items[64];

static size_t window_of(uint32_t part_id) {
    const size_t n = kspcore_part_window(sim, part_id, NULL, 0);
    CHECK(n <= 64);
    CHECK(kspcore_part_window(sim, part_id, items, 64) == n);
    return n;
}

static const kspcore_part_window_item* item(size_t n, int kind, const char* name) {
    size_t i;
    for (i = 0; i < n; ++i)
        if (items[i].kind == kind && strcmp(items[i].name, name) == 0) return &items[i];
    return NULL;
}

/* the part of vessel `vessel_id` (0: any) whose window has the button `name`, the nearest to `near`; 0 when there is none */
static uint32_t part_with_button(int32_t vessel_id, const char* name, const double* near, int farthest) {
    static uint32_t ids[256];
    static double where[256][3];
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t n = 0, i, best = 0;
    double best_d = 1e300;
    for (i = 0; i < s->part_count && n < 256; ++i) {
        if (vessel_id != 0 && s->parts[i].vessel_id != vessel_id) continue;
        ids[n] = s->parts[i].id;
        memcpy(where[n], s->parts[i].position, sizeof where[n]);
        ++n;
    }
    for (i = 0; i < n; ++i) {
        const size_t count = window_of(ids[i]);
        const double d = dist3(where[i], near);
        if (item(count, KSPCORE_PART_ITEM_EVENT, name) != NULL && (farthest ? -d : d) < best_d) best = ids[i], best_d = farthest ? -d : d;
    }
    return best;
}

/* ---- save files ------------------------------------------------------------------------------------------------------------- */

static void save_path(char* out, size_t size, const char* name) { snprintf(out, size, "%s/switch/%s.sfs", saves_dir, name); }

/* "<indent>key = value": the value when the line's key is `key` */
static const char* value_of(const char* line, const char* key) {
    const size_t n = strlen(key);
    while (*line == ' ' || *line == '\t') ++line;
    if (strncmp(line, key, n) != 0 || strncmp(line + n, " =", 2) != 0) return NULL;
    line += n + 2;
    while (*line == ' ') ++line;
    return line;
}

static const char* indent_of(const char* line) {
    static char out[64];
    size_t n = 0;
    while ((line[n] == '\t' || line[n] == ' ') && n < 63) out[n] = line[n], ++n;
    out[n] = '\0';
    return out;
}

/* copies `from` to `to` with the first VESSEL of the flight state moved into a circular orbit of body `ref` with radius `sma` */
static void orbit_save(const char* from, const char* to, int ref, double sma) {
    char path[1024], line[4096], node[64] = "", last[64] = "";
    FILE *in, *out;
    int depth = 0, vessel_depth = -1, orbit_depth = -1, vessels = 0, changed = 0;
    save_path(path, sizeof path, from);
    in = fopen(path, "r");
    save_path(path, sizeof path, to);
    out = fopen(path, "w");
    CHECK(in != NULL && out != NULL);
    while (fgets(line, sizeof line, in) != NULL) {
        char word[64] = "";
        const int words = sscanf(line, "%63s", word);
        const char* edit_key = NULL;
        char edit[96] = "";
        if (words == 1 && strcmp(word, "{") == 0) {
            ++depth;
            if (strcmp(last, "VESSEL") == 0 && vessels == 0) vessel_depth = depth, vessels = 1;
            if (strcmp(last, "ORBIT") == 0 && vessel_depth >= 0 && depth == vessel_depth + 1) orbit_depth = depth;
        } else if (words == 1 && strcmp(word, "}") == 0) {
            if (depth == orbit_depth) orbit_depth = -1;
            if (depth == vessel_depth) vessel_depth = -1;
            --depth;
        } else if (depth == orbit_depth) {
            static const char* keys[] = {"SMA", "ECC", "INC", "LPE", "LAN", "MNA", "EPH", "REF"};
            int k;
            for (k = 0; k < 8; ++k) {
                if (value_of(line, keys[k]) == NULL) continue;
                edit_key = keys[k];
                if (k == 0) snprintf(edit, sizeof edit, "%.17g", sma);
                else if (k == 7) snprintf(edit, sizeof edit, "%d", ref);
                else if (k == 6) edit_key = NULL; /* the epoch stays */
                else snprintf(edit, sizeof edit, "0");
            }
        } else if (depth == vessel_depth) {
            if (value_of(line, "sit") != NULL) edit_key = "sit", snprintf(edit, sizeof edit, "ORBITING");
            if (value_of(line, "landed") != NULL) edit_key = "landed", snprintf(edit, sizeof edit, "False");
            if (value_of(line, "landedAt") != NULL) edit_key = "landedAt", edit[0] = '\0';
            if (value_of(line, "displaylandedAt") != NULL) edit_key = "displaylandedAt", edit[0] = '\0';
        }
        (void)node;
        if (edit_key != NULL) {
            fprintf(out, "%s%s = %s\n", indent_of(line), edit_key, edit);
            ++changed;
        } else {
            fputs(line, out);
        }
        if (words == 1) strcpy(last, word);
    }
    fclose(in);
    fclose(out);
    CHECK(changed >= 9);
}

/* "name = X" / "density = Y" pairs of the stock resource definitions */
typedef struct density {
    char name[64];
    double value;
} density;
static density densities[128];
static int n_densities;

static void load_densities(const char* game_root) {
    char path[1024], line[1024], name[64] = "";
    FILE* f;
    snprintf(path, sizeof path, "%s/GameData/Squad/Resources/ResourcesGeneric.cfg", game_root);
    f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL && n_densities < 128) {
        const char* v;
        if ((v = value_of(line, "name")) != NULL) sscanf(v, "%63s", name);
        if ((v = value_of(line, "density")) != NULL) {
            strcpy(densities[n_densities].name, name);
            densities[n_densities].value = strtod(v, NULL);
            ++n_densities;
        }
    }
    fclose(f);
    CHECK(n_densities > 3);
}

typedef struct save_mass {
    int32_t id;
    int parts;
    double mass; /* t */
} save_mass;

/* the parts and mass of every VESSEL of a save */
static int vessel_masses(const char* name, save_mass* out, int capacity) {
    char path[1024], line[4096], last[64] = "", resource[64] = "";
    FILE* f;
    int object = 0, depth = 0, vessel_depth = -1, part_depth = -1, resource_depth = -1, n = 0;
    save_path(path, sizeof path, name);
    f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        char word[64] = "";
        const int words = sscanf(line, "%63s", word);
        const char* v;
        if (words == 1 && strcmp(word, "{") == 0) {
            ++depth;
            if (strcmp(last, "VESSEL") == 0 && n < capacity) {
                vessel_depth = depth;
                memset(&out[n], 0, sizeof out[n]);
                ++n;
            }
            if (strcmp(last, "PART") == 0 && vessel_depth >= 0 && depth == vessel_depth + 1) part_depth = depth, ++out[n - 1].parts;
            if (strcmp(last, "RESOURCE") == 0 && part_depth >= 0 && depth == part_depth + 1) resource_depth = depth;
        } else if (words == 1 && strcmp(word, "}") == 0) {
            if (depth == resource_depth) resource_depth = -1;
            if (depth == part_depth) part_depth = -1;
            if (depth == vessel_depth) {
                vessel_depth = -1;
                if (object) --n, object = 0; /* craft only: not the asteroids and comets the spawner adds (capi_craft.h) */
            }
            --depth;
        } else if (depth == vessel_depth && (v = value_of(line, "type")) != NULL && strncmp(v, "SpaceObject", 11) == 0) {
            object = 1;
        } else if (depth == vessel_depth && (v = value_of(line, "persistentId")) != NULL) {
            out[n - 1].id = (int32_t)strtoul(v, NULL, 10);
        } else if (depth == part_depth && (v = value_of(line, "mass")) != NULL) {
            out[n - 1].mass += strtod(v, NULL);
        } else if (depth == resource_depth && (v = value_of(line, "name")) != NULL) {
            sscanf(v, "%63s", resource);
        } else if (depth == resource_depth && (v = value_of(line, "amount")) != NULL) {
            int k;
            for (k = 0; k < n_densities && strcmp(densities[k].name, resource) != 0; ++k) {}
            CHECK(k < n_densities);
            out[n - 1].mass += strtod(v, NULL) * densities[k].value;
        }
        if (words == 1) strcpy(last, word);
    }
    fclose(f);
    return n;
}

/* "ejectionForce = N" of a decoupler's cfg */
static double decoupler_force(const char* game_root, const char* part_cfg) {
    char path[1024], line[1024];
    FILE* f;
    double force = 0.0;
    snprintf(path, sizeof path, "%s/GameData/Squad/Parts/%s", game_root, part_cfg);
    f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        const char* v = value_of(line, "ejectionForce");
        if (v != NULL) force = strtod(v, NULL);
    }
    fclose(f);
    CHECK(force > 0.0);
    return force;
}

/* whether the save has a PART with this flightID and this part name */
static int save_has_part(const char* name, uint32_t uid, const char* part) {
    char path[1024], line[4096], current[96] = "";
    FILE* f;
    int found = 0;
    save_path(path, sizeof path, name);
    f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        const char* v;
        if ((v = value_of(line, "name")) != NULL) sscanf(v, "%95s", current);
        if ((v = value_of(line, "uid")) != NULL && (uint32_t)strtoul(v, NULL, 10) == uid && strcmp(current, part) == 0) found = 1;
    }
    fclose(f);
    return found;
}

/* the flight as it is now, as <save>/<name>.sfs: KSP's quicksave key (GamePersistence.SaveGame of Game.Updated()), then a copy of its
 * file. (kspcore_game_save writes the game as it was loaded: core/STATUS.md.) */
static void save_flight(const char* name) {
    char from[1024], to[1024], buf[8192];
    FILE *in, *out;
    size_t n;
    tap(KEY_F5);
    save_path(from, sizeof from, "quicksave");
    save_path(to, sizeof to, name);
    in = fopen(from, "rb");
    out = fopen(to, "wb");
    CHECK(in != NULL && out != NULL);
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) CHECK(fwrite(buf, 1, n, out) == n);
    fclose(in);
    fclose(out);
}

/* the stack decoupler (Decoupler.1, by the save's PART nodes) farthest from the root: the engine above it stays with the pod */
static uint32_t lower_decoupler(int32_t vessel_id, const double* origin) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i, best = 0;
    double best_d = -1.0;
    for (i = 0; i < s->part_count; ++i) {
        const uint32_t id = s->parts[i].id;
        double d;
        if (s->parts[i].vessel_id != vessel_id || !save_has_part("whole", id, "Decoupler.1")) continue;
        d = dist3(s->parts[i].position, origin);
        if (d > best_d) best = id, best_d = d;
    }
    return best;
}

/* ---- the stages ------------------------------------------------------------------------------------------------------------- */

static double track[TRACK][3];
static double track_ut[TRACK];

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    save_mass before[4], after[4], whole;
    int32_t pod, stage;
    uint32_t decoupler, engine, pad_parts, icons_whole, icons_pod, icons_stage;
    double origin[3], worst = 0.0, mass_pod = 0.0, mass_stage = 0.0, separation;
    int i, n;

    if (argc < 6) {
        printf("usage: capi_vessel_switch game_root data_dir reduced_model_dir saves_dir craft\n");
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
    load_densities(argv[1]);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    {
        char path[1024];
        save_path(path, sizeof path, "quicksave");
        remove(path);
    }

    /* ---- the pad: the staging sound, then a quicksave of the fresh launch for the orbit ---- */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "switch") == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(150);
    pad_parts = kspcore_snapshot(sim)->part_count;
    CHECK(pad_parts == 33);
    tap(KEY_F5);
    CHECK(kspcore_game_has_quicksave(sim) == 1);
    n_seen = 0;
    tap(KEY_SPACE);
    frames(5);
    CHECK(has_text(KSPCORE_EVENT_SOUND_CUE, "nextStageClip"));
    CHECK(count_events(KSPCORE_EVENT_SOUND_CUE) == 1);
    printf("pad: %u parts, Space played nextStageClip\n", pad_parts);

    orbit_save("quicksave", "orbit", 1, 800000.0); /* Kerbin (flightGlobalsIndex 1), 200 km */

    /* ---- the control flight: the undivided craft ---- */
    resume("orbit");
    frames(150);
    CHECK(craft_in(kspcore_snapshot(sim)) == 1);
    CHECK(kspcore_snapshot(sim)->frame.frame_kind == KSPCORE_FRAME_INERTIAL);
    pod = active_id();
    CHECK(vessel(pod)->situation == 32); /* Vessel.Situations.ORBITING */
    printf("orbit: altitude %.1f m, situation %d\n", vessel(pod)->altitude, vessel(pod)->situation);
    for (i = 0; i < TRACK; ++i) {
        frames(1);
        body_fixed(vessel(pod)->com, track[i]);
        track_ut[i] = kspcore_snapshot(sim)->frame.ut;
    }

    /* ---- the same flight, split by the part action window's button ---- */
    resume("orbit");
    frames(150);
    CHECK(active_id() == pod);
    save_flight("whole");
    CHECK(vessel_masses("whole", before, 4) == 1);
    whole = before[0];
    icons_whole = staging_of(pod);
    memcpy(origin, vessel(pod)->root_position, sizeof origin);
    decoupler = lower_decoupler(pod, origin);
    CHECK(decoupler != 0);
    {
        const size_t count = window_of(decoupler);
        const kspcore_part_window_item* b = item(count, KSPCORE_PART_ITEM_EVENT, "Decouple");
        size_t k;
        CHECK(b != NULL && b->struct_size == sizeof(kspcore_part_window_item));
        CHECK(strcmp(b->control, "Button") == 0 && b->gui_name[0] != '\0' && b->value_text[0] == '\0');
        for (k = 0; k < count; ++k)
            printf("  window: %s %s.%s '%s' = '%s' [%s] group '%s'\n", items[k].kind == KSPCORE_PART_ITEM_EVENT ? "event" : "field",
                   items[k].module_name, items[k].name, items[k].gui_name, items[k].value_text, items[k].control, items[k].group_name);
    }
    n_seen = 0;
    command(KSPCORE_CMD_PART_EVENT, (int)decoupler, 0, 0.0, "Decouple");
    frames(2);
    CHECK(craft_in(kspcore_snapshot(sim)) == 2);
    CHECK(count_events(KSPCORE_EVENT_VESSEL_CREATED) == 1);
    CHECK(count_events(KSPCORE_EVENT_STRUCTURE_CHANGED) == 1);
    stage = craft_at(kspcore_snapshot(sim), 0)->id == pod ? craft_at(kspcore_snapshot(sim), 1)->id : craft_at(kspcore_snapshot(sim), 0)->id;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_STRUCTURE_CHANGED) CHECK(seen[i].id == pod);
    CHECK(active_id() == pod);
    CHECK(vessel(pod)->part_count + vessel(stage)->part_count == pad_parts);
    CHECK(item(window_of(decoupler), KSPCORE_PART_ITEM_EVENT, "Decouple") == NULL); /* it has decoupled */
    frames(3);
    save_flight("split");
    n = vessel_masses("split", after, 4);
    CHECK(n == 2);
    for (i = 0; i < n; ++i) {
        const uint32_t parts = vessel(after[i].id)->part_count;
        CHECK(after[i].id == pod || after[i].id == stage);
        CHECK(after[i].parts == (int)parts);
        if (after[i].id == pod) mass_pod = after[i].mass;
        else mass_stage = after[i].mass;
    }
    CHECK(mass_pod > 0.0 && mass_stage > 0.0);
    printf("split: %u + %u parts, %.6f + %.6f = %.6f t (whole %.6f t)\n", vessel(pod)->part_count, vessel(stage)->part_count, mass_pod,
           mass_stage, mass_pod + mass_stage, whole.mass);
    CHECK(fabs(mass_pod + mass_stage - whole.mass) < 1e-4 * whole.mass);
    /* momentum: from here to the end of the control track */
    {
        double alone = 0.0;
        int compared = 0;
        double both_saved[3], rel_a[3] = {0.0, 0.0, 0.0}, rel_v[3] = {0.0, 0.0, 0.0}, rel_ut = 0.0, worst_level = 0.0;
        double dev_a[3] = {0.0, 0.0, 0.0}, dev_b[3] = {0.0, 0.0, 0.0};
        double first = 0.0, first_ut = 0.0, last_d = 0.0, last_ut = 0.0, early = 0.0, middle = 0.0, late = 0.0;
        for (;;) {
            double both[3], world[3];
            int k;
            for (i = 0; i < TRACK; ++i)
                if (fabs(track_ut[i] - kspcore_snapshot(sim)->frame.ut) < 1e-6) break;
            if (i >= TRACK) break;
            for (k = 0; k < 3; ++k) world[k] = (mass_pod * vessel(pod)->com[k] + mass_stage * vessel(stage)->com[k]) / (mass_pod + mass_stage);
            body_fixed(world, both);
            memcpy(both_saved, both, sizeof both_saved);
            if (dist3(both, track[i]) > worst) worst = dist3(both, track[i]);
            body_fixed(vessel(pod)->com, both);
            alone = dist3(both, track[i]);
            ++compared;
            /* the deviation from the control flight, split into the part along the local vertical and the rest */
            {
                const double r = sqrt(track[i][0] * track[i][0] + track[i][1] * track[i][1] + track[i][2] * track[i][2]);
                const double d[3] = {both_saved[0] - track[i][0], both_saved[1] - track[i][1], both_saved[2] - track[i][2]};
                const double up = (d[0] * track[i][0] + d[1] * track[i][1] + d[2] * track[i][2]) / r;
                const double rest = sqrt(fmax(0.0, d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - up * up));
                if (rest > worst_level) worst_level = rest;
                if (compared == 1) {
                    for (k = 0; k < 3; ++k) dev_a[k] = d[k];
                }
                for (k = 0; k < 3; ++k) dev_b[k] = d[k];
                if (compared == 1) first = sqrt(up * up + rest * rest), first_ut = track_ut[i];
                if (compared == 90) middle = up;
                if (compared == 30) early = up;
                if (compared == 150) late = up;
                last_d = sqrt(up * up + rest * rest), last_ut = track_ut[i];
                {
                    double rel[3], other[3];
                    body_fixed(vessel(pod)->com, rel);
                    body_fixed(vessel(stage)->com, other);
                    for (k = 0; k < 3; ++k) rel[k] -= other[k];
                    if (compared == 50) memcpy(rel_a, rel, sizeof rel_a), rel_ut = track_ut[i];
                    if (compared == 150) {
                        for (k = 0; k < 3; ++k) rel_v[k] = (rel[k] - rel_a[k]) / (track_ut[i] - rel_ut);
                    }
                }
            }
            frames(1);
        }
        separation = dist3(vessel(pod)->com, vessel(stage)->com);
        printf("momentum: combined centre of mass %.4f m from the undivided craft at worst, %.4f m of it level; the pod alone %.3f m after "
               "%d frames, the halves %.3f m apart\n",
               worst, worst_level, alone, compared, separation);
        printf("momentum: speed of the deviation %.4f m/s, its second difference %.6f m\n", (last_d - first) / (last_ut - first_ut),
               early - 2.0 * middle + late);
        CHECK(compared > 150 && separation > 2.0 && alone > 1.0);
        /* nothing across the vertical; along it a constant speed and no acceleration of its own. The speed is the new vessel's: the
         * core's physics hands it half a fixed step of gravity less (5.5 m/s2 x 0.01 s x its share of the mass), see core/STATUS.md */
        CHECK(worst_level < 0.005);
        CHECK(fabs(last_d - first) / (last_ut - first_ut) < 0.06);
        CHECK(fabs(early - 2.0 * middle + late) < 0.001);
        /* ModuleDecouple.cs:63: each side gets ejectionForce x ejectionForcePercent (100) x 0.5 for one fixed step. The parting
         * velocity, with the new vessel's constant offset (seen on the combined centre of mass, scaled back to that vessel) added */
        {
            const double impulse = decoupler_force(argv[1], "Coupling/Decoupler_1.cfg") * 0.5 * 0.02;
            const double expected = impulse / mass_pod + impulse / mass_stage;
            double parting[3], zero[3] = {0.0, 0.0, 0.0};
            int k;
            for (k = 0; k < 3; ++k)
                parting[k] = rel_v[k] + (dev_b[k] - dev_a[k]) / (last_ut - first_ut) * (mass_pod + mass_stage) / mass_stage;
            printf("momentum: the halves part at %.4f m/s (%.4f before the offset), expected %.4f m/s\n", dist3(parting, zero),
                   dist3(rel_v, zero), expected);
            CHECK(fabs(dist3(parting, zero) - expected) < 0.005);
        }
    }

    /* ---- what follows the active vessel ---- */
    frames(100);
    command(KSPCORE_CMD_SAS_ENABLE, 1, 0, 0.0, NULL);
    frames(5);
    CHECK(kspcore_view_flight(sim)->sas_enabled == 1);
    icons_pod = staging_of(pod);
    CHECK(camera_aim(vessel(pod)->com) > 0.99);
    {
        /* the other vessel's window: none of its buttons may be pressed from here (ModuleDecouple.Decouple is not guiActiveUnfocused) */
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        uint32_t k;
        for (k = 0; k < s->part_count; ++k)
            if (s->parts[k].vessel_id == stage) break;
        CHECK(k < s->part_count);
        CHECK(part_with_button(stage, "Decouple", origin, 0) == 0);
    }

    n_seen = 0;
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, stage, 0, 0.0, NULL);
    frames(10);
    CHECK(active_id() == stage);
    CHECK((vessel(stage)->flags & KSPCORE_VESSEL_ACTIVE) != 0 && (vessel(pod)->flags & KSPCORE_VESSEL_ACTIVE) == 0);
    CHECK(count_events(KSPCORE_EVENT_VESSEL_SWITCHED) == 1 && count_events(KSPCORE_EVENT_STRUCTURE_CHANGED) == 0);
    icons_stage = staging_of(stage);
    CHECK(icons_stage > 0 && icons_pod + icons_stage <= icons_whole);
    CHECK(kspcore_view_flight(sim)->sas_enabled == 0);
    CHECK(camera_aim(vessel(stage)->com) > 0.99);
    printf("switched to the stage: staging %u icons (pod %u, whole %u), SAS off, camera on it\n", icons_stage, icons_pod, icons_whole);

    /* [ ]: from the stage (no command: debris) the next vessel is the pod; from the pod the debris is skipped without the modifier */
    n_seen = 0;
    tap(KEY_RIGHT_BRACKET);
    frames(5);
    CHECK(active_id() == pod);
    CHECK(kspcore_view_flight(sim)->sas_enabled == 1);
    CHECK(staging_of(pod) == icons_pod);
    n_seen = 0;
    tap(KEY_LEFT_BRACKET);
    CHECK(active_id() == pod);
    CHECK(has_text(KSPCORE_EVENT_SCREEN_MESSAGE, kspcore_game_localize("#autoLOC_8003367", NULL)));
    tap_modified(KEY_LEFT_BRACKET);
    frames(5);
    CHECK(active_id() == stage);
    CHECK(kspcore_view_flight(sim)->sas_enabled == 0);
    printf("[ and ]: debris skipped with KSP's message, taken with the modifier\n");

    /* ---- the debris offers no engine button (UIPartActionWindow.cs:800: uncommanded); the pod's side does, and its thrust refuses the switch ---- */
    CHECK(part_with_button(stage, "Activate", origin, 0) == 0);
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, pod, 0, 0.0, NULL);
    frames(5);
    CHECK(active_id() == pod);
    engine = part_with_button(pod, "Activate", origin, 0);
    CHECK(engine != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)engine, 0, 0.0, "Activate");
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, NULL);
    frames(50);
    {
        const size_t count = window_of(engine);
        const kspcore_part_window_item* off = item(count, KSPCORE_PART_ITEM_EVENT, "Shutdown");
        CHECK(item(count, KSPCORE_PART_ITEM_EVENT, "Activate") == NULL && off != NULL);
        printf("engine lit by the window: %s, throttle %.2f, %.2f g\n", off->gui_name, kspcore_view_flight(sim)->throttle,
               kspcore_view_flight(sim)->g_force);
    }
    CHECK(kspcore_view_flight(sim)->g_force > 0.1);
    n_seen = 0;
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, stage, 0, 0.0, NULL);
    CHECK(active_id() == pod);
    CHECK(has_text(KSPCORE_EVENT_SCREEN_MESSAGE, kspcore_game_localize("#autoLOC_6002347", NULL)));
    printf("switch refused under acceleration\n");
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, NULL);
    command(KSPCORE_CMD_PART_EVENT, (int)engine, 0, 0.0, "Shutdown");
    frames(50);
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, stage, 0, 0.0, NULL);
    frames(5);
    CHECK(active_id() == stage);
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, pod, 0, 0.0, NULL);
    CHECK(active_id() == pod);
    CHECK(kspcore_view_flight(sim)->throttle == 0.0f);

    /* ---- another body ---- */
    orbit_save("quicksave", "mun", 2, 260000.0); /* the Mun (flightGlobalsIndex 2), 60 km */
    resume("mun");
    {
        uint32_t added = 0, q;
        double lowest = 1e300, highest = 0.0;
        for (i = 0; i < 100; ++i) {
            const kspcore_snapshot_view* s;
            frames(1);
            s = kspcore_snapshot(sim);
            for (q = 0; q < s->quads_added_count; ++q) {
                const kspcore_terrain_quad* t = &s->quads_added[q];
                int v;
                if (t->body_id != 2) continue;
                ++added;
                for (v = 0; v < t->quad.vertex_count; ++v) {
                    const double x = t->quad.origin[0] + t->quad.positions[3 * v], y = t->quad.origin[1] + t->quad.positions[3 * v + 1],
                                 z = t->quad.origin[2] + t->quad.positions[3 * v + 2];
                    const double r = sqrt(x * x + y * y + z * z);
                    if (r < lowest) lowest = r;
                    if (r > highest) highest = r;
                }
            }
        }
        CHECK(kspcore_snapshot(sim)->frame.dominant_body_id == 2);
        CHECK(added > 0);
        printf("Mun orbit: %u terrain quads, vertex radius %.0f .. %.0f m\n", added, lowest, highest);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_vessel_switch: ok\n");
    return 0;
}
