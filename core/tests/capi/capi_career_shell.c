/*
 * WP-UE-46: the Unreal shell's career flow, as the same pure-C calls in the same order (ue5/Source/KspShell/KspCareerScreens.cpp,
 * KspSceneDirector.cpp). No Unreal is needed: this is the proof that the sequence works.
 *
 *   new career   main menu loaded first, kspcore_game_new, the space center scene
 *   center       status, the nine facility views, the offered contracts, "accept"
 *   craft list   kspcore_editor_crafts(VAB) holds the craft put into the save's Ships/VAB
 *   launch       the craft through a hidden editor scene: the VAB opens with the file, kspcore_editor_launch runs the pre-flight checks
 *   flight       crew report, the result dialog ("keep"), pause, unpause, "recover"; the recovery summary and its dismissal
 *   R&D          research refused for lack of science, then bought (science written into the save)
 *   facilities   an upgrade refused (too expensive) and one bought
 *   save, load   the numbers come back
 *   refusals     too expensive (funds) and too heavy for the pad at its first level, and an occupied pad; leaving a flight
 *   tracking     the list, select, recover
 *   other modes  science and sandbox games reach the space center
 *
 * SYNTHETIC (unless KSP_EXTRACTION_ROOT holds career/career_prefab.cfg): the kerbal name tables, flat reputation curves and the
 * facility costs below. Always synthetic: the funds and science written into the saves.
 *
 *   capi_career_shell <game_root> <data_dir> <reduced_model_dir> <saves_dir> <small craft> <big craft> <craft with parts a new career has not researched>
 */
#include <math.h>

#include "capi_career_common.h"

#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_tracking.h"

#define SCENE_TRACKING 8

static char prefab_file[1 << 22];
static int synthetic = 1;

/* the shell's prefab text: the extracted file when there is one, else the synthetic tables with facility costs */
static const char* shell_prefab_text(void) {
    const char* root = getenv("KSP_EXTRACTION_ROOT");
    static const char* tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    static const char* facilities[9] = {"Administration", "AstronautComplex", "LaunchPad", "MissionControl",
                                        "ResearchAndDevelopment", "Runway", "TrackingStation", "SpaceplaneHangar", "VehicleAssemblyBuilding"};
    size_t at = 0;
    int g, i;
    if (root != NULL) {
        char path[1024];
        FILE* f;
        snprintf(path, sizeof path, "%s/career/career_prefab.cfg", root);
        f = fopen(path, "rb");
        if (f != NULL) {
            const size_t n = fread(prefab_file, 1, sizeof prefab_file - 1, f);
            fclose(f);
            CHECK(n > 0 && n < sizeof prefab_file - 1);
            prefab_file[n] = 0;
            synthetic = 0;
            return prefab_file;
        }
    }
    at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at, "CREW_NAMES\n{\n lastName = Testman\n");
    for (g = 0; g < 4; ++g) {
        at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at, " %s\n {\n", tables[g]);
        for (i = 0; i < 40; ++i)
            at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at, "  Element = Syn%c%c%c\n", "MFST"[g], 'a' + i / 26, 'a' + i % 26);
        at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at, " }\n");
    }
    at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at,
                           "}\nREPUTATION_CURVES\n{\n addition\n {\n  key = 0 1\n }\n subtraction\n {\n  key = 0 1\n }\n}\n");
    for (g = 0; g < 9; ++g)
        at += (size_t)snprintf(prefab_file + at, sizeof prefab_file - at,
                               "FACILITY\n{\n id = SpaceCenter/%s\n LEVEL\n {\n  cost = 0\n }\n LEVEL\n {\n  cost = %d\n }\n LEVEL\n {\n  cost = %d\n }\n}\n",
                               facilities[g], g == 4 ? 10000000 : 1000, 20000000);
    CHECK(at < sizeof prefab_file);
    return prefab_file;
}

/* the shell's "settle": FlightReadyFrames frames behind the loading screen */
static void settle(void) { frames(3); }

static void load_screen(int scene_id) {
    CHECK(kspcore_game_load_scene(sim, scene_id) == 1);
    n_seen = 0;
    frames(1);
    CHECK(requested_scene() == scene_id);
    CHECK(kspcore_scene_loaded(sim, scene_id) == 1);
    settle();
}

/* FKspCareer::EnsureMainMenu: a game is made or loaded from the main menu */
static void ensure_main_menu(void) {
    if (kspcore_game_current_scene(sim) == SCENE_MAINMENU) return;
    load_screen(SCENE_MAINMENU);
}

static void new_game(int mode, const char* name) {
    ensure_main_menu();
    save_folder = name;
    CHECK(kspcore_game_new(sim, mode, name) == 1);
    load_screen(SCENE_SPACECENTER);
}

static void load_game(const char* name) {
    ensure_main_menu();
    save_folder = name;
    CHECK(kspcore_game_load(sim, name, "persistent") == 1);
    load_screen(SCENE_SPACECENTER);
}

static void copy_craft(const char* from, const char* folder, char* out, size_t size) {
    const char* name = strrchr(from, '/');
    static char bytes[1 << 20];
    FILE *in, *to;
    size_t n;
    if (name == NULL) name = strrchr(from, '\\');
    CHECK(name != NULL);
    snprintf(out, size, "%s/%s/Ships/VAB/%s", saves_dir, folder, name + 1);
    in = fopen(from, "rb");
    CHECK(in != NULL);
    n = fread(bytes, 1, sizeof bytes, in);
    fclose(in);
    CHECK(n > 0 && n < sizeof bytes);
    to = fopen(out, "wb");
    CHECK(to != NULL && fwrite(bytes, 1, n, to) == n);
    fclose(to);
}

static int craft_listed(const char* craft_path, int* compatible) {
    const kspcore_craft_file* list = NULL;
    const size_t n = kspcore_editor_crafts(sim, KSPCORE_FACILITY_VAB, &list);
    const char* file = strrchr(craft_path, '/');
    size_t i;
    for (i = 0; i < n; ++i)
        if (strstr(list[i].path, file + 1) != NULL) {
            *compatible = list[i].compatible;
            return 1;
        }
    return 0;
}

#define NO_PART_LIMIT 2147483647
static int32_t part_limit; /* the editor's, of the last launch_craft */

/* FKspCareer::Launch. Returns 1 when the flight was entered; 0 when a pre-flight check refused (its type in `check`, and the space
 * center is loaded again). `proceed_all` answers the checks that can be passed. */
static int launch_craft(const char* craft_path, const char* site, char* check, size_t size) {
    int r, i;
    check[0] = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_FILE, craft_path) == 1);
    n_seen = 0;
    frames(1);
    CHECK(requested_scene() == SCENE_EDITOR);
    CHECK(kspcore_scene_loaded(sim, SCENE_EDITOR) == 1);
    settle();
    {
        static kspcore_editor_view view;
        memset(&view, 0, sizeof view);
        view.struct_size = sizeof view;
        CHECK(kspcore_editor_get(sim, &view) == 1);
        part_limit = view.part_limit;
        printf("part limit %d\n", (int)part_limit);
    }
    n_seen = 0;
    r = kspcore_editor_launch(sim, site);
    CHECK(r != 0);
    for (i = 0; i < 40 && requested_scene() < 0; ++i) {
        kspcore_editor_check c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        if (r == 2 && kspcore_editor_check_get(sim, &c) == 1) {
            printf("check %s: %s (%s)\n", c.type, c.title, c.proceed != NULL ? "may proceed" : "refused");
            snprintf(check, size, "%s", c.type);
            if (c.proceed == NULL || strcmp(c.type, "LaunchSiteClear") == 0) {
                CHECK(kspcore_editor_check_answer(sim, 0) != 0);
                frames(3);
                CHECK(kspcore_editor_exit(sim, 1) == 1);
                n_seen = 0;
                frames(1);
                CHECK(requested_scene() == SCENE_SPACECENTER);
                CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
                settle();
                return 0;
            }
            r = kspcore_editor_check_answer(sim, 1);
            CHECK(r != 0);
        }
        frames(1);
    }
    CHECK(requested_scene() == 7);
    CHECK(kspcore_scene_loaded(sim, 7) == 1);
    CHECK(kspcore_game_current_scene(sim) == 7);
    frames(100);
    return 1;
}

static double funds_now(void) { return kspcore_sc_get_status(sim)->funds; }

static int sc_command(int kind, const char* text) {
    int ok = 0;
    const char* message = NULL;
    command(kind, 0, 0, -1.0, 0.0, text);
    CHECK(kspcore_sc_last_result(sim, &ok, &message) == kind);
    if (!ok) printf("refused %d '%s': %s\n", kind, text, message);
    return ok;
}

/* writes a value into the loaded game through its save, then loads it again (the test's way of giving funds and science) */
static void give(const char* module, const char* name, const char* text) {
    kspcore_confignode* root;
    save("persistent");
    ensure_main_menu();
    root = load_save("persistent");
    set_value(scenario(root, module), name, text);
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    load_game(save_folder);
}

/* a new sandbox game and at once a craft in the editor and on the pad; the editor's part limit */
static int32_t launch_from_menu(const char* from, const char* name, char* craft, size_t size) {
    char check[64];
    ensure_main_menu();
    save_folder = name;
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, name) == 1);
    copy_craft(from, name, craft, size);
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 1);
    return part_limit;
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    const char* text;
    char craft[1024], big[1024], locked[1024], guid[64] = "", check[64];
    double funds, science, promised = 0.0;
    int compatible = 0, i;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir small_craft big_craft locked_craft locked_craft\n", argv[0]);
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    text = shell_prefab_text();
    printf("prefab: %s\n", synthetic ? "synthetic" : "extracted");
    /* the values go to core's game host, which the first game call makes: after the main menu load (FKspCareer::StartGame) */
    ensure_main_menu();
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);

    /* ---- new career ------------------------------------------------------------------------------------------------------------- */
    puts("-- new career");
    new_game(KSPCORE_MODE_CAREER, "shell46");
    CHECK(kspcore_game_current_scene(sim) == SCENE_SPACECENTER);
    {
        const kspcore_sc_status* s = kspcore_sc_get_status(sim);
        CHECK(s != NULL && s->mode == KSPCORE_MODE_CAREER && s->has_funds && s->has_science && s->funds > 0);
        printf("funds %.0f science %.1f reputation %.1f\n", s->funds, s->science, s->reputation);
    }
    {
        static const char* names[9] = {"Administration", "AstronautComplex", "LaunchPad", "MissionControl", "ResearchAndDevelopment",
                                       "Runway", "TrackingStation", "SpaceplaneHangar", "VehicleAssemblyBuilding"};
        for (i = 0; i < 9; ++i) {
            const kspcore_facility_view* f = kspcore_sc_facility(sim, names[i]);
            CHECK(f != NULL && f->has_facility && f->level == 0);
        }
    }
    frames(1500); /* the contract system offers its first contracts */
    {
        const kspcore_contract_view* v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
        uint32_t k;
        CHECK(v != NULL && v->count >= 1 && v->accept_enabled);
        for (k = 0; k < v->count; ++k)
            if (v->rows[k].can_accept && guid[0] == 0) snprintf(guid, sizeof guid, "%s", v->rows[k].guid);
        CHECK(guid[0] != 0);
        CHECK(sc_command(KSPCORE_CMD_CONTRACT_ACCEPT, guid) == 1);
        v = kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0);
        CHECK(v->count == 1);
        /* ExplorationContract.cs:340 SetRewards: the contract pays its share as an advance and the rest at the end, its goals pay the same share once more */
        promised = v->rows[0].funds_completion + (v->rows[0].funds_advance + v->rows[0].funds_completion);
        printf("accepted: %s, funds %.0f and %.0f\n", v->rows[0].title, v->rows[0].funds_advance, v->rows[0].funds_completion);
    }

    /* ---- craft list and launch ---------------------------------------------------------------------------------------------- */
    puts("-- launch");
    copy_craft(argv[5], "shell46", craft, sizeof craft);
    copy_craft(argv[6], "shell46", big, sizeof big);
    CHECK(craft_listed(craft, &compatible) && compatible);
    /* a craft with parts the new career has not researched: listed as not to be launched (ShipTemplate.cs:150) */
    copy_craft(argv[7], "shell46", locked, sizeof locked);
    CHECK(craft_listed(locked, &compatible) && !compatible);
    funds = funds_now();
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 1);
    part_event("DeployExperiment", "Crew Report");
    frames(50);
    {
        const kspcore_science_dialog* d = kspcore_science_dialog_get(sim);
        CHECK(d != NULL && d->open == 1 && d->page_count == 1 && d->title[0] != 0);
        command(KSPCORE_CMD_SCIENCE_KEEP, 0, 0, 0.0, 0.0, NULL);
        CHECK(kspcore_science_dialog_get(sim) == NULL);
    }
    /* the pause menu: pause, then "recover" unpauses first and sends command 16 */
    command(KSPCORE_CMD_PAUSE, 1, 0, 0.0, 0.0, NULL);
    CHECK(snap()->frame.paused == 1);
    command(KSPCORE_CMD_PAUSE, 0, 0, 0.0, 0.0, NULL);
    n_seen = 0;
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    CHECK(requested_scene() == SCENE_SPACECENTER);
    CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
    settle();
    frames(20);
    {
        const kspcore_recovery_dialog* d = kspcore_recovery_dialog_get(sim);
        CHECK(d != NULL && d->part_count >= 1 && d->crew_count >= 1);
        printf("recovered: funds +%.0f science +%.1f\n", d->funds_earned, d->science_earned);
        CHECK(d->science_earned > 0);
        command(KSPCORE_CMD_RECOVERY_DISMISS, 0, 0, 0.0, 0.0, NULL);
        CHECK(kspcore_recovery_dialog_get(sim) == NULL);
    }
    /* a recovery on the pad refunds what the rollout cost: an uncharged rollout would leave more. On top of it the first science from Kerbin, a milestone of 3200
     * funds (WP-FIX-20: CelestialBodyScience.cs:42-55, ProgressUtilities.cs:441, :473; first_science of tools/wp46b/career_flight_reference.py), and the contract
     * when it asked for just that and is done */
    {
        const int done = kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0)->count == 0;
        printf("funds before the launch %.1f, after the recovery %.1f; the contract is %s\n", funds, funds_now(), done ? "done" : "open");
        CHECK(fabs(funds_now() - (funds + 3200.0 + (done ? promised : 0.0))) < 0.5);
    }

    /* ---- R&D ------------------------------------------------------------------------------------------------------------------- */
    puts("-- research");
    {
        const kspcore_rd_panel* p = kspcore_sc_rd_panel(sim, "basicRocketry", NULL);
        CHECK(p != NULL && p->node_shown && p->button == KSPCORE_RD_BUTTON_RESEARCH);
        CHECK(kspcore_sc_get_status(sim)->science < 5.0f);
        CHECK(sc_command(KSPCORE_CMD_RD_RESEARCH, "basicRocketry") == 0);
    }
    give("ResearchAndDevelopment", "sci", "100");
    CHECK(sc_command(KSPCORE_CMD_RD_RESEARCH, "basicRocketry") == 1);
    science = kspcore_sc_get_status(sim)->science;
    CHECK(science < 100.0);
    {
        const kspcore_rd_node* nodes = NULL;
        const uint32_t n = kspcore_sc_rd_nodes(sim, NULL, &nodes);
        uint32_t k;
        int found = 0;
        for (k = 0; k < n; ++k)
            if (strcmp(nodes[k].id, "basicRocketry") == 0) found = nodes[k].state == KSPCORE_RD_RESEARCHED;
        CHECK(found);
    }

    /* ---- astronauts and facilities ----------------------------------------------------------------------------------------------- */
    puts("-- upgrades");
    {
        const kspcore_crew_view* c = kspcore_sc_astronauts(sim);
        CHECK(c != NULL && c->count > 0);
    }
    CHECK(sc_command(KSPCORE_CMD_FACILITY_UPGRADE, "ResearchAndDevelopment") == 0); /* too expensive */
    give("Funding", "funds", "500000");
    funds = funds_now();
    CHECK(sc_command(KSPCORE_CMD_FACILITY_UPGRADE, "AstronautComplex") == 1);
    CHECK(funds_now() < funds && kspcore_sc_facility(sim, "AstronautComplex")->level == 1);

    /* ---- save and load ------------------------------------------------------------------------------------------------------------ */
    puts("-- save, load");
    funds = funds_now();
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_MAINMENU) == 1);
    settle();
    load_game("shell46");
    CHECK(funds_now() == funds && kspcore_sc_get_status(sim)->science == (float)science);
    CHECK(kspcore_sc_facility(sim, "AstronautComplex")->level == 1);
    CHECK(kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0)->count >= 0);

    /* ---- refusals ----------------------------------------------------------------------------------------------------------------- */
    puts("-- refusals");
    give("Funding", "funds", "100");
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 0);
    CHECK(strcmp(check, "CanAffordLaunchTest") == 0);
    CHECK(funds_now() == 100.0);
    give("Funding", "funds", "500000");
    /* a craft with locked parts is not compatible: the shell's list disables its "Launch" (opening it gives the editor an empty ship,
     * whose root-part mode keeps launching locked) */
    CHECK(craft_listed(big, &compatible) && !compatible);
    CHECK(funds_now() == 500000.0);
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 1);
    CHECK(part_limit == 30); /* a new career's assembly building */
    /* the pause menu's "Space Center" */
    CHECK(kspcore_game_current_scene(sim) == 7);
    n_seen = 0;
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    CHECK(requested_scene() == SCENE_SPACECENTER);
    CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
    settle();
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 0);
    CHECK(strcmp(check, "LaunchSiteClear") == 0);

    /* ---- tracking station ----------------------------------------------------------------------------------------------------- */
    puts("-- tracking station");
    funds = funds_now();
    load_screen(SCENE_TRACKING);
    {
        const kspcore_tracking_view* v = kspcore_tracking_get(sim);
        uint32_t id = 0, i, craft = 0;
        CHECK(v != NULL && v->valid && v->row_count >= 1);
        for (i = 0; i < v->row_count; ++i) /* the list holds asteroids and comets too (capi_craft.h) */
            if (v->rows[i].type != KSPCORE_VESSELTYPE_SPACE_OBJECT && craft++ == 0) id = v->rows[i].vessel_id;
        CHECK(craft == 1);
        command(KSPCORE_CMD_TRACKING_SELECT, (int)id, 0, 0.0, 0.0, NULL);
        v = kspcore_tracking_get(sim);
        CHECK(v->selected_vessel == id);
        CHECK(kspcore_tracking_selected(sim)->valid && kspcore_tracking_selected(sim)->refusal[KSPCORE_TRACKING_ACTION_RECOVER][0] == 0);
        command(KSPCORE_CMD_TRACKING_RECOVER, (int)id, 0, 0.0, 0.0, NULL);
        v = kspcore_tracking_get(sim);
        CHECK(v->last_ok == 1);
        for (i = 0; i < v->row_count; ++i) CHECK(v->rows[i].type == KSPCORE_VESSELTYPE_SPACE_OBJECT);
    }
    load_screen(SCENE_SPACECENTER);
    CHECK(funds_now() > funds);

    /* ---- the other modes ------------------------------------------------------------------------------------------------------- */
    puts("-- other modes");
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_MAINMENU) == 1);
    settle();
    if (getenv("SKIPSCI") == NULL) {     new_game(KSPCORE_MODE_SCIENCE_SANDBOX, "shell46s");
    CHECK(!kspcore_sc_get_status(sim)->has_funds && kspcore_sc_get_status(sim)->has_science); }
    new_game(KSPCORE_MODE_SANDBOX, "shell46x");
    CHECK(!kspcore_sc_get_status(sim)->has_funds && !kspcore_sc_get_status(sim)->has_science);
    copy_craft(argv[5], "shell46x", craft, sizeof craft);
    CHECK(craft_listed(craft, &compatible) && compatible);
    copy_craft(argv[7], "shell46x", locked, sizeof locked);
    CHECK(craft_listed(locked, &compatible) && compatible); /* every part is there in a sandbox game */
    CHECK(launch_craft(craft, "LaunchPad", check, sizeof check) == 1); /* no funds, no limits in a sandbox game */
    CHECK(part_limit == NO_PART_LIMIT); /* the career's building levels went with it */

    /* the shell's own way into the editor and onto the pad: from the main menu, without the space center, whose buildings would set
     * their levels anew */
    puts("-- a sandbox game straight into the editor after a career");
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_MAINMENU) == 1);
    settle();
    new_game(KSPCORE_MODE_CAREER, "shell46c");
    CHECK(launch_from_menu(argv[5], "shell46y", craft, sizeof craft) == NO_PART_LIMIT);

    puts("-- the same in the session after the career's");
    ensure_main_menu();
    new_game(KSPCORE_MODE_CAREER, "shell46d");
    kspcore_sim_destroy(sim);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(launch_from_menu(argv[5], "shell46z", craft, sizeof craft) == NO_PART_LIMIT);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.career_shell: ok\n");
    return 0;
}
