/*
 * WP-FIX-24: the three construction contracts (rover, orbital, vessel repair) in a hosted career: offered through the cheat console's
 * "/contract add" (the screen ScreenContractNewItem of Alt+F12), accepted by the Mission Control command, saved and loaded while active,
 * and completed. The console's "/b4d455"-like cheats open the tech tree and the progress the types ask for.
 *
 *   capi_construction <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 * SYNTHETIC: the facility costs, reputation curves and kerbal names of the career part are not KSP's (capi_career_common.h).
 */
#include "capi_career_common.h"
#include "kspcore/kspcore_debug.h"

static const char* const kTypes[3] = {"RoverConstructionContract", "OrbitalConstructionContract", "VesselRepairContract"};

static void console(const char* line) {
    const char* text = NULL;
    const int got = kspcore_console_execute(sim, line, &text);
    printf("> %s\n%s\n", line, text ? text : "");
    if (got != KSPCORE_CONSOLE_OK) {
        printf("FAIL \"%s\" gave %d (last error: %s)\n", line, got, kspcore_last_error());
        exit(1);
    }
}

/* the console's row of the contract of the type; 0 when there is none */
static int find(const char* type, int finished, kspcore_debug_contract* out) {
    static kspcore_debug_contract rows[128];
    const size_t n = kspcore_debug_contracts(sim, rows, 128);
    size_t i;
    CHECK(n < 128);
    for (i = 0; i < n; ++i)
        if (strcmp(rows[i].type, type) == 0 && rows[i].finished == finished) {
            if (out != NULL) *out = rows[i];
            return 1;
        }
    return 0;
}

/* the row of the contract of the type in this state (1 offered, 5 active, 6 completed): the contract system offers new ones by itself,
 * so an offer of the same type may stand beside the contract the test took */
static int find_state(const char* type, int state, kspcore_debug_contract* out) {
    static kspcore_debug_contract rows[128];
    const size_t n = kspcore_debug_contracts(sim, rows, 128);
    size_t i;
    CHECK(n < 128);
    for (i = 0; i < n; ++i)
        if (strcmp(rows[i].type, type) == 0 && rows[i].state == state) {
            if (out != NULL) *out = rows[i];
            return 1;
        }
    return 0;
}

static void guid_of(int display, const char* title, char* out, size_t size) {
    const kspcore_contract_view* v = kspcore_sc_contracts(sim, display, 0);
    int i;
    CHECK(v != NULL);
    for (i = 0; i < (int)v->count; ++i)
        if (strcmp(v->rows[i].title, title) == 0) {
            snprintf(out, size, "%s", v->rows[i].guid);
            return;
        }
    printf("no row \"%s\" in display %d\n", title, display);
    exit(1);
}

/* how many VESSEL nodes the game's save holds now */
static int vessels_in_save(const char* file) {
    kspcore_confignode* root;
    const kspcore_confignode* state;
    int n = 0;
    save(file);
    root = load_save(file);
    state = flight_state(root);
    while (kspcore_confignode_get_node(state, "VESSEL", n) != NULL) ++n;
    kspcore_confignode_release(root);
    return n;
}

int main(int argc, char** argv) {
    char line[256], guid[64];
    int t, vessels, at_accept;
    start_game(argc, argv, "constr24");
    kspcore_sim_destroy(sim);
    sim = kspcore_sim_create();
    save_folder = "constr24career";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
    prefab();
    go(SCENE_SPACECENTER);
    console("/funds 5000000");
    console("/maxtech");
    console("/maxfacilities");
    console("/maxxp");
    console("/maxprogress");
    frames(100);

    vessels = vessels_in_save("before");
    for (t = 0; t < 3; ++t) {
        kspcore_debug_contract c;
        snprintf(line, sizeof line, "/contract add %s trivial", kTypes[t]);
        /* the contract system may have offered one by itself; only one of a type may be on offer */
        if (!find(kTypes[t], 0, NULL)) console(line);
        CHECK(find(kTypes[t], 0, &c));
        CHECK(c.state == 1 /* Offered */);
        printf("offered %s: %s\n", c.type, c.title);
        guid_of(KSPCORE_MC_AVAILABLE, c.title, guid, sizeof guid);
        CHECK(strlen(kspcore_sc_contract_details(sim, guid)) > 100);
        command(KSPCORE_CMD_CONTRACT_ACCEPT, 0, 0, 0.0, 0.0, guid);
        frames(50);
        CHECK(find_state(kTypes[t], 5 /* Active */, NULL));
        /* accepting puts the contract's unfinished or broken vessel into the world */
        printf("vessels in the save: %d\n", vessels_in_save("accepted"));
        CHECK(vessels_in_save("accepted") == vessels + t + 1);
    }
    at_accept = vessels + 3;

    /* active contracts through a save and a load */
    save("active");
    go(SCENE_MAINMENU);
    CHECK(kspcore_game_load(sim, save_folder, "active") == 1);
    prefab();
    go(SCENE_SPACECENTER);
    frames(100);
    for (t = 0; t < 3; ++t) {
        CHECK(find_state(kTypes[t], 5 /* Active */, NULL));
    }
    CHECK(vessels_in_save("reloaded") == at_accept);

    for (t = 0; t < 3; ++t) {
        kspcore_debug_contract c;
        CHECK(find_state(kTypes[t], 5 /* Active */, &c));
        snprintf(line, sizeof line, "/contract complete %d", (int)c.index);
        console(line);
        frames(50);
        if (find(kTypes[t], 0, &c)) printf("still unfinished: %s, state %d\n", c.title, (int)c.state);
        CHECK(!find_state(kTypes[t], 5 /* Active */, NULL));
        CHECK(find_state(kTypes[t], 6 /* Completed */, NULL));
    }
    save("completed");

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.construction ok\n");
    return 0;
}
