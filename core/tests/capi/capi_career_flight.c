/*
 * WP-46b: the career in flight, through the pure-C ABI: the SCENARIO nodes of a career, science and sandbox game keep what they held
 * over a launch, a quicksave, a quickload and the exit to the main menu.
 *
 * SYNTHETIC: the funds, science and reputation below are written into the save the game made; the kerbal name tables are not KSP's.
 *
 *   capi_career_flight <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <phase>
 * phase "setup": the space center first (its modules are registered then), then flies; leaves the saves "cf46b_*".
 * phase "cold": a new process that loads the same saves and launches without ever entering the space center.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_space_center.h"

#define SCENE_MAINMENU 2
#define SCENE_SPACECENTER 5
#define SCENE_EDITOR 6

static const char* craft;

static void go(int scene) {
    CHECK(kspcore_game_load_scene(sim, scene) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    frames(5);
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

/* ---- the SCENARIO nodes ------------------------------------------------------------------------------------------------------ */

static kspcore_confignode* scenario(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* game = child(root, "GAME", 0);
    kspcore_confignode* s;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), name) == 0) return s;
    return NULL;
}

static int count_scenarios(const kspcore_confignode* root) {
    const kspcore_confignode* game = child(root, "GAME", 0);
    int n = 0;
    while (kspcore_confignode_get_node(game, "SCENARIO", n) != NULL) ++n;
    return n;
}

/* what a career holds in its SCENARIO nodes, as text: every line must be in the later save too */
static char state_text[1 << 16];

static void describe(const kspcore_confignode* root, char* out, size_t size) {
    static const struct {
        const char* module;
        const char* value;
    } values[] = {{"Funding", "funds"}, {"ResearchAndDevelopment", "sci"}, {"Reputation", "rep"}};
    const kspcore_confignode *s, *n, *c;
    size_t at = 0;
    int i, j;
    out[0] = 0;
    for (i = 0; i < 3; ++i) {
        const char* v;
        s = scenario(root, values[i].module);
        if (s == NULL) continue;
        v = kspcore_confignode_get_value(s, values[i].value, 0);
        at += (size_t)snprintf(out + at, size - at, "%s.%s = %s\n", values[i].module, values[i].value, v != NULL ? v : "<lost>");
    }
    s = scenario(root, "ResearchAndDevelopment");
    for (i = 0; s != NULL && (n = kspcore_confignode_get_node(s, "Tech", i)) != NULL; ++i)
        at += (size_t)snprintf(out + at, size - at, "Tech %s %s\n", text_of(n, "id"), text_of(n, "state"));
    s = scenario(root, "ContractSystem");
    n = s != NULL ? kspcore_confignode_get_node(s, "CONTRACTS", 0) : NULL;
    for (j = 0; n != NULL && (c = kspcore_confignode_get_node(n, "CONTRACT", j)) != NULL; ++j)
        at += (size_t)snprintf(out + at, size - at, "Contract %s %s\n", text_of(c, "guid"), text_of(c, "state"));
    s = scenario(root, "ScenarioUpgradeableFacilities");
    n = s != NULL ? kspcore_confignode_get_node(s, "SpaceCenter/ResearchAndDevelopment", 0) : NULL;
    if (n != NULL) at += (size_t)snprintf(out + at, size - at, "RnD lvl = %s\n", text_of(n, "lvl"));
    CHECK(at < size);
}

/* `funds_spent`: what the funds may have gone down by (the launch), -1 when the game has no funds */
static void compare_states(const char* what, const char* before, const char* after, double funds_spent) {
    char line[512];
    const char* at = before;
    int bad = 0, total = 0;
    while (*at != 0) {
        const size_t n = strcspn(at, "\n");
        snprintf(line, sizeof line, "%.*s", (int)n, at);
        at += n + 1;
        ++total;
        if (funds_spent >= 0 && strncmp(line, "Funding.funds", 13) == 0) {
            const char* now = strstr(after, "Funding.funds = ");
            const double was = atof(line + 16);
            if (now == NULL || fabs(was - funds_spent - atof(now + 16)) > 0.5) {
                printf("%s: funds %s -> %.*s, spent %.1f expected\n", what, line + 16, now != NULL ? (int)strcspn(now + 16, "\n") : 6,
                       now != NULL ? now + 16 : "<lost>", funds_spent);
                ++bad;
            }
        } else if (strstr(after, line) == NULL) {
            printf("%s: lost '%s'\n", what, line);
            ++bad;
        }
    }
    printf("%s: %d of %d career values kept\n", what, total - bad, total);
    CHECK(bad == 0);
}

static void check_save(const char* what, const char* file, const char* before, int scenarios, double funds_spent) {
    kspcore_confignode* root = load_save(file);
    describe(root, state_text, sizeof state_text);
    printf("%s: %d SCENARIO nodes (before %d)\n", what, count_scenarios(root), scenarios);
    CHECK(count_scenarios(root) >= scenarios);
    compare_states(what, before, state_text, funds_spent);
    kspcore_confignode_release(root);
}

/* ---- a game -------------------------------------------------------------------------------------------------------------------- */

/* launches from the main menu's loaded game, flies, quicksaves, quickloads and leaves; `funds` 0: a game without funds */
static void fly_and_check(const char* folder, int funds) {
    static char before[1 << 16];
    kspcore_confignode* root;
    double spent = -1.0;
    int scenarios;
    save_folder = folder;
    printf("-- %s\n", folder);
    CHECK(kspcore_game_load(sim, folder, "persistent") == 1);
    root = load_save("persistent");
    describe(root, before, sizeof before);
    scenarios = count_scenarios(root);
    CHECK(scenarios > 0);
    kspcore_confignode_release(root);

    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    puts("launching");
    enter_flight();
    puts("in flight");
    frames(100);
    puts("flown");
    if (funds) {
        /* the launch cost: what the pre-flight check of the craft says, read from the funds after the rollout (FlightDriver.cs:384) */
        const char* a;
        double was, now;
        CHECK(kspcore_game_save(sim, folder, "after_launch") == 1);
        root = load_save("after_launch");
        describe(root, state_text, sizeof state_text);
        a = strstr(state_text, "Funding.funds = ");
        CHECK(a != NULL);
        now = atof(a + 16);
        a = strstr(before, "Funding.funds = ");
        CHECK(a != NULL);
        was = atof(a + 16);
        spent = was - now;
        printf("launch: funds %.1f -> %.1f (cost %.1f)\n", was, now, spent);
        CHECK(spent > 0.0);
        kspcore_confignode_release(root);
    }
    CHECK(kspcore_game_quicksave(sim) == 1);
    check_save("quicksave", "quicksave", before, scenarios, spent);
    CHECK(kspcore_game_quickload(sim) == 1);
    enter_flight();
    frames(100);
    CHECK(kspcore_game_save(sim, folder, "after_quickload") == 1);
    check_save("save after the quickload", "after_quickload", before, scenarios, spent);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    check_save("exit to the main menu", "persistent", before, scenarios, spent);
    CHECK(kspcore_scene_loaded(sim, SCENE_MAINMENU) == 1);
    frames(2);
}

/* a new game of `mode` in `folder`, visited once at the space center; SYNTHETIC career values written into it */
static void make_game(const char* folder, int mode) {
    kspcore_confignode *root, *s;
    char guid[64] = "";
    save_folder = folder;
    CHECK(kspcore_game_new(sim, mode, folder) == 1);
    go(SCENE_SPACECENTER);
    frames(1500);
    if (mode == KSPCORE_MODE_CAREER) {
        const kspcore_contract_view* v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
        kspcore_command c;
        CHECK(v != NULL && v->count >= 1);
        snprintf(guid, sizeof guid, "%s", v->rows[0].guid);
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        c.kind = KSPCORE_CMD_CONTRACT_ACCEPT;
        c.text = guid;
        CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
        frames(2);
        CHECK(kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0)->count == 1);
    }
    CHECK(kspcore_game_save(sim, folder, "persistent") == 1);
    go(SCENE_MAINMENU);
    root = load_save("persistent");
    if (mode == KSPCORE_MODE_CAREER) {
        s = scenario(root, "Funding");
        CHECK(s != NULL);
        set_value(s, "funds", "500000");
        s = scenario(root, "Reputation");
        CHECK(s != NULL);
        set_value(s, "rep", "120");
    }
    if (mode != KSPCORE_MODE_SANDBOX) {
        s = scenario(root, "ResearchAndDevelopment");
        CHECK(s != NULL);
        set_value(s, "sci", "73.5");
    }
    store_save(root, "persistent");
    kspcore_confignode_release(root);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft setup|cold\n", argv[0]);
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    craft = argv[5];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (strcmp(argv[6], "setup") == 0) {
        save_folder = "cf46b_career";
        CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
        prefab();
        make_game("cf46b_career", KSPCORE_MODE_CAREER);
        make_game("cf46b_science", KSPCORE_MODE_SCIENCE_SANDBOX);
        make_game("cf46b_sandbox", KSPCORE_MODE_SANDBOX);
        /* a second career for the run that never visits the space center */
        make_game("cf46b_cold", KSPCORE_MODE_CAREER);
        fly_and_check("cf46b_career", 1);
        fly_and_check("cf46b_science", 0);
        fly_and_check("cf46b_sandbox", 0);
    } else {
        go(SCENE_MAINMENU);
        CHECK(kspcore_game_load(sim, "cf46b_cold", "persistent") == 1);
        prefab();
        fly_and_check("cf46b_cold", 1);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.career_flight %s: ok\n", argv[6]);
    return 0;
}
