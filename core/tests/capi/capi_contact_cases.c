/*
 * WP-FIX-19: contacts between a part whose model moves and another vessel, on the launch pad, through the C ABI only:
 *
 *   claw    a claw (GrapplingDevice) with its arm in holds what falls on it and does not grab it; the arm comes out, carries the load up and grabs it; saved,
 *           loaded, released. The same with a claw whose arm was out before the load came
 *   ports   a docking port with its shield closed (dockingPort1) holds another port (dockingPort2) and does not dock; the shield goes aside, the ports meet and
 *           dock; saved and loaded
 *
 * SYNTHETIC models (written here at run time, no game data) under the .mu paths of the parts: a stand (ServiceBay.125.v2: a base plate and a tower), a claw (a box
 * that the clip "Deploy" lifts by 1 m, the transform ArticulatedCap on its top), a shield (a box over the port that the clip "dockingring" moves 3 m aside), a
 * port. The expected heights are the models' own numbers.
 *
 *   capi_contact_cases <game_root> <data_dir> <work dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "capi_craft.h"

#define SEAT 0.2 /* the top of the stand's plate, where the claw and the port stand */
#define SCALE 1.25 /* the claw's cfg has no rescaleFactor: KSP's default */
#define ARM_IN (SEAT + SCALE * 1.0)
#define ARM_OUT (SEAT + SCALE * 2.0)
#define PORT_TOP (SEAT + 0.5)
#define SHIELD_TOP (SEAT + 0.8)
#define PORT2_LENGTH 0.28
#define PROBE_HALF 0.1870818 /* the probe core's stack nodes */

static void node_turned(const char* name, double x, double y, double z, double qx, double qw) {
    str(name);
    vec(x, y, z);
    f32(qx), f32(0.0), f32(0.0), f32(qw);
    vec(1.0, 1.0, 1.0);
}
#define UP 0.70710678118654752 /* a transform whose z axis is the part's y axis: -90 degrees about x */

static void begin_model(const char* dir, const char* file, const char* root) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore contact case test");
    node(root, 0.0, 0.0, 0.0);
}

static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    begin_model(dir, "stand.mu", "stand");
    box(4.0, 0.2, 4.0, 0.0, 0.1, 0.0);
    box(0.4, 3.0, 1.0, -1.7, 1.6, 0.0);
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
    node_turned("ArticulatedCap", 0.0, 1.0, 0.0, -UP, UP);
    child_end();
    child_end();
    fclose(mu);

    begin_model(dir, "shielded.mu", "shielded");
    clip("dockingring", 3);
    curve("shield", "m_LocalPosition.x", 1.0, 0.0, 3.0);
    curve("shield", "m_LocalPosition.y", 1.0, 0.0, 0.0);
    curve("shield", "m_LocalPosition.z", 1.0, 0.0, 0.0);
    clip_end();
    box(0.8, 0.5, 0.8, 0.0, 0.25, 0.0);
    child_begin();
    node_turned("dockingNode", 0.0, 0.5, 0.0, -UP, UP);
    child_end();
    child_begin();
    node("shield", 0.0, 0.0, 0.0);
    box(1.0, 0.2, 1.0, 0.0, 0.7, 0.0);
    child_end();
    fclose(mu);

    begin_model(dir, "port.mu", "port");
    box(0.8, PORT2_LENGTH, 0.8, 0.0, 0.5 * PORT2_LENGTH, 0.0);
    child_begin();
    node_turned("dockingNode", 0.0, PORT2_LENGTH, 0.0, -UP, UP);
    child_end();
    fclose(mu);

    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\n"
               "\"ServiceBay.125.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/ServiceBay_v2/Assets/ServiceBay_125_v2.mu\"}, \"reduced\": {\"file\": \"stand.mu\"}},\n"
               "\"GrapplingDevice\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/GrapplingDevice/GrapplingArm.mu\"}, \"reduced\": {\"file\": \"claw.mu\"}},\n"
               "\"dockingPort1\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/dockingPortShielded/dockingPortShielded.mu\"}, \"reduced\": {\"file\": \"shielded.mu\"}},\n"
               "\"dockingPort2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/dockingPort/dockingPort.mu\"}, \"reduced\": {\"file\": \"port.mu\"}}}}\n");
    fclose(f);
}

/* the stand with `device` on it; over it, on a decoupler, a probe core whose lowest point is at `bottom`, with a port below it if `with_port` */
static void write_craft(const char* path, const char* device, double bottom, int with_port, int arm_out) {
    char links[512], modules[256];
    const double probe_y = bottom + (with_port ? PORT2_LENGTH : 0.0) + PROBE_HALF;
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Contacts\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_103\n\tlink = Decoupler.1_101\n\tlink = %s_104\n\tattN = top,Decoupler.1_101_0|0.3|0\n"
             "\tattN = bottom,probeCoreOcto.v2_103_0|-0.3|0\n", device);
    craft_part(f, "ServiceBay.125.v2_100", 0.0, 0.0, -1, links, "");
    /* the stand's own core, on the tower: the first core below the root has the controls, and the vessel with them is the active one after the split (ModuleDecouple.cs:139) */
    craft_part(f, "probeCoreOcto.v2_103", -1.7, 3.4, -1, "\tattN = top,ServiceBay.125.v2_100_0|0.1870818|0\n", "");
    craft_part(f, "Decoupler.1_101", 0.0, probe_y + 3.0, 0,
               "\tlink = probeCoreOcto.v2_102\n\tattN = bottom,ServiceBay.125.v2_100_0|-0.05|0\n\tattN = top,probeCoreOcto.v2_102_0|0.05|0\n",
               "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    craft_part(f, "probeCoreOcto.v2_102", 0.0, probe_y, -1,
               with_port ? "\tlink = dockingPort2_105\n\tattN = top,Decoupler.1_101_0|0.1870818|0\n\tattN = bottom,dockingPort2_105_0|-0.1870818|0\n"
                         : "\tattN = top,Decoupler.1_101_0|0.1870818|0\n", "");
    snprintf(modules, sizeof modules, "\tMODULE\n\t{\n\t\tname = %s\n\t}\n\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = %s\n\t\tanimTime = %d\n"
             "\t\tanimSpeed = 1\n\t}\n", with_port ? "ModuleDockingNode" : "ModuleGrappleNode", arm_out ? "False" : "True", arm_out);
    snprintf(links, sizeof links, "%s_104", device);
    craft_part(f, links, 0.0, SEAT, -1, "\tsrfN = srfAttach,ServiceBay.125.v2_100\n", modules);
    if (with_port) {
        /* upside down: half a turn about x. A port without a MODULE node docks with nothing: ModuleDockingNode.OnLoad makes its list of node types */
        fprintf(f, "PART\n{\n\tpart = dockingPort2_105\n\tpartName = Part\n\tpos = 0,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = 0,%.9g,0\n\trot = 1,0,0,0\n\tattRot = 0,0,0,1\n"
                   "\tattRot0 = 1,0,0,0\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n\tattm = 0\n\tmodCost = 0\n"
                   "\tmodMass = 0\n\tmodSize = 0,0,0\n\tattN = bottom,probeCoreOcto.v2_102_0|0|0\n\tMODULE\n\t{\n\t\tname = ModuleDockingNode\n\t}\n}\n", probe_y - PROBE_HALF, -PROBE_HALF);
    }
    fclose(f);
}

static int32_t stand, load;
static int failures;

static void let_go(void) {
    uint32_t i;
    stand = active()->id;
    load = 0;
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(stand, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    frames(2);
    CHECK(craft_in(snap()) == 2);
    for (i = 0; i < snap()->vessel_count; ++i)
        if (snap()->vessels[i].vessel_type != KSPCORE_VESSELTYPE_SPACE_OBJECT && snap()->vessels[i].id != stand) load = snap()->vessels[i].id;
}

/* the height of the loose probe core's origin over the stand's, along the stand's up axis */
static double load_height(void) {
    const kspcore_vessel_state *b = vessel(stand), *p = vessel(load);
    double up[3], x, y, z, w;
    CHECK(b != NULL && p != NULL);
    x = b->root_rotation[0], y = b->root_rotation[1], z = b->root_rotation[2], w = b->root_rotation[3];
    up[0] = 2.0 * (x * y - w * z), up[1] = 1.0 - 2.0 * (x * x + z * z), up[2] = 2.0 * (y * z + w * x);
    return (p->root_position[0] - b->root_position[0]) * up[0] + (p->root_position[1] - b->root_position[1]) * up[1] +
           (p->root_position[2] - b->root_position[2]) * up[2];
}

static void expect_loose(const char* when, double height) {
    double h = -1.0;
    int ok = craft_in(snap()) == 2;
    if (ok) h = load_height(), ok = h > height - 0.06 && h < height + 0.06;
    printf("%-66s %u vessels, the load at %.3f m, expected 2 and %.3f%s\n", when, craft_in(snap()), h, height, ok ? "" : "   WRONG");
    if (!ok) ++failures;
}
static void expect_joined(const char* when, const char* module) {
    const int ok = craft_in(snap()) == 1;
    printf("%-66s %u vessels, expected 1%s\n", when, craft_in(snap()), ok ? "" : "   WRONG");
    if (ok) return;
    ++failures;
    if (vessel(stand) != NULL && vessel(load) != NULL) printf("    the load at %.3f m\n", load_height());
    print_state(module);
}

/* the stand is a service bay and has a "Toggle" of its own (without doors: its button must do no harm, main presses it once) */
static int threw = 0;
static void on_log(int level, const char* message, void* user) {
    (void)user, (void)level;
    if (strstr(message, "ModuleAnimateGeneric.cs:218") != NULL) ++threw;
}
static void toggle(const char* model) {
    uint32_t id, i;
    int skip;
    CHECK(active()->id == stand);
    for (skip = 0; (id = part_with_button(stand, "Toggle", skip)) != 0; ++skip)
        for (i = 0; i < snap()->part_count; ++i)
            if (snap()->parts[i].id == id && strcmp(kspcore_game_model_name(snap()->parts[i].model_id), model) == 0) {
                command(KSPCORE_CMD_PART_EVENT, (int)id, 0, 0.0, 0.0, "Toggle");
                return;
            }
    {   /* what the parts of the stand offer, and what their modules say */
        kspcore_part_window_item items[64];
        size_t k, n;
        for (i = 0; i < snap()->part_count; ++i) {
            if (snap()->parts[i].vessel_id != stand) continue;
            n = kspcore_part_window(sim, snap()->parts[i].id, items, 64);
            printf("    %s:", kspcore_game_model_name(snap()->parts[i].model_id));
            for (k = 0; k < n && k < 64; ++k)
                if (items[k].kind == KSPCORE_PART_ITEM_EVENT) printf(" %s", items[k].name);
            printf("\n");
        }
        print_state("ModuleDockingNode");
        print_state("ModuleGrappleNode");
        print_state("ModuleAnimateGeneric");
    }
    CHECK(!"no such button");
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
}

int main(int argc, char** argv) {
    char claw[1024], claw_out[1024], ports[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 5);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    snprintf(claw, sizeof claw, "%s/claw.craft", argv[3]);
    snprintf(claw_out, sizeof claw_out, "%s/claw_out.craft", argv[3]);
    snprintf(ports, sizeof ports, "%s/ports.craft", argv[3]);
    write_craft(claw, "GrapplingDevice", ARM_IN + 0.15, 0, 0);
    write_craft(claw_out, "GrapplingDevice", ARM_OUT + 0.15, 0, 1);
    /* the ports start 0.65 m apart, out of each other's reach (acquireRange, 0.5 m). Two ports of one craft in reach at the launch meet here in the first frame, before the closed
       one is disabled: this host unpacks a launched craft at once, KSP after half a second (OrbitPhysicsManager.cs:65); see STATUS, WP-FIX-19 */
    write_craft(ports, "dockingPort1", SHIELD_TOP + 0.35, 1, 0);
    for (i = 0; i < 6; ++i) args[i] = i < argc ? argv[i] : NULL;
    args[3] = models;
    start_game(6, args, "contacts");
    kspcore_set_log_callback(on_log, NULL);

    launch(claw);
    let_go();
    frames(150);
    expect_loose("claw: the arm is in, the load lies on it", ARM_IN + PROBE_HALF);
    toggle("ServiceBay.125.v2"); /* has no clip here: the C# throws, Unity logs it and the frame goes on */
    printf("%-66s %d logged, expected 1\n", "a button whose module has no clip: exceptions", threw);
    if (threw != 1) ++failures;
    toggle("GrapplingDevice");
    frames(150);
    expect_joined("claw: the arm came out under the load", "ModuleGrappleNode");
    save("grabbed");
    fly("grabbed", -1);
    frames(150);
    expect_joined("claw: saved and loaded", "ModuleGrappleNode");
    stand = active()->id;
    if (part_with_button(stand, "Release", 0) == 0) printf("    no button \"Release\"\n");
    else command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(stand, "Release", 0), 0, 0.0, 0.0, "Release");
    frames(3);
    printf("%-66s %u vessels, expected 2\n", "claw: released", craft_in(snap()));
    if (craft_in(snap()) != 2) ++failures;

    launch(claw_out);
    let_go();
    frames(150);
    expect_joined("claw: a load that comes down on the arm", "ModuleGrappleNode");

    launch(ports);
    let_go();
    frames(150);
    expect_loose("ports: the shield is closed", SHIELD_TOP + PORT2_LENGTH + PROBE_HALF);
    toggle("dockingPort1");
    frames(200);
    expect_joined("ports: the shield opened, the ports met", "ModuleDockingNode");
    save("docked");
    fly("docked", -1);
    frames(150);
    expect_joined("ports: saved and loaded", "ModuleDockingNode");

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures != 0) {
        printf("FAIL: %d\n", failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
