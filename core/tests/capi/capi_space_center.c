/*
 * WP-46a: the space center's building screens through the pure-C ABI on a career game of the GameData mirror: R&D (node states of five
 * career states, research and its refusals, part purchase), Astronaut Complex (hire, the funds and crew-limit refusals, dismiss),
 * Mission Control (accept, decline, the active limit, cancel), Administration (activate, the strategy limit, cancel), facility upgrades,
 * then save, main menu, load and the same state again.
 *
 * Expected numbers: tests/data/wp46a_expected.csv (core/tools/wp46a/space_center_reference.py, from the config files and the C#).
 * The career states are made by editing the save the game wrote. SYNTHETIC: the prefab values below (facility costs, flat reputation
 * curves, kerbal name tables) are not KSP's; the game data does not hold them.
 *
 *   capi_space_center <game_root> <data_dir> <reduced_model_dir> <saves_dir> <expected.csv>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_space_center.h"

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            printf("FAIL %s:%d: %s (last error: %s)\n", __FILE__, __LINE__, #cond, kspcore_last_error()); \
            kspcore_game_shutdown();                                                                    \
            exit(1);                                                                                    \
        }                                                                                               \
    } while (0)

#define SCENE_MAINMENU 2
#define SCENE_SPACECENTER 5
#define SAVE "sc46a"

static kspcore_sim* sim;
static const char* saves_dir;

/* ---- expected values ------------------------------------------------------------------------------------------------------- */

typedef struct row {
    char kind[24], key[96], value[256];
} row;
static row rows[600];
static int row_count;

static void load_expected(const char* path) {
    char line[512];
    FILE* f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        char* key;
        char* value;
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '#') continue;
        key = strchr(line, ',');
        CHECK(key != NULL);
        *key++ = 0;
        value = strchr(key, ',');
        CHECK(value != NULL && row_count < 600);
        *value++ = 0;
        snprintf(rows[row_count].kind, sizeof rows[0].kind, "%s", line);
        snprintf(rows[row_count].key, sizeof rows[0].key, "%s", key);
        snprintf(rows[row_count].value, sizeof rows[0].value, "%s", value);
        ++row_count;
    }
    fclose(f);
}

static const row* expected(const char* kind, const char* key) {
    int i;
    for (i = 0; i < row_count; ++i)
        if (strcmp(rows[i].kind, kind) == 0 && (key == NULL || strcmp(rows[i].key, key) == 0)) return &rows[i];
    printf("no expected value %s %s\n", kind, key ? key : "");
    CHECK(0);
    return NULL;
}

/* ---- the game ---------------------------------------------------------------------------------------------------------------- */

static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) CHECK(kspcore_frame(sim, 0.02) == 1);
}

/* ---- synthetic prefab data ------------------------------------------------------------------------------------------------- */

static void prefab(void) {
    static char text[16384];
    static const char* tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    static const struct {
        const char* id;
        int first, second;
    } facilities[4] = {{"Administration", 1000, 3000}, {"AstronautComplex", 1000, 3000}, {"MissionControl", 1000, 3000},
                       {"ResearchAndDevelopment", 10000000, 20000000}};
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
    for (g = 0; g < 4; ++g)
        at += (size_t)snprintf(text + at, sizeof text - at,
                               "FACILITY\n{\n id = SpaceCenter/%s\n LEVEL\n {\n  cost = 0\n }\n LEVEL\n {\n  cost = %d\n }\n LEVEL\n {\n  cost = %d\n }\n}\n",
                               facilities[g].id, facilities[g].first, facilities[g].second);
    CHECK(at < sizeof text);
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);
}

static void go(int scene) {
    CHECK(kspcore_game_load_scene(sim, scene) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    frames(5);
}

static void reload(void) {
    puts("menu");
    go(SCENE_MAINMENU);
    puts("load");
    CHECK(kspcore_game_load(sim, SAVE, "persistent") == 1);
    go(SCENE_SPACECENTER);
}

static kspcore_sc_status status(void) {
    const kspcore_sc_status* s = kspcore_sc_get_status(sim);
    CHECK(s != NULL);
    return *s;
}

/* submit one command, run the frame that applies it, return whether it was done; `message` is the refusal's */
static char message[512];
static int command(int kind, const char* text, double d0) {
    kspcore_command c;
    int32_t ok = 0;
    const char* m = "";
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.d0 = d0;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    frames(1);
    CHECK(kspcore_sc_last_result(sim, &ok, &m) == kind);
    snprintf(message, sizeof message, "%s", m);
    return ok;
}

/* ---- save editing ------------------------------------------------------------------------------------------------------------ */

static char base_save[1 << 20];
static char work_save[1 << 20];
static char edit_buffer[1 << 20];

static void save_path(char* out, size_t size) { snprintf(out, size, "%s/%s/persistent.sfs", saves_dir, SAVE); }

static void read_save(char* out, size_t size) {
    char path[1024];
    FILE* f;
    size_t n;
    save_path(path, sizeof path);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    n = fread(out, 1, size - 1, f);
    CHECK(n < size - 1);
    out[n] = 0;
    fclose(f);
}

static void write_save(void) {
    char path[1024];
    FILE* f;
    save_path(path, sizeof path);
    f = fopen(path, "wb");
    CHECK(f != NULL);
    CHECK(fwrite(work_save, 1, strlen(work_save), f) == strlen(work_save));
    fclose(f);
}

/* replaces the value behind `key` (the first one after `anchor`) in work_save */
static void set_value(const char* anchor, const char* key, const char* value) {
    char* at = strstr(work_save, anchor);
    char* end;
    CHECK(at != NULL);
    at = strstr(at, key);
    CHECK(at != NULL);
    at += strlen(key);
    end = at + strcspn(at, "\r\n");
    snprintf(edit_buffer, sizeof edit_buffer, "%.*s%s%s", (int)(at - work_save), work_save, value, end);
    strcpy(work_save, edit_buffer);
}

static void add_researched(const char* list) { /* "a;b;c" */
    static char block[8192];
    char names[1024];
    char* name;
    size_t n = 0;
    char* at = strstr(work_save, "name = ResearchAndDevelopment");
    CHECK(at != NULL);
    at = strstr(at, "Tech");
    CHECK(at != NULL);
    snprintf(names, sizeof names, "%s", list);
    block[0] = 0;
    for (name = strtok(names, ";"); name != NULL; name = strtok(NULL, ";"))
        n += (size_t)snprintf(block + n, sizeof block - n, "Tech\n{\nid = %s\nstate = Available\ncost = 5\n}\n", name);
    snprintf(edit_buffer, sizeof edit_buffer, "%.*s%s%s", (int)(at - work_save), work_save, block, at);
    strcpy(work_save, edit_buffer);
}

static void career_state(const char* science, const char* researched, const char* rnd_level) {
    strcpy(work_save, base_save);
    set_value("name = ResearchAndDevelopment", "sci = ", science);
    set_value("SpaceCenter/ResearchAndDevelopment", "lvl = ", rnd_level);
    if (researched[0] != 0) add_researched(researched);
}

/* ---- R&D --------------------------------------------------------------------------------------------------------------------- */

static const kspcore_rd_node* node(const char* id) {
    const kspcore_rd_node* nodes;
    uint32_t n = kspcore_sc_rd_nodes(sim, NULL, &nodes), i;
    for (i = 0; i < n; ++i)
        if (strcmp(nodes[i].id, id) == 0) return &nodes[i];
    CHECK(0);
    return NULL;
}

static void check_nodes(const char* tag) {
    const kspcore_rd_node* nodes;
    uint32_t n = kspcore_sc_rd_nodes(sim, NULL, &nodes), i;
    int bad = 0, count[4] = {0, 0, 0, 0};
    for (i = 0; i < n; ++i) {
        char key[96], got[64];
        const row* r;
        snprintf(key, sizeof key, "%s:%s", tag, nodes[i].id);
        snprintf(got, sizeof got, "%d:%d:%d", nodes[i].state, nodes[i].parts_total, nodes[i].parts_not_unlocked);
        r = expected("node", key);
        ++count[nodes[i].state];
        if (strcmp(got, r->value) != 0) {
            printf("node %s: %s, expected %s\n", key, got, r->value);
            ++bad;
        }
    }
    printf("R&D %s: %u nodes (researched %d, researchable %d, faded %d, hidden %d), %d differ\n", tag, n, count[0], count[1], count[2],
           count[3], bad);
    CHECK(n == 63 && bad == 0);
}

/* RDArchivesController over two SYNTHETIC subjects: data = scv * sbv / dsc, value = sci / cap, science = sci (gain multiplier 1) */
static void archive(void) {
    static const char* subjects =
        "Science\n{\nid = crewReport@KerbinSrfLandedLaunchPad\ntitle = x\ndsc = 1\nscv = 0.5\nsbv = 0.5\nsci = 1.5\ncap = 5\n}\n"
        "Science\n{\nid = evaReport@MunSrfLandedMidlands\ntitle = y\ndsc = 1\nscv = 1\nsbv = 4\nsci = 3\ncap = 4\n}\n";
    const kspcore_rd_archive* a;
    char* at;
    career_state("0", "", "0");
    at = strstr(work_save, "name = ResearchAndDevelopment");
    CHECK(at != NULL);
    at = strstr(at, "Tech");
    CHECK(at != NULL);
    snprintf(edit_buffer, sizeof edit_buffer, "%.*s%s%s", (int)(at - work_save), work_save, subjects, at);
    strcpy(work_save, edit_buffer);
    write_save();
    reload();
    a = kspcore_sc_rd_archive(sim, NULL, NULL, NULL, NULL, 0, 1); /* by title */
    /* the titles are rebuilt from the ids when the save loads: "Crew Report ..." sorts before "EVA Report ..." */
    CHECK(a->total == 2 && a->count == 2 && strncmp(a->reports[0].title, "Crew Report", 11) == 0);
    CHECK(a->reports[0].data == 0.25f && a->reports[0].value == 0.3f && a->reports[0].science == 1.5f);
    CHECK(a->reports[1].data == 4.0f && a->reports[1].value == 0.75f && a->reports[1].science == 3.0f);
    a = kspcore_sc_rd_archive(sim, NULL, NULL, NULL, NULL, 1, 0); /* by data, descending */
    CHECK(a->reports[0].data == 4.0f);
    a = kspcore_sc_rd_archive(sim, NULL, NULL, NULL, NULL, 3, 1); /* by science, ascending */
    CHECK(a->reports[0].data == 0.25f);
    a = kspcore_sc_rd_archive(sim, "Mun", NULL, NULL, NULL, 0, 1);
    CHECK(a->total == 2 && a->count == 1 && strcmp(a->reports[0].id, "evaReport@MunSrfLandedMidlands") == 0);
    a = kspcore_sc_rd_archive(sim, NULL, "crewReport", NULL, NULL, 0, 1);
    CHECK(a->count == 1 && a->reports[0].data == 0.25f);
    printf("R&D archive: 2 synthetic subjects, sorted and filtered\n");
}

static void rnd_screen(void) {
    const row* over = expected("over_limit", NULL);
    const row* first = expected("first_part", NULL);
    const int tech_cost = atoi(expected("tech_cost", "generalRocketry")->value);
    const int first_cost = atoi(first->value);
    const int all_cost = atoi(expected("purchase_all", "generalRocketry")->value);
    const kspcore_rd_panel* panel;

    career_state("0", "", "0");
    write_save();
    reload();
    check_nodes("s0");
    CHECK(status().science == 0.0f && status().funds == 25000.0);
    panel = kspcore_sc_rd_panel(sim, "basicRocketry", NULL);
    CHECK(panel->node_shown && panel->button == KSPCORE_RD_BUTTON_RESEARCH && panel->button_enabled && panel->part_count == 3);
    CHECK(panel->science_cost_limit == 100.0f);
    printf("R&D panel: '%s' '%s'\n", panel->title, panel->button_text);
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, "basicRocketry", 0) == 0); /* not enough science */
    printf("R&D refusal: %s\n", message);
    CHECK(message[0] != 0 && node("basicRocketry")->state == KSPCORE_RD_RESEARCHABLE && status().science == 0.0f);
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, "survivability", 0) == 0); /* faded: no parent researched */
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, "no-such-node", 0) == 0);

    career_state("100", "basicRocketry;engineering101", "0");
    set_value("BypassEntryPurchaseAfterResearch", "= ", "False");
    write_save();
    reload();
    check_nodes("s1");
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, "generalRocketry", 0) == 1);
    CHECK(status().science == 100.0f - (float)tech_cost && node("generalRocketry")->state == KSPCORE_RD_RESEARCHED);
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, "generalRocketry", 0) == 0); /* already researched */
    CHECK(status().science == 100.0f - (float)tech_cost);
    panel = kspcore_sc_rd_panel(sim, "generalRocketry", NULL);
    CHECK(panel->button == KSPCORE_RD_BUTTON_PURCHASE && panel->button_enabled);
    printf("R&D purchase button: %s\n", panel->button_text);
    CHECK(command(KSPCORE_CMD_RD_PURCHASE_PART, first->key, 0) == 1);
    CHECK(status().funds == 25000.0 - first_cost);
    CHECK(command(KSPCORE_CMD_RD_PURCHASE_PART, first->key, 0) == 0); /* already purchased */
    CHECK(command(KSPCORE_CMD_RD_PURCHASE_ALL, "generalRocketry", 0) == 1);
    printf("R&D funds after the purchases: %.1f (part %d, node %d)\n", status().funds, first_cost, all_cost);
    CHECK(status().funds == 25000.0 - all_cost);
    CHECK(node("generalRocketry")->parts_not_unlocked == 0);
    CHECK(kspcore_sc_rd_panel(sim, "generalRocketry", NULL)->button == KSPCORE_RD_BUTTON_NONE);

    career_state("5000", "basicRocketry;engineering101;survivability;stability;generalRocketry", "0");
    write_save();
    reload();
    check_nodes("s2");
    career_state("5000", "basicRocketry;engineering101;survivability;stability;generalRocketry", "1");
    write_save();
    reload();
    check_nodes("s3");

    career_state("5000", over->value, "0");
    write_save();
    reload();
    check_nodes("s4");
    CHECK(command(KSPCORE_CMD_RD_RESEARCH, over->key, 0) == 0); /* the facility's science cost limit */
    printf("R&D limit refusal: %s\n", message);
    CHECK(message[0] != 0 && status().science == 5000.0f);

    {
        const kspcore_rd_archive* a = kspcore_sc_rd_archive(sim, NULL, NULL, NULL, NULL, 0, 1);
        CHECK(a != NULL && a->total == 0 && a->count == 0);
        printf("R&D archive (new career): %s\n", a->found_text);
    }
    archive();
}

/* ---- Astronaut Complex ------------------------------------------------------------------------------------------------------- */

static const kspcore_crew_row* crew(const char* name) {
    const kspcore_crew_view* v = kspcore_sc_astronauts(sim);
    uint32_t i;
    for (i = 0; i < v->count; ++i)
        if (strcmp(v->rows[i].name, name) == 0) return &v->rows[i];
    return NULL;
}

static char hired[128];

static void astronaut_complex(void) {
    const double cost4 = atof(expected("hire_cost", "4")->value);
    const kspcore_crew_view* v;
    char second[128] = "";
    uint32_t i, found = 0;

    career_state("0", "", "0");
    write_save();
    reload();
    v = kspcore_sc_astronauts(sim);
    CHECK(v->active_crew == 4 && v->crew_limit == 5 && v->hire_cost == cost4 && v->hire_cost_shown);
    printf("AC: '%s' '%s'\n", v->active_text, v->hire_cost_text);
    for (i = 0; i < v->count; ++i)
        if (v->rows[i].list == KSPCORE_CREW_APPLICANTS) {
            if (found == 0) snprintf(hired, sizeof hired, "%s", v->rows[i].name);
            if (found == 1) snprintf(second, sizeof second, "%s", v->rows[i].name);
            ++found;
        }
    CHECK(found >= 2);
    CHECK(command(KSPCORE_CMD_CREW_HIRE, hired, 0) == 0); /* 25000 funds do not pay it */
    printf("AC refusal: %s\n", message);
    CHECK(message[0] != 0 && status().funds == 25000.0 && crew(hired)->list == KSPCORE_CREW_APPLICANTS);

    strcpy(work_save, base_save);
    set_value("name = Funding", "funds = ", "500000");
    write_save();
    reload();
    CHECK(command(KSPCORE_CMD_CREW_HIRE, hired, 0) == 1);
    CHECK(status().funds == 500000.0 - cost4);
    v = kspcore_sc_astronauts(sim);
    CHECK(v->active_crew == 5 && crew(hired)->list == KSPCORE_CREW_AVAILABLE);
    v = kspcore_sc_astronauts(sim);
    CHECK(v->hire_cost == atof(expected("hire_cost", "5")->value));
    CHECK(crew(second)->button == KSPCORE_CREW_BUTTON_HIRE && !crew(second)->button_enabled);
    CHECK(command(KSPCORE_CMD_CREW_HIRE, second, 0) == 0); /* the active crew limit */
    CHECK(status().funds == 500000.0 - cost4);
    CHECK(command(KSPCORE_CMD_CREW_DISMISS, "Bob Kerman", 0) == 1);
    CHECK(kspcore_sc_astronauts(sim)->active_crew == 4);
    CHECK(crew("Bob Kerman") == NULL || crew("Bob Kerman")->list == KSPCORE_CREW_APPLICANTS);
    CHECK(command(KSPCORE_CMD_CREW_DISMISS, "Nobody Testman", 0) == 0);
    printf("AC: hired %s, dismissed Bob Kerman, funds %.1f\n", hired, status().funds);
}

/* ---- Mission Control, Administration, facilities ------------------------------------------------------------------------------ */

static char accepted[2][64];

/* the progression contracts of a new career cannot be declined; after a first launch and an orbit of Kerbin the board holds others */
static void progressed(void) {
    strcpy(work_save, base_save);
    char* at = strstr(work_save, "name = ProgressTracking");
    CHECK(at != NULL);
    at = strstr(at, "Progress");
    CHECK(at != NULL);
    at = strstr(at + 8, "Progress");
    CHECK(at != NULL);
    at = strchr(at, '{');
    CHECK(at != NULL);
    snprintf(edit_buffer, sizeof edit_buffer,
             "%.*s{\nFirstLaunch\n{\ncompleted = 1\n}\nReachedSpace\n{\ncompleted = 1\n}\nKerbin\n{\nreached = 1\nOrbit\n{\nreached = 1\ncompleted = 1\n}\n}\n%s",
             (int)(at - work_save), work_save, at + 1);
    strcpy(work_save, edit_buffer);
    write_save();
    reload();
    frames(3000);
}

/* the title and guid of an offered contract that may be declined; the board is generated at random: wait until it holds one */
static void declinable(char* guid, size_t size) {
    int round;
    for (round = 0; round < 60; ++round) {
        const kspcore_contract_view* v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
        uint32_t i;
        for (i = 0; i < v->count; ++i)
            if (v->rows[i].can_decline) {
                snprintf(guid, size, "%s", v->rows[i].guid);
                printf("MC: '%s'\n", v->rows[i].title);
                return;
            }
        frames(500);
    }
    CHECK(0 && "no declinable contract offered");
}

/* decline and cancel: GameParameters Career.RepLossDeclined = 1 (Normal) through the flat synthetic curve */
static void decline_and_cancel(void) {
    const kspcore_contract_view* v;
    char guid[64];
    float rep;
    uint32_t i;
    progressed();
    declinable(guid, sizeof guid);
    rep = status().reputation;
    CHECK(command(KSPCORE_CMD_CONTRACT_DECLINE, guid, 0) == 1);
    printf("MC: declined, reputation %.4f -> %.4f\n", rep, status().reputation);
    CHECK(status().reputation == rep - 1.0f);
    v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
    for (i = 0; i < v->count; ++i) CHECK(strcmp(v->rows[i].guid, guid) != 0);
    CHECK(command(KSPCORE_CMD_CONTRACT_DECLINE, guid, 0) == 0);

    declinable(guid, sizeof guid);
    CHECK(command(KSPCORE_CMD_CONTRACT_CANCEL, guid, 0) == 0); /* only offered */
    CHECK(command(KSPCORE_CMD_CONTRACT_ACCEPT, guid, 0) == 1);
    v = kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0);
    CHECK(v->count == 1 && v->rows[0].can_cancel);
    CHECK(command(KSPCORE_CMD_CONTRACT_CANCEL, guid, 0) == 1);
    CHECK(kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0)->count == 0);
    v = kspcore_sc_contracts(sim, KSPCORE_MC_ARCHIVE, KSPCORE_MC_ARCHIVE_CANCELLED);
    CHECK(v->count == 1 && strcmp(v->rows[0].guid, guid) == 0);
    printf("MC: cancelled, archive '%s'\n", v->rows[0].label);
}

static void mission_control(void) {
    const kspcore_contract_view* v;
    char guid[3][64];
    double advance[3], funds;
    uint32_t i;

    strcpy(work_save, base_save);
    set_value("name = Funding", "funds = ", "500000");
    write_save();
    reload();
    v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
    printf("MC: %u offered, '%s'\n", v->count, v->stats_text);
    CHECK(v->count >= 3 && v->active_count == 0 && v->limit == 2 && v->accept_enabled);
    for (i = 0; i < 3; ++i) {
        snprintf(guid[i], sizeof guid[i], "%s", v->rows[i].guid);
        advance[i] = v->rows[i].funds_advance;
        printf("  %s (advance %.1f, can decline %d)\n", v->rows[i].title, advance[i], v->rows[i].can_decline);
    }
    CHECK(strlen(kspcore_sc_contract_details(sim, guid[0])) > 100);

    for (i = 0; i < 2; ++i) {
        funds = status().funds;
        CHECK(command(KSPCORE_CMD_CONTRACT_ACCEPT, guid[i], 0) == 1);
        CHECK(status().funds == funds + advance[i]);
        CHECK(command(KSPCORE_CMD_CONTRACT_ACCEPT, guid[i], 0) == 0); /* no longer offered */
        snprintf(accepted[i], sizeof accepted[i], "%s", guid[i]);
    }
    CHECK(command(KSPCORE_CMD_CONTRACT_ACCEPT, guid[2], 0) == 0); /* two active: the level 0 limit */
    CHECK(!kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0)->accept_enabled);
    v = kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0);
    CHECK(v->count == 2 && v->active_count == 2);
}

static const kspcore_strategy_row* strategy(const char* name) {
    const kspcore_strategy_row* r = kspcore_sc_strategy(sim, name, -1.0f);
    CHECK(r != NULL);
    return r;
}

static void administration(void) {
    const float cost = (float)atof(expected("strategy_cost", "OutsourcedResearchCfg")->value);
    const kspcore_administration_view* v = kspcore_sc_administration(sim);
    double funds = status().funds;
    CHECK(v != NULL && v->department_count == 4 && v->strategy_count > 8);
    printf("Admin: %s, commit %.2f\n", v->active_text, v->max_commit);
    CHECK(v->active_count == 0 && v->max_active == 1);
    CHECK(command(KSPCORE_CMD_STRATEGY_ACTIVATE, "no-such-strategy", 0.1) == 0);
    CHECK(command(KSPCORE_CMD_STRATEGY_ACTIVATE, "OutsourcedResearchCfg", 0.1) == 1);
    printf("Admin: OutsourcedResearch setup cost %.1f, funds %.1f -> %.1f\n", cost, funds, status().funds);
    CHECK(status().funds == funds - (double)cost);
    CHECK(strategy("OutsourcedResearchCfg")->active);
    CHECK(strategy("OutsourcedResearchCfg")->factor == 0.1f);
    CHECK(kspcore_sc_administration(sim)->active_count == 1);
    CHECK(command(KSPCORE_CMD_STRATEGY_ACTIVATE, "BailoutGrant", -1) == 0); /* one strategy at level 0 */
    printf("Admin refusal: %s\n", message);
    CHECK(message[0] != 0);
    CHECK(command(KSPCORE_CMD_STRATEGY_DEACTIVATE, "OutsourcedResearchCfg", 0) == 1);
    CHECK(kspcore_sc_administration(sim)->active_count == 0);
    CHECK(command(KSPCORE_CMD_STRATEGY_DEACTIVATE, "OutsourcedResearchCfg", 0) == 0);
    /* a currency exchange deactivates itself once it has been made */
    CHECK(command(KSPCORE_CMD_STRATEGY_ACTIVATE, "BailoutGrant", -1) == 1);
    CHECK(!strategy("BailoutGrant")->active);
    CHECK(command(KSPCORE_CMD_STRATEGY_ACTIVATE, "OutsourcedResearchCfg", 0.1) == 1);
}

static const kspcore_facility_view* facility(const char* name) {
    const kspcore_facility_view* f = kspcore_sc_facility(sim, name);
    CHECK(f != NULL);
    return f;
}

static void facilities(void) {
    const kspcore_facility_view* f = facility("MissionControl");
    double funds = status().funds;
    CHECK(f->has_facility && f->level == 0 && f->max_level == 2 && f->upgrade_cost == 1000.0f && f->upgrade_enabled && !f->repair_enabled);
    printf("Facility: %s '%s' '%s' '%s'\n", f->name, f->level_field, f->status_text, f->upgrade_text);
    CHECK(command(KSPCORE_CMD_FACILITY_UPGRADE, "MissionControl", 0) == 1);
    CHECK(status().funds == funds - 1000.0 && facility("MissionControl")->level == 1);
    CHECK(kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0)->limit == 7); /* level 1 of 2: normalised 0.5 (GameVariables.GetActiveContractsLimit) */
    CHECK(command(KSPCORE_CMD_FACILITY_UPGRADE, "MissionControl", 0) == 1);
    CHECK(status().funds == funds - 4000.0 && facility("MissionControl")->level == 2);
    CHECK(!facility("MissionControl")->upgrade_enabled);
    CHECK(command(KSPCORE_CMD_FACILITY_UPGRADE, "MissionControl", 0) == 0); /* the highest level */
    funds = status().funds;
    CHECK(command(KSPCORE_CMD_FACILITY_UPGRADE, "ResearchAndDevelopment", 0) == 0); /* not affordable */
    printf("Facility refusal: %s\n", message);
    CHECK(message[0] != 0 && status().funds == funds && facility("ResearchAndDevelopment")->level == 0);
    CHECK(command(KSPCORE_CMD_FACILITY_REPAIR, "MissionControl", 0) == 0); /* nothing damaged */
    CHECK(!facility("Runway")->has_facility && !facility("Runway")->upgrade_enabled);
}

static void persistence(void) {
    const double cost4 = atof(expected("hire_cost", "4")->value);
    kspcore_sc_status before;
    const kspcore_contract_view* v;
    const kspcore_crew_view* c = kspcore_sc_astronauts(sim);
    uint32_t i;
    /* one hire and one dismissal that the save must keep */
    hired[0] = 0;
    for (i = 0; i < c->count && hired[0] == 0; ++i)
        if (c->rows[i].list == KSPCORE_CREW_APPLICANTS) snprintf(hired, sizeof hired, "%s", c->rows[i].name);
    before = status();
    CHECK(command(KSPCORE_CMD_CREW_HIRE, hired, 0) == 1);
    CHECK(status().funds == before.funds - cost4);
    CHECK(command(KSPCORE_CMD_CREW_DISMISS, "Bill Kerman", 0) == 1);
    before = status();
    CHECK(kspcore_game_save(sim, SAVE, "persistent") == 1);
    reload();
    printf("saved funds %.3f sci %.3f rep %.4f; loaded %.3f %.3f %.4f\n", before.funds, before.science, before.reputation,
           status().funds, status().science, status().reputation);
    CHECK(status().funds == before.funds && status().science == before.science && status().reputation == before.reputation);
    CHECK(facility("MissionControl")->level == 2 && facility("ResearchAndDevelopment")->level == 0);
    CHECK(strategy("OutsourcedResearchCfg")->active && strategy("OutsourcedResearchCfg")->factor == 0.1f);
    CHECK(crew(hired) != NULL && crew(hired)->list == KSPCORE_CREW_AVAILABLE);
    CHECK(crew("Bill Kerman") == NULL || crew("Bill Kerman")->list == KSPCORE_CREW_APPLICANTS);
    v = kspcore_sc_contracts(sim, KSPCORE_MC_ACTIVE, 0);
    CHECK(v->count == 2);
    CHECK(strcmp(v->rows[0].guid, accepted[0]) == 0 || strcmp(v->rows[1].guid, accepted[0]) == 0);
    CHECK(strcmp(v->rows[0].guid, accepted[1]) == 0 || strcmp(v->rows[1].guid, accepted[1]) == 0);
    /* progression contracts cannot be cancelled */
    for (i = 0; i < v->count; ++i) CHECK(!v->rows[i].can_cancel);
    CHECK(command(KSPCORE_CMD_CONTRACT_CANCEL, accepted[0], 0) == 0);
}

/* leaving by the main menu writes what the space center's modules hold (KSCPauseMenu.cs:325: Updated() before the save) */
static void exit_saves(void) {
    const double cost = kspcore_sc_astronauts(sim)->hire_cost;
    const kspcore_crew_view* c = kspcore_sc_astronauts(sim);
    kspcore_sc_status before = status();
    uint32_t i;
    hired[0] = 0;
    for (i = 0; i < c->count && hired[0] == 0; ++i)
        if (c->rows[i].list == KSPCORE_CREW_APPLICANTS) snprintf(hired, sizeof hired, "%s", c->rows[i].name);
    CHECK(hired[0] != 0 && cost > 0 && command(KSPCORE_CMD_CREW_HIRE, hired, 0) == 1);
    CHECK(status().funds == before.funds - cost);
    before = status();
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_MAINMENU) == 1);
    CHECK(kspcore_game_load(sim, SAVE, "persistent") == 1);
    go(SCENE_SPACECENTER);
    printf("left by the main menu with funds %.3f; loaded %.3f\n", before.funds, status().funds);
    CHECK(status().funds == before.funds && status().science == before.science);
    CHECK(crew(hired) != NULL && crew(hired)->list == KSPCORE_CREW_AVAILABLE);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(argc >= 6);
    load_expected(argv[5]);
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
    CHECK(kspcore_sc_get_status(sim) == NULL); /* no game */

    CHECK(kspcore_game_new(sim, 1, SAVE) == 1);
    prefab();
    CHECK(kspcore_sc_get_status(sim) == NULL); /* no space center scene */
    go(SCENE_SPACECENTER);
    frames(1500); /* 30 s: the contract system offers its first contracts */
    CHECK(kspcore_game_save(sim, SAVE, "persistent") == 1);
    read_save(base_save, sizeof base_save);

    puts("saved");
    rnd_screen();
    astronaut_complex();
    decline_and_cancel();
    mission_control();
    administration();
    facilities();
    persistence();
    exit_saves();

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.space_center: ok\n");
    return 0;
}
