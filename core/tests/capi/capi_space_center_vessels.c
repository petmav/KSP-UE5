/*
 * WP-FIX-12: the game's vessels at the space center, through the C ABI. KSP loads them there (SpaceCenterMain.cs:22 game.Load), so what
 * the contracts and the progress tree ask of ProtoVessel.vesselRef and FlightGlobals.Vessels has an answer.
 *
 * The save is made by core and edited: Kerbal 1 on the pad, copies of it landed on the Mun with a crew, in orbit (a station, a piece of
 * debris), leaving the Mun's sphere of influence and falling onto the Mun, and an asteroid of the physprofile save. Then:
 *   flag     a career with a crew landed on the Mun and that landing done: a Trivial PlantFlag contract is generated and names the Mun
 *            (ProgressUtilities.cs:242 reads vesselRef.mainBody of every crewed craft)
 *   counts   Mun and Minmus have their flags; the crew on the Mun takes the Mun off the list (PlantFlag.cs:92), so only Minmus is offered
 *   vessels  all craft are there with their situations, orbits run on (the change of the sphere of influence, the fall), what a save
 *            keeps and what it drops; positions and elements go to files for tools/wpfix12/check_vessels.py
 *   ways     space center to flight, tracking station, editor, menu and back; a recovered craft; a game loaded at the space center
 *
 *   capi_space_center_vessels <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <asteroid_save> <out_dir>
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_space_center.h"
#include "kspcore/kspcore_tracking.h"
#include "capi_craft.h"

#define SUN 0
#define KERBIN 1
#define MUN 2
#define MINMUS 3
#define MUN_RADIUS 200000.0
#define MUN_SOI 2429559.11656475 /* harness/golden/body_catalog/body_catalog.json */

enum { LANDER, FALLER, STATION, DEBRIS, LEAVER, COPIES };
static const struct {
    const char *name, *type, *crew;
    unsigned id;
} copies[COPIES] = {{"Mun Base Camp", "Lander", "Bill Kerman", 700001u},
                    {"Faller", "Ship", "Bob Kerman", 700005u},
                    {"Quiet Station", "Station", NULL, 700002u},
                    {"Quiet Station Debris", "Debris", NULL, 700003u},
                    {"Leaver", "Probe", NULL, 700004u}};
static uint32_t pad_id, rock_id;
static double ut0;
static const char* out_dir;
static int coroutines_threw; /* a coroutine that throws ends: without this check the contracts would only stop coming */

static void on_log(int level, const char* message, void* user) {
    (void)user;
    if (strstr(message, "Coroutine threw") != NULL) ++coroutines_threw;
    if (level == 2 && getenv("KSP_TEST_LOG") != NULL) printf("  log: %s\n", message);
    if (strstr(message, "Coroutine threw") != NULL) printf("  %s\n", message);
}

/* ---- the save --------------------------------------------------------------------------------------------------------------------- */

/* `crew` (may be NULL: nobody aboard) takes the place of the kerbal in the pod */
static void copy_node(const kspcore_confignode* from, kspcore_confignode* to, int change_crew, const char* crew,
                      kspcore_confignode* modules) {
    int i;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i) {
        const char* name = kspcore_confignode_value_name(from, i);
        const int seat = change_crew && strcmp(name, "crew") == 0;
        if (!seat || crew != NULL) kspcore_confignode_add_value(to, name, seat ? crew : kspcore_confignode_value_at(from, i));
    }
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        /* the asteroid's save knows fewer vessel modules than this game: it gets the pad craft's node */
        if (modules != NULL && strcmp(kspcore_confignode_name(c), "VESSELMODULES") == 0) c = modules;
        /* the asteroid's copy (the one without change_crew) takes no CometVessel: CometVessel.cs:126, a VesselModule that is always active
         * (VesselModule.cs:44), removes itself from a vessel without a comet part, so no save of the game has one on an asteroid */
        if (!change_crew && strcmp(kspcore_confignode_name(c), "CometVessel") == 0) continue;
        copy_node(c, kspcore_confignode_add_node(to, kspcore_confignode_name(c)), change_crew, crew, NULL);
    }
}

static void put(kspcore_confignode* n, const char* name, const char* value) {
    if (kspcore_confignode_get_value(n, name, 0) == NULL)
        kspcore_confignode_add_value(n, name, value);
    else
        set_value(n, name, value);
}

static void put_number(kspcore_confignode* n, const char* name, double value) {
    char text[64];
    snprintf(text, sizeof text, "%.17g", value);
    put(n, name, text);
}

static kspcore_confignode* node(kspcore_confignode* n, const char* name) {
    kspcore_confignode* c = kspcore_confignode_get_node(n, name, 0);
    return c != NULL ? c : kspcore_confignode_add_node(n, name);
}

static kspcore_confignode* scenario(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* game = child(root, "GAME", 0);
    kspcore_confignode* s;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), name) == 0) return s;
    CHECK(!"the scenario is in the save");
    return NULL;
}

static kspcore_confignode* kerbal(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* roster = child(child(root, "GAME", 0), "ROSTER", 0);
    kspcore_confignode* k;
    int i;
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), name) == 0) return k;
    CHECK(!"the kerbal is in the roster");
    return NULL;
}

/* progress `what` of body `body`: how = "completed", "completedManned" (ProgressNode.cs:116 Save) */
static void progress(kspcore_confignode* root, const char* body, const char* what, const char* how) {
    kspcore_confignode* tree = node(scenario(root, "ProgressTracking"), "Progress");
    kspcore_confignode* n = tree;
    if (body != NULL) {
        n = node(tree, body);
        put(n, "reached", "1");
    }
    put(node(n, what), how, "1");
}

static void orbit(kspcore_confignode* v, int ref, double sma, double ecc, double inc, double lpe, double lan, double mna) {
    kspcore_confignode* o = child(v, "ORBIT", 0);
    put_number(o, "SMA", sma);
    put_number(o, "ECC", ecc);
    put_number(o, "INC", inc);
    put_number(o, "LPE", lpe);
    put_number(o, "LAN", lan);
    put_number(o, "MNA", mna);
    put_number(o, "EPH", ut0);
    put_number(o, "REF", ref);
}

static void situation(kspcore_confignode* v, const char* sit, int landed) {
    put(v, "sit", sit);
    put(v, "landed", landed ? "True" : "False");
    put(v, "splashed", "False");
    put(v, "landedAt", "");
    put(v, "displaylandedAt", "");
}

/* the mean anomaly at which an orbit of these elements passes radius `r`, going up or down */
static double anomaly(double r, double sma, double ecc, int down) {
    double m;
    if (ecc < 1.0) {
        const double e = acos((1.0 - r / sma) / ecc);
        m = e - ecc * sin(e);
    } else {
        const double h = acosh((1.0 - r / sma) / ecc);
        m = ecc * sinh(h) - h;
    }
    return down ? -m : m;
}

static void make_base(const char* craft, const char* asteroid_save) {
    kspcore_confignode *root, *state, *pad, *rocks, *rock, *weights;
    int i;
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(10);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    CHECK(kspcore_game_quicksave(sim) == 1);
    pad_id = (uint32_t)active()->id;
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);

    { /* the fleet is addressed by its place in FLIGHTSTATE: without what ScenarioDiscoverableObjects spawned on the pad */
        char path[1024];
        snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save_folder);
        CHECK(drop_space_objects(path));
    }
    root = load_save("quicksave");
    state = flight_state(root);
    ut0 = number(state, "UT");
    pad = vessel_node(root, (int32_t)pad_id, NULL);
    CHECK(pad != NULL);
    for (i = 0; i < COPIES; ++i) copy_node(pad, kspcore_confignode_add_node(state, "VESSEL"), 1, copies[i].crew, NULL);
    for (i = 0; i < COPIES; ++i) {
        kspcore_confignode* v = kspcore_confignode_get_node(state, "VESSEL", i + 1);
        kspcore_confignode* part;
        char text[64];
        int k;
        for (k = 0; (part = kspcore_confignode_get_node(v, "PART", k)) != NULL; ++k) {
            put_number(part, "persistentId", 710000000.0 + 1000.0 * i + k);
            put_number(part, "uid", 720000000.0 + 1000.0 * i + k);
        }
        snprintf(text, sizeof text, "%u", copies[i].id);
        put(v, "persistentId", text);
        snprintf(text, sizeof text, "1200000000000000000000000%07u", copies[i].id);
        put(v, "pid", text);
        put(v, "name", copies[i].name);
        put(v, "type", copies[i].type);
        if (copies[i].crew != NULL) put(kerbal(root, copies[i].crew), "state", "Assigned");
        switch (i) {
            case LANDER:
                /* as a landed craft is saved: the ORBIT follows from the place, which counts */
                orbit(v, MUN, 101000.0, 0.99, 0.0, 0.0, 0.0, 3.14);
                situation(v, "LANDED", 1);
                put_number(v, "lat", 3.25);
                put_number(v, "lon", 23.5);
                put_number(v, "alt", 3100.0);
                break;
            case STATION: orbit(v, KERBIN, 900000.0, 0.1, 12.0, 30.0, 45.0, 0.5); break;
            case DEBRIS: orbit(v, KERBIN, 1200000.0, 0.25, 60.0, 200.0, 10.0, 2.0); break;
            case LEAVER: orbit(v, MUN, -500000.0, 1.5, 20.0, 0.0, 33.0, anomaly(MUN_SOI - 2000.0, -500000.0, 1.5, 0)); break;
            case FALLER: orbit(v, MUN, 275000.0, 0.45, 5.0, 15.0, 80.0, anomaly(MUN_RADIUS + 8000.0, 275000.0, 0.45, 1)); break;
        }
        if (i != LANDER) situation(v, i == LEAVER ? "ESCAPING" : i == FALLER ? "SUB_ORBITAL" : "ORBITING", 0);
        if (i != LANDER) put(v, "hgt", "-1");
    }
    rocks = kspcore_confignode_load(asteroid_save);
    CHECK(rocks != NULL);
    rock = child(flight_state(rocks), "VESSEL", 0);
    CHECK(strcmp(text_of(rock, "type"), "SpaceObject") == 0);
    rock_id = (uint32_t)strtoul(text_of(rock, "persistentId"), NULL, 10);
    copy_node(rock, kspcore_confignode_add_node(state, "VESSEL"), 0, NULL, child(pad, "VESSELMODULES", 0));
    kspcore_confignode_release(rocks);

    progress(root, NULL, "FirstLaunch", "completed");
    progress(root, NULL, "ReachedSpace", "completed");
    progress(root, "Kerbin", "Orbit", "completed");
    progress(root, "Mun", "Landing", "completedManned");
    /* flags need the second level of the Astronaut Complex (GameVariables.cs:478) */
    put(node(scenario(root, "ScenarioUpgradeableFacilities"), "SpaceCenter/AstronautComplex"), "lvl", "0.5");
    /* only flag contracts: the weights as the contract system keeps them (ContractSystem.cs:918), the bodies' as they are */
    weights = child(scenario(root, "ContractSystem"), "WEIGHTS", 0);
    for (i = 0; i < kspcore_confignode_value_count(weights); ++i) {
        const char* name = kspcore_confignode_value_name(weights, i);
        const size_t n = strlen(name);
        if (n > 8 && strcmp(name + n - 8, "Contract") == 0) set_value(weights, name, "0");
    }
    for (i = 0; i < 2; ++i) {
        static const char* others[] = {"CollectScience", "PartTest"};
        if (kspcore_confignode_get_value(weights, others[i], 0) != NULL) set_value(weights, others[i], "0");
    }
    set_value(weights, "PlantFlag", "100");
    store_save(root, "base");
    kspcore_confignode_release(root);
}

/* "base" with what `edit` changes becomes "persistent" and is loaded at the space center */
static void at_space_center(void (*edit)(kspcore_confignode*)) {
    kspcore_confignode* root;
    if (kspcore_game_current_scene(sim) != KSPCORE_SCENE_MAINMENU) { /* the tracking station saves on the way out */
        CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_MAINMENU) == 1);
        frames(1);
        CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    }
    root = load_save("base");
    if (edit != NULL) edit(root);
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    CHECK(kspcore_game_load(sim, save_folder, "persistent") == 1);
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
}

/* ---- the contracts ------------------------------------------------------------------------------------------------------------------ */

static int decline(const char* guid) {
    int32_t ok = 0;
    const char* why = "";
    command(KSPCORE_CMD_CONTRACT_DECLINE, 0, 0, 0.0, 0.0, guid);
    CHECK(kspcore_sc_last_result(sim, &ok, &why) == KSPCORE_CMD_CONTRACT_DECLINE);
    return ok;
}

/* takes the easy offers off the list, a flag contract before any other, so that new ones come (there is one flag contract per body at a
 * time), until `wanted` flag contracts were seen: how many of them name `body` */
static int flags_for(const char* body, int wanted) {
    int found = 0, of_body = 0, others = 0, round;
    for (round = 0; round < 3000 && found < wanted; ++round) {
        const kspcore_contract_view* v = kspcore_sc_contracts(sim, KSPCORE_MC_AVAILABLE, 0);
        char flag[64] = "", other[64] = "";
        uint32_t i;
        for (i = 0; i < v->count; ++i) {
            if (v->rows[i].prestige != 0) continue;
            if (strncmp(v->rows[i].title, "Plant flag on ", 14) != 0) {
                snprintf(other, sizeof other, "%s", v->rows[i].guid);
            } else if (flag[0] == '\0') {
                snprintf(flag, sizeof flag, "%s", v->rows[i].guid);
                if (strstr(v->rows[i].title, body) != NULL) ++of_body;
                ++found;
            }
        }
        if (flag[0] != '\0') {
            CHECK(decline(flag) == 1);
        } else if (other[0] != '\0' && decline(other) == 1) {
            ++others;
        } else
            frames(100);
    }
    printf("  %d flag contracts, %d of them for %s; %d others declined\n", found, of_body, body, others);
    CHECK(found == wanted);
    return of_body;
}

static void flag_contract(void) {
    puts("flag: a crew landed on the Mun, the landing done");
    at_space_center(NULL);
    frames(10);
    CHECK(flags_for("Mun", 1) == 1);
}

/* the Mun has its flag; Minmus has had its landing */
static void two_landings(kspcore_confignode* root) {
    progress(root, "Mun", "FlagPlant", "completed");
    progress(root, "Minmus", "Landing", "completedManned");
}

static void two_landings_crews_up(kspcore_confignode* root) {
    static const int crewed[] = {LANDER, FALLER};
    int i;
    two_landings(root);
    for (i = 0; i < 2; ++i) {
        kspcore_confignode* v = vessel_node(root, (int32_t)copies[crewed[i]].id, NULL);
        orbit(v, MUN, 300000.0 + 50000.0 * i, 0.1, 5.0, 0.0, 0.0, 1.0);
        situation(v, "ORBITING", 0);
    }
}

static void crew_counts(void) {
    int mun;
    puts("counts: the Mun has a flag and a crew, Minmus only its landing");
    at_space_center(two_landings);
    CHECK(flags_for("Minmus", 8) == 8);
    puts("counts: the same with the crews in orbit");
    at_space_center(two_landings_crews_up);
    mun = flags_for("Mun", 8);
    CHECK(mun > 0);
}

/* ---- the vessels -------------------------------------------------------------------------------------------------------------------- */

static const char* listed(void) {
    const char* text = NULL;
    CHECK(kspcore_console_execute(sim, "/vessels", &text) == KSPCORE_CONSOLE_OK);
    CHECK(text != NULL);
    return text;
}

/* The vessels of FlightGlobals: lines "(index) name: situation". The fleet of the save has one asteroid (the rock, checked by name below);
 * ScenarioDiscoverableObjects adds further asteroids and comets while it runs (ScenarioDiscoverableObjects.cs:183), which are not counted:
 * however many there are, they are one, the rock. */
static int craft_count(void) {
    const char* p = listed();
    int n = 0, rock = 0;
    for (; p != NULL; p = strchr(p, '\n')) {
        const char* name;
        if (*p == '\n') ++p;
        if (*p != '(') continue;
        name = strchr(p, ' ');
        if (name != NULL && (strncmp(name + 1, "Ast. ", 5) == 0 || strncmp(name + 1, "Comet ", 6) == 0 || strncmp(name + 1, "UnknownComet", 12) == 0))
            rock = 1;
        else
            ++n;
    }
    return n + rock;
}

static int is_listed(const char* name, const char* where) {
    char want[160];
    const char* p;
    snprintf(want, sizeof want, ") %s: ", name);
    p = strstr(listed(), want);
    if (p == NULL) return 0;
    p += strlen(want);
    return where == NULL || strncmp(p, where, strlen(where)) == 0;
}

/* the number of values in which `now` differs from `was`; prints them */
static int differences(const kspcore_confignode* was, const kspcore_confignode* now, const char* path) {
    int i, n = 0;
    if (kspcore_confignode_value_count(was) != kspcore_confignode_value_count(now) ||
        kspcore_confignode_node_count(was) != kspcore_confignode_node_count(now)) {
        printf("  %s: %d values, %d nodes; now %d, %d\n", path, kspcore_confignode_value_count(was), kspcore_confignode_node_count(was),
               kspcore_confignode_value_count(now), kspcore_confignode_node_count(now));
        return 1;
    }
    for (i = 0; i < kspcore_confignode_value_count(was); ++i) {
        const char *name = kspcore_confignode_value_name(was, i), *a = kspcore_confignode_value_at(was, i), *b = kspcore_confignode_value_at(now, i);
        if (strcmp(name, kspcore_confignode_value_name(now, i)) == 0 && strcmp(a, b) == 0) continue;
        printf("  %s/%s: '%s', now '%s'\n", path, name, a, b);
        ++n;
    }
    for (i = 0; i < kspcore_confignode_node_count(was); ++i) {
        char full[300];
        snprintf(full, sizeof full, "%s/%s", path, kspcore_confignode_name(kspcore_confignode_child_at(was, i)));
        n += differences(kspcore_confignode_child_at(was, i), kspcore_confignode_child_at(now, i), full);
    }
    return n;
}

static void write_orbit(FILE* f, const char* what, const kspcore_confignode* v) {
    static const char* const names[] = {"SMA", "ECC", "INC", "LPE", "LAN", "MNA", "EPH", "REF"};
    const kspcore_confignode* o = child(v, "ORBIT", 0);
    int i;
    fprintf(f, "%s", what);
    for (i = 0; i < 8; ++i) fprintf(f, "\t%s", text_of(o, names[i]));
    fprintf(f, "\t%s\t%s\n", text_of(v, "lat"), text_of(v, "lon"));
}

static void vessels(void) {
    kspcore_confignode *base, *now;
    const kspcore_confignode* v;
    char path[1024];
    FILE* f;
    double last_seen = 0.0;
    int i, waited, bad = 0;
    puts("vessels: they are there, and a save keeps them");
    at_space_center(NULL);
    frames(1);
    puts(listed());
    CHECK(craft_count() == COPIES + 2);
    for (i = 0; i < COPIES; ++i) CHECK(is_listed(copies[i].name, NULL));
    save("sc0");
    base = load_save("base");
    now = load_save("sc0");
    CHECK(strcmp(text_of(flight_state(base), "activeVessel"), text_of(flight_state(now), "activeVessel")) == 0);
    for (i = 0; i < COPIES + 2; ++i) {
        const kspcore_confignode* was = child(flight_state(base), "VESSEL", i);
        bad += differences(was, child(flight_state(now), "VESSEL", i), text_of(was, "name"));
    }
    for (i = COPIES + 2; kspcore_confignode_get_node(flight_state(now), "VESSEL", i) != NULL; ++i) /* only what the spawner added */
        CHECK(strcmp(text_of(kspcore_confignode_get_node(flight_state(now), "VESSEL", i), "type"), "SpaceObject") == 0);
    CHECK(bad == 0);
    kspcore_confignode_release(now);

    puts("vessels: one leaves the Mun's sphere of influence, one falls onto the Mun");
    for (waited = 0; is_listed(copies[FALLER].name, NULL) && waited < 6000; waited += 10) {
        last_seen = snap()->frame.ut;
        frames(10);
    }
    printf("  the fall took %.1f s\n", waited * 0.02);
    CHECK(waited < 6000 && craft_count() == COPIES + 1);
    save("sc1");
    now = load_save("sc1");
    CHECK(vessel_node(now, (int32_t)copies[FALLER].id, NULL) == NULL);
    CHECK(strcmp(text_of(kerbal(base, "Bob Kerman"), "state"), "Assigned") == 0);
    CHECK(strcmp(text_of(kerbal(now, "Bob Kerman"), "state"), "Assigned") != 0);
    CHECK(strcmp(text_of(kerbal(now, "Bill Kerman"), "state"), "Assigned") == 0);
    v = vessel_node(now, (int32_t)copies[LEAVER].id, NULL);
    CHECK(number(child(v, "ORBIT", 0), "REF") == KERBIN);
    for (i = 0; i < COPIES; ++i) {
        const kspcore_confignode* was = vessel_node(base, (int32_t)copies[i].id, NULL);
        if (i != FALLER && i != LEAVER) bad += differences(was, vessel_node(now, (int32_t)copies[i].id, NULL), copies[i].name);
    }
    bad += differences(vessel_node(base, (int32_t)rock_id, NULL), vessel_node(now, (int32_t)rock_id, NULL), "asteroid");
    CHECK(bad == 0);
    snprintf(path, sizeof path, "%s/leaver.tsv", out_dir);
    CHECK((f = fopen(path, "w")) != NULL);
    fprintf(f, "gone\t%s\t%.17g\n", text_of(flight_state(now), "UT"), last_seen);
    write_orbit(f, "before", vessel_node(base, (int32_t)copies[LEAVER].id, NULL));
    write_orbit(f, "after", v);
    write_orbit(f, "faller", vessel_node(base, (int32_t)copies[FALLER].id, NULL));
    write_orbit(f, "pad", vessel_node(base, (int32_t)pad_id, NULL));
    fclose(f);
    kspcore_confignode_release(now);
    kspcore_confignode_release(base);
}

/* ---- the ways in and out -------------------------------------------------------------------------------------------------------------- */

static void go(int scene) {
    CHECK(kspcore_game_load_scene(sim, scene) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    CHECK(kspcore_game_current_scene(sim) == scene);
    frames(1);
}

static const kspcore_tracking_row* tracked(unsigned id) {
    const kspcore_tracking_view* v = kspcore_tracking_get(sim);
    uint32_t i;
    CHECK(v != NULL && v->valid == 1);
    for (i = 0; i < v->row_count; ++i)
        if (v->rows[i].vessel_id == id) return &v->rows[i];
    return NULL;
}

static void ways(void) {
    kspcore_confignode* root;
    int index, i;
    puts("ways: the tracking station: the sphere of influence is left there too");
    at_space_center(NULL);
    go(KSPCORE_SCENE_TRACKSTATION);
    CHECK(craft_count() == COPIES + 2);
    CHECK(tracked(copies[LEAVER].id) != NULL && tracked(copies[LEAVER].id)->body_id == MUN);
    frames(400);
    CHECK(tracked(copies[LEAVER].id)->body_id == KERBIN);
    /* and Kerbin's after it: the second change of one scene (OrbitDriver.cs:332 unlockFrameSwitch) */
    command(KSPCORE_CMD_TIME_WARP_INDEX, 6, 0, 0.0, 0.0, NULL);
    for (i = 0; i < 3000 && tracked(copies[LEAVER].id)->body_id == KERBIN; ++i) frames(1);
    command(KSPCORE_CMD_TIME_WARP_INDEX, 0, 0, 0.0, 0.0, NULL);
    printf("  around body %d at UT %.0f\n", tracked(copies[LEAVER].id)->body_id, snap()->frame.ut);
    CHECK(tracked(copies[LEAVER].id)->body_id == SUN);
    CHECK(tracked(copies[FALLER].id) == NULL);
    at_space_center(NULL);
    CHECK(craft_count() == COPIES + 2);

    puts("ways: the editor and back");
    go(KSPCORE_SCENE_EDITOR);
    CHECK(craft_count() == 0);
    frames(5);
    go(KSPCORE_SCENE_SPACECENTER);
    CHECK(craft_count() == COPIES + 2);

    puts("ways: to a craft whose place in the save changes on the way");
    root = load_save("persistent");
    CHECK(vessel_node(root, (int32_t)copies[STATION].id, &index) != NULL);
    CHECK(vessel_node(root, (int32_t)copies[FALLER].id, &i) != NULL && i < index);
    kspcore_confignode_release(root);
    for (i = 0; is_listed(copies[FALLER].name, NULL) && i < 6000; i += 50) frames(50);
    CHECK(i < 6000);
    fly("persistent", index);
    CHECK((uint32_t)active()->id == copies[STATION].id);
    CHECK(craft_count() == COPIES + 1);
    frames(30);
    command(KSPCORE_CMD_EXIT_TO_SPACE_CENTER, 0, 0, 0.0, 0.0, NULL);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(craft_count() == COPIES + 1);

    puts("ways: a craft is recovered");
    root = load_save("persistent");
    CHECK(vessel_node(root, (int32_t)pad_id, &index) != NULL);
    kspcore_confignode_release(root);
    fly("persistent", index);
    frames(60);
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(craft_count() == COPIES + 1);
    frames(20);
    CHECK(craft_count() == COPIES);
    root = load_save("persistent");
    CHECK(vessel_node(root, (int32_t)pad_id, NULL) == NULL);
    kspcore_confignode_release(root);

    puts("ways: another game is loaded at the space center");
    CHECK(kspcore_game_load(sim, save_folder, "base") == 1);
    CHECK(craft_count() == 0);
    go(KSPCORE_SCENE_SPACECENTER);
    CHECK(craft_count() == COPIES + 2);
    frames(10);
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    CHECK(craft_count() == 0);
}

/* a crew's log gets what the craft does (ModuleTripLogger.cs:96: 0.2 s after the situation changed) */
static void crew_log(void) {
    kspcore_confignode* root;
    const kspcore_confignode *k, *log;
    int i, flew = 0;
    puts("log: the pilot of a craft that lifts off");
    root = load_save("base");
    CHECK(vessel_node(root, (int32_t)pad_id, &i) != NULL);
    kspcore_confignode_release(root);
    fly("base", i);
    frames(60);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    tap(KEY_SPACE);
    frames(150);
    save("flying");
    root = load_save("flying");
    CHECK(strcmp(text_of(vessel_node(root, (int32_t)pad_id, NULL), "sit"), "FLYING") == 0);
    k = kerbal(root, "Jebediah Kerman");
    log = child(k, "FLIGHT_LOG", 0);
    for (i = 0; i < kspcore_confignode_value_count(log); ++i) {
        printf("  %s = %s\n", kspcore_confignode_value_name(log, i), kspcore_confignode_value_at(log, i));
        if (strcmp(kspcore_confignode_value_at(log, i), "Flight,Kerbin") == 0) flew = 1;
    }
    kspcore_confignode_release(root);
    CHECK(flew);
}

/* SYNTHETIC, not KSP's values (the game data does not hold them): a facility the save's level belongs to; names for the kerbals of the
 * rescue and tourist contracts, without which the contract system stops at the first of them */
static void prefab_data(void) {
    static const char* const tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    static char text[8192];
    size_t n = (size_t)snprintf(text, sizeof text, "FACILITY\n{\n id = SpaceCenter/AstronautComplex\n LEVEL\n {\n  cost = 0\n }\n LEVEL\n {\n"
                                                   "  cost = 1000\n }\n LEVEL\n {\n  cost = 3000\n }\n}\nCREW_NAMES\n{\n lastName = Testman\n");
    int i, k;
    for (i = 0; i < 4; ++i) {
        n += (size_t)snprintf(text + n, sizeof text - n, " %s\n {\n", tables[i]);
        for (k = 0; k < 40; ++k) n += (size_t)snprintf(text + n, sizeof text - n, "  Element = Test%c%c%c\n", 'a' + i, 'a' + k / 20, 'a' + k % 20);
        n += (size_t)snprintf(text + n, sizeof text - n, " }\n");
    }
    snprintf(text + n, sizeof text - n, "}\n");
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft asteroid_save out_dir\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    out_dir = argv[7];
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = saves_dir = argv[4];
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    kspcore_set_log_callback(on_log, NULL);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    save_folder = "fix12";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
    prefab_data();
    make_base(argv[5], argv[6]);
    flag_contract();
    crew_counts();
    vessels();
    ways();
    crew_log();
    CHECK(coroutines_threw == 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.space_center_vessels: passed\n");
    return 0;
}
