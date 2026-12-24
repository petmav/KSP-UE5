/*
 * WP-46b: what a flight earns in a career, through the pure-C ABI, from the launch to the space center:
 *   pad     Kerbal 1: rollout cost, crew report on the pad, "Recover": funds, science, crew, the vessel gone
 *   send    Science Jr: crew report, "Transmit Data": science without recovery
 *   launch  Kerbal 1 leaves the pad: the FirstLaunch milestone, an accepted contract
 *   exit    the space center button saves, the VAB reads the same funds
 *   paths   every way a game is saved, each time over a "persistent" put back to what it held before the action
 * Every value that changes is printed as "value <name> <number>"; core/tools/wp46b/career_flight_reference.py computes the same numbers
 * from the craft and config files and compares them (ctest capi.career_earn_reference).
 *
 * SYNTHETIC: the funds written into the new game's save and the kerbal name tables; the flat reputation curves.
 *
 *   capi_career_earn <game_root> <data_dir> <reduced_model_dir> <saves_dir> <pad craft> <send craft>
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_space_center.h"

#define SCENE_MAINMENU 2
#define SCENE_SPACECENTER 5
#define SCENE_EDITOR 6

static void scene(int s) {
    CHECK(kspcore_scene_loaded(sim, s) == 1);
    frames(5);
}

static void go(int s) {
    CHECK(kspcore_game_load_scene(sim, s) == 1);
    frames(1);
    scene(s);
}

static void prefab(void) {
    static char text[16384];
    static const char* tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    size_t at = 0;
    int g, i;
    at += (size_t)snprintf(text + at, sizeof text - at, "CREW_NAMES\n{\n lastName = Testman\n");
    for (g = 0; g < 4; ++g) {
        at += (size_t)snprintf(text + at, sizeof text - at, " %s\n {\n", tables[g]);
        for (i = 0; i < 40; ++i)
            at += (size_t)snprintf(text + at, sizeof text - at, "  Element = Syn%c%c%c\n", "MFST"[g], 'a' + i / 26, 'a' + i % 26);
        at += (size_t)snprintf(text + at, sizeof text - at, " }\n");
    }
    at += (size_t)snprintf(text + at, sizeof text - at,
                           "}\nREPUTATION_CURVES\n{\n addition\n {\n  key = 0 1\n }\n subtraction\n {\n  key = 0 1\n }\n}\n");
    CHECK(at < sizeof text);
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);
}

/* ---- the save ----------------------------------------------------------------------------------------------------------------- */

static kspcore_confignode* scenario(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* game = child(root, "GAME", 0);
    kspcore_confignode* s;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), name) == 0) return s;
    CHECK(0 && "no such SCENARIO");
    return NULL;
}

typedef struct career {
    double funds, science, reputation;
    int vessels;
} career;

static career read_career(const char* file) {
    career c;
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* state = flight_state(root);
    c.funds = number(scenario(root, "Funding"), "funds");
    c.science = number(scenario(root, "ResearchAndDevelopment"), "sci");
    c.reputation = number(scenario(root, "Reputation"), "rep");
    { /* the craft: without the asteroids and comets (ScenarioDiscoverableObjects.cs:183) */
        const kspcore_confignode* v;
        int i;
        for (i = 0, c.vessels = 0; (v = kspcore_confignode_get_node(state, "VESSEL", i)) != NULL; ++i)
            if (strcmp(text_of(v, "type"), "SpaceObject") != 0) ++c.vessels;
    }
    kspcore_confignode_release(root);
    return c;
}

/* the save of the game as it is now (the scene's modules write themselves) */
static career saved(const char* file) {
    save(file);
    return read_career(file);
}

static void value(const char* name, double v) { printf("value %s %.6f\n", name, v); }

/* the roster entry of `kerbal` in the save: "<state>" */
static void roster_state(const char* file, const char* kerbal, char* out, size_t size) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* roster = child(child(root, "GAME", 0), "ROSTER", 0);
    const kspcore_confignode* k;
    int i;
    out[0] = 0;
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), kerbal) == 0) snprintf(out, size, "%s", text_of(k, "state"));
    kspcore_confignode_release(root);
}

/* a new career with 500000 funds, loaded from the main menu */
static void new_career(const char* folder) {
    kspcore_confignode* root;
    save_folder = folder;
    printf("-- %s\n", folder);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, folder) == 1);
    prefab();
    go(SCENE_SPACECENTER);
    frames(1500); /* the contract system offers its first contracts */
    save("persistent");
    go(SCENE_MAINMENU);
    root = load_save("persistent");
    set_value(scenario(root, "Funding"), "funds", "500000");
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    CHECK(kspcore_game_load(sim, folder, "persistent") == 1);
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
}

/* runs the part window's event `name` on the first part that shows it and, when `title` is given, shows it with that name */
static void part_event(const char* name, const char* title) {
    kspcore_part_window_item items[64];
    int skip;
    for (skip = 0; skip < 32; ++skip) {
        const uint32_t id = part_with_button(0, name, skip);
        size_t k, count;
        CHECK(id != 0);
        count = kspcore_part_window(sim, id, items, 64);
        for (k = 0; k < count && k < 64; ++k)
            if (items[k].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[k].name, name) == 0 &&
                (title == NULL || strcmp(items[k].gui_name, title) == 0)) {
                command(KSPCORE_CMD_PART_EVENT, (int)id, items[k].module_index + 1, 0.0, 0.0, name);
                return;
            }
    }
    CHECK(0 && "no part with that event");
}

/* the space center the flight asked for is loaded; the recovery runs KSCFrameDelay frames later */
static void arrive(void) {
    CHECK(requested_scene() == SCENE_SPACECENTER);
    scene(SCENE_SPACECENTER);
    frames(20);
}

static const char* first_crew(char* out, size_t size) {
    kspcore_confignode* root = load_save("on_pad");
    const kspcore_confignode *v, *p;
    int i, j;
    out[0] = 0;
    for (i = 0; (v = kspcore_confignode_get_node(flight_state(root), "VESSEL", i)) != NULL && out[0] == 0; ++i)
        for (j = 0; (p = kspcore_confignode_get_node(v, "PART", j)) != NULL && out[0] == 0; ++j) {
            const char* c = kspcore_confignode_get_value(p, "crew", 0);
            if (c != NULL) snprintf(out, size, "%s", c);
        }
    kspcore_confignode_release(root);
    CHECK(out[0] != 0);
    return out;
}

/* ---- the flights ----------------------------------------------------------------------------------------------------------------- */

static void pad(const char* craft) {
    career before, out, after;
    char kerbal[64], state[32];
    new_career("earn_pad");
    launch(craft);
    n_seen = 0;
    before = read_career("persistent");
    out = saved("on_pad");
    first_crew(kerbal, sizeof kerbal);
    roster_state("on_pad", kerbal, state, sizeof state);
    CHECK(strcmp(state, "Assigned") == 0);
    value("pad.launch_cost", 500000.0 - out.funds);
    CHECK(out.vessels == 1);
    part_event("DeployExperiment", "Crew Report");
    frames(50);
    n_seen = 0;
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    arrive();
    after = read_career("persistent");
    value("pad.funds_recovered", after.funds - out.funds);
    value("pad.science_recovered", after.science - out.science);
    value("pad.reputation", after.reputation - out.reputation);
    roster_state("persistent", kerbal, state, sizeof state);
    printf("pad: %s is %s, %d vessel(s) left (launched from %.1f funds)\n", kerbal, state, after.vessels, before.funds);
    CHECK(after.vessels == 0 && strcmp(state, "Available") == 0);
    /* the space center's own status reads the same, and so does a second visit after the main menu */
    CHECK(kspcore_sc_get_status(sim)->funds == after.funds);
    go(SCENE_MAINMENU);
    CHECK(kspcore_game_load(sim, "earn_pad", "persistent") == 1);
    go(SCENE_SPACECENTER);
    CHECK(kspcore_sc_get_status(sim)->funds == after.funds && kspcore_sc_get_status(sim)->science == (float)after.science);
    go(SCENE_MAINMENU);
}

static void send(const char* craft) {
    career out, after;
    new_career("earn_send");
    launch(craft);
    out = saved("on_pad");
    value("send.launch_cost", 500000.0 - out.funds);
    part_event("DeployExperiment", "Crew Report");
    frames(50);
    part_event("StartTransmission", NULL);
    frames(1500); /* 30 s: more than the report's packets take */
    after = saved("sent");
    value("send.science_transmitted", after.science - out.science);
    value("send.funds", after.funds - out.funds);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(SCENE_MAINMENU);
    CHECK(read_career("persistent").science == after.science);
}

static void dump_scenario(const char* file, const char* name, const char* out_path) {
    kspcore_confignode* root = load_save(file);
    CHECK(kspcore_confignode_save(scenario(root, name), out_path) == 1);
    kspcore_confignode_release(root);
}

static void leave_the_pad(const char* craft) {
    career before, after;
    char path[1024], guid[64];
    new_career("earn_launch");
    go(SCENE_SPACECENTER);
    {
        const kspcore_contract_view* v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
        kspcore_command c;
        uint32_t i;
        CHECK(v != NULL && v->count >= 1);
        guid[0] = 0;
        for (i = 0; i < v->count; ++i) {
            printf("offered: %s\n", v->rows[i].title);
            if (strstr(v->rows[i].title, "Launch our first vessel") != NULL) snprintf(guid, sizeof guid, "%s", v->rows[i].guid);
        }
        CHECK(guid[0] != 0);
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        c.kind = KSPCORE_CMD_CONTRACT_ACCEPT;
        c.text = guid;
        CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
        frames(2);
    }
    launch(craft);
    before = saved("on_pad");
    tap(KEY_SPACE);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    frames(1000); /* 20 s of ascent */
    after = saved("flying");
    value("launch.funds", after.funds - before.funds);
    value("launch.science", after.science - before.science);
    value("launch.reputation", after.reputation - before.reputation);
    snprintf(path, sizeof path, "%s/%s/progress.cfg", saves_dir, save_folder);
    dump_scenario("flying", "ProgressTracking", path);
    snprintf(path, sizeof path, "%s/%s/contracts.cfg", saves_dir, save_folder);
    dump_scenario("flying", "ContractSystem", path);
    printf("contract %s\n", guid);
}

static void exit_and_vab(const char* craft) {
    career out, after;
    new_career("earn_exit");
    launch(craft);
    out = saved("on_pad");
    n_seen = 0;
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    arrive();
    after = read_career("persistent");
    CHECK(after.funds == out.funds && after.vessels == 1);
    CHECK(kspcore_sc_get_status(sim)->funds == out.funds);
    /* a kerbal hired, then straight into the VAB: the file holds the hire */
    {
        const kspcore_crew_view* v = kspcore_sc_astronauts(sim);
        kspcore_command c;
        uint32_t i;
        char name[64] = "";
        for (i = 0; i < v->count && name[0] == 0; ++i)
            if (v->rows[i].list == KSPCORE_CREW_APPLICANTS) snprintf(name, sizeof name, "%s", v->rows[i].name);
        CHECK(name[0] != 0);
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        c.kind = KSPCORE_CMD_CREW_HIRE;
        c.text = name;
        CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
        frames(2);
        after.funds = kspcore_sc_get_status(sim)->funds;
        CHECK(after.funds < out.funds);
    }
    value("vab.hire_cost", out.funds - after.funds);
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    CHECK(read_career("persistent").funds == after.funds);
    frames(1);
    scene(SCENE_EDITOR);
    CHECK(saved("in_vab").funds == after.funds);
    go(SCENE_SPACECENTER);
    after = saved("back");
    CHECK(after.funds == kspcore_sc_get_status(sim)->funds && after.vessels == 1);
    /* a second launch from the space center keeps the vessel that stands on the runway of the save */
    go(SCENE_MAINMENU);
}

/* ---- every way a game is saved -------------------------------------------------------------------------------------------------- */

static kspcore_confignode* stale;

/* "persistent" as it is now is kept, and put back after an action: the next way out of the scene has to write it again */
static void keep_stale(void) { stale = load_save("persistent"); }
static void put_stale(void) {
    store_save(stale, "persistent");
    kspcore_confignode_release(stale);
}

static double funds_in(const char* file) { return read_career(file).funds; }

/* hires the first applicant in the space center; "persistent" holds it at once (the screen's save). Returns the funds after. */
static double hire(void) {
    const kspcore_crew_view* v = kspcore_sc_astronauts(sim);
    const double before = kspcore_sc_get_status(sim)->funds;
    kspcore_command c;
    uint32_t i;
    char name[64] = "";
    double funds;
    for (i = 0; i < v->count && name[0] == 0; ++i)
        if (v->rows[i].list == KSPCORE_CREW_APPLICANTS) snprintf(name, sizeof name, "%s", v->rows[i].name);
    CHECK(name[0] != 0);
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = KSPCORE_CMD_CREW_HIRE;
    c.text = name;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    frames(2);
    funds = kspcore_sc_get_status(sim)->funds;
    CHECK(funds < before && funds_in("persistent") == funds);
    return funds;
}

static void open_editor(int facility, double funds) {
    put_stale();
    CHECK(kspcore_editor_open(sim, facility, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    CHECK(funds_in("persistent") == funds);
    frames(1);
    scene(SCENE_EDITOR);
}

static void save_paths(const char* craft) {
    double funds, cost;
    new_career("earn_paths");
    launch(craft);
    CHECK(kspcore_game_save(sim, save_folder, "on_pad_first") == 1);
    n_seen = 0;
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    arrive();

    printf("path vab\n");
    /* space center -> VAB, VAB -> SPH, a named save and the pause menu's exit from the editor */
    keep_stale();
    funds = hire();
    open_editor(KSPCORE_FACILITY_VAB, funds);
    keep_stale();
    open_editor(KSPCORE_FACILITY_SPH, funds);
    CHECK(saved("manual").funds == funds);
    keep_stale();
    put_stale();
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(SCENE_MAINMENU);
    CHECK(funds_in("persistent") == funds);
    CHECK(kspcore_game_load(sim, save_folder, "persistent") == 1);
    go(SCENE_SPACECENTER);

    printf("path tracking\n");
    /* space center -> tracking station (which reads "persistent") and back */
    keep_stale();
    funds = hire();
    put_stale();
    go(KSPCORE_SCENE_TRACKSTATION);
    CHECK(funds_in("persistent") == funds);
    CHECK(saved("in_tracking").funds == funds);
    go(SCENE_SPACECENTER);
    CHECK(kspcore_sc_get_status(sim)->funds == funds);

    printf("path fly\n");
    /* space center -> a vessel on the map (the file is read back) */
    keep_stale();
    funds = hire();
    put_stale();
    CHECK(kspcore_game_fly_vessel(sim, save_folder, "persistent", 0) == 1);
    CHECK(funds_in("persistent") == funds);
    enter_flight();
    frames(100);
    CHECK(saved("in_flight").funds == funds);
    n_seen = 0;
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    arrive();
    CHECK(kspcore_sc_get_status(sim)->funds == funds);

    printf("path launch\n");
    /* space center -> launch: the rollout is paid out of what the space center held */
    cost = 500000.0 - funds_in("on_pad_first");
    keep_stale();
    funds = hire();
    put_stale();
    launch(craft);
    CHECK(saved("on_pad").funds == funds - cost);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(SCENE_MAINMENU);
    CHECK(funds_in("persistent") == funds - cost);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir pad_craft send_craft\n", argv[0]);
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    pad(argv[5]);
    send(argv[6]);
    leave_the_pad(argv[5]);
    exit_and_vab(argv[5]);
    save_paths(argv[5]);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.career_earn: ok\n");
    return 0;
}
