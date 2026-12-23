/*
 * WP-46c: what a career asks the player, through the pure-C ABI:
 *   dialog    Science Jr on the pad: the experiment result dialog of the goo, the thermometer and the barometer; its pages, keep,
 *             discard / reset, the transmit warning and a transmission
 *   recover   "Recover": the mission summary's science, parts, resources and crew against the save
 *   autosave  FlightAutoSave after AUTOSAVE_INTERVAL (300 s of game time): the message, persistent and its backup
 *   purchase  the editor's entry purchase of a part, with BypassEntryPurchaseAfterResearch off
 * Numbers are printed as "value <name> <number>"; core/tools/wp46c/career_dialogs_reference.py computes the same numbers from the craft
 * and config files and compares them.
 *
 * SYNTHETIC: the funds written into the new game's save, the kerbal name tables, the flat reputation curves, the difficulty setting of
 * "purchase" and the part it takes out of the start node's purchased list.
 *
 *   capi_career_dialogs <game_root> <data_dir> <reduced_model_dir> <saves_dir> <send craft>
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_career.h"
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
    for (c.vessels = 0; kspcore_confignode_get_node(state, "VESSEL", c.vessels) != NULL; ++c.vessels) {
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


static const kspcore_science_dialog* dialog(void) {
    const kspcore_science_dialog* d = kspcore_science_dialog_get(sim);
    CHECK(d != NULL);
    return d;
}

static void print_page(const char* tag) {
    const kspcore_science_dialog* d = dialog();
    printf("%s: %s | %s | %s | %s | reset %d warning '%s' transmit %s signal %s\n", tag, d->title, d->data_text, d->recovery_text,
           d->transmit_text, d->show_reset, d->warning, d->transmit_percent, d->signal_text);
}

/* the page's numbers, as "value <tag>.<name>" */
static void page_values(const char* tag) {
    const kspcore_science_dialog* d = dialog();
    char name[96];
    const struct { const char* name; double v; } all[] = {
        {"data", d->data_size}, {"recovery", d->recovery_value}, {"transmit", d->transmit_value}, {"reference", d->reference_value},
        {"remaining", d->remaining_science}};
    size_t i;
    print_page(tag);
    for (i = 0; i < sizeof all / sizeof all[0]; ++i) {
        snprintf(name, sizeof name, "%s.%s", tag, all[i].name);
        value(name, all[i].v);
    }
}

static void press(int cmd, int i0, int i1) { command(cmd, i0, i1, 0.0, 0.0, NULL); }

static void science_dialog(const char* craft) {
    const kspcore_science_dialog* d;
    double before;
    char first[200];
    new_career("dlg");
    launch(craft);
    CHECK(kspcore_science_dialog_get(sim) == NULL);
    press(KSPCORE_CMD_SCIENCE_KEEP, 0, 0); /* no dialog: nothing */

    part_event("DeployExperiment", "Observe Mystery Goo");
    frames(200);
    d = dialog();
    CHECK(d->open == 1 && d->page_count == 1 && d->page_index == 0 && d->part_id != 0 && d->question == KSPCORE_SCIENCE_QUESTION_NONE);
    CHECK(d->show_reset == 1 && d->warning[0] != 0 && d->result_text[0] != 0 && d->has_lab == 0);
    page_values("goo");

    /* keep: the dialog closes and the data stays; "Review Data" opens it again */
    press(KSPCORE_CMD_SCIENCE_KEEP, 0, 0);
    CHECK(kspcore_science_dialog_get(sim) == NULL);
    CHECK(part_with_button(0, "ReviewDataEvent", 0) != 0);
    part_event("ReviewDataEvent", NULL);
    snprintf(first, sizeof first, "%s", dialog()->title);

    /* a second and a third experiment add pages; PAGE turns them; CLOSE keeps all */
    part_event("DeployExperiment", "Log Temperature");
    frames(100);
    part_event("DeployExperiment", "Log Pressure Data");
    frames(100);
    d = dialog();
    CHECK(d->page_count == 3 && d->page_index == 2);
    page_values("barometer");
    press(KSPCORE_CMD_SCIENCE_PAGE, 1, 0);
    CHECK(dialog()->page_index == 0 && strstr(dialog()->title, "[1/3]") != NULL);
    press(KSPCORE_CMD_SCIENCE_PAGE, -1, 0);
    press(KSPCORE_CMD_SCIENCE_PAGE, -1, 0);
    CHECK(dialog()->page_index == 1);
    page_values("thermometer");
    CHECK(dialog()->show_reset == 0 && dialog()->warning[0] == 0);
    /* discard the thermometer's: its page goes, the next one is the first (NextPage from a removed page) */
    press(KSPCORE_CMD_SCIENCE_DISCARD, 0, 0);
    CHECK(dialog()->page_count == 2 && dialog()->page_index == 0);
    CHECK(part_with_button(0, "DeployExperiment", 0) != 0);
    press(KSPCORE_CMD_SCIENCE_CLOSE, 0, 0);
    CHECK(kspcore_science_dialog_get(sim) == NULL);

    /* the goo is not rerunnable: transmitting asks first */
    part_event("ReviewDataEvent", NULL);
    CHECK(strcmp(dialog()->title + 5, first + 5) == 0); /* past "[1/1] " */
    press(KSPCORE_CMD_SCIENCE_TRANSMIT, 0, 0);
    d = dialog();
    CHECK(d->question == KSPCORE_SCIENCE_QUESTION_TRANSMIT && d->question_text[0] != 0 && d->proceed_text[0] != 0 && d->cancel_text[0] != 0);
    printf("question: %s / %s [%s|%s]\n", d->question_title, d->question_text, d->proceed_text, d->cancel_text);
    press(KSPCORE_CMD_SCIENCE_KEEP, 0, 0); /* the popup is modal */
    CHECK(dialog()->question == KSPCORE_SCIENCE_QUESTION_TRANSMIT);
    press(KSPCORE_CMD_SCIENCE_ANSWER, 0, 0);
    CHECK(dialog()->open == 1 && dialog()->question == KSPCORE_SCIENCE_QUESTION_NONE);
    before = saved("before_send").science;
    press(KSPCORE_CMD_SCIENCE_TRANSMIT, 0, 0);
    press(KSPCORE_CMD_SCIENCE_ANSWER, 1, 0);
    CHECK(kspcore_science_dialog_get(sim) == NULL);
    frames(1500);
    value("goo.science_transmitted", saved("sent").science - before);
}

static void recover(const char* craft) {
    const kspcore_recovery_dialog* r;
    career out, after;
    double total = 0.0, science = 0.0;
    uint32_t i;
    int parts = 0;
    new_career("dlg_recover");
    launch(craft);
    out = saved("on_pad");
    value("recover.launch_cost", 500000.0 - out.funds);
    part_event("DeployExperiment", "Log Temperature");
    frames(100);
    press(KSPCORE_CMD_SCIENCE_KEEP, 0, 0);
    CHECK(kspcore_recovery_dialog_get(sim) == NULL);
    n_seen = 0;
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    arrive();
    after = read_career("persistent");
    r = kspcore_recovery_dialog_get(sim);
    CHECK(r != NULL);
    printf("summary: %s | %s | %s\n", r->window_title, r->recovery_location, r->recovery_factor);
    CHECK(r->window_title[0] != 0 && r->recovery_location[0] != 0 && r->recovery_factor[0] != 0);
    for (i = 0; i < r->part_count; ++i) {
        printf("part: %d x %s (%s) %.2f\n", r->parts[i].count, r->parts[i].name, r->parts[i].title, r->parts[i].total_value);
        parts += r->parts[i].count;
        total += r->parts[i].total_value;
        CHECK(r->parts[i].total_value > 0.0f);
    }
    for (i = 0; i < r->resource_count; ++i) {
        printf("resource: %s %.2f x %.2f\n", r->resources[i].name, r->resources[i].amount, r->resources[i].unit_value);
        total += r->resources[i].total_value;
    }
    for (i = 0; i < r->science_count; ++i) {
        printf("science: %s %.2f mits %.3f\n", r->science[i].title, r->science[i].data_gathered, r->science[i].science);
        science += r->science[i].science;
    }
    CHECK(r->crew_count == 1 && r->crew[0].name[0] != 0 && r->crew[0].trait[0] != 0);
    printf("crew: %s %s xp %.1f level %d\n", r->crew[0].name, r->crew[0].trait, r->crew[0].xp_gained, r->crew[0].new_level);
    value("recover.parts", parts);
    value("recover.widgets_total", total);
    value("recover.funds_earned", r->funds_earned);
    value("recover.funds_saved", after.funds - out.funds);
    value("recover.science_listed", science);
    value("recover.science_earned", r->science_earned);
    value("recover.science_saved", after.science - out.science);
    value("recover.reputation", r->reputation_earned);
    CHECK(fabs(r->funds_total - after.funds) < 0.5 && fabs(r->science_total - after.science) < 1e-3);
    press(KSPCORE_CMD_RECOVERY_DISMISS, 0, 0);
    CHECK(kspcore_recovery_dialog_get(sim) == NULL);
    go(SCENE_MAINMENU);
}

static double file_ut(const char* file) {
    kspcore_confignode* root = load_save(file);
    const double ut = number(flight_state(root), "UT");
    kspcore_confignode_release(root);
    return ut;
}

static void autosave(const char* craft) {
    double at_launch;
    new_career("dlg_autosave");
    launch(craft);
    at_launch = file_ut("persistent");
    n_seen = 0;
    frames(14000); /* 280 s more */
    CHECK(!has_message("#autoLOC_133397"));
    CHECK(file_ut("persistent") == at_launch);
    n_seen = 0;
    frames(1200);
    CHECK(has_message("#autoLOC_133397"));
    value("autosave.seconds", file_ut("persistent") - at_launch);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(SCENE_MAINMENU);
}

static int tech_has(const char* file, const char* part) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* rnd = scenario(root, "ResearchAndDevelopment");
    const kspcore_confignode* t;
    const char* v;
    int i, j, found = 0;
    for (i = 0; (t = kspcore_confignode_get_node(rnd, "Tech", i)) != NULL; ++i)
        for (j = 0; (v = kspcore_confignode_get_value(t, "part", j)) != NULL; ++j)
            if (strcmp(v, part) == 0) found = 1;
    kspcore_confignode_release(root);
    return found;
}

static void open_vab(void) {
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    frames(1);
    scene(SCENE_EDITOR);
}

static void purchase(void) {
    kspcore_part_purchase p;
    kspcore_confignode* root;
    double funds;
    new_career("dlg_buy");
    go(SCENE_SPACECENTER);
    save("persistent");
    go(SCENE_MAINMENU);
    root = load_save("persistent");
    set_value(child(child(child(root, "GAME", 0), "PARAMETERS", 0), "DIFFICULTY", 0), "BypassEntryPurchaseAfterResearch", "False");
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    CHECK(kspcore_game_load(sim, "dlg_buy", "persistent") == 1);
    go(SCENE_SPACECENTER);
    CHECK(kspcore_editor_part_purchase(sim, "mk1pod.v2", &p) == -1); /* no editor here */
    open_vab();
    CHECK(kspcore_editor_part_purchase(sim, "no.such.part", &p) == -1);
    CHECK(kspcore_editor_part_purchase(sim, "mk1pod.v2", &p) == 0);
    CHECK(p.required == 1 && p.affordable == 1 && p.button_text[0] != 0);
    value("buy.entry_cost", p.entry_cost);
    printf("button: %s\n", p.button_text);
    CHECK(!tech_has("persistent", "mk1pod.v2"));
    funds = saved("vab_before").funds;
    command(KSPCORE_CMD_EDITOR_PURCHASE_PART, 0, 0, 0.0, 0.0, "mk1pod.v2");
    CHECK(kspcore_editor_part_purchase(sim, "mk1pod.v2", &p) == 0 && p.required == 0);
    CHECK(tech_has("persistent", "mk1pod.v2"));
    value("buy.paid", funds - read_career("persistent").funds);
}

int main(int argc, char** argv) {
    start_game(argc, argv, "dlg_sandbox");
    science_dialog(argv[5]);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(SCENE_MAINMENU);
    recover(argv[5]);
    autosave(argv[5]);
    purchase();
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_career_dialogs: ok\n");
    return 0;
}
