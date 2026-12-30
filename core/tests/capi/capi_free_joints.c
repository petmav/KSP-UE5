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

typedef enum { ALONE, PORTS, CLAWS, PAIRS } kind;
static void write_craft(const char* path, kind k) {
    const double bottom = k == PAIRS ? SEAT + 2.0 * PORT_LENGTH + DROP : ARM_OUT + (k == PORTS ? PORT_DROP : DROP), plate_x = k == PAIRS ? 0.4 : LOAD_X;
    FILE* f = fopen(path, "wb");
    char links[512];
    CHECK(f != NULL);
    fprintf(f, "ship = Joints\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_103\n\tlink = Decoupler.1_101\n%s%s%s\tattN = top,Decoupler.1_101_0|0.3|0\n\tattN = bottom,probeCoreOcto.v2_103_0|-0.3|0\n",
             k == PAIRS ? "\tlink = dockingPort1_104\n" : "\tlink = GrapplingDevice_104\n",
             k == CLAWS ? "\tlink = GrapplingDevice_106\n" : "", k == PORTS || k == PAIRS ? "\tlink = dockingPort1_106\n" : "");
    craft_part(f, "ServiceBay.125.v2_100", 0.0, 0.0, -1, links, "");
    craft_part(f, "probeCoreOcto.v2_103", -1.7, SEAT + PROBE_HALF, -1, "\tattN = top,ServiceBay.125.v2_100_0|0.1870818|0\n", "");
    craft_part(f, "Decoupler.1_101", plate_x, bottom + 3.0, 0,
               "\tlink = structuralPanel2_102\n\tattN = bottom,ServiceBay.125.v2_100_0|-0.05|0\n\tattN = top,structuralPanel2_102_0|0.05|0\n",
               "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_107\n%s%s\tattN = top,Decoupler.1_101_0|0.0275|0\n", k == PORTS || k == PAIRS ? "\tlink = dockingPort2_105\n" : "",
             k == PAIRS ? "\tlink = dockingPort2_108\n" : "");
    craft_part(f, "structuralPanel2_102", plate_x, bottom, -1, links, "");
    craft_part(f, "probeCoreOcto.v2_107", plate_x, bottom + 0.2 + PROBE_HALF, -1, "\tattN = bottom,structuralPanel2_102_0|-0.1870818|0\n", "");
    if (k == PAIRS) {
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
    static const char* names[4] = {"pivot", "ports", "claws", "pairs"};
    static void (*const cases[4])(const char*) = {pivot_case, ports_case, claws_case, pairs_case};
    char craft[4][1024], wheels[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 6);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    for (i = 0; i < 4; ++i) {
        snprintf(craft[i], sizeof craft[i], "%s/%s.craft", argv[3], names[i]);
        write_craft(craft[i], (kind)i);
    }
    snprintf(wheels, sizeof wheels, "%s/wheels.craft", argv[3]);
    write_wheels(wheels);
    for (i = 0; i < 6; ++i) args[i] = argv[i];
    args[3] = models;
    start_game(6, args, "joints");
    for (i = 0; i < 4; ++i)
        if (wanted(argc, argv, names[i])) cases[i](craft[i]);
    if (wanted(argc, argv, "wheels")) wheels_case(wheels);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures != 0) {
        printf("FAIL: %d\n", failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
