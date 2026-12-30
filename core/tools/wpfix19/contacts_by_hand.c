/*
 * WP-FIX-19: claws, docking ports and fairings of the real game. NOT a test: it reads the models of an unmodded KSP 1.12.5 install (read only), which the
 * repository does not have. Nothing of the game is written, only craft files and saves in the work directory.
 *
 *   contacts_by_hand <KSP install> <core/data> <work dir> [<stock craft with a fairing> ...]
 *
 *   claws     a claw stands on the LaunchPad, a probe core (probeStackLarge, 0.5 t) falls on it from 0.3 m over the arm: with the arm in (it may lie there or roll
 *             off, it must not be grabbed) and with the arm out (it is grabbed: one vessel)
 *   ports     dockingPort2 upside down under a probe core falls on a dockingPort1 with its shield closed (no docking) and open (docked)
 *   fairings  each stock craft stands on the LaunchPad for 5 s and deploys its fairings: how many parts it has before and after, and how fast it moves
 */
#include "../../tests/capi/capi_mu_writer.h"

static const double kUp[4] = {0.0, 0.0, 0.0, 1.0}, kDown[4] = {1.0, 0.0, 0.0, 0.0};

static void part(FILE* f, const char* id, double y, const double* q, int stage, const char* links, const char* modules) {
    fprintf(f, "PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = 0,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = 0,%.9g,0\n\trot = %.9g,0,0,%.9g\n"
               "\tattRot = 0,0,0,1\n\tattRot0 = %.9g,0,0,%.9g\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = %d\n\tdstg = 0\n\tsidx = 0\n\tsqor = %d\n\tsepI = 0\n"
               "\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n%s%s}\n",
            id, y, y, q[0], q[3], q[0], q[3], stage, stage, links, modules);
}

/* `device` on the ground, its ModuleAnimateGeneric at its end if `out`; `load` (with a port under it for a port) over it at `height` */
static void write_craft(const char* path, const char* device, const char* bottom_node, int port, int out, double height) {
    char links[512], modules[512], id[128];
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Contacts\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(id, sizeof id, "%s_100", device);
    snprintf(links, sizeof links, "\tlink = Decoupler.1_101\n\tattN = %s,Decoupler.1_101_0|-0.1|0\n", bottom_node);
    snprintf(modules, sizeof modules, "\tMODULE\n\t{\n\t\tname = %s\n\t}\n\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = %s\n\t\tanimTime = %d\n\t\tanimSpeed = 1\n\t}\n",
             port ? "ModuleDockingNode" : "ModuleGrappleNode", out ? "False" : "True", out);
    part(f, id, 0.0, kUp, -1, links, modules);
    snprintf(links, sizeof links, "\tlink = probeStackLarge_102\n\tattN = bottom,%s_100_0|-0.05|0\n\tattN = top,probeStackLarge_102_0|0.05|0\n", device);
    part(f, "Decoupler.1_101", height + 4.0, kUp, 0, links, "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    if (port) {
        part(f, "probeStackLarge_102", height + 0.6, kUp, -1, "\tlink = dockingPort2_103\n\tattN = top,Decoupler.1_101_0|0.1|0\n\tattN = bottom,dockingPort2_103_0|-0.1|0\n", "");
        part(f, "dockingPort2_103", height + 0.3, kDown, -1, "\tattN = bottom,probeStackLarge_102_0|0|0\n", "\tMODULE\n\t{\n\t\tname = ModuleDockingNode\n\t}\n");
    } else {
        part(f, "probeStackLarge_102", height + 0.15, kUp, -1, "\tattN = top,Decoupler.1_101_0|0.1|0\n", "");
    }
    fclose(f);
}

/* every case in a game of its own: what lies on the pad stays there otherwise */
static char** game_args;
static void new_game(void) {
    static int n = 0;
    static char name[32], saves[1024];
    static char* args[6];
    if (n++ > 0) {
        kspcore_sim_destroy(sim);
        kspcore_game_shutdown();
    }
    snprintf(name, sizeof name, "contacts%d", n);
    snprintf(saves, sizeof saves, "%s/saves", game_args[3]); /* the host keeps the first one it is given; the games have names of their own */
    args[0] = game_args[0], args[1] = game_args[1], args[2] = game_args[2], args[3] = NULL, args[4] = saves, args[5] = NULL;
    start_game(6, args, name);
}

/* where the load's root is over the device's: along the device's up axis, and beside it */
static void place(int32_t device, int32_t load, double* over, double* beside) {
    const kspcore_vessel_state *b = vessel(device), *p = vessel(load);
    double up[3], d[3], x, y, z, w, all = 0.0;
    int i;
    *over = *beside = -99.0;
    if (b == NULL || p == NULL) return;
    x = b->root_rotation[0], y = b->root_rotation[1], z = b->root_rotation[2], w = b->root_rotation[3];
    up[0] = 2.0 * (x * y - w * z), up[1] = 1.0 - 2.0 * (x * x + z * z), up[2] = 2.0 * (y * z + w * x);
    for (*over = 0.0, i = 0; i < 3; ++i) d[i] = p->root_position[i] - b->root_position[i], *over += d[i] * up[i];
    for (i = 0; i < 3; ++i) d[i] -= *over * up[i], all += d[i] * d[i];
    *beside = sqrt(all);
}

static void device_case(const char* dir, const char* what, const char* device, const char* node_name, int port, int out, double height) {
    char craft[1024];
    int i, joined = -1;
    uint32_t before;
    int32_t other = 0, load;
    double over, beside;
    uint32_t button;
    snprintf(craft, sizeof craft, "%s/contacts.craft", dir);
    write_craft(craft, device, node_name, port, out, height);
    new_game();
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(150);
    before = snap()->vessel_count;
    button = part_with_button(0, "Decouple", 0);
    CHECK(button != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)button, 0, 0.0, 0.0, "Decouple");
    frames(1);
    printf("| %-20s | %-24s | %u, %u | ", device, what, before, snap()->vessel_count);
    for (i = 0; i < (int)snap()->vessel_count; ++i)
        if (snap()->vessels[i].id != active()->id) other = snap()->vessels[i].id;
    load = active()->id;
    place(other, load, &over, &beside);
    printf("%.2f, %.2f | ", over, beside);
    for (i = 0; i < 300 && joined < 0; ++i) {
        frames(1);
        if (snap()->vessel_count == before) joined = i;
    }
    place(other, load, &over, &beside);
    printf("%u | %.2f, %.2f | ", snap()->vessel_count, over, beside);
    if (joined >= 0) printf("after %.2f s |\n", (double)joined * 0.02);
    else printf("no |\n");
    print_state(port ? "ModuleDockingNode" : "ModuleGrappleNode");
}

int main(int argc, char** argv) {
    int i;
    if (argc < 4) {
        printf("usage: %s <KSP install> <core/data> <work dir> [<stock craft> ...]\n", argv[0]);
        return 2;
    }
    MAKE_DIR(argv[3]);
    game_args = argv;
    printf("| device | state | vessels before, released | load over, beside the device, m | vessels after 6 s | load over, beside | joined |\n|---|---|---|---|---|---|---|\n");
    device_case(argv[3], "arm in", "GrapplingDevice", "top", 0, 0, 2.0);
    device_case(argv[3], "arm out", "GrapplingDevice", "top", 0, 1, 2.0);
    device_case(argv[3], "arm in", "smallClaw", "top", 0, 0, 1.2);
    device_case(argv[3], "arm out", "smallClaw", "top", 0, 1, 1.2);
    /* the ports start more than acquireRange (0.5 m) apart: this host unpacks a launched craft at once, KSP after half a second (OrbitPhysicsManager.cs:65), and
       two ports in reach would meet before the closed one is disabled */
    device_case(argv[3], "shield closed", "dockingPort1", "bottom", 1, 0, 0.95);
    device_case(argv[3], "shield open", "dockingPort1", "bottom", 1, 1, 0.95);
    if (argc > 4) printf("\n| craft | parts, vessels at the launch | after 5 s | after its fairings went | speed before, after m/s |\n|---|---|---|---|---|\n");
    for (i = 4; i < argc; ++i) {
        uint32_t parts, vessels, button, parts0, vessels0;
        double speed;
        int n = 0;
        const char* name = strrchr(argv[i], '/');
        new_game();
        CHECK(kspcore_game_launch_craft(sim, argv[i], strstr(argv[i], "/SPH/") != NULL ? "Runway" : "LaunchPad") == 1);
        enter_flight();
        parts0 = snap()->part_count, vessels0 = snap()->vessel_count;
        frames(250);
        parts = snap()->part_count, vessels = snap()->vessel_count, speed = (double)active()->surface_speed;
        while ((button = part_with_button(0, "DeployFairing", 0)) != 0 && n < 8) {
            command(KSPCORE_CMD_PART_EVENT, (int)button, 0, 0.0, 0.0, "DeployFairing");
            frames(25);
            ++n;
        }
        frames(250);
        printf("| %s, %d fairings | %u, %u | %u, %u | %u, %u | %.3f, %.3f |\n", name != NULL ? name + 1 : argv[i], n, parts0, vessels0, parts, vessels, snap()->part_count, snap()->vessel_count, speed, (double)active()->surface_speed);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
