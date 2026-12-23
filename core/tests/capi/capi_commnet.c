/*
 * WP-39c: the communication network in the hosted game, through the C ABI. A probe loses contact behind the Mun and gets it back, a relay
 * keeps it; what a probe without contact refuses; science sent with and without a link; save and load; two vessels; the network off.
 *
 *   capi_commnet game_root data_dir reduced_model_dir saves_dir probe.craft relay.craft stations.cfg samples.tsv
 *
 * The expected link states are not the code's: tools/wp39c/check_links.py recomputes them from the sampled positions.
 */
#include <time.h>

#include "capi_followups_common.h"

#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_commnet.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_eva.h"

static FILE* samples;

static kspcore_commnet_state net(void) {
    kspcore_commnet_state s;
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_commnet_get_state(sim, &s) == 0);
    return s;
}

static kspcore_commnet_settings settings(void) {
    kspcore_commnet_settings s;
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_commnet_get_settings(sim, &s) == 0);
    return s;
}

static void set_settings(kspcore_commnet_settings s) {
    CHECK(kspcore_commnet_set_settings(sim, &s) == 0);
    frames(3);
}

static float throttle(void) {
    const kspcore_flight_view* f = kspcore_view_flight(sim);
    CHECK(f != NULL && f->valid);
    return f->throttle;
}

static int stage_now(void) {
    const kspcore_staging_view* s = kspcore_view_staging(sim);
    CHECK(s != NULL && s->valid);
    return s->current_stage;
}

static void set_throttle(double t) {
    command(KSPCORE_CMD_THROTTLE, 0, 0, t, 0.0, NULL);
    frames(2);
}

static void console(const char* line) {
    const char* text = NULL;
    const int rc = kspcore_console_execute(sim, line, &text);
    if (rc != 0) printf("console %s -> %d %s\n", line, rc, text != NULL ? text : "");
    CHECK(rc == 0);
    frames(5);
}

static const kspcore_body_state* body(const char* name) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->body_count; ++i)
        if (strcmp(s->bodies[i].name, name) == 0) return &s->bodies[i];
    CHECK(0 && "no such body in the snapshot");
    return NULL;
}

/* one sample row: what the reference needs, and what the game says. relay: the relay's position in the same frame, or NULL */
static void sample(const char* scenario, const double* relay_from_mun) {
    const kspcore_commnet_state s = net();
    const kspcore_body_state *mun = body("Mun"), *kerbin = body("Kerbin");
    const kspcore_vessel_state* v = active();
    kspcore_commnet_line path[8];
    const int n = kspcore_commnet_get_lines(sim, 1, path, 8);
    int i;
    CHECK(n >= 0 && n <= 8);
    CHECK(n == s.hops);
    fprintf(samples, "%s\t%.17g\t%.17g\t%.17g", scenario, v->com[0] - mun->position[0], v->com[1] - mun->position[1], v->com[2] - mun->position[2]);
    fprintf(samples, "\t%.17g\t%.17g\t%.17g", kerbin->position[0] - mun->position[0], kerbin->position[1] - mun->position[1],
            kerbin->position[2] - mun->position[2]);
    fprintf(samples, "\t%.17g\t%.17g\t%.17g\t%.17g", kerbin->rotation[0], kerbin->rotation[1], kerbin->rotation[2], kerbin->rotation[3]);
    for (i = 0; i < 3; ++i) fprintf(samples, "\t%.17g", relay_from_mun != NULL ? relay_from_mun[i] : 0.0);
    fprintf(samples, "\t%d\t%d\t%d\t%d\t%.17g", relay_from_mun != NULL, s.connected, s.connected_home, s.hops, s.strength);
    fprintf(samples, "\t%.17g\n", n > 0 ? sqrt(pow(path[0].from[0] - path[0].to[0], 2) + pow(path[0].from[1] - path[0].to[1], 2) +
                                                   pow(path[0].from[2] - path[0].to[2], 2))
                                        : 0.0);
}

/* the active vessel on a circular equatorial orbit of the Mun, `deg` degrees of mean anomaly */
static void mun_orbit(double deg) {
    char line[160];
    snprintf(line, sizeof line, "/setorbit Mun 260000 0 0 0 0 %.6f force", deg * 3.14159265358979323846 / 180.0);
    console(line);
    frames(150); /* the set-position cheat holds the vessel on rails and eases it in (the throttle is held back that long) */
}

/* the sweep's angle at which the probe is (connected != 0) or is not connected */
static double find_angle(int connected) {
    double deg;
    for (deg = 0.0; deg < 360.0; deg += 15.0) {
        mun_orbit(deg);
        if (net().connected == connected) return deg;
    }
    CHECK(0 && "no such place on the orbit");
    return 0.0;
}

static double science_of_save(const char* file) {
    kspcore_confignode *root = load_save(file), *game;
    double sci = -1.0;
    int i, n;
    game = kspcore_confignode_get_node(root, "GAME", 0);
    CHECK(game != NULL);
    n = kspcore_confignode_node_count(game);
    for (i = 0; i < n; ++i) {
        kspcore_confignode* s = kspcore_confignode_child_at(game, i);
        const char* name = kspcore_confignode_get_value(s, "name", 0);
        if (name != NULL && strcmp(name, "ResearchAndDevelopment") == 0) {
            const char* v = kspcore_confignode_get_value(s, "sci", 0);
            sci = v != NULL ? atof(v) : 0.0;
        }
    }
    kspcore_confignode_release(root);
    return sci;
}

static double science_now(const char* file) {
    save(file);
    return science_of_save(file);
}

/* runs the experiment of the first part that has one and presses Transmit; returns the science gained */
static double transmit_experiment(const char* file, int skip) {
    const double before = science_now(file);
    const uint32_t part = part_with_button(snap()->frame.active_vessel_id, "DeployExperiment", skip);
    CHECK(part != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)part, 0, 0.0, 0.0, "DeployExperiment");
    frames(5);
    command(KSPCORE_CMD_SCIENCE_TRANSMIT, 0, 0, 0.0, 0.0, NULL);
    frames(1500); /* 30 s: the packets */
    return science_now(file) - before;
}

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    long n;
    char* text;
    if (f == NULL) {
        printf("FAIL cannot read %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = (char*)calloc((size_t)n + 1, 1);
    if (fread(text, 1, (size_t)n, f) != (size_t)n) exit(1);
    fclose(f);
    return text;
}

/* kspcore_game_load_scene does not save: the flight is written to the persistent file first, as the pause menu's exit does */
static void to_space_center(void) {
    save("persistent");
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(2);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(5);
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(20);
}

/* "bench" as the ninth argument: the cost of a frame with 30 vessels, with the network and with it off (what the game did before) */
static double frame_ms(int n) {
    const clock_t t0 = clock();
    int i;
    for (i = 0; i < n; ++i) frames(1);
    return 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC / n;
}

static void measure(const char* where) {
    kspcore_commnet_settings s = settings();
    int round;
    for (round = 0; round < 3; ++round) {
        double on, off;
        s.enabled = 1;
        set_settings(s);
        frames(50);
        on = frame_ms(600);
        s.enabled = 0;
        set_settings(s);
        frames(50);
        off = frame_ms(600);
        printf("bench %s round %d: network off %.4f ms, on %.4f ms per frame\n", where, round, off, on);
    }
    s.enabled = 1;
    set_settings(s);
}

static int bench(const char* probe) {
    char line[160];
    int i;
    for (i = 0; i < 30; ++i) {
        launch(probe);
        snprintf(line, sizeof line, "/setorbit Kerbin %d 0 %d 0 0 %.4f force", 800000 + 40000 * i, (i * 7) % 90, 0.2 * i);
        console(line);
        frames(150); /* the orbit is set before the vessel is saved */
        to_space_center();
    }
    printf("bench: space center snapshot %u vessels\n", snap()->vessel_count);
    printf("bench: %u vessels, %d links\n", snap()->vessel_count, kspcore_commnet_get_lines(sim, 0, NULL, 0));
    measure("space center");
    fly("persistent", 0);
    frames(100);
    printf("bench: in flight %u vessels, %d links\n", snap()->vessel_count, kspcore_commnet_get_lines(sim, 0, NULL, 0));
    measure("flight");
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}

/* "crew" as the ninth argument and a station craft as the tenth (WP-39d): a two-seat lander can with a relay antenna as a control point,
 * behind the Mun with the probe. Its ModuleProbeControlPoint needs two pilots. The probe's link and control level with one pilot, with
 * two (Bill Kerman made a pilot in the save), and after one of them has gone outside. */
/* the vessel of the save that has a part of this name (the two craft share none of these) */
static int vessel_with_part(const kspcore_confignode* root, const char* part) {
    const kspcore_confignode* fs = flight_state(root);
    const kspcore_confignode *v, *p;
    int i, k;
    for (i = 0; (v = kspcore_confignode_get_node(fs, "VESSEL", i)) != NULL; ++i)
        for (k = 0; (p = kspcore_confignode_get_node(v, "PART", k)) != NULL; ++k)
            if (strcmp(text_of(p, "name"), part) == 0) return i;
    CHECK(0);
    return -1;
}

static void fly_with_part(const char* part) {
    kspcore_confignode* root;
    int index;
    save("crew");
    root = load_save("crew");
    index = vessel_with_part(root, part);
    kspcore_confignode_release(root);
    fly("crew", index);
    frames(60);
}

static void make_pilot(const char* file, const char* kerbal) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* roster = child(child(root, "GAME", 0), "ROSTER", 0);
    kspcore_confignode* k;
    int i, found = 0;
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), kerbal) == 0) {
            set_value(k, "trait", "Pilot");
            found = 1;
        }
    CHECK(found);
    store_save(root, file);
    kspcore_confignode_release(root);
}

/* the probe's state at its place beside the station, both behind the Mun */
static kspcore_commnet_state beside(const char* what) {
    kspcore_commnet_state st = net();
    printf("control point, %s: connected %d home %d level %d state %d\n", what, st.connected, st.connected_home, st.control_level,
           st.control_state);
    return st;
}

static int crew(const char* probe, const char* station) {
    kspcore_commnet_settings s;
    kspcore_commnet_state st;
    kspcore_eva_crew_member members[8];
    double behind;
    uint32_t pod = 0, i;
    size_t n = 0;
    int seat = -1;

    launch(probe);
    behind = find_angle(0);
    mun_orbit(behind);
    CHECK(net().connected == 0);
    to_space_center();
    launch(station);
    mun_orbit(behind + 10.0);
    CHECK(net().connected_home == 0); /* the station itself has no way home */
    fly_with_part("probeCoreOcto.v2");
    mun_orbit(behind);
    st = beside("one pilot aboard the station");
    CHECK(st.connected == 0 && st.control_level == 1);
    s = settings();
    s.require_signal_for_control = 1;
    set_settings(s);
    st = beside("one pilot, signal required");
    CHECK(st.control_level == 0);
    s = settings();
    s.require_signal_for_control = 0;
    set_settings(s);

    save("crew");
    make_pilot("crew", "Bill Kerman");
    CHECK(kspcore_game_load(sim, save_folder, "crew") == 1);
    fly_with_part("probeCoreOcto.v2");
    mun_orbit(behind);
    st = beside("two pilots");
    CHECK(st.connected == 1 && st.connected_home == 0 && st.control_level == 3);

    /* going outside needs the kerbals' prefab data (core/tools/wp32b/extract_eva_kerbals.py, never committed): not on CI */
    if (extraction_root == NULL) {
        printf("control point, a pilot going outside: skipped, no kerbal data\n");
    } else {
        fly_with_part("mk2LanderCabin.v2");
        for (i = 0; i < snap()->part_count && n == 0; ++i)
            if (snap()->parts[i].vessel_id == active()->id) {
                pod = snap()->parts[i].id;
                n = kspcore_eva_crew(sim, pod, members, 8);
            }
        CHECK(n == 2);
        for (i = 0; i < n; ++i)
            if (strcmp(members[i].name, "Jebediah Kerman") == 0) seat = (int)i;
        CHECK(seat >= 0);
        CHECK(kspcore_eva_start(sim, pod, seat, KSPCORE_EVA_ANY_HATCH) != 0);
        frames(60);
        fly_with_part("probeCoreOcto.v2");
        mun_orbit(behind);
        st = beside("one pilot gone outside");
        CHECK(st.connected == 0 && st.control_level == 1);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_commnet: crew ok\n");
    return 0;
}

int main(int argc, char** argv) {
    const char *probe, *relay;
    char* stations;
    kspcore_commnet_settings s;
    kspcore_commnet_state st;
    double behind, front, gain_front, gain_weak, gain_behind, gain_off, relay_from_mun[3], deg, weak_strength = 0.0;
    int stage, i, saw_two_hops = 0;

    if (argc < 9) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir probe.craft relay.craft stations.cfg samples.tsv\n", argv[0]);
        return 2;
    }
    probe = argv[5];
    relay = argv[6];
    stations = read_file(argv[7]);
    samples = fopen(argv[8], "w");
    CHECK(samples != NULL);
    if (argc > 11 && strcmp(argv[9], "crew") == 0) { /* argument 11: the extraction root, used when the kerbals are in it */
        static char path[1024];
        FILE* f;
        snprintf(path, sizeof path, "%s/eva/kerbals.json", argv[11]);
        f = fopen(path, "rb");
        if (f != NULL) {
            fclose(f);
            extraction_root = argv[11];
        }
    }
    start_game(argc, argv, "commnet_off"); /* before any station: a new game has CommNet off */

    /* ---- off: what the game did before ---------------------------------------------------------------------------------------- */
    CHECK(settings().enabled == 0);
    launch(probe);
    CHECK(net().running == 0 && net().has_vessel == 0);
    CHECK(kspcore_commnet_get_lines(sim, 0, NULL, 0) == 0);
    set_throttle(0.5);
    CHECK(throttle() == 0.5f);

    CHECK(kspcore_commnet_available(sim) == 0);
    CHECK(kspcore_commnet_set_stations(sim, "nonsense") == -1);
    CHECK(kspcore_commnet_set_stations(sim, stations) == 0);
    CHECK(kspcore_commnet_available(sim) == 1);

    /* ---- on: a science game (experiments and R&D) ------------------------------------------------------------------------------ */
    save_folder = "commnet_on";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SCIENCE_SANDBOX, save_folder) == 1);
    CHECK(settings().enabled == 1);
    if (argc > 9 && strcmp(argv[9], "bench") == 0) return bench(probe);
    if (argc > 10 && strcmp(argv[9], "crew") == 0) return crew(probe, argv[10]);
    CHECK(settings().require_signal_for_control == 0 && settings().plasma_blackout == 0 && settings().ground_stations == 1);
    launch(probe);
    st = net();
    CHECK(st.running == 1 && st.has_vessel == 1 && st.stations == 3);
    CHECK(st.connected == 1 && st.connected_home == 1 && st.control_level == 3 && st.signal == 4 && st.hops == 1);
    CHECK(kspcore_commnet_get_lines(sim, 0, NULL, 0) >= 1);
    s = settings();
    s.ground_stations = 0; /* only the space center */
    set_settings(s);
    CHECK(net().stations == 1 && net().connected_home == 1);
    save("on_pad");

    /* ---- around the Mun -------------------------------------------------------------------------------------------------------- */
    behind = find_angle(0);
    for (deg = 0.0; deg < 360.0; deg += 15.0) {
        mun_orbit(deg);
        sample("mun", NULL);
    }
    front = find_angle(1);

    /* full control with a link */
    mun_orbit(front);
    st = net();
    CHECK(st.connected == 1 && st.control_level == 3);
    set_throttle(0.5);
    CHECK(throttle() == 0.5f);

    /* without a link and without requireSignalForControl: partial control. No throttle steps; cut and full, and staging, remain */
    mun_orbit(behind);
    st = net();
    CHECK(st.connected == 0 && st.control_level == 1 && st.signal == 0 && st.hops == 0 && st.strength == 0.0);
    {
        const float held = throttle();
        set_throttle(0.3);
        CHECK(throttle() == held); /* refused */
    }
    set_throttle(1.0);
    CHECK(throttle() == 1.0f);
    set_throttle(0.3);
    CHECK(throttle() == 1.0f);
    save("behind_partial");

    /* requireSignalForControl: nothing works */
    s = settings();
    s.require_signal_for_control = 1;
    set_settings(s);
    st = net();
    CHECK(st.control_level == 0);
    set_throttle(0.0); /* not even cut */
    CHECK(throttle() == 1.0f);
    stage = stage_now();
    command(KSPCORE_CMD_STAGE, 0, 0, 0.0, 0.0, NULL);
    frames(5);
    CHECK(stage_now() == stage);
    save("behind_none");

    /* contact again: control comes back */
    mun_orbit(front);
    CHECK(net().connected == 1 && net().control_level == 3);
    set_throttle(0.4);
    CHECK(throttle() == 0.4f);
    set_throttle(0.0);
    s = settings();
    s.require_signal_for_control = 0;
    set_settings(s);
    save("front_full");

    /* ---- science: a strong link, a weak link, none ------------------------------------------------------------------------------ */
    console("/cheat infiniteelectricity on"); /* the hosted game does not run the probe's RTGs */
    mun_orbit(front);
    save("sci_base");
    gain_front = transmit_experiment("sci", 1); /* the same experiment three times from the same save */
    fly("sci_base", 0);
    frames(150);
    s = settings();
    s.enabled = 0; /* no network: the value before the signal bonus */
    set_settings(s);
    gain_off = transmit_experiment("sci", 1);
    fly("sci_base", 0);
    frames(150);
    s = settings();
    s.range_modifier = 1.0e-4f; /* range about the Mun's distance: a weak signal */
    s.dsn_modifier = 3.0e-4f;
    set_settings(s);
    st = net();
    CHECK(st.connected == 1 && st.strength < 0.9);
    sample("weak", NULL);
    weak_strength = st.strength;
    gain_weak = transmit_experiment("sci", 1);
    s.range_modifier = 1.0f;
    s.dsn_modifier = 1.0f;
    set_settings(s);
    mun_orbit(behind);
    CHECK(net().connected == 0);
    n_seen = 0;
    gain_behind = transmit_experiment("sci", 0);
    printf("science gained: strong link %.6f, weak link %.6f (strength %.4f), network off %.6f, no link %.6f\n", gain_front, gain_weak, weak_strength,
           gain_off, gain_behind);
    CHECK(gain_off > 0.0);
    CHECK(gain_front > gain_weak && gain_weak >= gain_off); /* the signal bonus grows with the strength */
        CHECK(gain_behind == 0.0);
    console("/cheat infiniteelectricity off");

    /* ---- save and load in every state ------------------------------------------------------------------------------------------- */
    fly("behind_partial", 0);
    frames(30);
    st = net();
    CHECK(st.running == 1 && st.connected == 0 && st.control_level == 1);
    fly("behind_none", 0);
    frames(30);
    CHECK(settings().require_signal_for_control == 1);
    st = net();
    CHECK(st.connected == 0 && st.control_level == 0);
    fly("front_full", 0);
    frames(30);
    CHECK(net().connected == 1 && net().control_level == 3);
    fly("on_pad", 0);
    frames(30);
    CHECK(net().connected_home == 1 && net().control_level == 3 && net().stations == 1);

    /* ---- a relay: two vessels ----------------------------------------------------------------------------------------------------- */
    mun_orbit(behind);
    CHECK(net().connected == 0);
    to_space_center();
    st = net();
    CHECK(st.running == 1 && st.stations == 1 && st.has_vessel == 0);
    launch(relay);
    /* over the Mun's pole, far out: it sees the far side of the Mun and Kerbin */
    console("/setorbit Mun 1500000 0 90 0 0 1.5707963267948966 force");
    CHECK(net().connected_home == 1);
    {
        const kspcore_body_state* mun = body("Mun");
        const kspcore_vessel_state* v = active();
        for (i = 0; i < 3; ++i) relay_from_mun[i] = v->com[i] - mun->position[i];
    }
    to_space_center();
    fly("persistent", 0);
    frames(30);
    for (deg = 0.0; deg < 360.0; deg += 15.0) {
        kspcore_commnet_line lines[8];
        mun_orbit(deg);
        sample("relay", relay_from_mun);
        st = net();
        if (st.connected_home && st.hops == 2) {
            ++saw_two_hops;
            CHECK(kspcore_commnet_get_lines(sim, 1, lines, 8) == 2);
            CHECK(lines[0].on_path == 1 && strcmp(lines[1].to_name, "Test Home") == 0);
            CHECK(kspcore_commnet_get_lines(sim, 0, lines, 8) >= 2);
        }
    }
    CHECK(saw_two_hops > 0);

    /* ---- plasma blackout: a fall into Kerbin at 2.9 km/s, with the difficulty switch on and off --------------------------------- */
    {
        int pass, i, seen[2] = {0, 0};
        for (pass = 0; pass < 2; ++pass) {
            s = settings();
            s.plasma_blackout = pass == 0;
            set_settings(s);
            console("/setorbit Kerbin 1260000 0.5 0 0 0 0 force");
            for (i = 0; i < 60; ++i) {
                frames(5);
                if (net().in_plasma) seen[pass] = 1;
            }
            printf("plasma blackout %s: in_plasma seen %d\n", pass == 0 ? "on" : "off", seen[pass]);
        }
        CHECK(seen[0] == 1 && seen[1] == 0);
    }

    /* ---- switched off in flight ------------------------------------------------------------------------------------------------- */
    s = settings();
    s.require_signal_for_control = 1;
    set_settings(s);
    s.enabled = 0;
    set_settings(s);
    CHECK(net().running == 0);
    set_throttle(0.7);
    CHECK(throttle() == 0.7f);
    s.enabled = 1;
    set_settings(s);
    CHECK(net().running == 1 && net().has_vessel == 1);

    /* ---- the tracking station has the network too ------------------------------------------------------------------------------- */
    to_space_center();
    CHECK(kspcore_game_load_scene(sim, KSPCORE_SCENE_TRACKSTATION) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_TRACKSTATION) == 1);
    frames(10);
    CHECK(net().running == 1 && net().stations == 1); /* ground stations are still off in this game: the space centre only */

    fclose(samples);
    free(stations);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_commnet: ok\n");
    return 0;
}
