/*
 * WP-32b: a kerbal outside the ship, through the C ABI alone (kspcore_eva.h, the input layer, the snapshot and the save files).
 *
 * The expected numbers are in tests/data/wp32b/eva_reference.h: tools/wp32b/reference.py computes them from the part configs, Physics.cfg
 * and the C# formulas, without the port. The kerbal's colliders, clips and pivots and the hatch and ladder of the pod are SYNTHETIC
 * (tools/wp32b/make_test_data.py: the repository has no kerbal prefab and no pod model); no expected value of eva_reference.h depends on them.
 *
 * Without further arguments (capi.eva), with a pod whose ladder reaches the ground:
 *   pad      Kerbal X on the pad: refusals, a kerbal leaves, climbs down the ladder, walks out, turns, walks back, runs, jumps, takes an EVA
 *            report, climbs up and boards. A second one lets go at the hatch, falls 23 m, tumbles and stands up again.
 *   orbit    the same ship in a 200 km orbit: push off, jetpack away, stop, fly back, board; the used propellant goes into the seat
 *   water    a kerbal in the ocean swims
 *   crash    a kerbal hits the ground above its crash tolerance
 *
 * As tools/wp32b/eva_real.py starts it (capi.eva_pod, capi.eva_real), with any pod and any kerbals:
 *   capi_eva game_root data_dir reduced_model_dir saves_dir craft extraction_root expected section
 * `expected` has the values that depend on the kerbal's prefab, one "name value" a line, computed by reference.py. The sections:
 *   ship     Kerbal X on the pad: the hatch is looked for, a kerbal leaves, holds on, climbs and boards; a second one lets go
 *   ground   the pod alone on the pad: down, walk, turn, run, jump, report, back into the pod; then water and crash
 *   orbit    as above
 *
 * WP-32c (capi.eva_hatch, capi.eva_capped): a hatch with another part in its way, on the pods of tests/data/wp32b/hatch and capped. The
 * hatch on top of the pod lies under Kerbal X's parachute; the same hatch of the pod alone is free, so only that part can be what closes
 * it. The messages are compared by their localization key.
 *   hatch    two hatches: the one on top is refused when asked for, "any hatch" leaves through the other one; alone, the top one opens
 *   capped   only the hatch on top: refused either way; alone, "any hatch" opens it
 */
#include "../data/wp32b/eva_reference.h"
#include "capi_followups_common.h"
#include "kspcore/kspcore_eva.h"
#include "kspcore/kspcore_model.h"

#define KEY_W 119
#define KEY_S 115
#define KEY_A 97
#define KEY_D 100
#define KEY_F 102
#define KEY_B 98
#define KEY_R 114
#define KEY_LSHIFT 304
#define KEY_LCTRL 306
#define DT 0.02
/* the stand-in hatches of tools/wp32b/make_test_data.py, in the pod's frame */
#define TOP_HATCH_Y 1.0
#define SIDE_HATCH_X (-4.6)
#define SIDE_HATCH_Y 0.2

#define CHECK_NEAR(value, expected, tolerance)                                                                         \
    do {                                                                                                               \
        const double v_ = (value), e_ = (expected);                                                                    \
        printf("  %-44s %.6g (expected %.6g, tolerance %.3g)\n", #value, v_, e_, (double)(tolerance));                 \
        CHECK(fabs(v_ - e_) <= (tolerance));                                                                           \
    } while (0)

/* the mean over a window. Every fixed step KerbalEVA writes the kerbal's velocity, gravity adds g dt, and the ground takes away what is left of it
 * but the vertical speed v (< 0: it sinks or tips): the normal impulse is m (g dt + v), the friction mu times that */
static double after_friction(double commanded, double vertical_speed) {
    return commanded - EVA_REF_GROUND_FRICTION * (EVA_REF_GRAVITY_PAD * DT + vertical_speed);
}

static uint32_t kerbal; /* the vessel */
static int through = KSPCORE_EVA_ANY_HATCH; /* the hatch leave() uses */
static char name[2][64]; /* the first two of the crew */
static kspcore_eva_state eva;
static int synthetic = 1; /* the kerbals' data is make_test_data.py's, not the game's */
static double stand_height; /* m from the kerbal's origin to its sole; 0: not known */
static char walk_clip[64] = "syn_walkFwd", ladder_clip[64] = "syn_ladderIdle";
static double ladder_clip_length = 1.0, swim_up_clip_length = 1.0;

static int state_of(uint32_t vessel_id) {
    memset(&eva, 0, sizeof eva);
    eva.struct_size = sizeof eva;
    return kspcore_eva_get_state(sim, vessel_id, &eva);
}

static void look(void) { CHECK(state_of(kerbal) == 1); }

/* WP-UE-32: what is drawn besides the clips: the packs of the default inventory (a jetpack and a parachute), the suit, the flag, the parachute */
static void check_look(int jetpack, int chute_usable) {
    kspcore_eva_look l;
    memset(&l, 0, sizeof l);
    l.struct_size = sizeof l;
    CHECK(kspcore_eva_get_look(sim, 1, &l) == 0); /* no such vessel */
    CHECK(kspcore_eva_get_look(sim, kerbal, &l) == 1);
    printf("look      packs %02x  suit \"%s\" \"%s\"  flag \"%s\"  parachute %d (%.2f, %.2f)\n", l.packs, l.suit_combo, l.suit_texture, l.flag_url, l.chute_state,
           l.chute_semi_speed, l.chute_full_speed);
    CHECK(((l.packs & KSPCORE_EVA_PACK_JETPACK) != 0) == jetpack);
    if (jetpack) CHECK((l.packs & (KSPCORE_EVA_PACK_CHUTE_JETPACK | KSPCORE_EVA_PACK_BACKPACK)) == (chute_usable ? KSPCORE_EVA_PACK_CHUTE_JETPACK : KSPCORE_EVA_PACK_BACKPACK));
    CHECK(l.chute_state >= 0 && l.chute_state <= 1);
    CHECK(l.chute_semi_speed > 0.0f && l.chute_full_speed > 0.0f && l.chute_semi_pitch > 0.0f);
}

static int in_state(const char* name) { return strcmp(eva.fsm_state, name) == 0; }

static void trace(const char* what) {
    const kspcore_vessel_state* v = vessel((int32_t)kerbal);
    look();
    printf("%-9s %-22s %6.2f s  flags %04x  alt %.3f  vs %.3f  surface %.3f  height %.3f  propellant %.4f  %s %.2f\n", what, eva.fsm_state, eva.state_time, eva.flags,
           v != NULL ? v->altitude : 0.0, v != NULL ? v->vertical_speed : 0.0, v != NULL ? v->surface_speed : 0.0, eva.height_from_ground, eva.propellant, eva.animation, eva.animation_time);
}

/* `count` frames with the keys held; `pressed`: the first frame has them as newly pressed */
static void hold2(int32_t a, int32_t b, int count, int pressed) {
    int i;
    for (i = 0; i < count; ++i) {
        kspcore_input_frame in;
        int32_t keys[2];
        keys[0] = a;
        keys[1] = b;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_down = keys;
        in.keys_down_count = i == 0 && pressed ? (b != 0 ? 2 : 1) : 0;
        in.keys_held = keys;
        in.keys_held_count = b != 0 ? 2 : 1;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, DT) == 1);
        collect();
    }
}

/* a key goes down, stays for a frame and comes up: KSP boards on the way up (KerbalEVA.cs:4165 GetKeyUp) */
static void press(int32_t key) {
    kspcore_input_frame in;
    hold2(key, 0, 2, 1);
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_up = &key;
    in.keys_up_count = 1;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, DT) == 1);
    collect();
}

/* frames until the state is `name`, with one key held (0: none); the number of frames, fails after `limit` */
static int until(const char* name, int32_t key, int limit) {
    int i;
    for (i = 0; i < limit; ++i) {
        look();
        if (in_state(name)) return i;
        if (key != 0) hold2(key, 0, 1, i == 0);
        else frames(1);
    }
    trace("waiting");
    printf("  waited for \"%s\"\n", name);
    CHECK(0 && "the state was not reached");
    return -1;
}

static int events_of(int kind, uint32_t id) {
    int i, n = 0;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == kind && (id == 0 || seen[i].id == (int32_t)id)) ++n;
    return n;
}

static void messages(void) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) printf("  message: %s\n", seen[i].text);
}

static double altitude_of(int32_t id) {
    const kspcore_vessel_state* v = vessel(id);
    CHECK(v != NULL);
    return v->altitude;
}

static void place_of(int32_t id, double* out) {
    const kspcore_vessel_state* v = vessel(id);
    CHECK(v != NULL);
    body_fixed(v->root_position, out);
}

static void turn(const float* q, const double* v, double* out) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = v[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = v[2] + w * t[2] + x * t[1] - y * t[0];
}

static double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* WP-UE-32: the twelve groups of jets against the commands of the same frame (KerbalEVA.cs:4948): a group blows when the command along its axis,
 * in the kerbal's own axes, is above linFXLatch 0.02 / rotFXLatch 0.01, with that command as its power. 0 when one of them differs;
 * the mask gets a bit for each group that blows, in the order of names[]. */
static int jets_follow(unsigned* mask) {
    static const char* const names[12] = {"X+", "X-", "Y+", "Y-", "Z+", "Z-", "Pitch+", "Pitch-", "Yaw+", "Yaw-", "Roll+", "Roll-"};
    const float* q = active()->root_rotation;
    const float back[4] = {-q[0], -q[1], -q[2], q[3]};
    const double turning[3] = {eva.jetpack_angular[0], eva.jetpack_angular[1], eva.jetpack_angular[2]}; /* cmdRot: the world's axes */
    const double size = sqrt(turning[0] * turning[0] + turning[1] * turning[1] + turning[2] * turning[2]);
    kspcore_eva_jets jets[16];
    double own[3], want[6];
    size_t i, k;
    if (kspcore_eva_jet_groups(sim, kerbal, jets, 16) != 12) return 0;
    turn(back, turning, own);
    for (i = 0; i < 3; ++i) {
        want[i] = eva.jetpack_linear[i];
        want[3 + i] = own[i] / (size > 1.0 ? size : 1.0); /* Vector3.ClampMagnitude(cmdRot, 1) */
    }
    *mask = 0;
    for (k = 0; k < 12; ++k) {
        const double power = (k % 2 != 0 ? -1.0 : 1.0) * want[k / 2], latch = k < 6 ? 0.02 : 0.01;
        for (i = 0; i < 12 && strcmp(jets[i].group, names[k]) != 0; ++i) {}
        if (i == 12 || fabs(jets[i].power - power) > 1e-5) return 0;
        if (fabs(power - latch) > 1e-5 && (jets[i].on != 0) != (power > latch)) return 0;
        *mask |= jets[i].on != 0 ? 1u << k : 0u;
    }
    return 1;
}

/* ---- the save's view of the crew ------------------------------------------------------------------------------------------------ */

static const kspcore_confignode* part_node(const kspcore_confignode* v, uint32_t part_id) {
    const kspcore_confignode* p;
    int i;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
        if ((uint32_t)strtoul(text_of(p, "uid"), NULL, 10) == part_id) return p;
    CHECK(0 && "no such PART");
    return NULL;
}

static int crew_of(const kspcore_confignode* part) {
    int n = 0;
    while (kspcore_confignode_get_value(part, "crew", n) != NULL) ++n;
    return n;
}

static int has_crew(const kspcore_confignode* part, const char* name) {
    const char* c;
    int i;
    for (i = 0; (c = kspcore_confignode_get_value(part, "crew", i)) != NULL; ++i)
        if (strcmp(c, name) == 0) return 1;
    return 0;
}

static const kspcore_confignode* roster_node(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode *roster = child(child(root, "GAME", 0), "ROSTER", 0), *k;
    int i;
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), name) == 0) return k;
    CHECK(0 && "not in the roster");
    return NULL;
}

/* the EVA Propellant in the kerbal's inventory as the roster saves it */
static double seat_propellant(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode *inventory = kspcore_confignode_get_node(roster_node(root, name), "INVENTORY", 0), *stored, *p, *r;
    double total = 0.0;
    int i, j;
    CHECK(inventory != NULL);
    stored = child(inventory, "STOREDPARTS", 0);
    for (i = 0; (p = kspcore_confignode_get_node(stored, "STOREDPART", i)) != NULL; ++i)
        for (j = 0; (r = kspcore_confignode_get_node(child(p, "PART", 0), "RESOURCE", j)) != NULL; ++j)
            if (strcmp(text_of(r, "name"), "EVA Propellant") == 0) total += number(r, "amount");
    return total;
}

static const kspcore_part_state* part_of(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    CHECK(0 && "the part is gone");
    return NULL;
}

static uint32_t find_pod(void) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (strcmp(kspcore_game_model_name(s->parts[i].model_id), "mk1-3pod") == 0) return s->parts[i].id;
    CHECK(0 && "no pod");
    return 0;
}

/* the crew_index of a kerbal in a part, -1: not in it */
static int seat_of(uint32_t part_id, const char* name) {
    kspcore_eva_crew_member crew[8];
    const size_t n = kspcore_eva_crew(sim, part_id, crew, 8);
    size_t i;
    for (i = 0; i < n && i < 8; ++i)
        if (strcmp(crew[i].name, name) == 0) {
            CHECK(strcmp(crew[i].part_name, "kerbalEVA") == 0);
            return (int)i;
        }
    return -1;
}

/* a crew member leaves; the kerbal is the active vessel afterwards */
static void leave(uint32_t pod, int seat) {
    const uint32_t vessels = snap()->vessel_count;
    const int32_t ship = active()->id;
    int i;
    n_seen = 0;
    kerbal = kspcore_eva_start(sim, pod, seat, through);
    CHECK(kerbal != 0);
    look();
    CHECK(eva.vessel_id == kerbal && (eva.flags & KSPCORE_EVA_READY) == 0);
    /* FlightEVA.cs:285 SwitchToEVAVesselWhenReady: the focus follows when the state machine runs */
    for (i = 0; i < 5 && snap()->frame.active_vessel_id != (int32_t)kerbal; ++i) frames(1);
    CHECK(snap()->frame.active_vessel_id == (int32_t)kerbal);
    look();
    CHECK((eva.flags & KSPCORE_EVA_READY) != 0);
    CHECK(((eva.flags & KSPCORE_EVA_SYNTHETIC_DATA) != 0) == synthetic);
    CHECK((eva.flags & KSPCORE_EVA_HAS_JETPACK) != 0 && (eva.flags & KSPCORE_EVA_HAS_PARACHUTE) != 0 && (eva.flags & KSPCORE_EVA_HELMET) != 0);
    CHECK(snap()->vessel_count == vessels + 1);
    CHECK(vessel((int32_t)kerbal)->part_count == 1);
    CHECK(events_of(KSPCORE_EVENT_VESSEL_CREATED, kerbal) == 1);
    CHECK(events_of(KSPCORE_EVENT_VESSEL_SWITCHED, kerbal) == 1);
    CHECK(vessel(ship) != NULL);
}

/* the kerbal hangs on a ladder with the airlock in reach: B */
static void board(uint32_t pod, int32_t ship) {
    const uint32_t vessels = snap()->vessel_count;
    const uint32_t gone = kerbal;
    char prompt[128];
    const char* key = kspcore_game_localize("#autoLOC_114297", NULL); /* "[<<1>>]: Board" */
    look();
    CHECK(eva.airlock_part_id == pod);
    CHECK(key != NULL);
    snprintf(prompt, sizeof prompt, "%s", eva.prompts);
    printf("  prompts at the hatch: %s\n", prompt);
    CHECK(strstr(prompt, "[B]") != NULL);
    n_seen = 0;
    press(KEY_B);
    frames(1);
    messages();
    CHECK(state_of(gone) == 0);
    CHECK(vessel((int32_t)gone) == NULL);
    CHECK(snap()->vessel_count == vessels - 1);
    CHECK(snap()->frame.active_vessel_id == ship);
    CHECK(events_of(KSPCORE_EVENT_VESSEL_DESTROYED, gone) == 1);
    CHECK(events_of(KSPCORE_EVENT_VESSEL_SWITCHED, (uint32_t)ship) == 1);
}

/* ---- on the pad ----------------------------------------------------------------------------------------------------------------- */

/* `count` frames with the keys held; the mean speed over the ground against the momentum balance */
static void mean_speed(int32_t a, int32_t b, int count, double commanded) {
    double speed = 0.0, vertical = 0.0;
    int i;
    for (i = 0; i < count; ++i) {
        hold2(a, b, 1, 0);
        speed += active()->surface_speed / count;
        vertical += active()->vertical_speed / count;
    }
    CHECK_NEAR(speed, after_friction(commanded, vertical), 2e-3);
}

static void walk_check(int32_t key, const char* what, int seconds, double* from, double* to) {
    double d;
    hold2(key, 0, 50, 1);
    look();
    if (!in_state("Walk (Arcade)")) {
        until("Walk (Arcade)", key, 100);
        hold2(key, 0, 50, 0);
    }
    if (eva.state_time < 0.6) hold2(key, 0, 30, 0); /* it had to turn first: the velocity needs a moment after the 0.3 s ramp */
    trace(what);
    /* steady: the state is older than the 0.3 s ramp of KerbalEVA.cs:4781 */
    CHECK_NEAR(eva.speed, EVA_REF_WALK_SPEED, 1e-6);
    CHECK(strcmp(eva.animation, walk_clip) == 0);
    if (synthetic) CHECK_NEAR(active()->surface_speed, EVA_REF_WALK_AFTER_FRICTION, 2e-3); /* its centre of mass is above its sole: it does not tip */
    place_of((int32_t)kerbal, from);
    mean_speed(key, 0, 50 * seconds, EVA_REF_WALK_SPEED);
    place_of((int32_t)kerbal, to);
    d = dist3(from, to) / seconds;
    /* the body leans with the friction at its feet and correctGroundedRotation (KerbalEVA.cs:4885) moves the kerbal on by that lean: the way
     * made good is between what the friction leaves and what KerbalEVA commands */
    printf("  way made good: %.4f m/s, commanded %.4f, after friction %.4f\n", d, EVA_REF_WALK_SPEED, EVA_REF_WALK_AFTER_FRICTION);
    CHECK(d >= EVA_REF_WALK_AFTER_FRICTION - 2e-3 && d <= EVA_REF_WALK_SPEED + 2e-3);
}

/* about turn: rb.angularVelocity = turnRate about the up axis until 2 turnRate degrees are left */
static void turn_check(int32_t key) {
    const double forward[3] = {0.0, 0.0, 1.0};
    double f0[3], f1[3];
    float q[4];
    hold2(key, 0, 5, 1);
    look();
    CHECK(in_state("Turn to Heading"));
    memcpy(q, active()->root_rotation, sizeof q);
    turn(q, forward, f0);
    hold2(key, 0, 20, 0);
    look();
    CHECK(in_state("Turn to Heading"));
    memcpy(q, active()->root_rotation, sizeof q);
    turn(q, forward, f1);
    CHECK_NEAR(acos(dot3(f0, f1)) / (20.0 * DT), EVA_REF_TURN_RATE, 0.02);
}

static void run_check(int32_t key) {
    hold2(key, KEY_LSHIFT, 60, 1);
    trace("run");
    CHECK(in_state("Run (Arcade)"));
    if (eva.state_time < 1.0) hold2(key, KEY_LSHIFT, 50, 0); /* it had to turn first */
    look();
    CHECK_NEAR(eva.speed, EVA_REF_RUN_SPEED, 1e-6);
    if (synthetic) CHECK_NEAR(active()->surface_speed, EVA_REF_RUN_AFTER_FRICTION, 5e-3);
    mean_speed(key, KEY_LSHIFT, 25, EVA_REF_RUN_SPEED);
    until("Idle (Grounded)", 0, 100);
}

static void jump_check(void) {
    double top, feet, up;
    int n;
    frames(50);
    feet = altitude_of((int32_t)kerbal);
    tap(KEY_SPACE);
    look();
    CHECK(in_state("Jump (Still)") || in_state("Jumping") || (printf("%s\n", eva.fsm_state), 0));
    until("Idle (Floating)", 0, 30);
    for (n = 0, top = feet, up = 0.0; n < 60; ++n) {
        const double h = altitude_of((int32_t)kerbal);
        if (active()->vertical_speed > up) up = active()->vertical_speed;
        if (h > top) top = h;
        frames(1);
    }
    trace("jumped");
    CHECK_NEAR(up, EVA_REF_JUMP_SPEED - EVA_REF_GRAVITY_PAD * DT, 1e-3);
    CHECK_NEAR(top - feet, EVA_REF_JUMP_HEIGHT, 5e-3);
    until("Idle (Grounded)", 0, 300);
}

static void report_check(void) {
    kspcore_part_window_item items[64];
    const char* report = kspcore_game_localize("#autoLOC_502020", NULL);
    size_t count, q, at = 64;
    n_seen = 0;
    look();
    count = kspcore_part_window(sim, eva.part_id, items, 64);
    for (q = 0; q < count && q < 64; ++q) printf("  %s %s '%s' %s\n", items[q].module_name, items[q].name, items[q].gui_name, items[q].value_text);
    for (q = 0; q < count && q < 64; ++q)
        if (items[q].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[q].gui_name, report) == 0) at = q;
    for (q = 0; q < count && q < 64; ++q) CHECK(strcmp(items[q].name, "PlantFlag") != 0); /* not before there is a flag to plant */
    CHECK(at < 64);
    command(KSPCORE_CMD_PART_EVENT, (int)eva.part_id, items[at].module_index + 1, 0.0, 0.0, "DeployExperiment");
    frames(30);
    messages();
}

static void pad(const char* craft) {
    const char* crew = NULL;
    double a, b, before, after, out[3], back[3], home[3], here[3];
    uint32_t pod, other = 0, i;
    int32_t ship;
    int n, k;
    kspcore_confignode* root;
    const kspcore_confignode* p;

    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    ship = active()->id;
    pod = find_pod();
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    p = part_node(vessel_node(root, ship, NULL), pod);
    before = number(p, "mass");
    CHECK(crew_of(p) == 3);
    for (k = 0; k < 2; ++k) {
        crew = kspcore_confignode_get_value(p, "crew", k);
        snprintf(name[k], sizeof name[k], "%s", crew);
        CHECK_NEAR(seat_propellant(root, name[k]), EVA_REF_PROPELLANT, 0.0);
    }
    put_into_orbit(vessel_node(root, ship, NULL), 1, 800000.0, 0.0);
    store_save(root, "orbit");
    kspcore_confignode_release(root);

    /* refusals */
    CHECK(state_of(0) == 0); /* the active vessel is no kerbal */
    CHECK(kspcore_eva_board(sim, (uint32_t)ship) == -1);
    CHECK(kspcore_eva_board_decline(sim, (uint32_t)ship) == -1);
    CHECK(kspcore_eva_start(sim, pod, 7, KSPCORE_EVA_ANY_HATCH) == 0);
    for (i = 0; i < snap()->part_count && other == 0; ++i)
        if (snap()->parts[i].id != pod) other = snap()->parts[i].id;
    CHECK(kspcore_eva_start(sim, other, 0, KSPCORE_EVA_ANY_HATCH) == 0); /* nobody in it */

    /* the mouse on the hatch: 4.6 m to the pod's left, 0.2 m up (tools/wp32b/make_test_data.py) */
    {
        const kspcore_part_state* s = part_of(pod);
        const double from[3] = {-8.0, 0.2, 0.0}, over[3] = {-8.0, 1.5, 0.0}, inward[3] = {1.0, 0.0, 0.0};
        double o[3], u[3], w[3];
        uint32_t hit = 0;
        turn(s->rotation, from, o);
        turn(s->rotation, over, u);
        turn(s->rotation, inward, w);
        for (k = 0; k < 3; ++k) { o[k] += s->position[k]; u[k] += s->position[k]; }
        CHECK(kspcore_eva_pick_hatch(sim, u, w, &hit, &through) == 0);
        CHECK(kspcore_eva_pick_hatch(sim, o, w, &hit, &through) == 1);
        CHECK(hit == pod && through >= 0);
        CHECK(kspcore_eva_start(sim, pod, 0, through + 100) == 0); /* no such hatch */
        printf("  hatch %d; hatch %d refused: %s\n", through, through + 100, kspcore_eva_refusal(sim));
        CHECK(strcmp(kspcore_eva_refusal(sim), kspcore_game_localize("#autoLOC_111934", NULL)) == 0);
    }
    CHECK(snap()->vessel_count == 1);

    printf("-- %s leaves\n", name[0]);
    CHECK(seat_of(pod, name[0]) == 0);
    leave(pod, 0);
    CHECK(strcmp(eva.crew_name, name[0]) == 0);
    CHECK(strcmp(eva.part_name, "kerbalEVA") == 0);
    CHECK_NEAR(eva.propellant, EVA_REF_PROPELLANT, 0.0);
    CHECK_NEAR(eva.propellant_max, EVA_REF_PROPELLANT, 0.0);
    trace("out");
    save("outside");
    root = load_save("outside");
    p = part_node(vessel_node(root, ship, NULL), pod);
    after = number(p, "mass");
    CHECK(crew_of(p) == 2 && !has_crew(p, name[0]) && has_crew(p, name[1]));
    CHECK_NEAR(before - after, EVA_REF_KERBAL_MASS, 1e-6);
    p = child(vessel_node(root, (int32_t)kerbal, NULL), "PART", 0);
    CHECK(crew_of(p) == 1 && has_crew(p, name[0]));
    CHECK_NEAR(number(p, "mass"), EVA_REF_KERBAL_MASS, 1e-6);
    CHECK(strcmp(text_of(vessel_node(root, (int32_t)kerbal, NULL), "type"), "EVA") == 0);
    CHECK(strcmp(text_of(vessel_node(root, (int32_t)kerbal, NULL), "name"), name[0]) == 0);
    CHECK(strcmp(text_of(roster_node(root, name[0]), "state"), "Assigned") == 0);
    kspcore_confignode_release(root);

    /* the hatch starts next to a ladder: KerbalEVA.autoGrabLadderOnStart */
    CHECK((eva.flags & KSPCORE_EVA_ON_LADDER) != 0 && eva.ladder_part_id == pod);
    until("Ladder (Idle)", 0, 100);
    frames(5);
    a = altitude_of((int32_t)kerbal);
    frames(100);
    CHECK_NEAR(altitude_of((int32_t)kerbal) - a, 0.0, 1e-3); /* it holds on */

    printf("-- down\n");
    until("Ladder (Descend)", KEY_S, 5);
    hold2(KEY_S, 0, 50, 0);
    a = altitude_of((int32_t)kerbal);
    hold2(KEY_S, 0, 500, 0);
    b = altitude_of((int32_t)kerbal);
    trace("down");
    CHECK_NEAR(eva.speed, -EVA_REF_LADDER_UP_COMMAND, 1e-6);
    CHECK_NEAR((a - b) / 10.0, EVA_REF_LADDER_DOWN, 1e-3);
    until("Ladder (End Reached)", KEY_S, 1500);
    trace("end");
    tap(KEY_SPACE);
    until("Idle (Grounded)", 0, 200);
    frames(20);
    trace("ground");
    CHECK((eva.flags & KSPCORE_EVA_RAGDOLL) == 0);
    CHECK(active()->situation == 1);
    place_of((int32_t)kerbal, home);

    printf("-- walks out and back\n");
    walk_check(KEY_W, "walk", 6, out, here);
    CHECK(dist3(home, here) > 6.0 * EVA_REF_WALK_AFTER_FRICTION);
    turn_check(KEY_S);
    until("Walk (Arcade)", KEY_S, 60);
    walk_check(KEY_S, "back", 3, here, back);

    printf("-- runs and jumps\n");
    run_check(KEY_S);
    jump_check();

    printf("-- EVA report\n");
    report_check();
    save("report");
    printf("-- back to the ladder and up\n");
    for (n = 0; n < 4000; ++n) { /* W and S move along one line; the ladder is on it */
        look();
        if (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) break;
        hold2(KEY_W, 0, 1, n == 0);
    }
    trace("ladder");
    CHECK((eva.flags & KSPCORE_EVA_LADDER_IN_REACH) != 0);
    frames(5);
    tap(KEY_F);
    look();
    CHECK((eva.flags & KSPCORE_EVA_ON_LADDER) != 0);
    for (n = 0; n < 200 && !in_state("Ladder (Idle)") && !in_state("Ladder (End Reached)"); ++n) { frames(1); look(); }
    until("Ladder (Climb)", KEY_W, 5);
    hold2(KEY_W, 0, 50, 0);
    a = altitude_of((int32_t)kerbal);
    hold2(KEY_W, 0, 500, 0);
    b = altitude_of((int32_t)kerbal);
    trace("up");
    CHECK_NEAR((b - a) / 10.0, EVA_REF_LADDER_UP, 1e-3);
    for (n = 0; n < 4000 && (eva.flags & KSPCORE_EVA_AIRLOCK_IN_REACH) == 0; ++n) { hold2(KEY_W, 0, 1, 0); look(); }
    until("Ladder (Idle)", 0, 50);
    frames(2);
    trace("hatch");
    board(pod, ship);
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    p = part_node(vessel_node(root, ship, NULL), pod);
    CHECK(crew_of(p) == 3 && has_crew(p, name[0]));
    CHECK_NEAR(number(p, "mass"), before, 1e-6);
    CHECK_NEAR(seat_propellant(root, name[0]), EVA_REF_PROPELLANT, 0.0);
    kspcore_confignode_release(root);

    printf("-- %s lets go at the hatch\n", name[1]);
    leave(pod, seat_of(pod, name[1]));
    CHECK(strcmp(eva.crew_name, name[1]) == 0);
    until("Ladder (Idle)", 0, 100);
    tap(KEY_SPACE);
    until("Ragdoll", 0, 300);
    trace("impact");
    CHECK((eva.flags & KSPCORE_EVA_RAGDOLL) != 0);
    frames(150);
    trace("lies");
    CHECK(in_state("Ragdoll")); /* KerbalEVA.cs:5664: it stands up when it is told to move */
    until("Recover", KEY_W, 5);
    until("Idle (Grounded)", 0, 200);
    trace("stands");
    CHECK(events_of(KSPCORE_EVENT_PART_EXPLODED, 0) == 0); /* 21 m/s is below the crash tolerance */
    save("fallen");
}

/* ---- a kerbal in a save, elsewhere ------------------------------------------------------------------------------------------------ */

/* in water: 60 km east of the pad, floating at sea level */
static void water(void) {
    kspcore_confignode *root = load_save("fallen"), *v;
    double from[3], to[3];
    int index = 0;
    v = vessel_node(root, (int32_t)kerbal, &index);
    CHECK(v != NULL);
    set_value(v, "sit", "SPLASHED");
    set_value(v, "landed", "False");
    set_value(v, "splashed", "True");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
    set_number(v, "lat", 0.0);
    set_number(v, "lon", -68.8);
    set_number(v, "alt", 0.1);
    set_number(v, "hgt", 0.1);
    store_save(root, "water");
    kspcore_confignode_release(root);
    printf("-- in the water\n");
    fly("water", index);
    CHECK(state_of(0) == 1 && eva.vessel_id == kerbal);
    { /* it may lie when its feet get wet: then it gets up first (KerbalEVA.cs:2356), for the clip's length less 0.6 s */
        const double up = swim_up_clip_length - 0.6;
        double lay = 0.0;
        int i;
        for (i = 0; i < 50 + (int)(up / DT) + 1; ++i) {
            look();
            if (in_state("Swim (Idle)")) break;
            if (in_state("Recover")) lay = eva.state_time;
            frames(1);
        }
        if (lay > 0.0) CHECK_NEAR(lay, up, 2.0 * DT); /* the last frame it was seen lying */
        CHECK(in_state("Swim (Idle)"));
    }
    frames(300);
    trace("floats");
    CHECK(active()->situation == 2);
    CHECK(fabs(active()->vertical_speed) < 0.01 && active()->altitude < 0.0 && active()->altitude > -0.5); /* it floats, low in the water */
    hold2(KEY_W, 0, 200, 1);
    trace("swims");
    CHECK(in_state("Swim (fwd)"));
    CHECK_NEAR(active()->surface_speed, EVA_REF_SWIM_AFTER_DRAG, 1e-3);
    place_of((int32_t)kerbal, from);
    hold2(KEY_W, 0, 500, 0);
    place_of((int32_t)kerbal, to);
    CHECK_NEAR(dist3(from, to) / 10.0, EVA_REF_SWIM_AFTER_DRAG, 2e-3);
}

/* a kerbal falls from 1.5 km: the same orbit about Kerbin's centre as the standing one's (its apoapsis is the pad: it moves with the
 * ground), with the apoapsis 1.5 km higher and 15 s after it, turned back by what it moved on since */
static void crash(void) {
    kspcore_confignode *root = load_save("fallen"), *v, *o;
    const double pi = 3.14159265358979323846, mu = 1.0003416049313476 * 9.80665 * 600000.0 * 600000.0;
    double sma, ecc, r, v2, mean, e, nu, speed = 0.0, last = 0.0;
    int index = 0, i, n;
    v = vessel_node(root, (int32_t)kerbal, &index);
    CHECK(v != NULL);
    o = child(v, "ORBIT", 0);
    sma = number(o, "SMA");
    ecc = number(o, "ECC");
    v2 = mu / sma * (1.0 - ecc) / (1.0 + ecc);
    r = sma * (1.0 + ecc) + 1500.0;
    sma = 1.0 / (2.0 / r - v2 / mu);
    ecc = r / sma - 1.0;
    mean = pi + 15.0 * sqrt(mu / (sma * sma * sma));
    for (e = mean, i = 0; i < 200; ++i) e = e - (e - ecc * sin(e) - mean) / (1.0 - ecc * cos(e));
    nu = 2.0 * atan2(sqrt(1.0 + ecc) * sin(e / 2.0), sqrt(1.0 - ecc) * cos(e / 2.0));
    if (nu < 0.0) nu += 2.0 * pi;
    set_number(o, "SMA", sma);
    set_number(o, "ECC", ecc);
    set_number(o, "MNA", mean);
    set_number(o, "LPE", number(o, "LPE") - (nu - pi) * 180.0 / pi + 0.03);
    set_value(v, "sit", "FLYING");
    set_value(v, "landed", "False");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
    store_save(root, "falling");
    kspcore_confignode_release(root);
    printf("-- falls to the ground\n");
    fly("falling", index);
    n_seen = 0;
    trace("falls");
    for (n = 0; n < 1000 && state_of(kerbal) == 1; ++n) {
        const kspcore_vessel_state* k = vessel((int32_t)kerbal);
        if (n % 25 == 0) trace("falls");
        if (k != NULL) { last = speed; speed = k->surface_speed; }
        frames(1);
    }
    printf("  last speed %.2f m/s (%.2f a frame before), crash tolerance %.0f\n", speed, last, EVA_REF_CRASH_TOLERANCE);
    CHECK(last > EVA_REF_CRASH_TOLERANCE);
    CHECK(state_of(kerbal) == 0);
    frames(5);
    CHECK(events_of(KSPCORE_EVENT_PART_EXPLODED, 0) == 1);
    CHECK(events_of(KSPCORE_EVENT_VESSEL_DESTROYED, kerbal) == 1);
    messages();
    save("dead");
    root = load_save("dead");
    CHECK(vessel_node(root, (int32_t)kerbal, NULL) == NULL);
    printf("  %s: %s\n", name[1], text_of(roster_node(root, name[1]), "state"));
    /* ProtoCrewMember.Die, then StartRespawnPeriod: missing crews respawn in a new sandbox game */
    CHECK(strcmp(text_of(roster_node(root, name[1]), "state"), "Missing") == 0);
    kspcore_confignode_release(root);
}

/* ---- in orbit ------------------------------------------------------------------------------------------------------------------- */

/* the kerbal's place from the pod in the pod's own axes */
static void from_pod(uint32_t pod, double* place) {
    const kspcore_part_state* p = part_of(pod);
    const kspcore_vessel_state* k = active();
    const double d[3] = {k->root_position[0] - p->position[0], k->root_position[1] - p->position[1], k->root_position[2] - p->position[2]};
    const float q[4] = {-p->rotation[0], -p->rotation[1], -p->rotation[2], p->rotation[3]};
    turn(q, d, place);
}

/* the velocity of the kerbal's centre of mass from the ship's over the next frame (no keys), in the snapshot's axes (inertial up here) */
static void velocity_from(int32_t ship, double* v) {
    double a[3], b[3];
    int i;
    for (i = 0; i < 3; ++i) a[i] = active()->com[i] - vessel(ship)->com[i];
    frames(1);
    for (i = 0; i < 3; ++i) b[i] = active()->com[i] - vessel(ship)->com[i];
    for (i = 0; i < 3; ++i) v[i] = (b[i] - a[i]) / DT;
}

static double size3(const double* v) { return sqrt(dot3(v, v)); }

/* one frame with up to three thrust keys: a pilot who wants the kerbal at `target` (pod axes) at 0.5 m/s and less */
static double pilot(uint32_t pod, const double* target, double* last) {
    static const int32_t plus[3] = {KEY_D, KEY_LSHIFT, KEY_W}, minus[3] = {KEY_A, KEY_LCTRL, KEY_S}; /* right, up, forward */
    const kspcore_part_state* p = part_of(pod);
    const float* k = active()->root_rotation;
    const float back[4] = {-k[0], -k[1], -k[2], k[3]};
    double at[3], want[3], world[3], own[3], left[3];
    int32_t keys[3];
    kspcore_input_frame in;
    int i, n = 0;
    from_pod(pod, at);
    for (i = 0; i < 3; ++i) left[i] = target[i] - at[i];
    for (i = 0; i < 3; ++i) {
        const double speed = (at[i] - last[i]) / DT;
        double aim = 0.4 * left[i];
        if (aim > 0.5) aim = 0.5;
        if (aim < -0.5) aim = -0.5;
        want[i] = aim - speed;
        last[i] = at[i];
    }
    turn(p->rotation, want, world);
    turn(back, world, own);
    for (i = 0; i < 3; ++i) /* a frame of thrust is 0.055 m/s: for less it would fire to and fro, and the kerbal turns to where it is sent */
        if (fabs(own[i]) > 0.06) keys[n++] = own[i] > 0.0 ? plus[i] : minus[i];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_held = keys;
    in.keys_held_count = (uint32_t)n;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, DT) == 1);
    collect();
    return size3(left);
}

/* a copy of `from` without the launch clamps. The pad's save has them, and a ship that has one counts as landed wherever it is
 * (PermanentGroundContact, LaunchClamp.cs:154; Vessel.cs:1025). In orbit a kerbal that touches such a ship is landed too (Part.cs:3448), so
 * it "lands" when it lets go (KerbalEVA.cs:3872), and as a landed ship near by keeps the Krakensbane off (Krakensbane.cs:116) it does so at
 * 2100 m/s: it falls over. KSP would do the same; a ship in orbit has no launch clamps. */
static int drop_clamps(const kspcore_confignode* from, kspcore_confignode* to) {
    int i, dropped = 0, part_index = 0, first = -1;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i)
        kspcore_confignode_add_value(to, kspcore_confignode_value_name(from, i), kspcore_confignode_value_at(from, i));
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        const kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        if (strcmp(kspcore_confignode_name(c), "PART") == 0) {
            if (strcmp(kspcore_confignode_get_value(c, "name", 0), "launchClamp1") == 0) {
                if (first < 0) first = part_index;
                ++part_index;
                ++dropped;
                continue;
            }
            ++part_index;
            /* parts name each other by their place in the list: one behind the clamps may hang on nothing behind them, and have no twin */
            if (first >= 0) CHECK(number(c, "parent") < first && kspcore_confignode_get_value(c, "sym", 0) == NULL);
        }
        dropped += drop_clamps(c, kspcore_confignode_add_node(to, kspcore_confignode_name(c)));
    }
    return dropped;
}

static void orbit(void) {
    kspcore_confignode *root, *flying;
    double home[3], hung[3], v0[3], v1[3], dv[3], push[3] = {0.0, 0.0, 0.0}, last[3], far_away, mass, fuel, commands = 0.0, left = 0.0, nearest = 1e9;
    uint32_t pod;
    int32_t ship;
    int i, nearest_at = 0;
    unsigned blowing = 0, blown = 0;
    printf("-- in orbit\n");
    root = load_save("orbit");
    flying = kspcore_confignode_create(kspcore_confignode_name(root));
    CHECK(drop_clamps(root, flying) == 3);
    store_save(flying, "orbit");
    kspcore_confignode_release(flying);
    kspcore_confignode_release(root);
    fly("orbit", 0);
    frames(50);
    ship = active()->id;
    pod = find_pod();
    leave(pod, seat_of(pod, name[0]));
    until("Ladder (Idle)", 0, 100);
    frames(10);
    from_pod(pod, home);
    frames(100);
    from_pod(pod, hung);
    CHECK_NEAR(dist3(home, hung), 0.0, 1e-3); /* it holds on to the turning ship */
    /* shift leans, space then pushes off after 0.3 s; KSP keeps currentLadder there (KerbalEVA.cs:4087-4104), so "Idle (Floating)" goes
     * straight to "Ladder (End Reached)" (:4108): only space alone lets go (:4043) */
    hold2(KEY_LSHIFT, 0, 20, 1);
    look();
    CHECK(in_state("Ladder (Lean)"));
    hold2(KEY_LSHIFT, KEY_SPACE, 2, 1);
    look();
    CHECK(in_state("Ladder (Pushoff)"));
    until("Ladder (End Reached)", 0, 30);
    frames(10);
    look();
    if (!in_state("Idle (Floating)")) tap(KEY_SPACE); /* a short ladder: it has drifted off already */
    look();
    CHECK(in_state("Idle (Floating)"));
    CHECK((eva.flags & KSPCORE_EVA_JETPACK_DEPLOYED) == 0);
    check_look((eva.flags & KSPCORE_EVA_HAS_JETPACK) != 0, 1);
    tap(KEY_R);
    look();
    CHECK((eva.flags & KSPCORE_EVA_JETPACK_DEPLOYED) != 0);
    frames(50);

    /* one second of full thrust, backwards: the kerbal faces the hatch */
    velocity_from(ship, v0);
    look();
    fuel = eva.propellant;
    mass = EVA_REF_KERBAL_MASS - (EVA_REF_PROPELLANT - fuel) * EVA_REF_PROPELLANT_DENSITY;
    for (i = 0; i < 50; ++i) {
        const float *l, *a;
        hold2(KEY_S, 0, 1, i == 0);
        look();
        l = eva.jetpack_linear;
        a = eva.jetpack_angular;
        {
            const double command[3] = {l[0], l[1], l[2]};
            double w[3];
            int k;
            turn(active()->root_rotation, command, w); /* the force of the next fixed step: KerbalEVA keeps the command in world axes (:5053) */
            for (k = 0; k < 3; ++k) push[k] += w[k] * EVA_REF_PACK_THRUST / mass * DT;
        }
        CHECK(fabs(sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]) - 1.0) < 1e-6 && l[2] < -0.999f); /* full, backwards (the kerbal turns while it gives the command) */
        CHECK(jets_follow(&blowing));
        CHECK((blowing & 0x30u) == 0x20u); /* Z-, not Z+ */
        blown |= blowing;
        commands += (sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]) + sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])) * DT;
    }
    printf("  groups of jets that blew: %03x\n", blown);
    CHECK((blown & 0xfc0u) != 0); /* it turned meanwhile: some of the turning jets too */
    CHECK_NEAR(fuel - eva.propellant, EVA_REF_PACK_RATE * commands, 1e-6);
    CHECK((eva.flags & KSPCORE_EVA_JETPACK_THRUSTING) != 0);
    velocity_from(ship, v1);
    trace("thrust");
    for (i = 0; i < 3; ++i) dv[i] = v1[i] - v0[i];
    printf("  thrust * time / mass %.5f m/s, less what it turned meanwhile %.5f\n", EVA_REF_PACK_THRUST / mass, size3(push));
    CHECK_NEAR(size3(dv), size3(push), 0.01);
    CHECK_NEAR(dist3(dv, push), 0.0, 0.01); /* the direction too */
    CHECK(size3(push) > 0.8 * EVA_REF_PACK_THRUST / mass);
    frames(100);
    from_pod(pod, last);
    far_away = dist3(last, home);
    printf("  %.2f m away\n", far_away);
    CHECK(far_away > 2.0 * EVA_REF_PACK_THRUST / mass);

    /* back to the hatch by hand, on the ladder, inside. On the game's pod the helmet meets the hull above it 0.2 m
     * short of where the kerbal hung: there the way ends when it gets no nearer for two seconds and the ladder is in reach */
    for (i = 0; i < 3000; ++i) {
        left = pilot(pod, home, last);
        look();
        if (i % 100 == 0) printf("  %.2f m left, %s, propellant %.4f\n", left, eva.fsm_state, eva.propellant);
        if (left < nearest - 0.01) {
            nearest = left;
            nearest_at = i;
        }
        if ((left < 0.1 || (!synthetic && i - nearest_at > 100)) && (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) != 0) break;
    }
    printf("  %.2f m from where it hung, the ladder %s\n", left, (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) != 0 ? "in reach" : "out of reach");
    CHECK(left < (synthetic ? 0.1 : 0.3) && (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) != 0);
    tap(KEY_F);
    until("Ladder (Idle)", 0, 200);
    frames(5);
    trace("back");
    fuel = eva.propellant;
    CHECK(fuel < EVA_REF_PROPELLANT - 1.5 * EVA_REF_PACK_RATE);
    board(pod, ship);
    save("aboard");
    root = load_save("aboard");
    /* a ship fills the jetpack for nothing: evaJetpack has reinitResourcesOnStoreInVessel (ModuleInventoryPart.cs:832) */
    CHECK_NEAR(seat_propellant(root, name[0]), EVA_REF_PROPELLANT, 0.0);
    kspcore_confignode_release(root);

    /* boarding without the key; what the shell draws */
    leave(pod, seat_of(pod, name[0]));
    until("Ladder (Idle)", 0, 100);
    frames(60);
    look();
    {
        kspcore_eva_animation play[8];
        const size_t count = kspcore_eva_animations(sim, 0, play, 8);
        CHECK(count == 1 && strcmp(play[0].name, ladder_clip) == 0 && play[0].weight == 1.0f && play[0].length == (float)ladder_clip_length);
        CHECK(strcmp(eva.animation, play[0].name) == 0 && strcmp(eva.crew_name, name[0]) == 0 && strncmp(eva.part_name, "kerbalEVA", 9) == 0);
    }
    CHECK(kspcore_eva_board_decline(sim, kerbal) == 0); /* no question is open */
    CHECK(kspcore_eva_board(sim, kerbal) == 1);
    frames(2);
    CHECK(vessel((int32_t)kerbal) == NULL && active()->id == ship && seat_of(pod, name[0]) >= 0);

    /* the game ends with a kerbal outside */
    leave(pod, seat_of(pod, name[0]));
    until("Ladder (Idle)", 0, 100);
}

/* ---- any pod, any kerbals: tools/wp32b/eva_real.py --------------------------------------------------------------------------------- */

static void first_two(uint32_t pod) {
    kspcore_eva_crew_member crew[3];
    CHECK(kspcore_eva_crew(sim, pod, crew, 3) == 3);
    snprintf(name[0], sizeof name[0], "%s", crew[0].name);
    snprintf(name[1], sizeof name[1], "%s", crew[1].name);
}

/* the nodes of the pod's own model that a hatch or a ladder is made of (a stand-in from reduced_model_dir has no rig) */
static void print_triggers(uint32_t pod) {
    const uint32_t id = part_of(pod)->model_id;
    const int nodes = kspcore_game_part_rig_node_count(id), files = kspcore_game_part_model_file_count(id);
    int f, n;
    printf("  the pod's model: %d files, %d nodes\n", files, nodes);
    for (f = 0; f < files; ++f) {
        kspcore_part_model_file file;
        kspcore_model* model;
        memset(&file, 0, sizeof file);
        file.struct_size = sizeof file;
        CHECK(kspcore_game_part_model_file(id, f, &file) == 1);
        model = kspcore_model_load_file(file.path, file.parent_url);
        CHECK(model != NULL);
        for (n = 0; n < nodes; ++n) {
            kspcore_part_rig_node rig;
            kspcore_model_node node;
            memset(&rig, 0, sizeof rig);
            rig.struct_size = sizeof rig;
            memset(&node, 0, sizeof node);
            node.struct_size = sizeof node;
            CHECK(kspcore_game_part_rig_node(id, n, &rig) == 1);
            if (rig.file != f || kspcore_model_get_node(model, rig.file_node, &node) != 1) continue;
            if (node.layer == 21 || strcmp(node.tag, "Airlock") == 0 || strcmp(node.tag, "Ladder") == 0)
                printf("    %-24s tag %-8s layer %d, %d colliders, at (%.2f, %.2f, %.2f) in its parent\n", rig.name, node.tag, node.layer, node.collider_count,
                       rig.position[0], rig.position[1], rig.position[2]);
        }
        kspcore_model_release(model);
    }
}

/* rays at the pod's axis from all around, level, from above and from below: the first that meets a hatch */
static void find_hatch(uint32_t pod) {
    static const double pitch[3] = {0.0, -0.6, 0.6};
    const double pi = 3.14159265358979323846;
    const kspcore_part_state* s = part_of(pod);
    int p, a, h, k, found = 0, rays = 0, hatch = -1;
    print_triggers(pod);
    for (p = 0; p < 3; ++p)
        for (a = 0; a < 72; ++a)
            for (h = -20; h <= 30; ++h) {
                const double turned = a * 5.0 * pi / 180.0;
                const double inward[3] = {-cos(turned) * cos(pitch[p]), sin(pitch[p]), -sin(turned) * cos(pitch[p])};
                const double from[3] = {-10.0 * inward[0], 0.1 * h - 10.0 * inward[1], -10.0 * inward[2]};
                double o[3], w[3], away[3];
                uint32_t hit = 0;
                turn(s->rotation, from, o);
                turn(s->rotation, inward, w);
                for (k = 0; k < 3; ++k) { o[k] += s->position[k]; away[k] = -w[k]; }
                ++rays;
                if (kspcore_eva_pick_hatch(sim, o, w, &hit, &hatch) != 1) continue;
                CHECK(hit == pod && hatch >= 0);
                CHECK(kspcore_eva_pick_hatch(sim, o, away, &hit, &k) == 0); /* the other way: nothing */
                if (found++ == 0) {
                    through = hatch;
                    printf("  hatch %d seen from %.0f degrees, %.1f m up, pitch %.1f\n", hatch, a * 5.0, 0.1 * h, pitch[p]);
                }
            }
    printf("  %d of %d rays meet a hatch\n", found, rays);
    if (found == 0) printf("  the pod's model has no trigger collider with the tag Airlock on layer 21, or another trigger is before it\n");
    CHECK(found > 0);
}

/* it hangs at the hatch: as far down as the ladder goes, and up again until the airlock is in reach */
static void climb_a_bit(void) {
    double a, b, reached, last;
    int n, steady = 0, blocked = 0;
    a = altitude_of((int32_t)kerbal);
    until("Ladder (Descend)", KEY_S, 5);
    hold2(KEY_S, 0, 5, 0);
    look();
    b = reached = last = altitude_of((int32_t)kerbal);
    for (n = 0; n < 4000; ++n) {
        if (eva.state_time > 0.32) ++steady; /* KerbalEVA.cs:5791: the speed grows over the first 0.3 s */
        else b = reached;
        last = reached;
        hold2(KEY_S, 0, 1, 0);
        look();
        reached = altitude_of((int32_t)kerbal);
        blocked = in_state("Ladder (Descend)") && last - reached < 0.5 * EVA_REF_LADDER_DOWN * DT;
        if (blocked || !in_state("Ladder (Descend)")) break;
    }
    trace(blocked ? "stands" : "down"); /* blocked: its feet are on something */
    printf("  %.3f m down\n", a - reached);
    if (steady > 5) CHECK_NEAR((b - last) / ((steady - 1) * DT), EVA_REF_LADDER_DOWN, 1e-3);
    else printf("  ladder speed not checked: the ladder is too short\n");
    CHECK(blocked || in_state("Ladder (End Reached)"));
    for (n = 0; n < 4000; ++n) {
        hold2(KEY_W, 0, 1, n == 0);
        look();
        if ((eva.flags & KSPCORE_EVA_AIRLOCK_IN_REACH) != 0 && altitude_of((int32_t)kerbal) >= a) break;
        if (n > 50 && !in_state("Ladder (Climb)")) break; /* the upper end */
    }
    for (n = 0; n < 100 && !in_state("Ladder (Idle)") && !in_state("Ladder (End Reached)"); ++n) { frames(1); look(); }
    frames(2);
    trace("hatch");
}

static void ship_section(const char* craft) {
    uint32_t pod;
    int32_t ship;
    double a;
    int n;
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    ship = active()->id;
    pod = find_pod();
    first_two(pod);
    find_hatch(pod);
    printf("-- %s leaves\n", name[0]);
    leave(pod, seat_of(pod, name[0]));
    CHECK_NEAR(eva.propellant, EVA_REF_PROPELLANT, 0.0);
    trace("out");
    until("Ladder (Idle)", 0, 100);
    frames(5);
    look();
    CHECK(eva.ladder_part_id == pod);
    a = altitude_of((int32_t)kerbal);
    frames(100);
    CHECK_NEAR(altitude_of((int32_t)kerbal) - a, 0.0, 1e-3);
    climb_a_bit();
    board(pod, ship);
    CHECK(seat_of(pod, name[0]) >= 0);
    printf("-- %s lets go\n", name[1]);
    leave(pod, seat_of(pod, name[1]));
    until("Ladder (Idle)", 0, 100);
    tap(KEY_SPACE);
    for (n = 0; n < 750 && state_of(kerbal) == 1; ++n) { /* what it falls on depends on the ship: no expected value, it must only go on */
        if (n % 50 == 0) trace("falls");
        frames(1);
    }
    if (state_of(kerbal) == 1) trace("lies");
    else printf("  it did not survive the fall\n");
}

/* the craft file with nothing but the pod in it */
static void pod_alone(const char* craft, char* out, size_t size) {
    static char line[4096];
    FILE *in = fopen(craft, "rb"), *to;
    int part = 0, depth = 0;
    snprintf(out, size, "%s/pod_alone.craft", saves_dir);
    to = fopen(out, "wb");
    CHECK(in != NULL && to != NULL);
    while (fgets(line, sizeof line, in) != NULL) {
        const char* t = line + strspn(line, " \t");
        if (depth == 0 && strncmp(t, "PART", 4) == 0) ++part; /* the first one is the root: the pod */
        if (t[0] == '}') --depth;
        if (part == 1 && depth == 1 && strncmp(t, "part =", 6) == 0) CHECK(strstr(t, "mk1-3pod_") != NULL);
        if (part <= 1 && strncmp(t, "link =", 6) != 0 && strncmp(t, "attN =", 6) != 0 && strncmp(t, "sym =", 5) != 0) fputs(line, to);
        if (t[0] == '{') ++depth;
    }
    fclose(in);
    fclose(to);
}

static const int32_t walk_keys[4] = {KEY_W, KEY_D, KEY_S, KEY_A};

/* the kerbal walks to a place (pod axes, level) with W A S D; `way`: where W takes it. 0 when it does not get there */
static int walk_to(uint32_t pod, const double* target, const double* way) {
    int i, k, last = -1;
    for (i = 0; i < 3000; ++i) {
        double at[3], left[2], best = -1.0;
        int key = 0;
        from_pod(pod, at);
        left[0] = target[0] - at[0];
        left[1] = target[2] - at[2];
        if (left[0] * left[0] + left[1] * left[1] < 0.01) return 1;
        for (k = 0; k < 4; ++k) {
            const double c = k == 0 ? 1.0 : k == 2 ? -1.0 : 0.0, s = k == 1 ? 1.0 : k == 3 ? -1.0 : 0.0;
            const double d = left[0] * (c * way[0] + s * way[1]) + left[1] * (c * way[1] - s * way[0]); /* D is to the right of W */
            if (d > best) { best = d; key = k; }
        }
        hold2(walk_keys[key], 0, 1, key != last);
        last = key;
    }
    return 0;
}

/* it has let go of the ladder: until it stands */
static void stand(void) {
    int n;
    for (n = 0; n < 500; ++n) {
        look();
        if (in_state("Idle (Grounded)")) break;
        if (in_state("Ragdoll")) hold2(KEY_W, 0, 1, n % 10 == 0); /* it stands up when it is told to move */
        else frames(1);
    }
    CHECK(in_state("Idle (Grounded)"));
    frames(50);
}

static void ground_section(const char* craft) {
    char alone[1024];
    double foot[3], at[3], out[3], here[3], way[2], size;
    uint32_t pod;
    int32_t ship;
    int n, away, back;
    pod_alone(craft, alone, sizeof alone);
    CHECK(kspcore_game_launch_craft(sim, alone, "LaunchPad") == 1);
    enter_flight();
    frames(100);
    CHECK(snap()->part_count == 1);
    ship = active()->id;
    pod = find_pod();
    first_two(pod);
    find_hatch(pod);
    printf("-- %s leaves the pod\n", name[0]);
    leave(pod, seat_of(pod, name[0]));
    until("Ladder (Idle)", 0, 100);
    climb_a_bit();
    tap(KEY_SPACE);
    stand();
    trace("ground");
    CHECK(active()->situation == 1);
    /* the solver lets a resting body sink up to 0.02 m into the ground (Jolt's PhysicsSettings::mPenetrationSlop) */
    printf("  its origin is %.4f m above the ground, its sole %.4f m below it\n", eva.height_from_ground, stand_height);
    CHECK(eva.height_from_ground <= stand_height + 1e-3 && eva.height_from_ground >= stand_height - 0.021);
    from_pod(pod, foot);

    /* which way does W go: W against S, then the one of the four keys that leads away from the pod */
    hold2(KEY_W, 0, 75, 1);
    from_pod(pod, out);
    until("Idle (Grounded)", 0, 100);
    hold2(KEY_S, 0, 75, 1);
    from_pod(pod, here);
    until("Idle (Grounded)", 0, 100);
    way[0] = out[0] - here[0];
    way[1] = out[2] - here[2];
    size = sqrt(way[0] * way[0] + way[1] * way[1]);
    CHECK(size > 0.2);
    way[0] /= size;
    way[1] /= size;
    from_pod(pod, at);
    {
        const double forward = at[0] * way[0] + at[2] * way[1], right = at[0] * way[1] - at[2] * way[0];
        away = fabs(forward) >= fabs(right) ? (forward > 0.0 ? 0 : 2) : (right > 0.0 ? 1 : 3);
        back = (away + 2) % 4;
        printf("  W goes to (%.2f, %.2f) in the pod's axes, the kerbal is at (%.2f, %.2f): %c leads away\n", way[0], way[1], at[0], at[2], "WDSA"[away]);
    }
    printf("-- walks out and back\n");
    walk_check(walk_keys[away], "walk", 6, out, here);
    turn_check(walk_keys[back]);
    until("Walk (Arcade)", walk_keys[back], 60);
    walk_check(walk_keys[back], "back", 3, out, here);
    printf("-- runs and jumps\n");
    until("Idle (Grounded)", 0, 100);
    run_check(walk_keys[away]);
    jump_check();
    walk_check(walk_keys[away], "after", 1, out, here); /* the landing is over */
    until("Idle (Grounded)", 0, 100);
    printf("-- EVA report\n");
    report_check();
    printf("-- back into the pod\n");
    CHECK(walk_to(pod, foot, way) == 1);
    until("Idle (Grounded)", 0, 100);
    look();
    for (n = 0; n < 3 && (eva.flags & KSPCORE_EVA_ON_LADDER) == 0; ++n) {
        int i;
        if ((eva.flags & KSPCORE_EVA_LADDER_IN_REACH) == 0) { /* above it: jump */
            printf("  the ladder is out of reach from the ground: a jump\n");
            tap(KEY_SPACE);
        }
        for (i = 0; i < 100 && (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) == 0; ++i) { frames(1); look(); }
        tap(KEY_F);
        look();
    }
    trace("ladder");
    if (eva.flags & KSPCORE_EVA_ON_LADDER) {
        for (n = 0; n < 200 && !in_state("Ladder (Idle)") && !in_state("Ladder (End Reached)"); ++n) { frames(1); look(); }
        for (n = 0; n < 1500 && (n < 15 || (eva.flags & KSPCORE_EVA_AIRLOCK_IN_REACH) == 0); ++n) { hold2(KEY_W, 0, 1, n == 0); look(); }
        until("Ladder (Idle)", 0, 50);
        frames(2);
        board(pod, ship);
        CHECK(seat_of(pod, name[0]) >= 0);
    } else {
        CHECK(!synthetic); /* a real pod's ladder may be too high up for a jump at 1 g */
        printf("NOTE the ladder cannot be reached from the ground: not boarded here (the ship and orbit sections board)\n");
    }

    printf("-- %s steps down\n", name[1]);
    leave(pod, seat_of(pod, name[1]));
    until("Ladder (Idle)", 0, 100);
    tap(KEY_SPACE);
    stand();
    trace("stands");
    save("fallen");
    water();
    crash();
}

/* ---- a hatch with a part in its way (WP-32c) ----------------------------------------------------------------------------------- */

/* the number of the hatch a ray along the pod's x axis meets, at this height in the pod's frame; from_x = the side it comes from */
static int hatch_at(uint32_t pod, double from_x, double height) {
    const kspcore_part_state* s = part_of(pod);
    const double from[3] = {from_x, height, 0.0}, inward[3] = {from_x > 0.0 ? -1.0 : 1.0, 0.0, 0.0};
    double o[3], w[3];
    uint32_t hit = 0;
    int k, hatch = -1;
    turn(s->rotation, from, o);
    turn(s->rotation, inward, w);
    for (k = 0; k < 3; ++k) o[k] += s->position[k];
    CHECK(kspcore_eva_pick_hatch(sim, o, w, &hit, &hatch) == 1);
    CHECK(hit == pod);
    return hatch;
}

/* refused: nobody left, nothing was made, and KSP's message of this key is the answer and on the screen */
static void refused(uint32_t pod, int hatch, const char* key) {
    const uint32_t vessels = snap()->vessel_count;
    const char* text;
    char message[200];
    int i, shown = 0;
    n_seen = 0;
    CHECK(kspcore_eva_start(sim, pod, seat_of(pod, name[0]), hatch) == 0);
    text = kspcore_game_localize(key, NULL);
    CHECK(text != NULL && strcmp(text, key) != 0 && text[0] != '\0');
    snprintf(message, sizeof message, "%s", text);
    CHECK(strcmp(kspcore_eva_refusal(sim), message) == 0);
    frames(2);
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strcmp(seen[i].text, message) == 0) ++shown;
    CHECK(shown == 1);
    CHECK(snap()->vessel_count == vessels);
    CHECK(seat_of(pod, name[0]) >= 0);
    printf("  hatch %d refused (%s)\n", hatch, key);
}

static uint32_t launched_pod(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    first_two(find_pod());
    return find_pod();
}

/* capped: the pod has no hatch but the one on top */
static void hatch_section(const char* craft, int capped) {
    char alone[1024];
    double at[3];
    uint32_t pod;
    int top;
    pod_alone(craft, alone, sizeof alone);
    printf("-- under the parachute\n");
    pod = launched_pod(craft);
    top = hatch_at(pod, 10.0, TOP_HATCH_Y);
    refused(pod, top, "#autoLOC_111978");
    if (capped) {
        refused(pod, KSPCORE_EVA_ANY_HATCH, "#autoLOC_111971");
    } else {
        CHECK(hatch_at(pod, -10.0, SIDE_HATCH_Y) != top);
        through = KSPCORE_EVA_ANY_HATCH;
        leave(pod, seat_of(pod, name[0]));
        from_pod(pod, at);
        printf("  any hatch: out at (%.2f, %.2f, %.2f) in the pod's axes\n", at[0], at[1], at[2]);
        CHECK_NEAR(at[0], SIDE_HATCH_X, 0.6);
    }
    printf("-- the pod alone\n");
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "eva_alone") == 1); /* the first ship still has the crew */
    save_folder = "eva_alone";
    pod = launched_pod(alone);
    CHECK(snap()->part_count == 1);
    through = capped ? KSPCORE_EVA_ANY_HATCH : hatch_at(pod, 10.0, TOP_HATCH_Y);
    leave(pod, seat_of(pod, name[0]));
    from_pod(pod, at);
    printf("  out at (%.2f, %.2f, %.2f)\n", at[0], at[1], at[2]);
    CHECK_NEAR(at[0], 0.0, 0.6);
    CHECK_NEAR(at[1], TOP_HATCH_Y, 0.6);
}

static void read_expected(const char* path) {
    char key[64], value[128];
    FILE* f = fopen(path, "rb");
    CHECK(f != NULL);
    while (fscanf(f, "%63s %127s", key, value) == 2) {
        if (strcmp(key, "synthetic") == 0) synthetic = atoi(value);
        if (strcmp(key, "stand_height") == 0) stand_height = atof(value);
        if (strcmp(key, "walk_clip") == 0) snprintf(walk_clip, sizeof walk_clip, "%.63s", value);
        if (strcmp(key, "ladder_clip") == 0) snprintf(ladder_clip, sizeof ladder_clip, "%.63s", value);
        if (strcmp(key, "ladder_clip_length") == 0) ladder_clip_length = atof(value);
        if (strcmp(key, "swim_up_clip_length") == 0) swim_up_clip_length = atof(value);
    }
    fclose(f);
    CHECK(stand_height > 0.0);
}

int main(int argc, char** argv) {
    const char* section = argc > 8 ? argv[8] : "";
    extraction_root = argc > 6 ? argv[6] : argc > 3 ? argv[3] : NULL;
    if (argc > 7 && strcmp(argv[7], "-") != 0) read_expected(argv[7]);
    start_game(argc, argv, "eva");
    if (argc <= 8) {
        pad(argv[5]);
        water();
        crash();
        orbit();
    } else if (strcmp(section, "ship") == 0) {
        ship_section(argv[5]);
    } else if (strcmp(section, "hatch") == 0 || strcmp(section, "capped") == 0) {
        hatch_section(argv[5], section[0] == 'c');
    } else if (strcmp(section, "ground") == 0) {
        ground_section(argv[5]);
    } else {
        CHECK(strcmp(section, "orbit") == 0);
        make_orbit_save(argv[5]);
        first_two(find_pod());
        find_hatch(find_pod());
        orbit();
    }
    kspcore_sim_destroy(sim); /* before the shutdown (kspcore_game.h), and its worker threads end */
    kspcore_game_shutdown();
    printf("capi.eva: ok\n");
    return 0;
}
