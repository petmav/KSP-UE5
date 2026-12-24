/*
 * WP-44c: our tracking station in the game host, through the C ABI only. A career save is made by core itself: a new game, Kerbal 1 on
 * the pad, copies of that craft on the orbits of the in-game capture C8 (tests/data/wp44c/fleet.tsv), a manoeuvre node on one of them,
 * an untracked asteroid of the physprofile save and one crew report in the pad craft's pod. Then: the list (names, sort, filters,
 * search), the panels, an hour of warp, rename, change of type, end of a mission, recovery, flying another craft, the save.
 * The positions after the warp and the funds of the recovery are checked against tools/wp44c/check_tracking.py (ctest
 * capi.tracking_station_reference) from the files written here.
 *
 *   capi_tracking_station <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <fleet.tsv> <asteroid_save> <out_dir>
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_tracking.h"
#include "capi_craft.h"

#define FLEET_MAX 8
#define PAD_ID_UNSET 0

static struct fleet_entry {
    char name[64], type[32];
    int ref, node_after;
    double sma, ecc, inc, lpe, lan, mna, epoch, mu;
    uint32_t id;
} fleet[FLEET_MAX];
static int n_fleet;
static double ut0;
static uint32_t pad_id, rock_id;
static const char* out_dir;

enum { PROBE, STATION, SHIP, RELAY, LANDER };

static void read_fleet(const char* path) {
    char line[512];
    FILE* f = fopen(path, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        struct fleet_entry* e = &fleet[n_fleet];
        char* t;
        double* values[8];
        int i;
        if (line[0] == '#') continue;
        CHECK(n_fleet < FLEET_MAX);
        values[0] = &e->sma, values[1] = &e->ecc, values[2] = &e->inc, values[3] = &e->lpe;
        values[4] = &e->lan, values[5] = &e->mna, values[6] = &e->epoch, values[7] = &e->mu;
        t = strtok(line, "\t");
        snprintf(e->name, sizeof e->name, "%s", t);
        snprintf(e->type, sizeof e->type, "%s", strtok(NULL, "\t"));
        e->ref = atoi(strtok(NULL, "\t"));
        for (i = 0; i < 8; ++i) *values[i] = atof(strtok(NULL, "\t"));
        e->node_after = atoi(strtok(NULL, "\t"));
        e->id = 500001u + (uint32_t)n_fleet;
        ++n_fleet;
    }
    fclose(f);
    CHECK(n_fleet == 5);
    ut0 = fleet[0].epoch;
}

/* ---- the save ----------------------------------------------------------------------------------------------------------------- */

static void copy_node(const kspcore_confignode* from, kspcore_confignode* to, int no_crew) {
    int i;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i) {
        if (no_crew && strcmp(kspcore_confignode_value_name(from, i), "crew") == 0) continue;
        kspcore_confignode_add_value(to, kspcore_confignode_value_name(from, i), kspcore_confignode_value_at(from, i));
    }
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        copy_node(c, kspcore_confignode_add_node(to, kspcore_confignode_name(c)), no_crew);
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

static void identify(kspcore_confignode* v, uint32_t id, const char* name, const char* type, double age) {
    char text[64];
    snprintf(text, sizeof text, "%u", id);
    put(v, "persistentId", text);
    snprintf(text, sizeof text, "4400000000000000000000000%07u", id);
    put(v, "pid", text);
    put(v, "name", name);
    put(v, "type", type);
    put_number(v, "lct", ut0 - age);
    put_number(v, "met", age);
    put_number(v, "lastUT", ut0);
}

static kspcore_confignode* scenario(kspcore_confignode* game, const char* name) {
    kspcore_confignode* s;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), name) == 0) return s;
    CHECK(!"the scenario is in the save");
    return NULL;
}

static void make_save(const char* craft, const char* asteroid_save) {
    kspcore_confignode *root, *game, *state, *pad, *part, *module, *roster, *k, *science, *rocks, *rock;
    const char* kerbal = NULL;
    int i, j, injected = 0, aboard = 0;
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    CHECK(kspcore_game_quicksave(sim) == 1);
    pad_id = (uint32_t)active()->id;
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);

    /* the base is the quicksave: a new career's SCENARIO nodes are still empty, the pad craft and the roster are in it */
    { /* the fleet is addressed by its place in FLIGHTSTATE: without what ScenarioDiscoverableObjects spawned on the pad */
        char path[1024];
        snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save_folder);
        CHECK(drop_space_objects(path));
    }
    root = load_save("quicksave");
    pad = vessel_node(root, (int32_t)pad_id, NULL);
    CHECK(pad != NULL);
    game = child(root, "GAME", 0);
    state = child(game, "FLIGHTSTATE", 0);
    put_number(state, "UT", ut0);
    put(state, "activeVessel", "0");

    /* the copies are made before the report goes into the pad craft */
    for (i = 0; i < n_fleet; ++i) copy_node(pad, kspcore_confignode_add_node(state, "VESSEL"), 1);
    {
        kspcore_confignode* v = pad;
        put_number(v, "lct", ut0 - 50000.0);
        put_number(v, "lastUT", ut0);
        /* a crew report in the pod: ScienceData as ModuleScienceContainer saves it (ScienceData.cs Save) */
        for (i = 0; (part = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i) {
            const char* crew = kspcore_confignode_get_value(part, "crew", 0);
            if (crew != NULL) {
                kerbal = crew;
                ++aboard;
            }
            for (j = 0; (module = kspcore_confignode_get_node(part, "MODULE", j)) != NULL && !injected; ++j)
                if (strcmp(text_of(module, "name"), "ModuleScienceContainer") == 0) {
                    kspcore_confignode* d = kspcore_confignode_add_node(module, "ScienceData");
                    put(d, "data", "5");
                    put(d, "subjectID", "crewReport@KerbinSrfLandedLaunchPad");
                    put(d, "title", "Crew Report from LaunchPad");
                    injected = 1;
                }
        }
        CHECK(injected == 1 && aboard == 1 && kerbal != NULL);
    }
    for (i = 0; i < n_fleet; ++i) {
        const struct fleet_entry* e = &fleet[i];
        kspcore_confignode* v = kspcore_confignode_get_node(state, "VESSEL", i + 1);
        kspcore_confignode* o;
        identify(v, e->id, e->name, e->type, 100.0 * (i + 1));
        o = child(v, "ORBIT", 0);
        put_number(o, "SMA", e->sma);
        put_number(o, "ECC", e->ecc);
        put_number(o, "INC", e->inc);
        put_number(o, "LPE", e->lpe);
        put_number(o, "LAN", e->lan);
        put_number(o, "MNA", e->mna);
        put_number(o, "EPH", e->epoch);
        put_number(o, "REF", e->ref);
        put(v, "sit", e->ecc < 1.0 ? "ORBITING" : "ESCAPING");
        put(v, "landed", "False");
        put(v, "splashed", "False");
        put(v, "landedAt", "");
        put(v, "displaylandedAt", "");
        if (e->node_after != 0) {
            kspcore_confignode* plan = kspcore_confignode_get_node(v, "FLIGHTPLAN", 0);
            kspcore_confignode* node;
            if (plan == NULL) plan = kspcore_confignode_add_node(v, "FLIGHTPLAN");
            node = kspcore_confignode_add_node(plan, "MANEUVER");
            put_number(node, "UT", ut0 + e->node_after);
            put(node, "dV", "3,4,12"); /* |dV| = 13 */
            put(node, "nodeRotation", "0,0,0,1");
        }
    }
    rocks = kspcore_confignode_load(asteroid_save);
    CHECK(rocks != NULL);
    rock = child(flight_state(rocks), "VESSEL", 0);
    CHECK(strcmp(text_of(rock, "type"), "SpaceObject") == 0);
    rock_id = (uint32_t)strtoul(text_of(rock, "persistentId"), NULL, 10);
    { /* seen at the save's own time: an untracked object whose signal life has run out is removed at the scenario's first update
         (ScenarioDiscoverableObjects.cs:219), and the real save's observation is from the start of its game */
        kspcore_confignode* copy = kspcore_confignode_add_node(state, "VESSEL");
        copy_node(rock, copy, 0);
        put_number(child(copy, "DISCOVERY", 0), "lastObservedTime", ut0);
    }
    kspcore_confignode_release(rocks);

    roster = child(game, "ROSTER", 0);
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), kerbal) == 0) put(k, "state", "Assigned");
    /* the subject of the report, as R&D holds it after the experiment ran: data scale 1, value of landed science at Kerbin 0.3 */
    science = kspcore_confignode_add_node(scenario(game, "ResearchAndDevelopment"), "Science");
    put(science, "id", "crewReport@KerbinSrfLandedLaunchPad");
    put(science, "title", "Crew Report from LaunchPad");
    put(science, "dsc", "1");
    put(science, "scv", "1");
    put(science, "sbv", "0.3");
    put(science, "sci", "0");
    put(science, "asc", "False");
    put(science, "cap", "1.5");

    /* the tracking station as a new career has it: not upgraded (ScenarioUpgradeableFacilities.cs Save) */
    kspcore_confignode_add_value(
        kspcore_confignode_add_node(scenario(game, "ScenarioUpgradeableFacilities"), "SpaceCenter/TrackingStation"), "lvl", "0");

    store_save(root, "persistent");
    kspcore_confignode_release(root);
}

static double scenario_number(const char* file, const char* name, const char* value) {
    kspcore_confignode* root = load_save(file);
    const double x = number(scenario(child(root, "GAME", 0), name), value);
    kspcore_confignode_release(root);
    return x;
}

/* ---- the screen ----------------------------------------------------------------------------------------------------------------- */

static void enter_tracking(void) {
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_TRACKSTATION) == 1);
    n_seen = 0;
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_TRACKSTATION) == 1);
    CHECK(kspcore_game_current_scene(sim) == KSPCORE_SCENE_TRACKSTATION);
    frames(3);
}

static const kspcore_tracking_view* view(void) {
    const kspcore_tracking_view* v = kspcore_tracking_get(sim);
    CHECK(v != NULL && v->valid == 1);
    return v;
}

/* an asteroid or comet the running ScenarioDiscoverableObjects added to the fleet of the save (capi_craft.h); the save's own is rock_id */
static int spawned(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if ((uint32_t)s->vessels[i].id == id) return s->vessels[i].vessel_type == KSPCORE_VESSELTYPE_SPACE_OBJECT && id != rock_id;
    return 0;
}

static uint32_t spawned_count(void) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i, n = 0;
    for (i = 0; i < s->vessel_count; ++i) n += (uint32_t)spawned((uint32_t)s->vessels[i].id);
    return n;
}

/* the list's rows without them */
static uint32_t fleet_rows(void) {
    const kspcore_tracking_view* v = view();
    uint32_t i, n = 0;
    for (i = 0; i < v->row_count; ++i) n += !spawned(v->rows[i].vessel_id);
    return n;
}

static uint32_t fleet_total(void) { return view()->total_count - spawned_count(); }

static const kspcore_tracking_row* row(uint32_t id) {
    const kspcore_tracking_view* v = view();
    uint32_t i;
    for (i = 0; i < v->row_count; ++i)
        if (v->rows[i].vessel_id == id) return &v->rows[i];
    return NULL;
}

static void expect_order(const char* what, const uint32_t* ids, uint32_t n) {
    const kspcore_tracking_view* v = view();
    uint32_t i, k = 0;
    printf("  %-22s", what);
    for (i = 0; i < v->row_count; ++i) printf(" [%s]", v->rows[i].name);
    printf("\n");
    CHECK(fleet_rows() == n);
    for (i = 0; i < v->row_count; ++i)
        if (!spawned(v->rows[i].vessel_id) && k < n) CHECK(v->rows[i].vessel_id == ids[k++]);
    CHECK(k == n);
}

static void sort(int key, int reversed) { command(KSPCORE_CMD_TRACKING_SORT, key, reversed, 0.0, 0.0, NULL); }

static const kspcore_tracking_vessel* select_vessel(uint32_t id) {
    const kspcore_tracking_vessel* p;
    command(KSPCORE_CMD_TRACKING_SELECT, (int)id, 0, 0.0, 0.0, NULL);
    p = kspcore_tracking_selected(sim);
    CHECK(p != NULL && p->valid == 1 && p->row.vessel_id == id);
    return p;
}

static void expect_message(int ok, const char* text_key) {
    const kspcore_tracking_view* v = view();
    printf("  message: %s\n", v->message);
    CHECK(v->last_ok == ok);
    if (text_key != NULL) CHECK(strcmp(v->message, kspcore_tracking_text(text_key)) == 0);
}

/* ut and every vessel's position relative to the body it orbits, for the two-body reference */
static void write_positions(FILE* f) {
    const kspcore_snapshot_view* s = snap();
    int i;
    for (i = 0; i < n_fleet; ++i) {
        const kspcore_vessel_state* v = vessel((int32_t)fleet[i].id);
        const kspcore_body_state* b = NULL;
        uint32_t j;
        CHECK(v != NULL);
        for (j = 0; j < s->body_count; ++j)
            if (s->bodies[j].id == fleet[i].ref) b = &s->bodies[j];
        CHECK(b != NULL);
        fprintf(f, "%s\t%.17g\t%.17g\t%.17g\t%.17g\n", fleet[i].name, s->frame.ut, v->com[0] - b->position[0], v->com[1] - b->position[1],
                v->com[2] - b->position[2]);
    }
}

static void check_list(void) {
    const uint32_t probe = fleet[PROBE].id, station = fleet[STATION].id, ship = fleet[SHIP].id, relay = fleet[RELAY].id,
                   lander = fleet[LANDER].id;
    const kspcore_tracking_view* v = view();
    CHECK(fleet_total() == 7 && fleet_rows() == 7 && craft_in(snap()) == 6);
    CHECK(fabs(v->ut - ut0) < 1.0 && v->focus_body == 1);
    {
        const uint32_t by_name[] = {pad_id, relay, probe, lander, ship, station, rock_id};
        /* a craft waiting on the pad counts as launching now (Vessel.cs:2997: launchTime follows UT in PRELAUNCH) */
        const uint32_t newest[] = {pad_id, probe, station, ship, relay, lander, rock_id};
        const uint32_t next[] = {probe, ship, lander, station, pad_id, relay, rock_id};
        const uint32_t far[] = {pad_id, probe, ship, relay, station, lander, rock_id};
        const uint32_t farthest[] = {lander, station, relay, ship, probe, pad_id, rock_id};
        sort(KSPCORE_TRACKING_SORT_NAME, 0);
        expect_order("by name", by_name, 7);
        sort(KSPCORE_TRACKING_SORT_NEWEST, 0);
        expect_order("newest first", newest, 7);
        sort(KSPCORE_TRACKING_SORT_NEXT_EVENT, 0);
        expect_order("next event first", next, 7);
        sort(KSPCORE_TRACKING_SORT_DISTANCE, 0);
        expect_order("nearest first", far, 7);
        sort(KSPCORE_TRACKING_SORT_DISTANCE, 1);
        expect_order("farthest first", farthest, 7);
        sort(KSPCORE_TRACKING_SORT_NAME, 0);
    }
    {
        const uint32_t two[] = {probe, station};
        const uint32_t mun[] = {lander};
        const uint32_t found[] = {probe, lander};
        command(KSPCORE_CMD_TRACKING_FILTER_TYPES, KSPCORE_FILTER_PROBES | KSPCORE_FILTER_STATIONS, 0, 0.0, 0.0, NULL);
        expect_order("probes and stations", two, 2);
        command(KSPCORE_CMD_TRACKING_FILTER_TYPES, -1, 0, 0.0, 0.0, NULL);
        command(KSPCORE_CMD_TRACKING_FILTER_BODY, 2, 0, 0.0, 0.0, NULL);
        expect_order("around the Mun", mun, 1);
        command(KSPCORE_CMD_TRACKING_FILTER_BODY, -1, 0, 0.0, 0.0, NULL);
        command(KSPCORE_CMD_TRACKING_SEARCH, 0, 0, 0.0, 0.0, "LO");
        CHECK(view()->row_count >= 1 && row(probe) != NULL);
        command(KSPCORE_CMD_TRACKING_SEARCH, 0, 0, 0.0, 0.0, "lan");
        expect_order("search 'lan'", &found[1], 1);
        command(KSPCORE_CMD_TRACKING_SEARCH, 0, 0, 0.0, 0.0, "no such craft");
        CHECK(fleet_rows() == 0 && fleet_total() == 7);
        command(KSPCORE_CMD_TRACKING_SEARCH, 0, 0, 0.0, 0.0, "");
        CHECK(fleet_rows() == 7);
    }
    CHECK(strcmp(row(probe)->place_text, "In orbit around Kerbin") == 0);
    CHECK(strcmp(row(relay)->place_text, "Leaving Kerbin") == 0);
    /* the body names are the game's display names, "The Mun" among them */
    CHECK(strcmp(row(lander)->body_name, "The Mun") == 0);
    CHECK(row(ship)->next_event == KSPCORE_TRACKING_EVENT_MANEUVER && row(ship)->next_maneuver_ut == ut0 + 1500.0);
    CHECK(row(probe)->next_event == KSPCORE_TRACKING_EVENT_APOAPSIS);
    CHECK(fabs(row(probe)->mission_time - (view()->ut - (ut0 - 100.0))) < 0.05 && row(probe)->crew_count == 0);
    CHECK(row(pad_id)->crew_count == 1 && (row(pad_id)->flags & KSPCORE_TRACKING_ROW_RECOVERABLE) != 0);
    CHECK((row(rock_id)->flags & KSPCORE_TRACKING_ROW_UNKNOWN) != 0 && strcmp(row(rock_id)->name, "Unknown object") == 0);
    printf("  pad craft: %s\n  asteroid: %s\n", row(pad_id)->place_text, row(rock_id)->place_text);
    /* every vessel's line and every body's but the Sun's */
    {
        const kspcore_orbit_view* lines = NULL;
        const int n = kspcore_view_orbits(sim, &lines);
        printf("  %d orbit lines, %u bodies\n", n, snap()->body_count);
        CHECK(n == 7 + (int)snap()->body_count - 1 && lines != NULL);
    }
}

static void check_panels(void) {
    const kspcore_tracking_vessel* p;
    kspcore_tracking_body body;

    p = select_vessel(fleet[SHIP].id);
    printf("  Survey Ship: Ap %.0f m, Pe %.0f m, inc %.3f, mass %.4f t, %d parts, dV %.3f\n", p->apoapsis_altitude, p->periapsis_altitude,
           p->inclination, p->mass, p->part_count, p->maneuver_delta_v);
    CHECK(p->has_orbit == 1 && fabs(p->semi_major_axis - 4000000.0) < 1e-6 && fabs(p->eccentricity - 0.81) < 1e-12);
    CHECK(fabs(p->apoapsis_altitude - (4000000.0 * 1.81 - 600000.0)) < 1e-6);
    CHECK(fabs(p->periapsis_altitude - (4000000.0 * 0.19 - 600000.0)) < 1e-6);
    CHECK(p->maneuver_delta_v == 13.0 && p->crew_count == 0 && p->resource_count >= 1 && p->mass > 0.0);
    CHECK(view()->focus_vessel == fleet[SHIP].id && view()->selected_vessel == fleet[SHIP].id);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_FLY], "") == 0);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_END], "") == 0);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_RECOVER], "") != 0);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_TRACK], kspcore_tracking_text("reason.owned")) == 0);

    p = select_vessel(pad_id);
    printf("  pad craft: %u crew (%s, %s), %u resources, %.4f t\n", p->crew_count, p->crew[0].name, p->crew[0].trait, p->resource_count,
           p->mass);
    CHECK(p->has_orbit == 0 && p->crew_count == 1 && p->crew[0].trait[0] != '\0');
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_RECOVER], "") == 0);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_END], kspcore_tracking_text("reason.recover_instead")) == 0);

    p = select_vessel(rock_id);
    printf("  asteroid: size class %d, fly: %s, track: %s\n", p->object_size_class, p->refusal[KSPCORE_TRACKING_ACTION_FLY],
           p->refusal[KSPCORE_TRACKING_ACTION_TRACK]);
    CHECK(p->has_orbit == 0 && p->mass == 0.0 && p->object_size_class >= 0);
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_FLY], kspcore_tracking_text("reason.untracked")) == 0);
    /* a new career: the station is not upgraded */
    CHECK(strcmp(p->refusal[KSPCORE_TRACKING_ACTION_TRACK], kspcore_tracking_text("reason.tracking_level")) == 0);
    command(KSPCORE_CMD_TRACKING_TRACK, (int)rock_id, 1, 0.0, 0.0, NULL);
    expect_message(0, "reason.tracking_level");

    CHECK(kspcore_tracking_body_info(sim, 1, &body) == 1);
    printf("  %s: radius %.0f, g %.3f, day %.0f, air %.0f, SOI %.0f, %d moons, %d vessels\n", body.name, body.radius, body.surface_gravity,
           body.solar_day_length, body.atmosphere_depth, body.sphere_of_influence, body.moon_count, body.vessel_count);
    CHECK(strcmp(body.name, "Kerbin") == 0 && body.radius == 600000.0 && body.atmosphere == 1 && body.atmosphere_oxygen == 1);
    CHECK(body.atmosphere_depth == 70000.0 && fabs(body.sphere_of_influence - 84159286.0) < 1.0);
    CHECK(body.parent_id == 0 && body.has_orbit == 1 && body.moon_count == 2 && body.vessel_count == 5);
    CHECK(kspcore_tracking_body_info(sim, 9999, &body) == 0);
    command(KSPCORE_CMD_TRACKING_FOCUS, KSPCORE_TRACKING_FOCUS_BODY, 2, 0.0, 0.0, NULL);
    CHECK(view()->focus_body == 2 && view()->focus_vessel == 0 && snap()->camera.map_valid == 1);
    command(KSPCORE_CMD_TRACKING_FOCUS, KSPCORE_TRACKING_FOCUS_VESSEL, (int)fleet[PROBE].id, 0.0, 0.0, NULL);
    CHECK(view()->focus_vessel == fleet[PROBE].id && view()->focus_body == -1);
}

static void check_warp(void) {
    char path[1024];
    FILE* f;
    double start, target;
    int i;
    snprintf(path, sizeof path, "%s/positions.tsv", out_dir);
    f = fopen(path, "w");
    CHECK(f != NULL);
    write_positions(f);
    start = snap()->frame.ut;
    command(KSPCORE_CMD_TIME_WARP_INDEX, 4, 0, 0.0, 0.0, NULL);
    for (i = 0; i < 3000 && snap()->frame.ut < start + 3600.0; ++i) frames(1);
    command(KSPCORE_CMD_TIME_WARP_INDEX, 0, 0, 0.0, 0.0, NULL);
    frames(120);
    printf("  warped %.1f s, rate now %.1f\n", snap()->frame.ut - start, snap()->frame.warp_rate);
    CHECK(snap()->frame.ut >= start + 3600.0 && snap()->frame.ut < start + 3900.0);
    CHECK(snap()->frame.warp_index == 0 && snap()->frame.warp_rate == 1.0f);
    write_positions(f);
    /* warp to a time */
    target = snap()->frame.ut + 2000.0;
    command(KSPCORE_CMD_TRACKING_WARP_TO, 0, 0, target, 0.0, NULL);
    for (i = 0; i < 3000 && (i < 10 || snap()->frame.warp_index != 0 || snap()->frame.warp_rate != 1.0f); ++i) frames(1);
    printf("  warp to: %.2f s from the target after %d frames\n", snap()->frame.ut - target, i);
    CHECK(fabs(snap()->frame.ut - target) < 10.0);
    write_positions(f);
    fclose(f);
    /* the node is behind us: the ship's next event is an apsis now */
    CHECK(row(fleet[SHIP].id)->next_maneuver_ut == -1.0 && row(fleet[SHIP].id)->next_event != KSPCORE_TRACKING_EVENT_MANEUVER);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    const kspcore_tracking_vessel* p;
    double ut_before, funds_before, funds_after, science_before, science_after;
    char path[1024];
    FILE* f;

    if (argc < 9) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft fleet.tsv asteroid_save out_dir\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    out_dir = argv[8];
    read_fleet(argv[6]);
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
    save_folder = "tracking";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, save_folder) == 1);
    CHECK(kspcore_tracking_get(sim) != NULL && kspcore_tracking_get(sim)->valid == 0);
    make_save(argv[5], argv[7]);
    CHECK(kspcore_game_load(sim, save_folder, "persistent") == 1);

    printf("enter\n");
    enter_tracking();
    printf("list\n");
    check_list();
    printf("panels\n");
    check_panels();
    printf("warp\n");
    check_warp();

    printf("actions\n");
    command(KSPCORE_CMD_TRACKING_RENAME, (int)fleet[PROBE].id, 0, 0.0, 0.0, "");
    expect_message(0, "reason.name_empty");
    command(KSPCORE_CMD_TRACKING_RENAME, (int)fleet[PROBE].id, 0, 0.0, 0.0, "Pathfinder");
    expect_message(1, NULL);
    CHECK(strcmp(row(fleet[PROBE].id)->name, "Pathfinder") == 0);
    command(KSPCORE_CMD_TRACKING_SET_TYPE, (int)fleet[PROBE].id, 11 /* EVA */, 0.0, 0.0, NULL);
    expect_message(0, "reason.type_not_allowed");
    command(KSPCORE_CMD_TRACKING_SET_TYPE, (int)fleet[PROBE].id, 4 /* Relay */, 0.0, 0.0, NULL);
    expect_message(1, NULL);
    CHECK(row(fleet[PROBE].id)->type == 4);

    select_vessel(fleet[LANDER].id);
    command(KSPCORE_CMD_TRACKING_END, (int)fleet[LANDER].id, 0, 0.0, 0.0, NULL);
    CHECK(view()->confirm_vessel == fleet[LANDER].id && view()->confirm_text[0] != '\0' && row(fleet[LANDER].id) != NULL);
    printf("  question: %s\n", view()->confirm_text);
    command(KSPCORE_CMD_TRACKING_CANCEL, 0, 0, 0.0, 0.0, NULL);
    CHECK(view()->confirm_vessel == 0 && row(fleet[LANDER].id) != NULL);
    command(KSPCORE_CMD_TRACKING_END, (int)fleet[LANDER].id, 1, 0.0, 0.0, NULL);
    expect_message(1, NULL);
    CHECK(row(fleet[LANDER].id) == NULL && fleet_total() == 6 && view()->selected_vessel == 0 && view()->focus_body == 1);
    command(KSPCORE_CMD_TRACKING_END, (int)pad_id, 1, 0.0, 0.0, NULL);
    expect_message(0, "reason.recover_instead");
    command(KSPCORE_CMD_TRACKING_RECOVER, (int)fleet[STATION].id, 0, 0.0, 0.0, NULL);
    CHECK(view()->last_ok == 0 && row(fleet[STATION].id) != NULL);

    save("before_recover");
    funds_before = scenario_number("before_recover", "Funding", "funds");
    science_before = scenario_number("before_recover", "ResearchAndDevelopment", "sci");
    command(KSPCORE_CMD_TRACKING_RECOVER, (int)pad_id, 0, 0.0, 0.0, NULL);
    expect_message(1, NULL);
    CHECK(row(pad_id) == NULL && fleet_total() == 5);
    funds_after = scenario_number("persistent", "Funding", "funds");
    science_after = scenario_number("persistent", "ResearchAndDevelopment", "sci");
    printf("  funds %.2f -> %.2f, science %.4f -> %.4f\n", funds_before, funds_after, science_before, science_after);
    CHECK(funds_after > funds_before && science_after > science_before);
    snprintf(path, sizeof path, "%s/recovery.tsv", out_dir);
    f = fopen(path, "w");
    CHECK(f != NULL);
    fprintf(f, "%s/%s/before_recover.sfs\t%u\t%.17g\t%.17g\t%.17g\t%.17g\n", saves_dir, save_folder, pad_id, funds_before, funds_after,
            science_before, science_after);
    fclose(f);

    printf("fly\n");
    ut_before = view()->ut;
    n_seen = 0;
    command(KSPCORE_CMD_TRACKING_FLY, (int)fleet[SHIP].id, 0, 0.0, 0.0, NULL);
    CHECK(requested_scene() == KSPCORE_SCENE_FLIGHT);
    printf("  funds in the save flown from: %.2f\n", scenario_number("persistent", "Funding", "funds"));
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    frames(10);
    CHECK((uint32_t)active()->id == fleet[SHIP].id && strcmp(active()->name, "Survey Ship") == 0);
    CHECK(kspcore_tracking_get(sim)->valid == 0);
    CHECK(fabs(snap()->frame.ut - ut_before) < 2.0);

    printf("back\n");
    save("persistent");
    printf("  funds in the save the flight wrote: %.2f, science %.2f\n", scenario_number("persistent", "Funding", "funds"),
           scenario_number("persistent", "ResearchAndDevelopment", "sci"));
    /* WP-46b: the flight runs the career modules, so what was recovered is kept and the orbiting ship may earn milestones on top */
    CHECK(scenario_number("persistent", "Funding", "funds") >= funds_after);
    CHECK(scenario_number("persistent", "ResearchAndDevelopment", "sci") >= science_after);
    enter_tracking();
    CHECK(fleet_total() == 5 && row(fleet[LANDER].id) == NULL && row(pad_id) == NULL);
    CHECK(strcmp(row(fleet[PROBE].id)->name, "Pathfinder") == 0 && row(fleet[PROBE].id)->type == 4);
    ut_before = view()->ut;
    command(KSPCORE_CMD_TRACKING_RENAME, (int)fleet[STATION].id, 0, 0.0, 0.0, "Waypoint");
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    CHECK(kspcore_tracking_get(sim)->valid == 0);
    {
        kspcore_confignode* root = load_save("persistent");
        const kspcore_confignode* state = flight_state(root);
        CHECK(fabs(number(state, "UT") - ut_before) < 2.0);
        CHECK(vessel_node(root, (int32_t)fleet[LANDER].id, NULL) == NULL && vessel_node(root, (int32_t)pad_id, NULL) == NULL);
        CHECK(strcmp(text_of(vessel_node(root, (int32_t)fleet[STATION].id, NULL), "name"), "Waypoint") == 0);
        CHECK(vessel_node(root, (int32_t)rock_id, NULL) != NULL);
        kspcore_confignode_release(root);
    }
    CHECK(scenario_number("persistent", "Funding", "funds") >= funds_after);
    CHECK(scenario_number("persistent", "ResearchAndDevelopment", "sci") >= science_after);
    CHECK(kspcore_tracking_text_count() > 80 && kspcore_tracking_set_text("screen.title", "Suivi") == 1);
    CHECK(strcmp(kspcore_tracking_text("screen.title"), "Suivi") == 0 && kspcore_tracking_set_text("no.such.key", "x") == 0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.tracking_station: passed\n");
    return 0;
}
