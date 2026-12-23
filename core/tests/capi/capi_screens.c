/*
 * WP-58b through the pure-C ABI: the career console commands in a hosted flight (over a quicksave and the way back to the space center),
 * the contract, kerbal, physics and database screens, and the rows a debug window reads. The figures go to <work>/facts.tsv and are
 * checked, with the saves, by core/tools/wp58b/check_screens.py, written from the C# and the game's own data.
 *
 *   capi_screens <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <work_dir>
 * SYNTHETIC: the facility costs, reputation curves and kerbal names (the game data does not hold them).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "capi_followups_common.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_space_center.h"

static FILE* facts;
static const char* answer;

static const char* console_at(int line_no, int want, const char* line) {
    const char* text = NULL;
    const int got = kspcore_console_execute(sim, line, &text);
    if (got != want) {
        printf("FAIL line %d: \"%s\" gave %d, wanted %d:\n%s\n(last error: %s)\n", line_no, line, got, want, text ? text : "", kspcore_last_error());
        kspcore_game_shutdown();
        exit(1);
    }
    answer = text;
    return text;
}
#define console(want, line) console_at(__LINE__, want, line)
#define OK(line) console_at(__LINE__, KSPCORE_CONSOLE_OK, line)

static void fact_text(const char* key, const char* text) {
    const char* p = text;
    while (*p != '\0') {
        const char* e = strchr(p, '\n');
        const int n = e != NULL ? (int)(e - p) : (int)strlen(p);
        fprintf(facts, "%s\t%.*s\n", key, n, p);
        p += n + (e != NULL);
    }
}

static kspcore_debug_value values[128];
static const kspcore_debug_value* value_of(const char* group, const char* name) {
    const size_t n = kspcore_debug_values(sim, values, 128);
    size_t i;
    CHECK(n > 0 && n <= 128);
    for (i = 0; i < n; ++i)
        if (strcmp(values[i].group, group) == 0 && strcmp(values[i].name, name) == 0) return &values[i];
    CHECK(0 && "no such value");
    return NULL;
}

static kspcore_debug_contract contracts[256];
static size_t read_contracts(void) {
    const size_t n = kspcore_debug_contracts(sim, contracts, 256);
    CHECK(n <= 256);
    return n;
}
static kspcore_debug_kerbal kerbals[256];
static const kspcore_debug_kerbal* kerbal(const char* name) {
    const size_t n = kspcore_debug_kerbals(sim, kerbals, 256);
    size_t i;
    CHECK(n <= 256);
    for (i = 0; i < n; ++i)
        if (strcmp(kerbals[i].name, name) == 0) return &kerbals[i];
    return NULL;
}

/* the fall from 1 km over the sea: the speed after 6 s */
static double fall_speed(void) {
    OK("/setposition Kerbin 0 -70 1000 asl");
    frames(300);
    return active()->vertical_speed;
}

/* ---- synthetic prefab data of the career part (the shape of capi_space_center's) --------------------------------------------- */

static void prefab(void) {
    static char text[16384];
    static const char* tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    static const char* facility[4] = {"Administration", "AstronautComplex", "MissionControl", "ResearchAndDevelopment"};
    size_t at = 0;
    int g, i;
    at += (size_t)snprintf(text + at, sizeof text - at, "CREW_NAMES\n{\n lastName = Testman\n");
    for (g = 0; g < 4; ++g) {
        at += (size_t)snprintf(text + at, sizeof text - at, " %s\n {\n", tables[g]);
        for (i = 0; i < 40; ++i) at += (size_t)snprintf(text + at, sizeof text - at, "  Element = Syn%c%c%c\n", "MFST"[g], 'a' + i / 26, 'a' + i % 26);
        at += (size_t)snprintf(text + at, sizeof text - at, " }\n");
    }
    at += (size_t)snprintf(text + at, sizeof text - at, "}\nREPUTATION_CURVES\n{\n addition\n {\n  key = 0 1\n }\n subtraction\n {\n  key = 0 1\n }\n}\n");
    for (g = 0; g < 4; ++g)
        at += (size_t)snprintf(text + at, sizeof text - at,
                               "FACILITY\n{\n id = SpaceCenter/%s\n LEVEL\n {\n  cost = 0\n }\n LEVEL\n {\n  cost = 1000\n }\n LEVEL\n {\n  cost = 3000\n }\n}\n",
                               facility[g]);
    CHECK(at < sizeof text);
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);
}

static void go(int scene) {
    CHECK(kspcore_game_load_scene(sim, scene) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    frames(5);
}

int main(int argc, char** argv) {
    char line[512];
    const char* craft;
    double drag_on, drag_off;
    size_t n, i, before;
    static const char* const bodies[] = {"Moho", "Eve", "Gilly", "Kerbin", "Mun", "Minmus", "Duna", "Ike", "Dres", "Jool", "Laythe", "Vall", "Tylo", "Bop", "Pol", "Eeloo"};

    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft work_dir\n", argv[0]);
        return 2;
    }
    craft = argv[5];
    snprintf(line, sizeof line, "%s/facts.tsv", argv[6]);
    facts = fopen(line, "w");
    CHECK(facts != NULL);
    start_game(argc, argv, "dbg58bsandbox");
    kspcore_sim_destroy(sim);

    /* ---- a career, flown ---------------------------------------------------------------------------------------------------- */
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    save_folder = "dbg58bcareer";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
    prefab();
    go(KSPCORE_SCENE_SPACECENTER);
    OK("/funds 500000");
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(150);

    /* physics globals: the values, a change that reaches the flight, reset */
    CHECK(value_of("physics", "DragMultiplier")->value == value_of("physics", "DragMultiplier")->original);
    fprintf(facts, "drag\t%.9g\n", value_of("physics", "DragMultiplier")->value);
    fprintf(facts, "lift\t%.9g\n", value_of("physics", "LiftMultiplier")->value);
    /* the falls move the vessel into the air, where the flight cannot be left or saved: quickload puts it back */
    CHECK(kspcore_game_quicksave(sim) == 1);
    drag_on = fall_speed();
    OK("/physics set ApplyDrag off");
    CHECK(value_of("physics", "ApplyDrag")->value == 0.0 && value_of("physics", "ApplyDrag")->original == 1.0);
    drag_off = fall_speed();
    fprintf(facts, "fall\t%.17g\t%.17g\n", drag_on, drag_off);
    CHECK(kspcore_debug_set_value(sim, "physics", "DragMultiplier", 4.0) == KSPCORE_CONSOLE_OK);
    CHECK(value_of("physics", "DragMultiplier")->value == 4.0);
    CHECK(kspcore_debug_set_value(sim, "physics", "NoSuchThing", 1.0) == KSPCORE_CONSOLE_BAD_ARGS);
    console(KSPCORE_CONSOLE_BAD_ARGS, "/physics set ApplyDrag 3");
    fact_text("physics", OK("/physics"));
    OK("/physics reset");
    CHECK(value_of("physics", "ApplyDrag")->value == 1.0 && value_of("physics", "DragMultiplier")->value == value_of("physics", "DragMultiplier")->original);

    CHECK(kspcore_game_quickload(sim) == 1);
    enter_flight();
    frames(150);

    /* the career commands in flight */
    fact_text("flight_funds", OK("/funds 640000"));
    fact_text("flight_addfunds", OK("/addfunds 1234"));
    fact_text("flight_science", OK("/science 800"));
    OK("/addscience 25");
    OK("/reputation 100");
    OK("/addreputation 50");
    fact_text("waypoint", OK("/waypoint Kerbin 12.5 -40.25 My Camp"));
    fact_text("ksc", OK("/ksc"));
    OK("/waypoint");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/waypoint Vulcan 1 2 x");

    /* set orbit's lower limit on every body with a surface: what the refusal says */
    for (i = 0; i < sizeof bodies / sizeof bodies[0]; ++i) {
        snprintf(line, sizeof line, "/setorbit %s 1 0 0 0 0 0", bodies[i]);
        { /* the autoLOC text ends in a newline: one fact per body */
            char flat[512];
            char* c;
            snprintf(flat, sizeof flat, "%s", console(KSPCORE_CONSOLE_REFUSED, line));
            for (c = flat; *c != '\0'; ++c)
                if (*c == '\n' || *c == '\r') *c = ' ';
            fprintf(facts, "limit\t%s\t%s\n", bodies[i], flat);
        }
    }
    console(KSPCORE_CONSOLE_REFUSED, "/setorbit Mun 212000 0 0 0 0 0"); /* 210,000 x 1.025 = 215,250 */

    /* contracts */
    fact_text("types", OK("/contract types"));
    OK("/contract clearcurrent");
    CHECK(read_contracts() == 0);
    OK("/contract add ExplorationContract trivial");
    OK("/contract add ExplorationContract significant");
    n = read_contracts();
    CHECK(n == 2 && contracts[0].state == 1 && contracts[1].state == 1); /* the type may choose its own prestige (ExplorationContract) */
    CHECK(strcmp(contracts[0].type, "ExplorationContract") == 0 && contracts[0].title[0] != '\0');
    console(KSPCORE_CONSOLE_BAD_ARGS, "/contract add NoSuchContract");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/contract accept 7");
    console(KSPCORE_CONSOLE_REFUSED, "/contract complete 0"); /* only an active one */
    OK("/contract accept 0");
    OK("/contract accept 1");
    read_contracts();
    CHECK(contracts[0].state == 5 && contracts[1].state == 5);
    OK("/contract complete 0");
    frames(150);
    n = read_contracts();
    for (i = 0, before = 0; i < n; ++i)
        if (contracts[i].finished != 0 && contracts[i].state == 6) ++before;
    CHECK(before >= 1);
    fact_text("contracts", OK("/contracts"));
    OK("/contract resetweights");

    /* kerbals */
    OK("/kerbal create Testra gender=female class=engineer level=3 courage=0.25 stupidity=0.75 veteran");
    console(KSPCORE_CONSOLE_REFUSED, "/kerbal create Delme class=pilot level=0"); /* four initial crew and Testra: the level 1 complex is full */
    OK("/maxfacilities");
    OK("/kerbal create Delme class=pilot level=0");
    console(KSPCORE_CONSOLE_REFUSED, "/kerbal create Testra");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/kerbal create Bob level=9");
    console(KSPCORE_CONSOLE_REFUSED, "/kerbal respawn Testra");
    OK("/kerbal edit Testra courage=0.5 badass=on class=scientist");
    {
        const kspcore_debug_kerbal* k = kerbal("Testra Kerman");
        CHECK(k != NULL && k->level == 3 && k->gender == 1 && k->status == 0 && strcmp(k->trait, "Scientist") == 0 && k->courage == 0.5);
    }
    CHECK(kerbal("Delme Kerman") != NULL);
    OK("/kerbal remove Delme");
    CHECK(kerbal("Delme Kerman") == NULL);
    OK("/kerbal create"); /* drawn as the screen draws it */
    fact_text("kerbals", OK("/kerbals"));

    /* the switches as rows */
    CHECK(value_of("cheat", "infinitepropellant")->value == 0.0);
    CHECK(kspcore_debug_set_value(sim, "cheat", "infinitepropellant", 1.0) == KSPCORE_CONSOLE_OK);
    CHECK(value_of("cheat", "infinitepropellant")->value == 1.0 && kspcore_cheats(sim) == KSPCORE_CHEAT_INFINITE_PROPELLANT);
    CHECK(kspcore_debug_set_value(sim, "cheat", "infinitepropellant", 0.0) == KSPCORE_CONSOLE_OK && kspcore_cheats(sim) == 0);
    CHECK(kspcore_debug_set_value(sim, "gravity", "factor", 0.5) == KSPCORE_CONSOLE_OK);
    CHECK(value_of("gravity", "hack")->value == 1.0 && value_of("gravity", "factor")->value == 0.5);
    CHECK(kspcore_debug_set_value(sim, "gravity", "hack", 0.0) == KSPCORE_CONSOLE_OK && value_of("gravity", "factor")->value == 1.0);

    fact_text("database", OK("/database"));

    /* quicksave, and back to the space center */
    OK("/addfunds 0");
    fact_text("before_quicksave", answer);
    OK("/addreputation 0");
    fact_text("reputation", answer);
    CHECK(kspcore_game_quicksave(sim) == 1);
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    go(KSPCORE_SCENE_SPACECENTER);
    fact_text("center_funds", OK("/addfunds 0"));
    fact_text("center_science", OK("/addscience 0"));
    CHECK(kerbal("Testra Kerman") != NULL);
    CHECK(read_contracts() >= 2);
    CHECK(kspcore_game_save(sim, save_folder, "center") == 1);
    fprintf(facts, "career_dir\t%s/%s\n", saves_dir, save_folder);

    fclose(facts);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.screens ok\n");
    return 0;
}
