/*
 * WP-46c: what a career asks the player, through the pure-C ABI:
 *   dialog    Science Jr on the pad: the experiment result dialog of the goo, the thermometer and the barometer; its pages, keep,
 *             discard / reset, the transmit warning and a transmission
 *   recover   "Recover": the mission summary's science, parts, resources and crew against the save
 *   autosave  FlightAutoSave after AUTOSAVE_INTERVAL (300 s of game time): the message, persistent and its backup
 *   purchase  the editor's entry purchase of a part researched with BypassEntryPurchaseAfterResearch off
 * Numbers are printed as "value <name> <number>"; core/tools/wp46c/career_dialogs_reference.py computes the same numbers from the craft
 * and config files and compares them.
 *
 * SYNTHETIC: the funds written into the new game's save, the kerbal name tables, the flat reputation curves, and in "purchase" the
 * difficulty setting and the science written into the save.
 *
 *   capi_career_dialogs <game_root> <data_dir> <reduced_model_dir> <saves_dir> <send craft>
 */
#include "capi_career_common.h"

#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_editor.h"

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
    CHECK(dialog()->show_reset == 1 && dialog()->warning[0] == 0); /* an experiment's page offers Reset; no warning: rerunnable */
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
    n_seen = 0;
    press(KSPCORE_CMD_SCIENCE_ANSWER, 1, 0);
    CHECK(kspcore_science_dialog_get(sim) == NULL);
    frames(1500);
    {
        int i;
        for (i = 0; i < n_seen; ++i)
            if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) printf("message: %s\n", seen[i].text);
    }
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
    press(KSPCORE_CMD_FLIGHT_AUTOSAVE, 1, 0);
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

#define BOUGHT "liquidEngine2.v2" /* a part of the basicRocketry node with an entry cost */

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

/* the funds in a save; a save made from the editor holds no FLIGHTSTATE for read_career */
static double funds_of(const char* file) {
    kspcore_confignode* root = load_save(file);
    const double funds = number(scenario(root, "Funding"), "funds");
    kspcore_confignode_release(root);
    return funds;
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
    set_value(scenario(root, "ResearchAndDevelopment"), "sci", "1000");
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    CHECK(kspcore_game_load(sim, "dlg_buy", "persistent") == 1);
    go(SCENE_SPACECENTER);
    CHECK(kspcore_editor_part_purchase(sim, BOUGHT, &p) == -1); /* no editor here */
    command(KSPCORE_CMD_RD_RESEARCH, 0, 0, 0.0, 0.0, "basicRocketry"); /* researched, its parts not yet bought */
    frames(2);
    open_vab();
    CHECK(kspcore_editor_part_purchase(sim, "no.such.part", &p) == -1);
    CHECK(kspcore_editor_part_purchase(sim, BOUGHT, &p) == 0);
    CHECK(p.required == 1 && p.affordable == 1 && p.button_text[0] != 0);
    value("buy.entry_cost", p.entry_cost);
    printf("button: %s\n", p.button_text);
    CHECK(!tech_has("persistent", BOUGHT));
    funds = funds_of("persistent");
    command(KSPCORE_CMD_EDITOR_PURCHASE_PART, 0, 0, 0.0, 0.0, BOUGHT);
    CHECK(kspcore_editor_part_purchase(sim, BOUGHT, &p) == 0 && p.required == 0);
    CHECK(tech_has("persistent", BOUGHT));
    value("buy.paid", funds - funds_of("persistent"));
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
