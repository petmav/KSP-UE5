/*
 * WP-FIX-22: the craft lists of the editor and the launch dialog, and every one of KSP's preset ships, through the pure-C ABI.
 * tools/wpfix22/craft_list_reference.py names the ships (plan.tsv) and afterwards checks the dump against its own reading of the craft and .cfg
 * files. usage: capi_craft_list game_root data_dir reduced_model_dir saves_dir plan.tsv dump.tsv [locked]
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_editor.h"

static FILE* out;
static int missing_lines, root_lines;
static void on_log(int level, const char* message, void* user) {
    (void)level, (void)user;
    if (strstr(message, "No AvailablePart found") != NULL) ++missing_lines;
    if (strstr(message, "Could not locate root part") != NULL) ++root_lines;
}

typedef struct entry {
    char kind[8], facility[4], name[96], path[1024];
} entry;
static entry plan[256];
static int n_plan;

static void read_plan(const char* file) {
    char line[1400];
    FILE* f = fopen(file, "r");
    CHECK(f != NULL);
    while (n_plan < 256 && fgets(line, sizeof line, f) != NULL) {
        entry* e = &plan[n_plan];
        const char* kind = strtok(line, "\t\n");
        const char* facility = strtok(NULL, "\t\n");
        const char* name = strtok(NULL, "\t\n");
        const char* path = strtok(NULL, "\t\n");
        CHECK(kind != NULL && facility != NULL && name != NULL && path != NULL);
        snprintf(e->kind, sizeof e->kind, "%s", kind);
        snprintf(e->facility, sizeof e->facility, "%s", facility);
        snprintf(e->name, sizeof e->name, "%s", name);
        snprintf(e->path, sizeof e->path, "%s", path);
        ++n_plan;
    }
    fclose(f);
}

static const entry* find(const char* name) {
    int i;
    for (i = 0; i < n_plan; ++i)
        if (strcmp(plan[i].name, name) == 0) return &plan[i];
    CHECK(0 && "no such ship in the plan");
    return NULL;
}

/* the craft into the save's own Ships folder, so that the list shows it */
static void install(const entry* e) {
    char to[1400], block[4096];
    size_t n;
    FILE *in, *o;
    snprintf(to, sizeof to, "%s/%s/Ships/%s/%s.craft", saves_dir, save_folder, e->facility, e->name);
    in = fopen(e->path, "rb");
    o = fopen(to, "wb");
    CHECK(in != NULL && o != NULL);
    while ((n = fread(block, 1, sizeof block, in)) > 0) CHECK(fwrite(block, 1, n, o) == n);
    fclose(in);
    fclose(o);
}

static void print_text(const char* t) {
    for (; *t != '\0'; ++t) fputc(*t == '\n' || *t == '\r' || *t == '\t' ? ' ' : *t, out);
}

static void dump_row(const kspcore_craft_file* c, const char* head) {
    const char* slash = strrchr(c->path, '/');
    const char* stem = slash != NULL ? slash + 1 : c->path;
    fprintf(out, "%s\t%d\t%.*s\t%d\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%u\t%u\t%u\t", head, c->facility, (int)(strlen(stem) - 6), stem, c->part_count,
            c->stage_count, c->total_cost, c->total_mass, c->size[0], c->size[1], c->size[2], c->compatible, c->can_load, c->can_launch);
    print_text(c->warning);
    fputc('\t', out);
    print_text(c->details);
    fputc('\n', out);
}

static void list(int dump) {
    int facility;
    for (facility = KSPCORE_FACILITY_VAB; facility <= KSPCORE_FACILITY_SPH; ++facility) {
        const kspcore_craft_file* files = NULL;
        const size_t n = kspcore_editor_crafts(sim, facility, &files);
        size_t i;
        CHECK(n > 0);
        for (i = 0; dump && i < n; ++i) dump_row(&files[i], "row");
    }
}

static void enter_editor(void) {
    int i;
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    frames(5);
}

static kspcore_editor_view view;
static void look(void) {
    memset(&view, 0, sizeof view);
    view.struct_size = sizeof view;
    CHECK(kspcore_editor_get(sim, &view) == 1);
}

static void dump_ship(const char* label) {
    const kspcore_staging_view* staging;
    uint32_t i;
    look();
    staging = kspcore_view_staging(sim);
    fprintf(out, "ship\t%s\t%u\t%u\t%.17g\t%.17g\t", label, view.editor_part_count, staging != NULL ? staging->stage_count : 0u, view.cost, view.mass);
    for (i = 0; i < view.editor_part_count; ++i) fprintf(out, "%s%s", i == 0 ? "" : ",", view.parts[i].name);
    fputc('\n', out);
}

static void refused(const char* key, int result) {
    fprintf(out, "fact\t%s\t%s\t", key, result == 1 ? "accepted" : "refused");
    print_text(kspcore_last_error());
    fputc('\n', out);
}

static void count_fact(const char* key, int n) { fprintf(out, "fact\t%s\t%d\n", key, n); }

static void locked(void) {
    const entry* kx = find("Kerbal X");
    const kspcore_craft_file* files = NULL;
    size_t n, i;
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, "wpfix22career") == 1);
    save_folder = "wpfix22career";
    install(kx);
    /* in the VAB, as a player sees the list: the career's R&D is there */
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    enter_editor();
    n = kspcore_editor_crafts(sim, KSPCORE_FACILITY_VAB, &files);
    for (i = 0; i < n; ++i)
        if (strstr(files[i].path, "/Kerbal X.craft") != NULL && !files[i].stock) {
            fprintf(out, "locked_row\t%u\t%u\t%u\t", files[i].compatible, files[i].can_load, files[i].can_launch);
            print_text(files[i].warning);
            fputc('\t', out);
            print_text(files[i].details);
            fputc('\n', out);
        }
    fprintf(out, "locked_launch\t%s\n", kspcore_game_launch_craft(sim, kx->path, "LaunchPad") == 1 ? "accepted" : "refused");
}

int main(int argc, char** argv) {
    const entry *bad, *flea, *kx;
    int i, launched = 0;
    char folder[64];
    if (argc != 7 && argc != 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir plan.tsv dump.tsv [locked]\n", argv[0]);
        return 2;
    }
    kspcore_set_log_callback(on_log, NULL);
    start_game(argc, argv, "wpfix22");
    read_plan(argv[5]);
    out = fopen(argv[6], "w");
    CHECK(out != NULL);
    if (argc == 8) {
        locked();
        fclose(out);
        kspcore_game_shutdown();
        return 0;
    }
    bad = find("Unknown Part");
    flea = find("Jumping Flea");
    kx = find("Kerbal X");

    /* every ship of the preset folder and the synthetic one, in the save's own folders */
    for (i = 0; i < n_plan; ++i)
        if (strcmp(plan[i].kind, "launch") != 0) install(&plan[i]);
    missing_lines = root_lines = 0;
    list(0);
    count_fact("log_lines_first_list", missing_lines);
    missing_lines = 0;
    list(1);
    count_fact("log_lines_second_list", missing_lines);
    count_fact("root_part_lines", root_lines);

    /* each preset ship into the editor */
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    enter_editor();
    for (i = 0; i < n_plan; ++i) {
        if (strcmp(plan[i].kind, "craft") != 0) continue;
        if (kspcore_editor_load_craft(sim, plan[i].path, 0) != 1) {
            printf("load %s: %s\n", plan[i].name, kspcore_last_error());
            continue;
        }
        frames(3);
        /* without a crew: the totals are then those of the parts (ShipConstruct.cs:833 adds the manifest) */
        CHECK(kspcore_editor_crew_action(sim, KSPCORE_EDITOR_CREW_CLEAR) == 1);
        frames(2);
        dump_ship(plan[i].name);
    }

    /* a craft with a part nothing has: refused on every way, the ship stays */
    CHECK(kspcore_editor_load_craft(sim, flea->path, 0) == 1);
    frames(3);
    refused("bad_load", kspcore_editor_load_craft(sim, bad->path, 0));
    refused("bad_merge", kspcore_editor_load_craft(sim, bad->path, 1));
    refused("bad_start", kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_FILE, bad->path));
    refused("bad_launch", kspcore_game_launch_craft(sim, bad->path, "LaunchPad"));
    frames(3);
    look();
    count_fact("ship_after_bad", (int)view.editor_part_count);
    /* merge of a craft with old part names */
    CHECK(kspcore_editor_load_craft(sim, kx->path, 1) == 1);
    frames(3);
    look();
    count_fact("merged", (int)view.editor_part_count);
    /* the scene's start craft (the launch dialog's Edit, -KspEditorCraft) */
    CHECK(kspcore_editor_exit(sim, 1) == 1);
    frames(5);
    if (requested_scene() >= 0) {
        const int to = requested_scene();
        n_seen = 0;
        CHECK(kspcore_scene_loaded(sim, to) == 1);
        frames(5);
    }
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_FILE, kx->path) == 1);
    enter_editor();
    look();
    count_fact("start_craft", (int)view.editor_part_count);
    fflush(out);

    /* a handful on the pad or the runway, four seconds each */
    for (i = 0; i < n_plan; ++i) {
        int start;
        if (strcmp(plan[i].kind, "launch") != 0) continue;
        snprintf(folder, sizeof folder, "wpfix22_%d", launched++);
        kspcore_sim_destroy(sim);
        sim = kspcore_sim_create();
        CHECK(sim != NULL && kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, folder) == 1);
        save_folder = folder;
        n_seen = 0;
        CHECK(kspcore_game_launch_craft(sim, plan[i].path, strcmp(plan[i].facility, "SPH") == 0 ? "Runway" : "LaunchPad") == 1);
        enter_flight();
        frames(2);
        start = (int)active()->part_count;
        frames(200);
        fprintf(out, "launch\t%s\t%d\t%d\n", plan[i].name, start, (int)active()->part_count);
        fflush(out);
    }
    fclose(out);
    kspcore_game_shutdown();
    return 0;
}
