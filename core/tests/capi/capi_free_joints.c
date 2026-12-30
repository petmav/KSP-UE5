/*
 * WP-FIX-25: joints that change in flight, on the launch pad, through the C ABI only:
 *
 *   pivot   a claw holds a load whose centre of mass is beside it. "Free Pivot": the load falls over, to the claw's pivotRange (30 degrees) and no further;
 *           "Lock Pivot" keeps it there, also over a save and a load. Loose again after the load it falls past the 30 degrees: Part.Unpack gives the joint
 *           the limits of any other joint (PartJoint.cs:359), so KSP's claw has its limit only until the first time warp or loading
 *   ports   the same load has a port that meets a port of the stand: two ports of one craft. They dock ("Docked (same vessel)") and hold the load although the
 *           claw's pivot is free, also after a save and a load; undocked, it falls
 *   claws   the same with a second claw instead of the ports: it grabs a part of its own ship, holds it, lets it go
 *   pairs   a load on two pairs of ports: one pair makes the two ships one, the other docks inside it; undocking the first leaves the second as the joint
 *           between the two ships. The ports are 0.15 m apart at the launch, with closed shields: they must not meet through them
 *   wheels  a ship that stands anchored on the pad turns as soon as its reaction wheels work, and stands still again after them (Part.AddTorque, Part.cs:8684)
 *
 * SYNTHETIC models (written here at run time, no game data) under the .mu paths of the parts, as capi_contact_cases.c's.
 *
 *   capi_free_joints <game_root> <data_dir> <work dir> <saves_dir> <unused> [<case> ...]
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_firework.h"
#include "capi_mu_writer.h"
#include "capi_craft.h"

#define SEAT 0.2   /* the top of the stand's plate */
#define SCALE 1.25 /* the claw's cfg has no rescaleFactor: KSP's default */
#define ARM_OUT (SEAT + SCALE * 2.0)
#define PORT_LENGTH 0.28
#define PROBE_HALF 0.1870818
#define LOAD_X 0.3 /* the load's centre of mass, from the first claw's axis */
#define SIDE_X 1.2 /* the port or the second claw */
#define DROP 0.15
#define PORT_DROP 0.55 /* beyond ModuleDockingNode.acquireRange, 0.5 m */
#define PIVOT_RANGE 30.0
#define KEY_Q 113

static int failures;
static void verdict(const char* what, double got, double low, double high) {
    const int ok = got >= low && got <= high;
    printf("%-84s %8.3f, expected %g .. %g%s\n", what, got, low, high, ok ? "" : "   WRONG");
    if (!ok) ++failures;
}

/* ---- the models and the crafts ------------------------------------------------------------------------------------------------- */

#define UP 0.70710678118654752 /* a transform whose z axis is the part's y axis: -90 degrees about x */
static void node_up(const char* name, double y) {
    str(name);
    vec(0.0, y, 0.0);
    f32(-UP), f32(0.0), f32(0.0), f32(UP);
    vec(1.0, 1.0, 1.0);
}
static void begin_model(const char* dir, const char* file, const char* root) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore free joint test");
    node(root, 0.0, 0.0, 0.0);
}
static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    begin_model(dir, "stand.mu", "stand");
    box(4.0, 0.2, 4.0, 0.0, 0.1, 0.0);
    fclose(mu);

    begin_model(dir, "claw.mu", "claw");
    clip("Deploy", 3);
    curve("arm", "m_LocalPosition.x", 1.0, 0.0, 0.0);
    curve("arm", "m_LocalPosition.y", 1.0, 0.0, 1.0);
    curve("arm", "m_LocalPosition.z", 1.0, 0.0, 0.0);
    clip_end();
    child_begin();
    node("arm", 0.0, 0.0, 0.0);
    box(0.8, 1.0, 0.8, 0.0, 0.5, 0.0);
    child_begin();
    node_up("ArticulatedCap", 1.0);
    child_end();
    child_end();
    fclose(mu);

    begin_model(dir, "port.mu", "port");
    box(0.8, PORT_LENGTH, 0.8, 0.0, 0.5 * PORT_LENGTH, 0.0);
    child_begin();
    node_up("dockingNode", PORT_LENGTH);
    child_end();
    child_begin();
    node("port", 0.0, 0.0, 0.0); /* rotationTransformName, the ring that turns */
    child_end();
    fclose(mu);

    /* the port whose shield, an object without a collider, has to go aside first */
    begin_model(dir, "shielded.mu", "shielded");
    clip("dockingring", 3);
    curve("shield", "m_LocalPosition.x", 1.0, 0.0, 3.0);
    curve("shield", "m_LocalPosition.y", 1.0, 0.0, 0.0);
    curve("shield", "m_LocalPosition.z", 1.0, 0.0, 0.0);
    clip_end();
    box(0.8, PORT_LENGTH, 0.8, 0.0, 0.5 * PORT_LENGTH, 0.0);
    child_begin();
    node_up("dockingNode", PORT_LENGTH);
    child_end();
    child_begin();
    node("shield", 0.0, 0.0, 0.0);
    child_end();
    child_begin();
    node("Clampotron.003", 0.0, 0.0, 0.0);
    child_end();
    fclose(mu);

    begin_model(dir, "plate.mu", "plate"); /* its origin, KSP's centre of mass, is in the lower face */
    box(2.6, 0.2, 1.0, 0.2, 0.1, 0.0);
    fclose(mu);

    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\n"
               "\"ServiceBay.125.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/ServiceBay_v2/Assets/ServiceBay_125_v2.mu\"}, \"reduced\": {\"file\": \"stand.mu\"}},\n"
               "\"GrapplingDevice\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/GrapplingDevice/GrapplingArm.mu\"}, \"reduced\": {\"file\": \"claw.mu\"}},\n"
               "\"structuralPanel2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Structural/structuralPanel2x2/model.mu\"}, \"reduced\": {\"file\": \"plate.mu\"}},\n"
               "\"dockingPort1\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/dockingPortShielded/dockingPortShielded.mu\"}, \"reduced\": {\"file\": \"shielded.mu\"}},\n"
               "\"dockingPort2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/dockingPort/dockingPort.mu\"}, \"reduced\": {\"file\": \"port.mu\"}}}}\n");
    fclose(f);
}

#define PORT_MODULE "\tMODULE\n\t{\n\t\tname = ModuleDockingNode\n\t}\n" /* ModuleDockingNode.OnLoad makes its list of node types */
static void device_part(FILE* f, const char* id, const char* module, double x, double y, int out) {
    char modules[256];
    snprintf(modules, sizeof modules, "\tMODULE\n\t{\n\t\tname = %s\n\t}\n\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n"
             "\t\tanimSwitch = %s\n\t\tanimTime = %d\n\t\tanimSpeed = 1\n\t}\n", module, out ? "False" : "True", out);
    craft_part(f, id, x, y, -1, "\tsrfN = srfAttach,ServiceBay.125.v2_100\n", modules);
}
static void claw_part(FILE* f, const char* id, double x, double y, int arm_out) { device_part(f, id, "ModuleGrappleNode", x, y, arm_out); }
static void shielded_port(FILE* f, const char* id, double x, double y) { device_part(f, id, "ModuleDockingNode", x, y, 0); }
/* a port under the plate, upside down: half a turn about x */
static void hanging_port(FILE* f, const char* id, double x, double y, double plate_x) {
    fprintf(f, "PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = %.9g,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = %.9g,0,0\n\trot = 1,0,0,0\n\tattRot = 0,0,0,1\n"
               "\tattRot0 = 1,0,0,0\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n\tattm = 1\n\tmodCost = 0\n"
               "\tmodMass = 0\n\tmodSize = 0,0,0\n\tsrfN = srfAttach,structuralPanel2_102\n%s}\n", id, x, y, x - plate_x, PORT_MODULE);
}

typedef enum { ALONE, PORTS, CLAWS, PAIRS, TURN } kind;
static void write_craft(const char* path, kind k) {
    const double bottom = k == PAIRS || k == TURN ? SEAT + 2.0 * PORT_LENGTH + DROP : ARM_OUT + (k == PORTS ? PORT_DROP : DROP), plate_x = k == PAIRS ? 0.4 : k == TURN ? 0.0 : LOAD_X;
    FILE* f = fopen(path, "wb");
    char links[512];
    CHECK(f != NULL);
    fprintf(f, "ship = Joints\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_103\n\tlink = Decoupler.1_101\n%s%s%s\tattN = top,Decoupler.1_101_0|0.3|0\n\tattN = bottom,probeCoreOcto.v2_103_0|-0.3|0\n",
             k == PAIRS || k == TURN ? "\tlink = dockingPort1_104\n" : "\tlink = GrapplingDevice_104\n",
             k == CLAWS ? "\tlink = GrapplingDevice_106\n" : "", k == PORTS || k == PAIRS ? "\tlink = dockingPort1_106\n" : "");
    craft_part(f, "ServiceBay.125.v2_100", 0.0, 0.0, -1, links, "");
    craft_part(f, "probeCoreOcto.v2_103", -1.7, SEAT + PROBE_HALF, -1, "\tattN = top,ServiceBay.125.v2_100_0|0.1870818|0\n", "");
    craft_part(f, "Decoupler.1_101", plate_x, bottom + 3.0, 0,
               "\tlink = structuralPanel2_102\n\tattN = bottom,ServiceBay.125.v2_100_0|-0.05|0\n\tattN = top,structuralPanel2_102_0|0.05|0\n",
               "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_107\n%s%s\tattN = top,Decoupler.1_101_0|0.0275|0\n", k == PORTS || k == PAIRS || k == TURN ? "\tlink = dockingPort2_105\n" : "",
             k == PAIRS ? "\tlink = dockingPort2_108\n" : "");
    craft_part(f, "structuralPanel2_102", plate_x, bottom, -1, links, "");
    craft_part(f, "probeCoreOcto.v2_107", plate_x, bottom + 0.2 + PROBE_HALF, -1, "\tattN = bottom,structuralPanel2_102_0|-0.1870818|0\n", "");
    if (k == TURN) { /* one pair on the upright axis */
        shielded_port(f, "dockingPort1_104", 0.0, SEAT);
        hanging_port(f, "dockingPort2_105", 0.0, bottom, plate_x);
    } else if (k == PAIRS) {
        shielded_port(f, "dockingPort1_104", -0.2, SEAT);
        shielded_port(f, "dockingPort1_106", 1.0, SEAT);
        hanging_port(f, "dockingPort2_105", -0.2, bottom, plate_x);
        hanging_port(f, "dockingPort2_108", 1.0, bottom, plate_x);
    } else {
        claw_part(f, "GrapplingDevice_104", 0.0, SEAT, 1);
    }
    /* what meets the load beside the first claw: 2 cm below the plate or its port when the first claw holds it */
    if (k == CLAWS) claw_part(f, "GrapplingDevice_106", SIDE_X, SEAT - 0.02, 0);
    if (k == PORTS) {
        shielded_port(f, "dockingPort1_106", SIDE_X, ARM_OUT - 2.0 * PORT_LENGTH - 0.02);
        hanging_port(f, "dockingPort2_105", SIDE_X, bottom, plate_x);
    }
    fclose(f);
}

static void write_wheels(const char* path) {
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Wheels\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    craft_part(f, "probeCoreOcto.v2_100", 0.0, 1.0, -1, "\tlink = asasmodule1-2_101\n\tattN = bottom,asasmodule1-2_101_0|-0.1870818|0\n", "");
    craft_part(f, "asasmodule1-2_101", 0.0, 1.0 - PROBE_HALF - 0.25, -1, "\tlink = batteryBank_102\n\tattN = top,probeCoreOcto.v2_100_0|0.25|0\n\tattN = bottom,batteryBank_102_0|-0.25|0\n", "");
    craft_part(f, "batteryBank_102", 0.0, 1.0 - PROBE_HALF - 0.5 - 0.1108553, -1, "\tattN = top,asasmodule1-2_101_0|0.1108553|0\n", "");
    fclose(f);
}

/* ---- the scene ----------------------------------------------------------------------------------------------------------------- */

static const kspcore_part_state* part_of(const char* model) {
    uint32_t i;
    for (i = 0; i < snap()->part_count; ++i)
        if (strcmp(kspcore_game_model_name(snap()->parts[i].model_id), model) == 0) return &snap()->parts[i];
    CHECK(!"no such part");
    return NULL;
}
static void axis_of(const float* q, int k, double* out) { /* the part's x (0), y (1) or z axis */
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double m[3][3] = {{1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)},
                            {2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)},
                            {2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)}};
    out[0] = m[k][0], out[1] = m[k][1], out[2] = m[k][2];
}
static double angle_between(const double* a, const double* b) { /* not by acos: an axis from a float quaternion is not quite of length 1, 0.007 degrees from itself */
    const double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    return atan2(sqrt(x * x + y * y + z * z), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) * 57.29577951308232;
}
/* how far the load leans from the stand's upright (degrees) */
static double lean(void) {
    double a[3], b[3];
    axis_of(part_of("structuralPanel2")->rotation, 1, a);
    axis_of(part_of("ServiceBay.125.v2")->rotation, 1, b);
    return angle_between(a, b);
}
static double most_lean(int n) {
    double most = 0.0;
    int i;
    for (i = 0; i < n; ++i) {
        frames(1);
        if (lean() > most) most = lean();
    }
    return most;
}
/* the distance between the claw's tip and the point of the load it holds, from the poses: the joint keeps them together */
static double gap(void) {
    static double held[3];
    static int known;
    const kspcore_part_state *p = part_of("structuralPanel2"), *c = part_of("GrapplingDevice");
    double tip[3], up[3], ax[3][3], d[3];
    int i, k;
    axis_of(c->rotation, 1, up);
    for (i = 0; i < 3; ++i) tip[i] = c->position[i] + up[i] * SCALE * 2.0 - p->position[i];
    for (k = 0; k < 3; ++k) {
        axis_of(p->rotation, k, ax[k]);
        d[k] = tip[0] * ax[k][0] + tip[1] * ax[k][1] + tip[2] * ax[k][2];
    }
    if (!known) held[0] = -LOAD_X, held[1] = 0.0, held[2] = 0.0, known = 1; /* the plate's own space, where the claw met it */
    return sqrt((d[0] - held[0]) * (d[0] - held[0]) + (d[1] - held[1]) * (d[1] - held[1]) + (d[2] - held[2]) * (d[2] - held[2]));
}

static void press(const char* button, int skip) {
    const uint32_t id = part_with_button(0, button, skip);
    if (id == 0) {
        printf("    no button \"%s\"   WRONG\n", button);
        ++failures;
        print_state("ModuleGrappleNode"), print_state("ModuleDockingNode");
        return;
    }
    command(KSPCORE_CMD_PART_EVENT, (int)id, 0, 0.0, 0.0, button);
}
/* the shield of the skip-th port, the arm of the skip-th claw */
static void toggle(const char* model, int skip) {
    uint32_t i, id = 0;
    int k;
    for (k = 0; (id = part_with_button(0, "Toggle", k)) != 0; ++k) {
        for (i = 0; i < snap()->part_count && snap()->parts[i].id != id; ++i) {}
        if (strcmp(kspcore_game_model_name(snap()->parts[i].model_id), model) == 0 && skip-- == 0) break;
    }
    CHECK(id != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)id, 0, 0.0, 0.0, "Toggle");
}
static int offered(const char* button) {
    int n = 0;
    while (part_with_button(0, button, n) != 0) ++n;
    return n;
}

/* the modules of the save whose `state` begins with `state` */
static int in_state(const char* module, const char* state) {
    kspcore_confignode *root, *v, *p, *m;
    const char* text;
    int i, j, k, n = 0;
    save("state");
    root = load_save("state");
    for (i = 0; (v = kspcore_confignode_get_node(flight_state(root), "VESSEL", i)) != NULL; ++i)
        for (j = 0; (p = kspcore_confignode_get_node(v, "PART", j)) != NULL; ++j)
            for (k = 0; (m = kspcore_confignode_get_node(p, "MODULE", k)) != NULL; ++k)
                if (strcmp(text_of(m, "name"), module) == 0 && (text = kspcore_confignode_get_value(m, "state", 0)) != NULL && strncmp(text, state, strlen(state)) == 0) ++n;
    kspcore_confignode_release(root);
    return n;
}
static void count(const char* what, int got, int expected) { verdict(what, got, expected, expected); }

static void launch(const char* craft) {
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
}
static void launch_and_drop(const char* craft) {
    launch(craft);
    press("Decouple", 0);
    frames(150);
}

/* ---- the cases ------------------------------------------------------------------------------------------------------------------ */

static void pivot_case(const char* craft) {
    double before;
    launch_and_drop(craft);
    count("pivot: vessels after the load came down on the claw", (int)craft_in(snap()), 1);
    verdict("pivot: the load's lean, held", lean(), 0.0, 0.5);
    verdict("pivot: caught up to 0.1 m away, the load is at the claw's tip (m)", gap(), 0.0, 0.005);
    count("pivot: \"Free Pivot\" offered, \"Lock Pivot\" not", offered("SetLoose") * 10 + offered("LockPivot"), 10);
    press("SetLoose", 0);
    count("pivot: free: \"Lock Pivot\" offered, \"Free Pivot\" not", offered("SetLoose") * 10 + offered("LockPivot"), 1);
    verdict("pivot: the largest lean of the free load", most_lean(200), PIVOT_RANGE - 0.5, PIVOT_RANGE + 1.0);
    verdict("pivot: it lies at the limit", lean(), PIVOT_RANGE - 0.5, PIVOT_RANGE + 0.5);
    verdict("pivot: the claw's tip is still where it held the load (m)", gap(), 0.0, 0.01);
    count("pivot: vessels", (int)craft_in(snap()), 1);
    press("LockPivot", 0);
    before = lean();
    frames(100);
    verdict("pivot: locked: the lean changes by", fabs(lean() - before), 0.0, 0.01);
    save("locked");
    fly("locked", -1);
    frames(100);
    count("pivot: vessels after the load", (int)craft_in(snap()), 1);
    verdict("pivot: the lean after the load changed by", fabs(lean() - before), 0.0, 0.05);
    verdict("pivot: the claw's tip after the load (m)", gap(), 0.0, 0.01);
    press("SetLoose", 0);
    verdict("pivot: loose again after the load: no limit any more", most_lean(150), 60.0, 180.0);
    verdict("pivot: the claw's tip, the load swinging (m)", gap(), 0.0, 0.02);
    press("LockPivot", 0);
    before = lean();
    frames(50);
    verdict("pivot: locked in its swing: the lean changes by", fabs(lean() - before), 0.0, 0.01);
    press("Release", 0);
    frames(3);
    count("pivot: vessels after the release", (int)craft_in(snap()), 2);
}

static void ports_case(const char* craft) {
    launch_and_drop(craft);
    count("ports: vessels after the load came down on the claw", (int)craft_in(snap()), 1);
    count("ports: claws that hold", in_state("ModuleGrappleNode", "Grappled"), 1);
    count("ports: \"Disabled\", the shield is closed", in_state("ModuleDockingNode", "Disabled"), 1);
    toggle("dockingPort1", 0);
    frames(150);
    count("ports: \"Docked (same vessel)\"", in_state("ModuleDockingNode", "Docked (same vessel)"), 1);
    count("ports: \"Docked (dockee)\"", in_state("ModuleDockingNode", "Docked (dockee)"), 1);
    press("SetLoose", 0);
    verdict("ports: the claw is loose, the ports hold: the largest lean", most_lean(150), 0.0, 0.5);
    save("self");
    fly("self", -1);
    frames(100);
    count("ports: vessels after the load", (int)craft_in(snap()), 1);
    count("ports: \"Docked (same vessel)\" after the load", in_state("ModuleDockingNode", "Docked (same vessel)"), 1);
    press("SetLoose", 0);
    verdict("ports: loose after the load, the ports hold: the largest lean", most_lean(150), 0.0, 0.5);
    press("UndockSameVessel", 0);
    verdict("ports: undocked: the load falls", most_lean(150), 20.0, 180.0);
    count("ports: vessels", (int)craft_in(snap()), 1);
    count("ports: \"Docked (same vessel)\" at the end", in_state("ModuleDockingNode", "Docked (same vessel)"), 0);
}

static void claws_case(const char* craft) {
    launch_and_drop(craft);
    count("claws: vessels after the load came down on the first claw", (int)craft_in(snap()), 1);
    count("claws: claws that hold", in_state("ModuleGrappleNode", "Grappled"), 1);
    {   /* the second arm comes out: the claw that does not hold */
        const uint32_t holder = part_with_button(0, "SetLoose", 0);
        int skip;
        uint32_t id;
        for (skip = 0; (id = part_with_button(0, "Toggle", skip)) != 0; ++skip) {
            uint32_t i;
            for (i = 0; i < snap()->part_count && snap()->parts[i].id != id; ++i) {}
            if (id != holder && strcmp(kspcore_game_model_name(snap()->parts[i].model_id), "GrapplingDevice") == 0) break;
        }
        CHECK(id != 0);
        command(KSPCORE_CMD_PART_EVENT, (int)id, 0, 0.0, 0.0, "Toggle");
        frames(150);
        count("claws: \"Grappled (same vessel)\"", in_state("ModuleGrappleNode", "Grappled (same vessel)"), 1);
        command(KSPCORE_CMD_PART_EVENT, (int)holder, 0, 0.0, 0.0, "SetLoose");
    }
    verdict("claws: the first is loose, the second holds: the largest lean", most_lean(150), 0.0, 0.5);
    press("ReleaseSameVessel", 0);
    verdict("claws: the second lets go: the largest lean", most_lean(200), PIVOT_RANGE - 0.5, PIVOT_RANGE + 1.0);
    count("claws: vessels", (int)craft_in(snap()), 1);
}

static void pairs_case(const char* craft) {
    launch_and_drop(craft);
    count("pairs: vessels, the shields closed", (int)craft_in(snap()), 2);
    toggle("dockingPort1", 0);
    frames(150);
    count("pairs: vessels, one shield open", (int)craft_in(snap()), 1);
    toggle("dockingPort1", 0);
    frames(150);
    count("pairs: vessels", (int)craft_in(snap()), 1);
    count("pairs: \"Docked (docker)\"", in_state("ModuleDockingNode", "Docked (docker)"), 1);
    count("pairs: \"Docked (same vessel)\"", in_state("ModuleDockingNode", "Docked (same vessel)"), 1);
    count("pairs: \"Docked (dockee)\"", in_state("ModuleDockingNode", "Docked (dockee)"), 2);
    save("pairs");
    fly("pairs", -1);
    frames(100);
    count("pairs: vessels after the load", (int)craft_in(snap()), 1);
    count("pairs: \"Docked (same vessel)\" after the load", in_state("ModuleDockingNode", "Docked (same vessel)"), 1);
    press("Undock", 0);
    frames(50);
    count("pairs: vessels after the first pair undocked", (int)craft_in(snap()), 1);
    count("pairs: \"Docked (docker)\" then", in_state("ModuleDockingNode", "Docked (docker)"), 1);
    count("pairs: \"Docked (same vessel)\" then", in_state("ModuleDockingNode", "Docked (same vessel)"), 0);
    press("Undock", 0);
    frames(3);
    count("pairs: vessels after the second pair undocked", (int)craft_in(snap()), 2);
}

/* the first part whose window has the field `name`, after `skip` such parts, with the module that has it */
static uint32_t part_with_field(const char* name, int skip, int32_t* module) {
    kspcore_part_window_item items[64];
    uint32_t ids[64], n = 0, i;
    size_t k, size;
    for (i = 0; i < snap()->part_count && n < 64; ++i) ids[n++] = snap()->parts[i].id;
    for (i = 0; i < n; ++i) {
        size = kspcore_part_window(sim, ids[i], items, 64);
        for (k = 0; k < size && k < 64; ++k)
            if (items[k].kind == KSPCORE_PART_ITEM_FIELD && strcmp(items[k].name, name) == 0) {
                if (skip-- == 0) {
                    if (module != NULL) *module = items[k].module_index;
                    return ids[i];
                }
                break;
            }
    }
    return 0;
}
static void set_field(uint32_t part, int module, const char* name, double value) {
    command(KSPCORE_CMD_PART_FIELD, (int)part, module, value, 0.0, name);
    frames(1);
}
/* how far the load is turned against the stand about the ports' axis (degrees, 0 to 180) */
static double turned(void) {
    double a[3], b[3];
    axis_of(part_of("ServiceBay.125.v2")->rotation, 0, a);
    axis_of(part_of("structuralPanel2")->rotation, 0, b);
    return angle_between(a, b);
}
static double charge(void) {
    kspcore_part_resource rows[16];
    double sum = 0.0;
    uint32_t i;
    size_t k, size;
    for (i = 0; i < snap()->part_count; ++i) {
        size = kspcore_part_resources(sim, snap()->parts[i].id, rows, 16);
        for (k = 0; k < size && k < 16; ++k)
            if (strcmp(rows[k].name, "ElectricCharge") == 0) sum += rows[k].amount;
    }
    return sum;
}
static void turn_case(const char* craft) {
    uint32_t port;
    int32_t module = -1;
    double before, idle, used;
    CHECK(kspcore_settings_set("ADVANCED_TWEAKABLES", "True") == 1); /* "Rotation" of the port is an advanced tweakable */
    launch_and_drop(craft);
    toggle("dockingPort1", 0);
    frames(200);
    count("turn: vessels", (int)craft_in(snap()), 1);
    count("turn: \"Docked (docker)\"", in_state("ModuleDockingNode", "Docked (docker)"), 1);
    port = part_with_field("nodeIsLocked", 0, &module);
    CHECK(port != 0);
    verdict("turn: docked, not turned (degrees)", turned(), 0.0, 0.1);
    before = charge();
    frames(100);
    idle = before - charge();
    set_field(port, module, "nodeIsLocked", 0.0);
    set_field(port, module, "targetAngle", 30.0); /* a port goes to 15 either way (hardMinMaxLimits, ModuleDockingNode.cs:138) */
    before = charge();
    frames(100);
    used = before - charge() - idle;
    /* traverseVelocity 2.5 deg/s (ModuleDockingNode.cs:135): 2 s, 5 degrees */
    verdict("turn: after 2 s (degrees)", turned(), 4.6, 5.2);
    /* maxMotorOutput 200, baseResourceConsumptionRate 0.02, 2.5 / 180, efficiency 0.75, rate 1: 0.074 EC/s for each of the two ports (both turn, ModuleDockingNode.cs:1539-1553; :499) */
    verdict("turn: electric charge of those 2 s", used, 0.27, 0.33);
    frames(400);
    verdict("turn: at its limit (degrees)", turned(), 14.8, 15.2);
    verdict("turn: the load stays upright, lean", lean(), 0.0, 0.5);
    set_field(port, module, "nodeIsLocked", 1.0);
    frames(200);
    verdict("turn: locked, it stays (degrees)", turned(), 14.8, 15.2);
    save("turn");
    fly("turn", -1);
    frames(300);
    count("turn: vessels after the load", (int)craft_in(snap()), 1);
    verdict("turn: after the load (degrees)", turned(), 14.7, 15.3);
    port = part_with_field("nodeIsLocked", 0, &module);
    set_field(port, module, "nodeIsLocked", 0.0);
    frames(100);
    verdict("turn: unlocked after the load, nothing moves (degrees)", turned(), 14.7, 15.3);
    set_field(port, module, "targetAngle", -10.0);
    frames(1100);
    verdict("turn: to -10 degrees, 10 from the start", turned(), 9.7, 10.3);
    press("Undock", 0);
    frames(5);
    count("turn: vessels after undocking", (int)craft_in(snap()), 2);
    CHECK(kspcore_settings_set("ADVANCED_TWEAKABLES", "False") == 1);
}

/* a firework launcher lying on its side on a probe core: the shell leaves along the cannon (here the part's up, +x), the recoil goes the other way */
static void write_fireworks(const char* path) {
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Fireworks\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    craft_part(f, "probeCoreOcto.v2_100", 0.0, 1.0, -1, "\tlink = fireworksLauncherSmall_101\n\tattN = top,fireworksLauncherSmall_101_0|0.1870818|0\n", "");
    fprintf(f, "PART\n{\n\tpart = fireworksLauncherSmall_101\n\tpartName = Part\n\tpos = 0,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = 0,%.9g,0\n"
               "\trot = 0,0,-0.70710678,0.70710678\n\tattRot = 0,0,0,1\n\tattRot0 = 0,0,-0.70710678,0.70710678\n\tmir = 1,1,1\n\tsymMethod = Radial\n"
               "\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n"
               "\tattN = bottom,probeCoreOcto.v2_100_0|-0.175|0\n}\n",
            1.0 + PROBE_HALF + 0.175, 1.0 + PROBE_HALF + 0.175);
    fclose(f);
}

static uint32_t fireworks(const kspcore_firework** list) { return (uint32_t)kspcore_fireworks(sim, list); }
static void fireworks_case(const char* craft) {
    const kspcore_firework* list = NULL;
    kspcore_part_field_control control;
    kspcore_part_window_item items[64];
    uint32_t id, i;
    int32_t module = -1;
    double start[3], at[3], v[3];
    size_t k, n;
    write_fireworks(craft);
    launch(craft);
    frames(100);
    id = part_with_button(0, "LaunchShellEvent", 0);
    CHECK(id != 0);
    n = kspcore_part_window(sim, id, items, 64);
    for (k = 0; k < n && k < 64; ++k)
        if (strcmp(items[k].name, "primaryBurstColorChanger") == 0) module = items[k].module_index;
    CHECK(module >= 0);
    memset(&control, 0, sizeof control);
    control.struct_size = sizeof control;
    count("fireworks: the primary burst colour can be changed", kspcore_part_field(sim, id, module, "primaryBurstColorChanger", &control), 1);
    count("fireworks: it is a colour", control.kind, KSPCORE_PART_CONTROL_COLOR);
    set_field(id, module, "primaryBurstColorChanger", (double)0x00ff00);
    set_field(id, module, "primaryTrailColorChanger", (double)0x0000ff);
    count("fireworks: none in the air before the launch", (int)fireworks(&list), 0);
    for (i = 0; i < snap()->part_count && snap()->parts[i].id != id; ++i) {}
    memcpy(start, snap()->parts[i].position, sizeof start);
    command(KSPCORE_CMD_PART_EVENT, (int)id, 0, 0.0, 0.0, "LaunchShellEvent");
    frames(3);
    count("fireworks: one shell", (int)fireworks(&list), 1);
    if (fireworks(&list) != 1) return;
    count("fireworks: it flies", (int)(list[0].flags & (KSPCORE_FIREWORK_FLYING | KSPCORE_FIREWORK_BURST)), KSPCORE_FIREWORK_FLYING);
    /* launched on the pad: it sounds, and gravity pulls its sparks (WP-UE-72) */
    count("fireworks: it sounds in the atmosphere", (int)(list[0].flags & KSPCORE_FIREWORK_ATMOSPHERE), KSPCORE_FIREWORK_ATMOSPHERE);
    count("fireworks: the whistle of the part", strcmp(list[0].whistle_clip, "Squad/Sounds/fireworks_whistle") == 0, 1);
    count("fireworks: one of the first two explosions", strcmp(list[0].explosion_clip, "Squad/Sounds/fireworks_explosion_2") == 0 ||
          strcmp(list[0].explosion_clip, "Squad/Sounds/fireworks_explosion_3") == 0, 1);
    verdict("fireworks: gravity on the sparks (m/s^2)", sqrt(list[0].gravity[0] * list[0].gravity[0] + list[0].gravity[1] * list[0].gravity[1] +
            list[0].gravity[2] * list[0].gravity[2]), 9.0, 10.0);
    verdict("fireworks: green burst (r, g, b as 4r + 2g + b)", 4 * list[0].burst_color[0][0] + 2 * list[0].burst_color[0][1] + list[0].burst_color[0][2], 2.0, 2.0);
    verdict("fireworks: blue trail", 4 * list[0].trail_color[0][0] + 2 * list[0].trail_color[0][1] + list[0].trail_color[0][2], 1.0, 1.0);
    verdict("fireworks: bursts at the launcher's flight duration (s)", list[0].burst_time, 5.0, 5.0);
    memcpy(v, list[0].velocity, sizeof v);
    /* shellVelocity 50 m/s (ModulePartFirework.cs:71), a direction varied by up to 0.02 */
    verdict("fireworks: the shell's speed (m/s)", sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 40.0, 55.0);
    memcpy(at, list[0].position, sizeof at);
    frames(25);
    count("fireworks: still one", (int)fireworks(&list), 1);
    {
        const double d[3] = {list[0].position[0] - at[0], list[0].position[1] - at[1], list[0].position[2] - at[2]};
        double axis[3], along, moved;
        for (i = 0; i < snap()->part_count && snap()->parts[i].id != id; ++i) {}
        axis_of(snap()->parts[i].rotation, 1, axis); /* the cannon's direction: the part's up */
        along = d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2];
        moved = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        verdict("fireworks: in half a second it went (m)", moved, 18.0, 28.0);
        verdict("fireworks: of that along the cannon (part of the way)", along / moved, 0.97, 1.01);
        {   /* the recoil: against the cannon */
            const double r[3] = {snap()->parts[i].position[0] - start[0], snap()->parts[i].position[1] - start[1], snap()->parts[i].position[2] - start[2]};
            verdict("fireworks: the launcher went back (m)", -(r[0] * axis[0] + r[1] * axis[1] + r[2] * axis[2]), 0.005, 20.0);
        }
    }
    frames(240);
    count("fireworks: listed", (int)fireworks(&list), 1);
    if (fireworks(&list) == 1) count("fireworks: it has burst", (int)(list[0].flags & (KSPCORE_FIREWORK_FLYING | KSPCORE_FIREWORK_BURST)), KSPCORE_FIREWORK_BURST);
    frames(150);
    count("fireworks: gone after the burst's duration", (int)fireworks(&list), 0);
}

static void held(int32_t key, int n) {
    int i;
    for (i = 0; i < n; ++i) {
        kspcore_input_frame in;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_held = &key;
        in.keys_held_count = 1;
        in.keys_down = &key;
        in.keys_down_count = i == 0;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        collect();
    }
}
static void wheels_case(const char* craft) {
    double a[3], b[3];
    launch(craft);
    frames(100); /* landed and still for more than VESSEL_ANCHOR_TIME_THRESHOLD, 1.5 s: anchored */
    axis_of(part_of("asasmodule1-2")->rotation, 0, a);
    frames(50);
    axis_of(part_of("asasmodule1-2")->rotation, 0, b);
    verdict("wheels: the anchored ship turns by (degrees)", angle_between(a, b), 0.0, 0.001);
    held(KEY_Q, 15);
    axis_of(part_of("asasmodule1-2")->rotation, 0, b);
    verdict("wheels: after 0.3 s of the Q key it has turned by", angle_between(a, b), 5.0, 180.0);
    frames(500);
    axis_of(part_of("asasmodule1-2")->rotation, 0, a);
    frames(50);
    axis_of(part_of("asasmodule1-2")->rotation, 0, b);
    verdict("wheels: ten seconds later it stands still again", angle_between(a, b), 0.0, 0.001);
}

static int wanted(int argc, char** argv, const char* name) {
    int i;
    for (i = 6; i < argc; ++i)
        if (strcmp(argv[i], name) == 0) return 1;
    return argc <= 6;
}

int main(int argc, char** argv) {
    static const char* names[5] = {"pivot", "ports", "claws", "pairs", "turn"};
    static void (*const cases[5])(const char*) = {pivot_case, ports_case, claws_case, pairs_case, turn_case};
    char craft[5][1024], wheels[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 6);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    for (i = 0; i < 5; ++i) {
        snprintf(craft[i], sizeof craft[i], "%s/%s.craft", argv[3], names[i]);
        write_craft(craft[i], (kind)i);
    }
    snprintf(wheels, sizeof wheels, "%s/wheels.craft", argv[3]);
    write_wheels(wheels);
    for (i = 0; i < 6; ++i) args[i] = argv[i];
    args[3] = models;
    start_game(6, args, "joints");
    for (i = 0; i < 5; ++i)
        if (wanted(argc, argv, names[i])) cases[i](craft[i]);
    if (wanted(argc, argv, "wheels")) wheels_case(wheels);
    if (wanted(argc, argv, "fireworks")) {
        snprintf(wheels, sizeof wheels, "%s/fireworks.craft", argv[3]);
        fireworks_case(wheels);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures != 0) {
        printf("FAIL: %d\n", failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
