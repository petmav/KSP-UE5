/*
 * WP-28c: the part modules that make, use and move resources and heat (generators, alternators, converters, drills, ablators, radiators, the
 * science lab), in the hosted flight. The flights are scripts of tools/wp28c/processing_flight_reference.py --cases, which also writes the
 * craft files; this program runs them through the C ABI, presses the part windows' buttons as the shell does and dumps the watched values;
 * the reference script judges the dump by the formulas of the C#.
 *
 *   capi_processing <game_root> <data_dir> <reduced_model_dir> <saves_dir> <cases dir> <cases.txt> <dump.tsv> [<case name> ...]
 *
 * A script line is `word arguments`, separated by tabs:
 *   case NAME | craft FILE (launch it, 30 frames, quicksave, open the quicksave for editing) | open SAVE (of the active vessel) | write SAVE
 *   game KEY VALUE (a value of FLIGHTSTATE) | skip SECONDS (FLIGHTSTATE.UT) | seed N (ResourceScenario) | set KEY VALUE (of the vessel node) | orbit REF SMA ECC INC MNA
 *   part NAME INDEX KEY VALUE | module NAME INDEX CLASS INDEX KEY VALUE | resource NAME INDEX RESOURCE AMOUNT | crew NAME INDEX KERBAL
 *   fly SAVE | save SAVE | frames N | key CODE | stage | throttle X | sas ON
 *   press NAME INDEX EVENT | window NAME INDEX EVERY-FRAME(0/1: read it in every frame from here on, as an open window) | watch NAME INDEX WHAT
 */
#include "capi_followups_common.h"
#include "processing_probe.h"

#define MAX_WATCH 48
#define MAX_ARGS 8

typedef struct watch_line {
    char part[64], what[128];
    int index;
} watch_line;

static FILE* dump;
static char case_name[64];
static watch_line watches[MAX_WATCH];
static int n_watches, sample_index, new_flight;
static char open_window[64];
static int open_index = -1;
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

static void read_window(void) {
    kspcore_part_window_item items[96];
    const uint32_t id = open_index < 0 ? 0u : probe_part(open_window, open_index);
    if (id != 0) kspcore_part_window(sim, id, items, 96);
}

static void header(void) {
    int i;
    fprintf(dump, "H\t%s\tn\tsince\tut\tdt\tpacked\tparts", case_name);
    for (i = 0; i < n_watches; ++i) fprintf(dump, "\t%s/%d/%s", watches[i].part, watches[i].index, watches[i].what);
    fprintf(dump, "\n");
}

static void sample(void) {
    double since, ut, dt;
    int packed, i;
    if (n_watches == 0) return;
    if (new_flight) header();
    new_flight = 0;
    probe_clock(&since, &ut, &dt, &packed);
    fprintf(dump, "S\t%s\t%d\t%.17g\t%.17g\t%.17g\t%d\t%u", case_name, sample_index++, since, ut, dt, packed, active()->part_count);
    for (i = 0; i < n_watches; ++i) fprintf(dump, "\t%s", probe_value(probe_part(watches[i].part, watches[i].index), watches[i].what));
    fprintf(dump, "\n");
}

/* one frame, every one of them sampled: the judge goes from step to step */
static void one_frame(const int32_t* key) {
    read_window();
    frame_keys(key, key != NULL ? 1 : 0);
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

/* what the player was told since the last call */
static void messages(void) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) fprintf(dump, "T\t%s\t%d\t%s\n", case_name, sample_index, seen[i].text);
    n_seen = 0;
}

/* the PART node of the save that is the `index`th of its name (`name = partname` in a save file) */
static kspcore_confignode* saved_part(const char* name, int index) {
    kspcore_confignode* p;
    int i;
    for (i = 0; (p = kspcore_confignode_get_node(save_vessel, "PART", i)) != NULL; ++i)
        if (strcmp(text_of(p, "name"), name) == 0 && index-- == 0) return p;
    CHECK(0 && "no such part in the save");
    return NULL;
}

static kspcore_confignode* named_child(kspcore_confignode* parent, const char* kind, const char* name, int index) {
    kspcore_confignode* c;
    int i;
    for (i = 0; (c = kspcore_confignode_get_node(parent, kind, i)) != NULL; ++i)
        if (strcmp(text_of(c, "name"), name) == 0 && index-- == 0) return c;
    printf("no %s %s\n", kind, name);
    CHECK(0 && "no such node in the save");
    return NULL;
}

static void put_value(kspcore_confignode* n, const char* key, const char* value) {
    CHECK(kspcore_confignode_set_value(n, key, value, 1) == 1);
}

static void open_save(const char* file) {
    if (save_root != NULL) kspcore_confignode_release(save_root);
    save_root = load_save(file);
    save_vessel = vessel_node(save_root, active()->id, NULL);
    CHECK(save_vessel != NULL);
}

static void print_window(const char* part, int index) {
    kspcore_part_window_item items[96];
    const uint32_t id = probe_part(part, index);
    size_t n, i;
    CHECK(id != 0);
    n = kspcore_part_window(sim, id, items, 96);
    for (i = 0; i < n && i < 96; ++i)
        fprintf(dump, "W\t%s\t%d\t%s\t%s\t%s\t%s\t%s\t%s\n", case_name, sample_index, part, items[i].kind == KSPCORE_PART_ITEM_EVENT ? "event" : "field",
                items[i].module_name, items[i].name, items[i].gui_name, items[i].value_text);
}

static void step(char** a) {
    const char* w = a[0];
    int i;
    if (strcmp(w, "case") == 0) {
        snprintf(case_name, sizeof case_name, "%s", a[1]);
        n_watches = sample_index = 0;
        open_index = -1;
        n_seen = 0;
    } else if (strcmp(w, "craft") == 0) {
        CHECK(kspcore_game_launch_craft(sim, a[1], "LaunchPad") == 1);
        enter_flight();
        frames(30);
        CHECK(kspcore_game_quicksave(sim) == 1);
        open_save("quicksave");
    } else if (strcmp(w, "open") == 0) {
        open_save(a[1]);
    } else if (strcmp(w, "write") == 0) {
        store_save(save_root, a[1]);
    } else if (strcmp(w, "game") == 0) {
        set_value(flight_state(save_root), a[1], a[2]);
    } else if (strcmp(w, "set") == 0) {
        put_value(save_vessel, a[1], a[2]);
    } else if (strcmp(w, "orbit") == 0) {
        kspcore_confignode* o = child(save_vessel, "ORBIT", 0);
        put_into_orbit(save_vessel, atoi(a[1]), atof(a[2]), atof(a[5]));
        set_value(o, "ECC", a[3]);
        set_value(o, "INC", a[4]);
        set_value(o, "EPH", text_of(flight_state(save_root), "UT"));
    } else if (strcmp(w, "part") == 0) {
        put_value(saved_part(a[1], atoi(a[2])), a[3], a[4]);
    } else if (strcmp(w, "module") == 0) {
        char value[64];
        if (strncmp(a[6], "@core ", 6) == 0) { /* the core energy at that temperature (ModuleCoreHeat.cs:156), by the flying part's thermal mass */
            snprintf(value, sizeof value, "%.17g", atof(a[6] + 6) * atof(probe_value(probe_part(a[1], atoi(a[2])), "thermalMass")));
            a[6] = value;
        }
        put_value(named_child(saved_part(a[1], atoi(a[2])), "MODULE", a[3], atoi(a[4])), a[5], a[6]);
    } else if (strcmp(w, "skip") == 0) { /* time that passed while the vessel was not loaded */
        set_number(flight_state(save_root), "UT", number(flight_state(save_root), "UT") + atof(a[1]));
    } else if (strcmp(w, "seed") == 0) { /* ResourceScenario's RESOURCE_SETTINGS.GameSeed: which places have ore */
        put_value(child(named_child(child(save_root, "GAME", 0), "SCENARIO", "ResourceScenario", 0), "RESOURCE_SETTINGS", 0), "GameSeed", a[1]);
    } else if (strcmp(w, "resource") == 0) {
        put_value(named_child(saved_part(a[1], atoi(a[2])), "RESOURCE", a[3], 0), "amount", a[4]);
    } else if (strcmp(w, "crew") == 0) {
        kspcore_confignode *roster = child(child(save_root, "GAME", 0), "ROSTER", 0), *k2;
        for (i = 0; (k2 = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
            if (strcmp(text_of(k2, "name"), a[3]) == 0) {
                set_value(k2, "state", "Assigned");
                put_value(k2, "idx", "0");
                break;
            }
        CHECK(k2 != NULL);
        kspcore_confignode_add_value(saved_part(a[1], atoi(a[2])), "crew", a[3]);
    } else if (strcmp(w, "fly") == 0) {
        fly(a[1], -1);
        new_flight = 1;
        sample();
    } else if (strcmp(w, "save") == 0) {
        save(a[1]);
    } else if (strcmp(w, "watch") == 0) {
        CHECK(n_watches < MAX_WATCH);
        snprintf(watches[n_watches].part, sizeof watches[0].part, "%s", a[1]);
        watches[n_watches].index = atoi(a[2]);
        snprintf(watches[n_watches].what, sizeof watches[0].what, "%s", a[3]);
        ++n_watches;
        new_flight = 1;
    } else if (strcmp(w, "frames") == 0) {
        for (i = 0; i < atoi(a[1]); ++i) one_frame(NULL);
        messages();
    } else if (strcmp(w, "key") == 0) {
        const int32_t code = atoi(a[1]);
        one_frame(&code);
        one_frame(NULL);
    } else if (strcmp(w, "stage") == 0) {
        const int32_t code = KEY_SPACE;
        one_frame(&code);
        one_frame(NULL);
    } else if (strcmp(w, "throttle") == 0) {
        send(KSPCORE_CMD_THROTTLE, 0, 0, atof(a[1]), NULL);
    } else if (strcmp(w, "sas") == 0) {
        send(KSPCORE_CMD_SAS_ENABLE, atoi(a[1]), 0, 0.0, NULL);
    } else if (strcmp(w, "window") == 0) {
        print_window(a[1], atoi(a[2]));
        if (atoi(a[3]) != 0) {
            snprintf(open_window, sizeof open_window, "%s", a[1]);
            open_index = atoi(a[2]);
        }
    } else if (strcmp(w, "press") == 0) {
        kspcore_part_window_item items[96];
        const uint32_t id = probe_part(a[1], atoi(a[2]));
        size_t count, j; /* the first module of the window that has the button */
        CHECK(id != 0);
        count = kspcore_part_window(sim, id, items, 96);
        if (count > 96) count = 96;
        for (j = 0; j < count; ++j)
            if (items[j].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[j].name, a[3]) == 0) break;
        fprintf(dump, "P\t%s\t%d\t%s\t%s\t%d\n", case_name, sample_index, a[1], a[3], j < count ? 1 : 0);
        if (j < count) send(KSPCORE_CMD_PART_EVENT, (int)id, items[j].module_index + 1, 0.0, a[3]);
        messages();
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
    start_game(argc, argv, "processing");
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
        if (strcmp(args[0], "craft") == 0) {
            snprintf(path, sizeof path, "%s/%s", argv[5], args[1]);
            args[1] = path;
        }
        step(args);
    }
    fclose(f);
    fclose(dump);
    CHECK(cases > 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_processing: %d flights\n", cases);
    return 0;
}
