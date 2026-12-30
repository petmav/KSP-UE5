/*
 * WP-58a: the debug console and the Alt+F12 cheats (kspcore_debug.h) through the pure-C ABI: the command list, the cheat switches in a
 * hosted flight (fuel, electricity, crash damage), set orbit, rendezvous, set position, hack gravity, the read-only figures, and the
 * career cheats through a save and a load.
 *
 * This program checks what it can tell by itself (on / off differences, refusals). The numbers it reads (positions, speeds, masses, the
 * career save) go to <work>/facts.tsv and are checked by core/tools/wp58a/check_debug.py, written from the C# and the game's cfgs.
 *
 *   capi_debug <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <work_dir>
 * SYNTHETIC: the facility costs, reputation curves and kerbal names of the career part are not KSP's (the game data does not hold them).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "capi_followups_common.h"
#include "capi_craft.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_space_center.h"

static FILE* facts;
static const char* answer;

/* runs a console line and demands the status */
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

static void fact(const char* key, const char* value) { fprintf(facts, "%s\t%s\n", key, value); }
static void fact_d(const char* key, double v) { fprintf(facts, "%s\t%.17g\n", key, v); }
static void fact_text(const char* key, const char* text) {
    /* one line per output line */
    const char* p = text;
    while (*p != '\0') {
        const char* e = strchr(p, '\n');
        const int n = e != NULL ? (int)(e - p) : (int)strlen(p);
        fprintf(facts, "%s\t%.*s\n", key, n, p);
        p += n + (e != NULL);
    }
}

/* the sum of one resource over every part of the active vessel */
static double resource_sum(const char* name, int capacity) {
    const kspcore_vessel_state* v = active();
    double sum = 0.0;
    uint32_t i;
    for (i = 0; i < v->part_count; ++i) {
        kspcore_part_resource r[8];
        size_t n, k;
        memset(r, 0, sizeof r);
        n = kspcore_part_resources(sim, snap()->parts[v->first_part + i].id, r, 8);
        for (k = 0; k < n && k < 8; ++k)
            if (strcmp(r[k].name, name) == 0) sum += capacity ? r[k].max_amount : r[k].amount;
    }
    return sum;
}
static double resource(const char* name) { return resource_sum(name, 0); }

static const kspcore_body_state* body(const char* name) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->body_count; ++i)
        if (strcmp(s->bodies[i].name, name) == 0) return &s->bodies[i];
    CHECK(0 && "no such body");
    return NULL;
}

/* name, body, sma, ecc, inc, lan, lpe, mna, epoch, ut, position relative to the body */
static void dump_orbit(const char* name, const char* body_name, const double* el, double epoch) {
    const kspcore_vessel_state* v = active();
    const kspcore_body_state* b = body(body_name);
    fprintf(facts, "orbit\t%s\t%s\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\n", name, body_name, el[0], el[1], el[2],
            el[3], el[4], el[5], epoch, snap()->frame.ut, v->com[0] - b->position[0], v->com[1] - b->position[1], v->com[2] - b->position[2]);
}

static void set_orbit(const char* name, const char* body_name, const double* el) {
    char line[256];
    const double epoch = snap()->frame.ut;
    int i;
    snprintf(line, sizeof line, "/setorbit %s %.17g %.17g %.17g %.17g %.17g %.17g", body_name, el[0], el[1], el[2], el[3], el[4], el[5]);
    OK(line);
    for (i = 0; i < 4; ++i) {
        frames(i == 0 ? 1 : 100);
        dump_orbit(name, body_name, el, epoch);
    }
    CHECK(active()->situation == 32 /* ORBITING */);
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
    char path[1024], line[512];
    const char* craft;
    double fuel0, solid0, charge0, v0, dv_full, dv_half;
    uint32_t parts_before;
    size_t n_commands, i;
    static kspcore_console_command commands[64];

    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft work_dir\n", argv[0]);
        return 2;
    }
    craft = argv[5];
    snprintf(path, sizeof path, "%s/facts.tsv", argv[6]);
    facts = fopen(path, "w");
    CHECK(facts != NULL);
    start_game(argc, argv, "dbg58a");

    /* ---- the command list, help, unknown commands, no flight --------------------------------------------------------------- */
    n_commands = kspcore_console_commands(sim, commands, 64);
    CHECK(n_commands > 20 && n_commands < 64);
    for (i = 0; i < n_commands; ++i) fprintf(facts, "command\t%s\t%s\n", commands[i].name, commands[i].help);
    fact_text("help", OK("/help"));
    fact_text("help_funds", OK("help /funds"));
    fact_text("help_similar", OK("/help orbit"));
    fact_text("unknown", console(KSPCORE_CONSOLE_UNKNOWN, "/nosuchthing 1"));
    CHECK(kspcore_cheats(sim) == 0);
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/setorbit Mun 250000 0 0 0 0 0");
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/funds 5");
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/vesselmass");
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/deltav");

    /* ---- the pad ------------------------------------------------------------------------------------------------------------- */
    n_seen = 0;
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(150);
    fact_text("vesselmass", OK("/vesselmass"));
    fact_text("info", OK("/info"));
    fact_text("flightinfo", OK("/flightinfo"));
    fact_text("deltav", OK("/deltav"));
    fact_text("thermal", OK("/thermal"));
    fact_text("aero", OK("/aero"));
    fact_text("time", OK("/time"));
    fact_text("comment", OK("/comment KSP is great!"));
    fact_text("vessels", OK("/vessels"));
    CHECK(strstr(OK("/waypoint"), "Added waypoint") != NULL); /* tags the current position; the scenario runs in flight since WP-46b */
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/stacktrace");
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/maxtech");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/cheat nosuch");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/cheat infinitepropellant maybe");
    OK("/settingssave");
    OK("/settingsload");

    /* ---- infinite propellant and electricity: engines at full throttle with the switches on, then off --------------------- */
    OK("/cheat infinitepropellant on");
    OK("/cheat infiniteelectricity on");
    CHECK(kspcore_cheats(sim) == (KSPCORE_CHEAT_INFINITE_PROPELLANT | KSPCORE_CHEAT_INFINITE_ELECTRICITY));
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    command(KSPCORE_CMD_STAGE, 0, 0, 0.0, 0.0, NULL);
    fuel0 = resource("LiquidFuel");
    solid0 = resource("SolidFuel");
    charge0 = resource("ElectricCharge");
    v0 = active()->altitude;
    frames(200);
    CHECK(active()->altitude > v0 + 5.0); /* it flies */
    CHECK(resource("LiquidFuel") == fuel0 && resource("SolidFuel") == solid0);
    /* Part.cs:6486 frees requests (demand > 0) only: what the engines' alternators give is still stored (WP-28c), up to the batteries' capacity */
    printf("electric charge %.17g -> %.17g of %.17g\n", charge0, resource("ElectricCharge"), resource_sum("ElectricCharge", 1));
    CHECK(charge0 < resource_sum("ElectricCharge", 1));
    CHECK(resource("ElectricCharge") == resource_sum("ElectricCharge", 1));
    fact_text("cheats_on", OK("/cheat"));
    OK("/cheat infinitepropellant off");
    OK("/cheat infiniteelectricity");
    CHECK(kspcore_cheats(sim) == 0);
    frames(100);
    CHECK(resource("LiquidFuel") < fuel0 - 1.0);
    CHECK(resource("ElectricCharge") != charge0 || charge0 == 0.0);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, 0.0, NULL);

    /* ---- set orbit --------------------------------------------------------------------------------------------------------- */
    console(KSPCORE_CONSOLE_BAD_ARGS, "/setorbit Kerbin 900000");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/setorbit Vulcan 900000 0 0 0 0 0");
    console(KSPCORE_CONSOLE_REFUSED, "/setorbit Kerbin 650000 0 0 0 0 0"); /* below the atmosphere's edge x 1.025 */
    fact_text("refused_low", answer);
    console(KSPCORE_CONSOLE_REFUSED, "/setorbit Kerbin 900000 -0.1 0 0 0 0");
    console(KSPCORE_CONSOLE_REFUSED, "/setorbit Kerbin 900000 0 181 0 0 0");
    {
        const double kerbin[6] = {900000.0, 0.05, 10.0, 20.0, 30.0, 0.5};
        const double mun[6] = {260000.0, 0.02, 45.0, 100.0, 200.0, 2.0};
        set_orbit("mun", "Mun", mun);
        set_orbit("kerbin", "Kerbin", kerbin);
    }

    /* ---- rendezvous and target: a dropped stage is the second vessel ------------------------------------------------------ */
    for (i = 0; i < 4 && craft_in(snap()) < 2; ++i) {
        command(KSPCORE_CMD_STAGE, 0, 0, 0.0, 0.0, NULL);
        frames(120);
    }
    CHECK(craft_in(snap()) >= 2);
    fact_text("vessels_orbit", OK("/vessels"));
    console(KSPCORE_CONSOLE_REFUSED, "/rendezvous 0 0 0 0 0 0 0"); /* self */
    console(KSPCORE_CONSOLE_BAD_ARGS, "/rendezvous 1 0 0");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/rendezvous 99 0 0 0 0 0 0");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/targetv x");
    console(KSPCORE_CONSOLE_REFUSED, "/setrendezvous 0");
    {
        const int32_t mine = snap()->frame.active_vessel_id;
        const char* sets[2] = {"/rendezvous 1 0 200 0 0 0 0", "/setrendezvous 1 120"};
        const double want[2] = {200.0, 120.0};
        for (i = 0; i < 2; ++i) {
            uint32_t k;
            double best = -1.0;
            OK(sets[i]);
            frames(1);
            CHECK(snap()->frame.active_vessel_id == mine);
            for (k = 0; k < snap()->vessel_count; ++k) {
                const kspcore_vessel_state* v = &snap()->vessels[k];
                const double d = dist3(v->com, active()->com);
                if (v->id != mine && (best < 0.0 || fabs(d - want[i]) < fabs(best - want[i]))) best = d;
            }
            fprintf(facts, "rendezvous\t%.17g\t%.17g\n", want[i], best);
        }
        fact_text("targetv", OK("/targetv 1"));
    }

    /* ---- set position, hack gravity ------------------------------------------------------------------------------------------ */
    console(KSPCORE_CONSOLE_REFUSED, "/setposition Kerbin 0 -160 1"); /* under the suggested altitude */
    fact_text("refused_alt", answer);
    console(KSPCORE_CONSOLE_REFUSED, "/setposition Kerbin 91 0 20000");
    console(KSPCORE_CONSOLE_BAD_ARGS, "/setposition Kerbin 0");
    for (i = 0; i < 2; ++i) {
        double before, fixed[3];
        if (i == 1) OK("/hackgravity 0.5");
        OK("/setposition Kerbin 0 -70 20000 asl");
        frames(3);
        body_fixed(active()->com, fixed);
        fprintf(facts, "position\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\n", 0.0, -70.0, 20000.0, fixed[0], fixed[1], fixed[2]);
        frames(100);
        before = active()->vertical_speed;
        frames(50);
        if (i == 0) dv_full = active()->vertical_speed - before;
        else dv_half = active()->vertical_speed - before;
    }
    fact_d("fall_full", dv_full);
    fact_d("fall_half", dv_half);
    fact_text("hackgravity", OK("/hackgravity"));
    OK("/hackgravity off");

    /* ---- no crash damage (with unbreakable joints): a fall onto the land west of the KSC with the switches on, then off ------ */
    /* not over the sea: PartBuoyancy.cs:480 does not ask the switch */
    OK("/cheat nocrashdamage on");
    OK("/cheat unbreakablejoints on");
    parts_before = active()->part_count;
    OK("/setposition Kerbin -0.1 -74.9 300");
    frames(1);
    v0 = active()->altitude;
    frames(900);
    printf("cheats on: parts %u of %u, altitude %.1f from %.1f, vertical speed %.2f\n", active()->part_count, parts_before, active()->altitude, v0,
           active()->vertical_speed);
    CHECK(active()->part_count == parts_before);
    CHECK(active()->altitude < v0 - 200.0); /* it reached the ground */
    OK("/cheat nocrashdamage off");
    OK("/cheat unbreakablejoints off");
    OK("/setposition Kerbin -0.1 -75.0 600");
    frames(900);
    {
        const kspcore_vessel_state* v = vessel(snap()->frame.active_vessel_id);
        printf("cheats off: parts %u of %u\n", v != NULL ? v->part_count : 0u, parts_before);
        CHECK(v == NULL || v->part_count < parts_before);
    }
    kspcore_sim_destroy(sim);

    /* ---- a flight left while the placed vessel is still held (WP-UE-72) ----------------------------------------------------------- */
    /* FlightGlobals.overrideOrbit holds it for two seconds; the next flight of the process has a FlightGlobals of its own */
    for (i = 0; i < 2; ++i) {
        sim = kspcore_sim_create();
        CHECK(sim != NULL);
        save_folder = i == 0 ? "dbg58aleft" : "dbg58aafter";
        CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
        n_seen = 0;
        CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
        enter_flight();
        frames(150);
        if (i == 0) {
            OK("/setposition Kerbin -0.1 -75.0 600");
            frames(1);
        } else {
            CHECK((active()->flags & KSPCORE_VESSEL_PACKED) == 0);
            command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
            command(KSPCORE_CMD_STAGE, 0, 0, 0.0, 0.0, NULL);
            v0 = active()->altitude;
            frames(200);
            printf("after a held flight: altitude %.1f from %.1f\n", active()->altitude, v0);
            CHECK(active()->altitude > v0 + 5.0);
        }
        kspcore_sim_destroy(sim);
    }

    /* ---- the career cheats, through a save and a load ------------------------------------------------------------------------ */
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    save_folder = "dbg58acareer";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
    prefab();
    go(KSPCORE_SCENE_SPACECENTER);
    fact_text("funds_set", OK("/funds 500000"));
    fact_text("funds_add", OK("/addfunds 1000"));
    console(KSPCORE_CONSOLE_BAD_ARGS, "/funds lots");
    fact_text("science_set", OK("/science 2500"));
    fact_text("science_add", OK("/addscience -100"));
    fact_text("rep_set", OK("/reputation 100"));
    fact_text("rep_add", OK("/addreputation 50"));
    OK("/maxtech");
    OK("/maxfacilities");
    OK("/maxxp");
    OK("/earlyprogress");
    fact_text("waypoint", console(KSPCORE_CONSOLE_UNAVAILABLE, "/waypoint Kerbin 1 2 x"));
    console(KSPCORE_CONSOLE_UNAVAILABLE, "/setorbit Mun 250000 0 0 0 0 0");
    CHECK(kspcore_game_save(sim, save_folder, "cheated") == 1);
    go(2 /* MAINMENU */);
    CHECK(kspcore_game_load(sim, save_folder, "cheated") == 1);
    prefab();
    go(KSPCORE_SCENE_SPACECENTER);
    CHECK(kspcore_game_save(sim, save_folder, "reloaded") == 1);
    fact_text("after_load", OK("/addfunds 0"));
    fact_text("after_load", OK("/addscience 0"));
    fact_text("after_load", OK("/addreputation 0"));
    OK("/maxprogress");
    CHECK(kspcore_game_save(sim, save_folder, "maxed") == 1);
    OK("/b4d455");
    CHECK(kspcore_game_save(sim, save_folder, "badass") == 1);
    snprintf(line, sizeof line, "%s/%s", saves_dir, save_folder);
    fact("career_dir", line);

    fclose(facts);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.debug ok\n");
    return 0;
}
