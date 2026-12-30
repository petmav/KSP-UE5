/*
 * WP-54e: a Making History mission played in the game host through the C ABI. The missions are SYNTHETIC (written here, in the
 * .mission format of Mission.Load; none is taken from the game): node names, altitudes and scores are this file's own, and every
 * expected value below follows from that text and the cited C#.
 *
 * "Ladder": a craft of the repository on the launch pad (ActionCreateVessel docked to the start node), a briefing, two altitude
 * objectives (TestVesselAltitude) with a completion score each, the second one the end node. Flown by staging; saved after the first
 * objective, left, resumed, finished.
 *
 * "Yard": a test play with every other starting action docked beside the craft (asteroid, comet, kerbal, flag), the automatic
 * checkpoint and the score rules.
 *
 *   capi_mission <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0777)
#endif

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_commnet.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_inventory.h"
#include "kspcore/kspcore_space_center.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_view.h"

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            printf("FAIL %s:%d: %s (last error: %s)\n", __FILE__, __LINE__, #cond, kspcore_last_error()); \
            kspcore_game_shutdown();                                                                    \
            exit(1);                                                                                    \
        }                                                                                               \
    } while (0)

static kspcore_sim* sim;
static float real_time;
static char root[1024]; /* the parent of saves_dir: KSP's ApplicationRootPath */

static void on_log(int level, const char* message, void* user) {
    (void)user;
    if (level > 0) printf("log %d: %s\n", level, message);
}

static void frame(void) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
}
static void frames(int n) {
    int i;
    for (i = 0; i < n; ++i) frame();
}
static void load_requested(int scene) {
    frames(1);
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    CHECK(kspcore_game_current_scene(sim) == scene);
}
static void command(int kind, double d0) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.d0 = d0;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    frames(1);
}

/* ---- files ------------------------------------------------------------------------------------------------------- */

static void make_dirs(const char* path) {
    char p[1024];
    size_t i;
    snprintf(p, sizeof p, "%s", path);
    for (i = 1; p[i] != 0; ++i)
        if (p[i] == '/' || p[i] == '\\') {
            const char was = p[i];
            p[i] = 0;
            MKDIR(p);
            p[i] = was;
        }
}
static void write_file(const char* path, const char* text) {
    FILE* f;
    make_dirs(path);
    f = fopen(path, "wb");
    CHECK(f != NULL);
    CHECK(fwrite(text, 1, strlen(text), f) == strlen(text));
    fclose(f);
}
static void copy_file(const char* from, const char* to) {
    static char buffer[1 << 20];
    FILE *a, *b;
    size_t n;
    make_dirs(to);
    a = fopen(from, "rb");
    b = fopen(to, "wb");
    CHECK(a != NULL && b != NULL);
    while ((n = fread(buffer, 1, sizeof buffer, a)) > 0) CHECK(fwrite(buffer, 1, n, b) == n);
    fclose(a);
    fclose(b);
}
static int file_exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f != NULL) fclose(f);
    return f != NULL;
}
static int file_contains(const char* path, const char* needle) {
    static char buffer[1 << 23];
    FILE* f = fopen(path, "rb");
    size_t n;
    if (f == NULL) return 0;
    n = fread(buffer, 1, sizeof buffer - 1, f);
    buffer[n] = 0;
    fclose(f);
    return strstr(buffer, needle) != NULL;
}
/* lines of the file that equal `line` after their leading tabs */
static int count_lines(const char* path, const char* line) {
    char buffer[4096];
    FILE* f = fopen(path, "r");
    int n = 0;
    if (f == NULL) return -1;
    while (fgets(buffer, sizeof buffer, f) != NULL) {
        const char* p = buffer;
        while (*p == '\t' || *p == ' ') ++p;
        if (strncmp(p, line, strlen(line)) == 0 && (p[strlen(line)] == '\n' || p[strlen(line)] == '\r' || p[strlen(line)] == 0)) ++n;
    }
    fclose(f);
    return n;
}
/* a VESSEL node of the save with this persistentId and name (ProtoVessel.Save writes them one after the other) */
static int has_vessel(const char* path, const char* id, const char* name) {
    char buffer[4096], wanted[2][128], last[4096] = "";
    FILE* f = fopen(path, "r");
    int found = 0;
    if (f == NULL) return 0;
    snprintf(wanted[0], sizeof wanted[0], "persistentId = %s", id);
    snprintf(wanted[1], sizeof wanted[1], "name = %s", name);
    while (fgets(buffer, sizeof buffer, f) != NULL) {
        const char* p = buffer;
        while (*p == '\t') ++p;
        if (strncmp(p, wanted[1], strlen(wanted[1])) == 0 && strncmp(last, wanted[0], strlen(wanted[0])) == 0) ++found;
        snprintf(last, sizeof last, "%s", p);
    }
    fclose(f);
    return found;
}
/* the first line beginning with `key` after the VESSEL node's name line */
static double vessel_value(const char* path, const char* name, const char* key) {
    char buffer[4096], wanted[128];
    FILE* f = fopen(path, "r");
    int in = 0;
    double value = 1e30;
    if (f == NULL) return value;
    snprintf(wanted, sizeof wanted, "name = %s", name);
    while (fgets(buffer, sizeof buffer, f) != NULL) {
        const char* p = buffer;
        while (*p == '\t') ++p;
        if (strncmp(p, wanted, strlen(wanted)) == 0) in = 1;
        if (in && strncmp(p, key, strlen(key)) == 0) {
            value = atof(p + strlen(key));
            break;
        }
    }
    fclose(f);
    return value;
}
static const char* in_root(const char* rest) {
    static char path[4][1024];
    static int i;
    i = (i + 1) % 4;
    snprintf(path[i], sizeof path[i], "%s/%s", root, rest);
    return path[i];
}

/* ---- the synthetic mission ----------------------------------------------------------------------------------------- */

#define ID_START "a0000000-0000-0000-0000-000000000001"
#define ID_SPAWN "a0000000-0000-0000-0000-000000000002"
#define ID_LOW "a0000000-0000-0000-0000-000000000003"
#define ID_HIGH "a0000000-0000-0000-0000-000000000004"
#define VESSEL_ID "4242"
#define LOW_ALT 250.0
#define HIGH_ALT 900.0
#define LOW_SCORE 40.0
#define HIGH_SCORE 25.0

/* a node reached when the mission's vessel is above `altitude`, which awards `score` (ActionMissionScore, ScoreModule_Completion) */
#define ALTITUDE_NODE(id, from, title, altitude, score, extra)                                                                        \
    "NODE\n{\ntitle = " title "\nid = " id "\nisObjective = True\nFROMNODES\n{\nNODE\n{\nnodeID = " from "\n}\n}\n" extra                                                       \
    "TESTGROUPS\n{\nTESTGROUP\n{\ntitle = Test Group\nTESTMODULE\n{\nname = TestVesselAltitude\nvesselID = " VESSEL_ID          \
    "\naltitude = " altitude "\ncomparisonOperator = GreaterThan\n}\n}\n}\n"                                                    \
    "ACTIONS\n{\nACTIONMODULE\n{\nname = ActionMissionScore\nSCOREMODULES\n{\nSCOREMODULE\n{\nname = ScoreModule_Completion\n"  \
    "bonusScore = " score "\n}\n}\n}\n}\n}\n"

static const char* const ladder_mission =
    "MISSION\n{\nid = b0000000-0000-0000-0000-000000000001\ntitle = Altitude ladder\nbriefing = Climb twice.\n"
    "expansionVersion = 1.12.0\nisScoreEnabled = True\nmaxScore = 65\n"
    "SITUATION\n{\nstartType = VesselList\nstartVessel = " VESSEL_ID "\nstartUT = 7200\nshowBriefing = True\n}\n"
    "NODES\n{\n"
    "NODE\n{\ntitle = Start\nid = " ID_START "\nisStartNode = True\nTONODEIDS\n{\nnodeID = " ID_LOW "\n}\n"
    "DOCKEDNODEIDS\n{\nnodeID = " ID_SPAWN "\n}\n}\n"
    "NODE\n{\ntitle = Spawn\nid = " ID_SPAWN "\ndockParentNodeID = " ID_START "\n"
    "ACTIONS\n{\nACTIONMODULE\n{\nname = ActionCreateVessel\nVESSELSITUATION\n{\npersistentId = " VESSEL_ID "\n"
    "ship = Ladder rocket\nfocusonSpawn = True\nplayerCreated = False\ncraftFile = Ladder.craft\n"
    "LOCATION\n{\nsit = PRELAUNCH\nlaunchSite = LaunchPad\nfacility = VAB\n}\n}\n}\n}\n}\n"
    ALTITUDE_NODE(ID_LOW, ID_START, "Low rung", "250", "40", "TONODEIDS\n{\nnodeID = " ID_HIGH "\n}\n")
    ALTITUDE_NODE(ID_HIGH, ID_LOW, "High rung", "900", "25", "isEndNode = True\nmissionEndOptions = Success\nmessage = Both rungs climbed.\n")
    "}\n}\n";

/* ---- helpers --------------------------------------------------------------------------------------------------------- */

static kspcore_mission_state state(void) {
    kspcore_mission_state s;
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_mission_get_state(sim, &s) == 1);
    return s;
}
static kspcore_mission_objective objective(int i) {
    kspcore_mission_objective o;
    memset(&o, 0, sizeof o);
    o.struct_size = sizeof o;
    CHECK(kspcore_mission_get_objective(sim, i, &o) == 1);
    return o;
}
static double altitude(void) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    CHECK(s->vessel_count >= 1);
    return s->vessels[0].altitude;
}
static void print_state(const char* label) {
    const kspcore_mission_state s = state();
    const kspcore_snapshot_view* v = kspcore_snapshot(sim);
    printf("%s: state %d node '%s' score %g/%g objectives %d dialogs %d end_serial %u; vessels %u parts %u alt %.1f ut %.2f\n", label,
           s.state, s.active_node_title, s.score, s.max_score, s.objective_count, s.dialog_count, s.end_serial, v->vessel_count,
           v->part_count, v->vessel_count ? v->vessels[0].altitude : 0.0, v->frame.ut);
}
/* frames until the active node is `title` (or the mission ended); the altitude of that frame */
static double fly_to(const char* title, int limit) {
    int i;
    for (i = 0; i < limit; ++i) {
        const kspcore_mission_state s = state();
        if (strcmp(s.active_node_title, title) == 0) return altitude();
        CHECK(s.state == KSPCORE_MISSION_RUNNING);
        frames(1);
        if (i % 500 == 499) print_state("flying");
    }
    print_state("limit");
    CHECK(0 && "the node was not reached");
    return 0.0;
}

static void ladder(const char* craft) {
    static const char* const stale[] = {"saves/missions/Ladder/persistent.sfs", "saves/missions/Ladder/midflight.sfs",
                                        "saves/missions/Ladder/persistent.loadmeta", "saves/missions/Ladder/midflight.loadmeta",
                                        "Missions/MissionScoreInfo.cfg"};
    kspcore_mission_state s;
    kspcore_mission_objective o;
    size_t i;
    double at_low, saved_score, saved_altitude, at_high;
    uint32_t parts;

    for (i = 0; i < sizeof stale / sizeof stale[0]; ++i) remove(in_root(stale[i]));
    write_file(in_root("Missions/Ladder/persistent.mission"), ladder_mission);
    copy_file(craft, in_root("Missions/Ladder/Ships/VAB/Ladder.craft"));

    CHECK(kspcore_mission_start(sim, "Ladder", KSPCORE_MISSION_USER, 0) == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    frames(5);
    print_state("started");
    s = state();
    CHECK(s.state == KSPCORE_MISSION_RUNNING);
    CHECK(strcmp(s.title, "Altitude ladder") == 0);
    CHECK(strcmp(s.active_node_title, "Start") == 0 && strcmp(s.active_node_id, "a0000000-0000-0000-0000-000000000001") == 0);
    CHECK(s.score_enabled == 1 && s.score == 0.0 && s.max_score == LOW_SCORE + HIGH_SCORE);
    CHECK(s.objective_count == 2);
    /* the briefing (MissionSystem.CheckFireBriefingDialog) is open until its button is pressed */
    CHECK(s.dialog_count == 1 && strstr(s.dialog_message, "Climb twice.") != NULL);
    printf("dialog: '%s' / '%s' [%s]\n", s.dialog_heading, s.dialog_message, s.dialog_button);
    CHECK(s.end_message[0] == 0 && s.end_serial == 0);
    o = objective(0);
    CHECK(strcmp(o.title, "Low rung") == 0 && o.reached == 0 && o.active == 0);
    o = objective(1);
    CHECK(strcmp(o.title, "High rung") == 0 && o.reached == 0);
    printf("objectives:\n%s\n", kspcore_mission_objectives_text(sim));
    CHECK(strstr(kspcore_mission_objectives_text(sim), "Low rung") != NULL);
    /* the craft of the mission folder, on the pad: every PART of the file */
    {
        const kspcore_snapshot_view* v = kspcore_snapshot(sim);
        CHECK(v->vessel_count == 1);
        parts = v->part_count;
        CHECK(parts == 21); /* the PART blocks of PhysProf-S.craft */
        CHECK(altitude() < LOW_ALT);
    }
    CHECK(kspcore_mission_close_dialog(sim) == 1);
    frames(100);
    CHECK(state().dialog_count == 0);
    CHECK(kspcore_mission_close_dialog(sim) == 0);
    CHECK(strcmp(state().active_node_title, "Start") == 0); /* standing on the pad reaches nothing */

    command(KSPCORE_CMD_THROTTLE, 1.0);
    printf("staging before: current %d of %u\n", kspcore_view_staging(sim)->current_stage, kspcore_view_staging(sim)->stage_count);
    command(KSPCORE_CMD_STAGE, 0.0);
    frames(20);
    printf("staging after: current %d throttle %g sit %d thrust %g flags %u\n", kspcore_view_staging(sim)->current_stage, kspcore_view_flight(sim)->throttle,
           kspcore_snapshot(sim)->vessels[0].situation, kspcore_view_flight(sim)->g_force, kspcore_snapshot(sim)->vessels[0].flags);
    frames(50);
    CHECK(kspcore_game_save(sim, "missions/Ladder", "dbg") == 1);
    at_low = fly_to("Low rung", 3000);
    frames(2);
    print_state("low rung");
    s = state();
    CHECK(at_low > LOW_ALT && at_low < HIGH_ALT);
    CHECK(s.state == KSPCORE_MISSION_RUNNING && s.score == LOW_SCORE);
    CHECK(objective(0).reached == 1 && objective(0).active == 1);
    CHECK(objective(1).reached == 0);
    /* not a test play: no automatic checkpoint (MissionSystem.onMissionNodeChanged) */
    CHECK(!file_exists(in_root("saves/missions/Ladder/checkpoint_" ID_LOW ".sfs")));
    printf("next objective flags: %d %d\n", objective(0).next, objective(1).next);

    /* save in the middle, leave, resume */
    /* GamePersistence.SaveGame: F5 is refused while the craft climbs close to the ground (QuickSaveLoad.QuickSave) */
    CHECK(kspcore_game_save(sim, "missions/Ladder", "midflight") == 1);
    saved_score = state().score;
    saved_altitude = altitude();
    CHECK(file_exists(in_root("saves/missions/Ladder/midflight.sfs")));
    CHECK(file_contains(in_root("saves/missions/Ladder/midflight.sfs"), "name = MissionSystem"));
    CHECK(file_contains(in_root("saves/missions/Ladder/midflight.sfs"), "Mode = MISSION"));
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_mission_get_state(sim, &s) == 0); /* no mission in the main menu */

    {
        const kspcore_snapshot_view* v;
        uint32_t i;
        int requested = -1;
        /* the mission dialog's Resume: the mission's persistent.sfs, saved in flight at the vessel's spawn (Mission.cs:869) */
        CHECK(kspcore_mission_start(sim, "Ladder", KSPCORE_MISSION_USER, 0) == 1);
        frames(1);
        v = kspcore_snapshot(sim);
        for (i = 0; i < v->event_count; ++i)
            if (v->events[i].kind == KSPCORE_EVENT_SCENE_LOAD_REQUESTED) requested = v->events[i].a;
        CHECK(requested == KSPCORE_SCENE_FLIGHT);
    }
    CHECK(kspcore_game_fly_vessel(sim, "missions/Ladder", "midflight", -1) == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    frames(5);
    print_state("resumed");
    s = state();
    CHECK(s.state == KSPCORE_MISSION_RUNNING && strcmp(s.active_node_title, "Low rung") == 0);
    CHECK(s.score == saved_score && s.score == LOW_SCORE);
    CHECK(s.dialog_count == 0);
    CHECK(objective(0).reached == 1 && objective(1).reached == 0);
    CHECK(kspcore_snapshot(sim)->part_count == parts);
    printf("saved at %.1f, resumed at %.1f\n", saved_altitude, altitude());
    CHECK(fabs(altitude() - saved_altitude) < 50.0); /* five frames of flight */

    command(KSPCORE_CMD_THROTTLE, 1.0);
    at_high = fly_to("High rung", 6000);
    frames(5);
    print_state("end");
    s = state();
    CHECK(at_high > HIGH_ALT);
    CHECK(s.state == KSPCORE_MISSION_SUCCEEDED);
    CHECK(s.score == LOW_SCORE + HIGH_SCORE);
    CHECK(strcmp(s.end_message, "Both rungs climbed.") == 0);
    CHECK(s.end_serial == 1);
    printf("end score text:\n%s\n", s.end_score_text);
    CHECK(s.end_score_text[0] != 0);
    /* Mission.UpdateMission: an ended mission does not end again */
    frames(50);
    CHECK(state().end_serial == 1 && state().score == LOW_SCORE + HIGH_SCORE);
    /* MissionSystem.onMissionEnded (MissionSystem.cs): not a test play, so the score is recorded */
    CHECK(file_exists(in_root("Missions/MissionScoreInfo.cfg")));
    CHECK(file_contains(in_root("Missions/MissionScoreInfo.cfg"), "b0000000-0000-0000-0000-000000000001"));
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
}

/* ---- "Yard": the starting actions beside the craft, a test play -------------------------------------------------------- */

#define ID_READY "a0000000-0000-0000-0000-000000000005"
#define ID_TOP "a0000000-0000-0000-0000-000000000006"

/* a node docked to the start node with one action */
#define DOCKED(id, title, action)                                                                                               \
    "NODE\n{\ntitle = " title "\nid = " id "\ndockParentNodeID = " ID_START "\nACTIONS\n{\nACTIONMODULE\n{\n" action "}\n}\n}\n"
#define DOCK_ID(n) "d0000000-0000-0000-0000-00000000000" n

static int editor_runs(void) {
    kspcore_editor_view v;
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    return kspcore_editor_get(sim, &v);
}

static const char* const yard_mission =
    "MISSION\n{\nid = b0000000-0000-0000-0000-000000000002\ntitle = Yard\nbriefing = Look around.\n"
    "expansionVersion = 1.12.0\nisScoreEnabled = True\nmaxScore = 10\n"
    "SITUATION\n{\nstartType = VesselList\nstartVessel = " VESSEL_ID "\nstartUT = 7200\nshowBriefing = False\n"
    /* the mission's own roster: the walker is a named kerbal of it (the host has no name lists to make one up) */
    "ROSTER\n{\nKERBAL\n{\nname = Yard Walker\ngender = Male\ntype = Crew\ntrait = Pilot\nbrave = 0.5\ndumb = 0.5\nstate = Available\nidx = -1\n}\n}\n}\n"
    "NODES\n{\n"
    "NODE\n{\ntitle = Start\nid = " ID_START "\nisStartNode = True\nTONODEIDS\n{\nnodeID = " ID_READY "\n}\n"
    "DOCKEDNODEIDS\n{\nnodeID = " ID_SPAWN "\nnodeID = " DOCK_ID("1") "\nnodeID = " DOCK_ID("2") "\nnodeID = " DOCK_ID("3")
    "\nnodeID = " DOCK_ID("4") "\nnodeID = " DOCK_ID("5") "\nnodeID = " DOCK_ID("6") "\n}\n}\n"
    DOCKED(ID_SPAWN, "Spawn",
           "name = ActionCreateVessel\nVESSELSITUATION\n{\npersistentId = " VESSEL_ID "\nship = Yard rocket\nfocusonSpawn = True\n"
           "playerCreated = False\ncraftFile = Yard.craft\nLOCATION\n{\nsit = PRELAUNCH\nlaunchSite = LaunchPad\nfacility = VAB\n}\n}\n")
    DOCKED(DOCK_ID("1"), "Rock",
           "name = ActionCreateAsteroid\nasteroidName = Yard rock\nasteroidSeed = 12345\nasteroidClass = B\nasteroidType = Regular\n"
           "persistentId = 5001\nlocationChoice = orbit\nORBITDATA\n{\nSMA = 750000\nECC = 0.01\nMNA = 1\nEPH = 7200\nREF = 1\n}\n")
    DOCKED(DOCK_ID("2"), "Snow",
           "name = ActionCreateComet\ncometName = Yard comet\ncometSeed = 777\ncometClass = C\ncometType = intermediate\n"
           "persistentId = 5002\nlocationChoice = orbit\nORBITDATA\n{\nSMA = 900000\nECC = 0.02\nMNA = 2\nEPH = 7200\nREF = 1\n}\n")
    DOCKED(DOCK_ID("3"), "Walker",
           "name = ActionCreateKerbal\nkerbalName = Yard Walker\npersistentId = 5003\nlocationChoice = orbit\nORBITDATA\n{\nSMA = 800000\nECC = 0\n"
           "MNA = 3\nEPH = 7200\nREF = 1\n}\n")
    DOCKED(DOCK_ID("4"), "Marker",
           "name = ActionCreateFlag\nsiteName = Yard marker\nplaqueText = Planted for the test\npersistentId = 5004\n"
           "bodyName = Kerbin\nlat = -0.1\nlon = -74.6\nalt = 68\n")
    DOCKED(DOCK_ID("5"), "Stranger", /* WP-FIX-27: no kerbalName, so one is generated */
           "name = ActionCreateKerbal\npersistentId = 5005\nlocationChoice = orbit\nORBITDATA\n{\nSMA = 850000\nECC = 0\n"
           "MNA = 4\nEPH = 7200\nREF = 1\n}\n")
    DOCKED(DOCK_ID("6"), "Strip", /* WP-FIX-27: a second craft, on the runway */
           "name = ActionCreateVessel\nVESSELSITUATION\n{\npersistentId = 4243\nship = Yard plane\nplayerCreated = False\ncraftFile = Yard.craft\n"
           "LOCATION\n{\nsit = PRELAUNCH\nlaunchSite = Runway\nfacility = VAB\n}\n}\n")
    ALTITUDE_NODE(ID_READY, ID_START, "Ready", "50", "6", "TONODEIDS\n{\nnodeID = " ID_TOP "\n}\n")
    ALTITUDE_NODE(ID_TOP, ID_READY, "Top", "300", "4", "isEndNode = True\nmissionEndOptions = Fail\nmessage = Out of the yard.\n")
    "}\n}\n";

static void yard(const char* craft) {
    static const char* const stale[] = {"saves/test_missions/Yard/persistent.sfs", "saves/test_missions/Yard/start.sfs",
                                        "saves/test_missions/Yard/checkpoint_" ID_READY ".sfs",
                                        "saves/test_missions/Yard/persistent.loadmeta",
                                        "saves/test_missions/Yard/checkpoint_" ID_TOP ".sfs"};
    static const struct {
        const char* line;
        const char* what;
    } expected[] = {
        {"name = Yard rocket", "the craft"},
        {"name = Yard rock", "ActionCreateAsteroid"},
        {"name = PotatoRoid", "its part (ActionCreateAsteroid.cs:114)"},
        {"name = Yard comet", "ActionCreateComet"},
        {"name = PotatoComet", "its part (ActionCreateComet.cs:114)"},
        {"typeName = intermediate", "the comet's definition (CometManager.GenerateDefinition)"},
        {"name = Yard marker", "ActionCreateFlag"},
        {"PlaqueText = Planted for the test", "the flag's plaque (ActionCreateFlag.cs:71)"},
        {"crew = Yard Walker", "its crew member"},
    };
    const char* start = "saves/test_missions/Yard/start.sfs";
    size_t i;
    kspcore_mission_state s;

    for (i = 0; i < sizeof stale / sizeof stale[0]; ++i) remove(in_root(stale[i]));
    write_file(in_root("Missions/Yard/persistent.mission"), yard_mission);
    copy_file(craft, in_root("Missions/Yard/Ships/VAB/Yard.craft"));
    CHECK(kspcore_settings_set("MISSION_TEST_AUTOMATIC_CHECKPOINTS", "True") == 1);

    CHECK(kspcore_mission_start(sim, "Yard", KSPCORE_MISSION_USER, KSPCORE_MISSION_START_TEST) == 1);
    CHECK(editor_runs() == 0);
    load_requested(KSPCORE_SCENE_FLIGHT);
    frames(100);
    print_state("yard");
    s = state();
    CHECK(s.dialog_count == 0); /* showBriefing = False */
    CHECK(strcmp(s.active_node_title, "Ready") == 0 && s.score == 6.0);
    CHECK(kspcore_game_save(sim, "test_missions/Yard", "start") == 1);
    for (i = 0; i < sizeof expected / sizeof expected[0]; ++i) {
        const int n = count_lines(in_root(start), expected[i].line);
        printf("%s: %d of '%s'\n", expected[i].what, n, expected[i].line);
    }
    for (i = 0; i < sizeof expected / sizeof expected[0]; ++i) CHECK(count_lines(in_root(start), expected[i].line) == 1);
    /* the vessels carry the ids the mission gives them, and no starting action made a second one */
    CHECK(has_vessel(in_root(start), VESSEL_ID, "Yard rocket") == 1);
    CHECK(has_vessel(in_root(start), "5001", "Yard rock") == 1);
    CHECK(has_vessel(in_root(start), "5002", "Yard comet") == 1);
    CHECK(has_vessel(in_root(start), "5004", "Yard marker") == 1);
    /* WP-FIX-27: the generated kerbal (CrewGenerator over the game's name tables; the last name is "Kerman") is crew of a vessel of its own */
    CHECK(count_lines(in_root(start), "persistentId = 5005") >= 1);
    CHECK(count_lines(in_root(start), "type = EVA") == 2);
    CHECK(count_lines(in_root(start), "VESSEL") == 7);
    CHECK(kspcore_snapshot(sim)->vessel_count == 7);
    /* the runway's spawn point, not the pad's (the pad is at -74.56, the west end of the runway at -74.72) */
    {
        const double lon = vessel_value(in_root(start), "Yard plane", "lon = ");
        printf("runway craft: lon %.4f\n", lon);
        CHECK(lon > -74.76 && lon < -74.68);
    }
    /* MissionSystem.onMissionNodeChanged: a test play with the setting on writes a checkpoint for the node, standing still */
    CHECK(file_exists(in_root("saves/test_missions/Yard/checkpoint_" ID_READY ".sfs")));
    CHECK(kspcore_settings_set("MISSION_TEST_AUTOMATIC_CHECKPOINTS", "False") == 1);

    command(KSPCORE_CMD_THROTTLE, 1.0);
    command(KSPCORE_CMD_STAGE, 0.0);
    fly_to("Top", 3000);
    frames(5);
    s = state();
    CHECK(s.state == KSPCORE_MISSION_FAILED); /* missionEndOptions = Fail */
    CHECK(s.score == 10.0 && strcmp(s.end_message, "Out of the yard.") == 0 && s.end_serial == 2);
    /* the setting was off again when the end node became active */
    CHECK(!file_exists(in_root("saves/test_missions/Yard/checkpoint_" ID_TOP ".sfs")));
    /* a test play records no score */
    CHECK(!file_contains(in_root("Missions/MissionScoreInfo.cfg"), "b0000000-0000-0000-0000-000000000002"));
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
}

/* WP-39d (argument 6, a STATION file): the communication network in a mission is what the mission's difficulty says, and off without
 * ground stations. The same synthetic mission with a PARAMETERS node in its SITUATION, each variant under its own name. */
static int mission_network(const char* craft, const char* name, int enabled) {
    static char text[8192];
    char file[128], ship[128];
    const char* at = strstr(ladder_mission, "showBriefing = True\n");
    kspcore_commnet_state n;
    CHECK(at != NULL);
    at += strlen("showBriefing = True\n");
    snprintf(text, sizeof text, "%.*sPARAMETERS\n{\nDIFFICULTY\n{\nEnableCommNet = %s\n}\n}\n%s", (int)(at - ladder_mission), ladder_mission,
             enabled ? "True" : "False", at);
    snprintf(file, sizeof file, "Missions/%s/persistent.mission", name);
    write_file(in_root(file), text);
    snprintf(ship, sizeof ship, "Missions/%s/Ships/VAB/Ladder.craft", name);
    copy_file(craft, in_root(ship));
    CHECK(kspcore_mission_start(sim, name, KSPCORE_MISSION_USER, 0) == 1);
    load_requested(KSPCORE_SCENE_FLIGHT);
    frames(10);
    memset(&n, 0, sizeof n);
    n.struct_size = sizeof n;
    CHECK(kspcore_commnet_get_state(sim, &n) == 0);
    printf("mission %s: EnableCommNet %d, network running %d, stations %d, connected home %d\n", name, enabled, n.running, n.stations,
           n.connected_home);
    CHECK(n.running == 0 || (n.stations > 0 && n.connected_home == 1));
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    return n.running;
}

static void network(const char* craft, const char* stations_path) {
    static char stations[65536];
    FILE* f = fopen(stations_path, "rb");
    size_t length;
    CHECK(f != NULL);
    length = fread(stations, 1, sizeof stations - 1, f);
    fclose(f);
    stations[length] = 0;
    CHECK(mission_network(craft, "SignalNoData", 1) == 0);
    CHECK(kspcore_commnet_set_stations(sim, stations) == 0);
    CHECK(mission_network(craft, "SignalOn", 1) == 1);
    CHECK(mission_network(craft, "SignalOff", 0) == 0);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    char* slash;

    if (argc < 6) {
        printf("usage: capi_mission game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(root, sizeof root, "%s", argv[4]);
    slash = strrchr(root, '/');
    CHECK(slash != NULL);
    *slash = 0;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    kspcore_set_log_callback(on_log, NULL);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);

    /* the repository's GameData has no SquadExpansion folder: without the override there is no Making History */
    CHECK(kspcore_mission_start(sim, "Ladder", KSPCORE_MISSION_USER, 0) == 0);
    CHECK(strstr(kspcore_last_error(), "Making History") != NULL);
    CHECK(kspcore_mission_set_expansion_installed(sim, 1) == 1);
    CHECK(kspcore_mission_start(sim, "NoSuchMission", KSPCORE_MISSION_USER, 0) == 0);

    if (argc > 7) { /* WP-FIX-27: the game's kerbal name tables (core/testdata/crew-names), as the shell hands them over */
        static char names[600000];
        FILE* f = fopen(argv[7], "rb");
        size_t got;
        CHECK(f != NULL);
        got = fread(names, 1, sizeof names - 1, f);
        fclose(f);
        CHECK(got > 0 && got < sizeof names - 1);
        names[got] = 0;
        CHECK(kspcore_sc_set_prefab_data(sim, names) == 0);
    }
    ladder(argv[5]);
    /* WP-41a: a mission started while an editor is open closes the editor */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "vab_first") == 1);
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    load_requested(KSPCORE_SCENE_EDITOR);
    frames(2);
    CHECK(editor_runs() == 1);
    /* WP-FIX-16: the crew steps of the editor start from the manifest that the mission's ship left in ShipConstruction.ShipManifest */
    CHECK(kspcore_editor_load_craft(sim, argv[5], 0) == 1);
    frames(2);
    kspcore_inventory_containers(sim, NULL, 0);
    yard(argv[5]);
    if (argc > 6) {
        CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
        frames(1);
        CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
        network(argv[5], argv[6]);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_mission: ok\n");
    return 0;
}
