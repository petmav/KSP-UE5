/*
 * WP-FIX-11: what KSP makes with Guid.NewGuid() is unique over play sessions. Three processes on one save: "new" starts a game
 * and saves it as "base"; "first" loads that, launches a craft and saves "a"; "second", another session, does the same as "first"
 * and must not get the same ids. "second" then adds a launch to "a" (two vessels in one save), makes a save in which both have one
 * id (what earlier builds could write) and checks what a load does with it. kspcore_game_config as every caller up to now fills it (zeroed), so the ids are random.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            printf("FAIL %s:%d: %s (last error: %s)\n", __FILE__, __LINE__, #cond, kspcore_last_error()); \
            kspcore_game_shutdown();                                                                    \
            exit(1);                                                                                    \
        }                                                                                               \
    } while (0)

#define MAX_VESSELS 8

typedef struct saved_vessels {
    int count;
    char pid[MAX_VESSELS][64];
    char persistent_id[MAX_VESSELS][32];
    int index[MAX_VESSELS];
} saved_vessels;

static kspcore_sim* sim;
static const char* saves_dir;

static void save_path(char* out, size_t n, const char* file) { snprintf(out, n, "%s/ids/%s.sfs", saves_dir, file); }

/* the value of "<tabs>key = value" at exactly `tabs` tabs, or NULL */
static char* value_at(char* line, int tabs, const char* key) {
    int i;
    size_t k = strlen(key);
    for (i = 0; i < tabs; ++i)
        if (line[i] != '\t') return NULL;
    if (strncmp(line + tabs, key, k) != 0 || strncmp(line + tabs + k, " = ", 3) != 0) return NULL;
    line[strcspn(line, "\r\n")] = '\0';
    return line + tabs + k + 3;
}

/* GAME { FLIGHTSTATE { VESSEL { pid, persistentId: two tabs. `out_path` non-NULL: a copy in which the second vessel has the first's ids */
/* The craft of a save: the asteroids and comets the running ScenarioDiscoverableObjects added (ScenarioDiscoverableObjects.cs:183) are
 * left out; index[] is each craft's place among the save's VESSEL nodes. */
static saved_vessels read_vessels(const char* file, const char* out_path) {
    saved_vessels r;
    char objects[64][64], last[64] = "";
    int n_objects = 0, node = 0, skip = 0, i;
    char path[1024], line[4096], copy[4096];
    FILE* in;
    FILE* out = NULL;
    memset(&r, 0, sizeof r);
    save_path(path, sizeof path, file);
    in = fopen(path, "rb");
    CHECK(in != NULL);
    while (fgets(line, sizeof line, in) != NULL) {
        const char* v;
        if ((v = value_at(line, 3, "pid")) != NULL)
            snprintf(last, sizeof last, "%s", v);
        else if ((v = value_at(line, 3, "type")) != NULL && strncmp(v, "SpaceObject", 11) == 0) {
            CHECK(n_objects < 64);
            snprintf(objects[n_objects++], sizeof objects[0], "%s", last);
        }
    }
    rewind(in);
    if (out_path != NULL) {
        out = fopen(out_path, "wb");
        CHECK(out != NULL);
    }
    while (fgets(line, sizeof line, in) != NULL) {
        const char* v;
        strcpy(copy, line);
        if ((v = value_at(line, 3, "pid")) != NULL) {
            skip = 0;
            for (i = 0; i < n_objects; ++i) skip |= strcmp(objects[i], v) == 0;
            ++node;
        }
        if (v != NULL && !skip) {
            CHECK(r.count < MAX_VESSELS);
            r.index[r.count] = node - 1;
            snprintf(r.pid[r.count], sizeof r.pid[0], "%s", v);
            if (out != NULL && r.count == 1) snprintf(copy, sizeof copy, "\t\t\tpid = %s\r\n", r.pid[0]);
            ++r.count;
        } else if (v == NULL && !skip && (v = value_at(line, 3, "persistentId")) != NULL && r.count > 0) {
            snprintf(r.persistent_id[r.count - 1], sizeof r.persistent_id[0], "%s", v);
            if (out != NULL && r.count == 2) snprintf(copy, sizeof copy, "\t\t\tpersistentId = %s\r\n", r.persistent_id[0]);
        }
        strcpy(line, copy);
        if (out != NULL) fputs(copy, out);
    }
    fclose(in);
    if (out != NULL) fclose(out);
    return r;
}

static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) CHECK(kspcore_frame(sim, 0.02) == 1);
}

/* a fresh sim has no scene yet: the main menu, from which a save is loaded */
static void load_from_main_menu(const char* file) {
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_MAINMENU) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    CHECK(kspcore_game_load(sim, "ids", file) == 1);
}

static void enter_flight(void) {
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    frames(50);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    saved_vessels v;

    if (argc < 7) {
        printf("usage: capi_unique_ids game_root data_dir reduced_model_dir saves_dir craft new|first|second\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);

    if (strcmp(argv[6], "new") == 0) {
        CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "ids") == 1);
        CHECK(kspcore_game_save(sim, "ids", "base") == 1);
    } else if (strcmp(argv[6], "first") == 0) {
        load_from_main_menu("base");
        CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
        enter_flight();
        CHECK(kspcore_game_save(sim, "ids", "a") == 1);
        v = read_vessels("a", NULL);
        printf("first session: %d vessel(s), pid %s persistentId %s\n", v.count, v.pid[0], v.persistent_id[0]);
        CHECK(v.count == 1);
    } else {
        char path[1024];
        saved_vessels after, a;
        a = read_vessels("a", NULL);
        load_from_main_menu("base");
        CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
        enter_flight();
        CHECK(kspcore_game_save(sim, "ids", "b") == 1);
        v = read_vessels("b", NULL);
        printf("second session: pid %s persistentId %s\n", v.pid[0], v.persistent_id[0]);
        CHECK(v.count == 1);
        CHECK(strcmp(v.pid[0], a.pid[0]) != 0);
        /* the persistentId is the craft file's (ShipConstruction.cs:306), the same in both sessions as in KSP; only in one save is a
         * collision reassigned (below) */
        CHECK(strcmp(v.persistent_id[0], a.persistent_id[0]) == 0);

        load_from_main_menu("a");
        CHECK(kspcore_game_launch_craft(sim, argv[5], "Runway") == 1);
        enter_flight();
        CHECK(kspcore_game_save(sim, "ids", "both") == 1);
        v = read_vessels("both", NULL);
        printf("one save, two launches: %d vessels, pids %s %s persistentIds %s %s\n", v.count, v.pid[0], v.pid[1], v.persistent_id[0],
               v.persistent_id[1]);
        CHECK(v.count == 2);
        CHECK(strcmp(v.pid[0], v.pid[1]) != 0);
        CHECK(strcmp(v.persistent_id[0], v.persistent_id[1]) != 0);

        /* two vessels with one id in a save: both load and can be flown; the Guid stays (no repair, as KSP), the persistentId is
         * reassigned (FlightGlobals.CheckVesselpersistentId, FlightGlobals.cs:487) */
        save_path(path, sizeof path, "dup");
        read_vessels("both", path);
        after = read_vessels("dup", NULL);
        CHECK(after.count == 2 && strcmp(after.pid[0], after.pid[1]) == 0);
        CHECK(kspcore_game_fly_vessel(sim, "ids", "dup", after.index[1]) == 1);
        enter_flight();
        CHECK(kspcore_game_save(sim, "ids", "dup_saved") == 1);
        after = read_vessels("dup_saved", NULL);
        printf("duplicate save: %d vessels, pids %s %s persistentIds %s %s\n", after.count, after.pid[0], after.pid[1],
               after.persistent_id[0], after.persistent_id[1]);
        CHECK(after.count == 2);
        CHECK(strcmp(after.pid[0], v.pid[0]) == 0 && strcmp(after.pid[1], v.pid[0]) == 0);
        CHECK(strcmp(after.persistent_id[0], after.persistent_id[1]) != 0);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
