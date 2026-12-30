/*
 * WP-48a: lights, colour changers and status lamps in the hosted game, through the C ABI (kspcore_lamps.h). The flights are a script written
 * by tools/wp48a/lights_reference.py --cases (with its craft files and SYNTHETIC part models); this program plays it and dumps every frame
 * what is watched; lights_reference.py --judge recomputes the values from the C#'s formulas.
 *
 *   capi_lights <game_root> <data_dir> <reduced_model_dir> <saves_dir> <cases dir> <cases.txt> <dump.tsv> [<case> ...]
 *
 * A script line is `word arguments`, separated by tabs:
 *   case NAME | craft FILE (launch it on the pad, 30 frames) | quick (quicksave, open it for editing) | write SAVE | fly SAVE | save SAVE
 *   resource PART INDEX RESOURCE AMOUNT | flow PART INDEX RESOURCE 0/1 | module PART INDEX CLASS KEY VALUE | part PART INDEX KEY VALUE   (of the opened save)
 *   watch PART INDEX WHAT | frames N | key CODE | field PART INDEX CLASS FIELD VALUE | press PART INDEX EVENT | color PART INDEX CLASS R,G,B
 *   spacecenter (leave to the space center, then fly the persistent save) | editor FILE (open the craft in the VAB) | time NAME FRAMES | console LINE
 * WHAT: "lamp NODE", "mc NODE PROPERTY", "rot NODE", "count", "colors" or a word of processing_probe.h
 */
#include <time.h>

#include "capi_followups_common.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_lamps.h"
#include "processing_probe.h"

#define MAX_WATCH 32
#define MAX_ARGS 8

static FILE* dump;
static char case_name[64];
static struct {
    char part[64], what[128];
    int index;
    uint32_t id; /* found once: a part that leaves the active vessel keeps its id */
} watches[MAX_WATCH];
static int n_watches, sample_index, new_flight, in_editor;
static kspcore_confignode *save_root, *save_vessel;

static int split(char* line, char** args) {
    int n = 0;
    char* p = line;
    line[strcspn(line, "\r\n")] = '\0';
    if (*p == '\0' || *p == '#') return 0;
    while (n < MAX_ARGS) {
        args[n++] = p;
        p = strchr(p, '\t');
        if (p == NULL) break;
        *p++ = '\0';
    }
    return n;
}

/* the part's id: in flight its flightID; in the editor the ids of the lamp list, in the order the parts first appear */
static uint32_t part_id(const char* part, int index) {
    const kspcore_lamp* l = NULL;
    size_t n, i;
    uint32_t last = 0;
    if (!in_editor) return probe_part(part, index);
    n = kspcore_lamps(sim, &l);
    for (i = 0; i < n; ++i) {
        if (l[i].part_id == last) continue;
        last = l[i].part_id;
        if (index-- == 0) return last;
    }
    return 0;
}

static void watched(int w) {
    const char* what = watches[w].what;
    const uint32_t found = part_id(watches[w].part, watches[w].index);
    const uint32_t id = found != 0 ? found : watches[w].id;
    char node[64], property[64];
    size_t n, i;
    watches[w].id = id;
    if (strcmp(what, "count") == 0) { /* entries of the two lists, all parts */
        fprintf(dump, "\t%zu;%zu", kspcore_lamps(sim, NULL), kspcore_material_colors(sim, NULL));
        return;
    } else if (strcmp(what, "colors") == 0) { /* which renderers of the part have a written colour */
        const kspcore_material_color* c = NULL;
        n = kspcore_material_colors(sim, &c);
        fprintf(dump, "\t");
        for (i = 0; i < n; ++i)
            if (c[i].part_id == id) fprintf(dump, "%s:%s ", c[i].transform_name, c[i].property);
        return;
    } else if (strncmp(what, "lamp ", 5) == 0) {
        const kspcore_lamp* l = NULL;
        n = kspcore_lamps(sim, &l);
        for (i = 0; i < n; ++i)
            if (l[i].part_id == id && strcmp(l[i].transform_name, what + 5) == 0) {
                CHECK(l[i].struct_size == sizeof(kspcore_lamp));
                fprintf(dump, "\t%u;%.9g;%.9g;%.9g;%.9g;%.9g;%.9g;%.9g;%d", l[i].flags, l[i].color[0], l[i].color[1], l[i].color[2], l[i].color[3],
                        l[i].intensity, l[i].range, l[i].spot_angle, l[i].type);
                return;
            }
    } else if (sscanf(what, "mc %63s %63s", node, property) == 2) {
        const kspcore_material_color* c = NULL;
        n = kspcore_material_colors(sim, &c);
        for (i = 0; i < n; ++i)
            if (c[i].part_id == id && strcmp(c[i].transform_name, node) == 0 && strcmp(c[i].property, property) == 0) {
                CHECK(c[i].struct_size == sizeof(kspcore_material_color));
                fprintf(dump, "\t%.9g;%.9g;%.9g;%.9g;%u", c[i].color[0], c[i].color[1], c[i].color[2], c[i].color[3], c[i].flags);
                return;
            }
    } else if (strncmp(what, "rot ", 4) == 0) {
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        for (i = 0; s != NULL && i < s->node_count; ++i)
            if (s->nodes[i].part_id == id && strcmp(s->nodes[i].node_name, what + 4) == 0) {
                const float* q = s->nodes[i].local_rotation;
                fprintf(dump, "\t%.9g;%.9g;%.9g;%.9g", q[0], q[1], q[2], q[3]);
                return;
            }
    } else {
        fprintf(dump, "\t%s", probe_value(id, what));
        return;
    }
    fprintf(dump, "\t-");
}

static void sample(void) {
    double since = 0, ut = 0, dt = 0;
    int packed = 0, i;
    if (n_watches == 0) return;
    if (new_flight) {
        fprintf(dump, "H\t%s\tn\tdt\tsince", case_name);
        for (i = 0; i < n_watches; ++i) fprintf(dump, "\t%s/%d/%s", watches[i].part, watches[i].index, watches[i].what);
        fprintf(dump, "\n");
        new_flight = 0;
    }
    if (!in_editor) probe_clock(&since, &ut, &dt, &packed);
    fprintf(dump, "S\t%s\t%d\t%.17g\t%.17g", case_name, sample_index++, dt, since);
    for (i = 0; i < n_watches; ++i) watched(i);
    fprintf(dump, "\n");
}

static void one_frame(const int32_t* key) {
    frame_keys(key, key != NULL ? 1 : 0);
    sample();
}

/* the frame that reports the key's release (GameSettings.BRAKES.GetKeyUp) */
static void release(int32_t key) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_up = &key;
    in.keys_up_count = 1;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
    sample();
}

static void send(int kind, int i0, int i1, double d0, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    one_frame(NULL);
}

static kspcore_confignode* saved_part(const char* name, int index) {
    kspcore_confignode* p;
    int i;
    for (i = 0; (p = kspcore_confignode_get_node(save_vessel, "PART", i)) != NULL; ++i)
        if (strcmp(text_of(p, "name"), name) == 0 && index-- == 0) return p;
    CHECK(0 && "no such part in the save");
    return NULL;
}

static kspcore_confignode* named_child(kspcore_confignode* parent, const char* kind, const char* name) {
    kspcore_confignode* c;
    int i;
    for (i = 0; (c = kspcore_confignode_get_node(parent, kind, i)) != NULL; ++i)
        if (strcmp(text_of(c, "name"), name) == 0) return c;
    printf("no %s %s\n", kind, name);
    CHECK(0 && "no such node in the save");
    return NULL;
}

/* the window item `name` of the module class: its module index, or -1 when the window does not list it */
static int item_of(uint32_t id, const char* cls, const char* name) {
    kspcore_part_window_item items[96];
    size_t n = kspcore_part_window(sim, id, items, 96), i;
    for (i = 0; i < n && i < 96; ++i)
        if (strcmp(items[i].name, name) == 0 && strcmp(items[i].module_name, cls) == 0) return items[i].module_index;
    return -1;
}

static void step(char** a) {
    const char* w = a[0];
    int i;
    if (strcmp(w, "case") == 0) {
        snprintf(case_name, sizeof case_name, "%s", a[1]);
        n_watches = sample_index = 0;
        in_editor = 0;
        n_seen = 0;
    } else if (strcmp(w, "craft") == 0) {
        CHECK(kspcore_game_launch_craft(sim, a[1], "LaunchPad") == 1);
        enter_flight();
        frames(30);
    } else if (strcmp(w, "quick") == 0) {
        CHECK(kspcore_game_quicksave(sim) == 1);
        if (save_root != NULL) kspcore_confignode_release(save_root);
        save_root = load_save("quicksave");
        save_vessel = vessel_node(save_root, active()->id, NULL);
        CHECK(save_vessel != NULL);
    } else if (strcmp(w, "write") == 0) {
        store_save(save_root, a[1]);
    } else if (strcmp(w, "fly") == 0) {
        fly(a[1], -1);
        new_flight = 1;
        sample();
    } else if (strcmp(w, "save") == 0) {
        save(a[1]);
    } else if (strcmp(w, "flow") == 0) { /* the green arrow of the part window's resource bar */
        send(KSPCORE_CMD_PART_RESOURCE_FLOW, (int)part_id(a[1], atoi(a[2])), atoi(a[4]), 0.0, a[3]);
    } else if (strcmp(w, "resource") == 0) {
        set_value(named_child(saved_part(a[1], atoi(a[2])), "RESOURCE", a[3]), "amount", a[4]);
    } else if (strcmp(w, "module") == 0) {
        CHECK(kspcore_confignode_set_value(named_child(saved_part(a[1], atoi(a[2])), "MODULE", a[3]), a[4], a[5], 1) == 1);
    } else if (strcmp(w, "part") == 0) {
        CHECK(kspcore_confignode_set_value(saved_part(a[1], atoi(a[2])), a[3], a[4], 1) == 1);
    } else if (strcmp(w, "watch") == 0) {
        CHECK(n_watches < MAX_WATCH);
        snprintf(watches[n_watches].part, sizeof watches[0].part, "%s", a[1]);
        watches[n_watches].index = atoi(a[2]);
        watches[n_watches].id = 0;
        snprintf(watches[n_watches].what, sizeof watches[0].what, "%s", a[3]);
        ++n_watches;
        new_flight = 1;
    } else if (strcmp(w, "frames") == 0) {
        for (i = 0; i < atoi(a[1]); ++i) one_frame(NULL);
    } else if (strcmp(w, "key") == 0) {
        const int32_t code = atoi(a[1]);
        one_frame(&code);
        release(code);
    } else if (strcmp(w, "field") == 0) {
        const uint32_t id = part_id(a[1], atoi(a[2]));
        const int module = item_of(id, a[3], a[4]);
        fprintf(dump, "F\t%s\t%d\t%s\t%s\t%d\n", case_name, sample_index, a[1], a[4], module >= 0);
        if (module >= 0) send(KSPCORE_CMD_PART_FIELD, (int)id, module, atof(a[5]), a[4]);
    } else if (strcmp(w, "press") == 0) {
        const uint32_t id = part_id(a[1], atoi(a[2]));
        kspcore_part_window_item items[96];
        size_t n = kspcore_part_window(sim, id, items, 96), j;
        for (j = 0; j < n && j < 96; ++j)
            if (items[j].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[j].name, a[3]) == 0) break;
        fprintf(dump, "P\t%s\t%d\t%s\t%s\t%d\n", case_name, sample_index, a[1], a[3], j < n && j < 96);
        if (j < n && j < 96) send(KSPCORE_CMD_PART_EVENT, (int)id, items[j].module_index + 1, 0.0, a[3]);
    } else if (strcmp(w, "color") == 0) {
        const uint32_t id = part_id(a[1], atoi(a[2]));
        const int module = item_of(id, a[3], "colorChanger");
        fprintf(dump, "F\t%s\t%d\t%s\tcolorChanger\t%d\n", case_name, sample_index, a[1], module >= 0);
        send(KSPCORE_CMD_PART_COLOR, (int)id, module >= 0 ? module : 0, 0.0, a[4]);
    } else if (strcmp(w, "console") == 0) { /* a line of the debug console (kspcore_debug.h) */
        const char* text = NULL;
        const int status = kspcore_console_execute(sim, a[1], &text);
        fprintf(dump, "K\t%s\t%d\t%d\t%s\n", case_name, sample_index, status, a[1]);
    } else if (strcmp(w, "spacecenter") == 0) {
        n_seen = 0;
        send(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, NULL);
        frames(2);
        CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
        frames(20);
        CHECK(kspcore_lamps(sim, NULL) == 0 && kspcore_material_colors(sim, NULL) == 0);
        fly("persistent", -1);
        new_flight = 1;
        sample();
    } else if (strcmp(w, "editor") == 0) {
        n_seen = 0;
        if (kspcore_game_current_scene(sim) == KSPCORE_SCENE_FLIGHT) {
            send(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, NULL);
            frames(2);
            CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
            frames(20);
        }
        n_seen = 0;
        CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_FILE, a[1]) == 1);
        frames(1);
        CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
        in_editor = 1;
        new_flight = 1;
        frames(5);
        sample();
    } else if (strcmp(w, "time") == 0) {
        const int count = atoi(a[2]);
        const kspcore_lamp* l = NULL;
        const kspcore_material_color* c = NULL;
        size_t lamps = 0, colors = 0;
        clock_t t0 = clock(), t1, t2;
        for (i = 0; i < count; ++i) frames(1);
        t1 = clock();
        for (i = 0; i < count; ++i) lamps = kspcore_lamps(sim, &l), colors = kspcore_material_colors(sim, &c);
        t2 = clock();
        fprintf(dump, "C\t%s\t%s\t%.6g\t%.6g\t%zu\t%zu\n", case_name, a[1], 1000.0 * (double)(t1 - t0) / CLOCKS_PER_SEC / count,
                1000.0 * (double)(t2 - t1) / CLOCKS_PER_SEC / count, lamps, colors);
    } else {
        printf("unknown word %s\n", w);
        CHECK(0 && "script");
    }
}

int main(int argc, char** argv) {
    char line[1024], path[1024];
    char* args[MAX_ARGS];
    FILE* f;
    int i, on = 1, cases = 0;
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir cases_dir cases dump [case ...]\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "lights");
    f = fopen(argv[6], "r");
    CHECK(f != NULL);
    dump = fopen(argv[7], "w");
    CHECK(dump != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        const int n = split(line, args);
        if (n == 0) continue;
        if (strcmp(args[0], "case") == 0) {
            on = argc <= 8;
            for (i = 8; i < argc; ++i) on = on || strcmp(args[1], argv[i]) == 0;
            if (on) printf("%s\n", args[1]);
            cases += on;
        }
        if (!on) continue;
        if (strcmp(args[0], "craft") == 0 || strcmp(args[0], "editor") == 0) {
            snprintf(path, sizeof path, "%s/%s", argv[5], args[1]);
            args[1] = path;
        }
        step(args);
        fflush(dump);
    }
    fclose(f);
    fclose(dump);
    CHECK(cases > 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_lights: %d cases\n", cases);
    return 0;
}
