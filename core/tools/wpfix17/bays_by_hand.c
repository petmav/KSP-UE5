/*
 * WP-FIX-17: something inside a bay of the real game. NOT a test: it reads the models of an unmodded KSP 1.12.5 install (read only), which the repository does not
 * have. Nothing of the game is written, only a craft file and saves in the work directory.
 *
 *   bays_by_hand <KSP install> <core/data> <work dir> [rover: only the last part]
 *
 * In a circular orbit of 200 km, so that nothing but the bay touches the payload: a probe core inside a bay is let go by a small decoupler at a few decimetres a
 * second towards the doors. Printed per case: how far from the bay's origin the probe came along that axis and across it within 60 s, and its greatest speed
 * against the bay after the release. A bay that is closed holds it, an open one lets it out.
 *
 * On the LaunchPad: a Mk3 cargo ramp lies level on four trusses, 4.4 m over the ground, with a small rover (a probe core on four roverWheel2, brakes on) set down
 * on the closed ramp, whose floor is a slope of 24 degrees (collider_motion ... mk3CargoRamp). The ramp goes down (to 21 degrees the other way) and comes up again
 * under it. Printed: where the rover is along the bay (aft) and over its axis, and its speed.
 */
#include "../../tests/capi/capi_mu_writer.h"

typedef struct bay_case {
    const char *part, *what;
    double release[3], direction[3], rotation[4]; /* the decoupler: its place in the bay, the way out and the rotation that takes +y there */
    const char* inner_node;
    double inner_y;
    int closed_at; /* ModuleCargoBay.closedPosition: the clip's end at which it is closed */
} bay_case;

static const bay_case bays[] = {
    {"ServiceBay.250.v2", "service bay 2.5 m, through the doors", {-0.2, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, -0.70710678, 0.70710678}, "top2", 0.55, 0},
    {"mk3CargoRamp", "Mk3 cargo ramp, aft", {0.0, 1.0, 0.0}, {0.0, -1.0, 0.0}, {1.0, 0.0, 0.0, 0.0}, "top2", 3.0, 1},
    {"mk3CargoBayS", "Mk3 cargo bay CRG-25, through the roof", {0.0, 0.0, 0.5}, {0.0, 0.0, -1.0}, {-0.70710678, 0.0, 0.0, 0.70710678}, "top2", 1.25, 1},
};

static int32_t bay_vessel, probe_vessel;

static void part(FILE* f, const char* id, const double* at, const double* q, int stage, const char* links, const char* modules) {
    fprintf(f, "PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = %.9g,%.9g,%.9g\n\tattPos = 0,0,0\n\tattPos0 = %.9g,%.9g,%.9g\n\trot = %.9g,%.9g,%.9g,%.9g\n"
               "\tattRot = 0,0,0,1\n\tattRot0 = %.9g,%.9g,%.9g,%.9g\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = %d\n\tdstg = 0\n\tsidx = 0\n\tsqor = %d\n\tsepI = 0\n"
               "\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n%s%s}\n",
            id, at[0], at[1], at[2], at[0], at[1], at[2], q[0], q[1], q[2], q[3], q[0], q[1], q[2], q[3], stage, stage, links, modules);
}

static void write_craft(const char* path, const bay_case* b, double percent) {
    static const double none[4] = {0.0, 0.0, 0.0, 1.0}, origin[3] = {0.0, 0.0, 0.0};
    double at[3];
    char links[512], modules[512], state[512];
    int k;
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Bay\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(links, sizeof links, "\tlink = Decoupler.0_101\n\tlink = probeCoreOcto.v2_103\n\tattN = %s,Decoupler.0_101_0|%g|0\n\tattN = top,probeCoreOcto.v2_103_0|%g|0\n", b->inner_node, b->inner_y,
             b->inner_y);
    snprintf(modules, sizeof modules, "%s_100", b->part);
    snprintf(state, sizeof state, "\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = %s\n\t\tanimTime = %d\n\t\tanimSpeed = 1\n\t}\n", b->closed_at ? "False" : "True",
             b->closed_at);
    part(f, modules, origin, none, -1, links, state);
    snprintf(links, sizeof links, "\tlink = probeCoreOcto.v2_102\n\tattN = bottom,%s_100_0|-0.0325|0\n\tattN = top,probeCoreOcto.v2_102_0|0.0325|0\n", b->part);
    snprintf(modules, sizeof modules, "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = %g\n\t\tisDecoupled = False\n\t}\n", percent);
    part(f, "Decoupler.0_101", b->release, b->rotation, 0, links, modules);
    for (k = 0; k < 3; ++k) at[k] = b->release[k] + 0.25 * b->direction[k];
    part(f, "probeCoreOcto.v2_102", at, b->rotation, -1, "\tattN = bottom,Decoupler.0_101_0|-0.1870818|0\n", "");
    at[0] = 0.0, at[1] = b->inner_y + 0.3, at[2] = 0.0;
    snprintf(links, sizeof links, "\tattN = bottom,%s_100_0|-0.1870818|0\n", b->part);
    part(f, "probeCoreOcto.v2_103", at, none, -1, links, "");
    fclose(f);
}

/* the probe in the bay's own axes */
static void place(double* out) {
    const kspcore_vessel_state *b = vessel(bay_vessel), *p = vessel(probe_vessel);
    double d[3], t[3];
    const double x = -b->root_rotation[0], y = -b->root_rotation[1], z = -b->root_rotation[2], w = b->root_rotation[3];
    int k;
    for (k = 0; k < 3; ++k) d[k] = p->root_position[k] - b->root_position[k];
    t[0] = 2.0 * (y * d[2] - z * d[1]), t[1] = 2.0 * (z * d[0] - x * d[2]), t[2] = 2.0 * (x * d[1] - y * d[0]);
    out[0] = d[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = d[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = d[2] + w * t[2] + x * t[1] - y * t[0];
}

/* degrees from the bay's plane to the rover's: 24 when it is parallel to the closed ramp, -21 to the open one */
static double pitch(void) {
    const float *b = vessel(bay_vessel)->root_rotation, *p = vessel(probe_vessel)->root_rotation;
    const double up[3] = {2.0 * (p[0] * p[1] - p[3] * p[2]), 1.0 - 2.0 * (p[0] * p[0] + p[2] * p[2]), 2.0 * (p[1] * p[2] + p[3] * p[0])}; /* the core's y axis */
    const double fore[3] = {2.0 * (b[0] * b[1] - b[3] * b[2]), 1.0 - 2.0 * (b[0] * b[0] + b[2] * b[2]), 2.0 * (b[1] * b[2] + b[3] * b[0])}; /* the bay's y axis */
    return asin(up[0] * fore[0] + up[1] * fore[1] + up[2] * fore[2]) * 57.29577951308232;
}

static void toggle(void) {
    if (active()->id != bay_vessel) command(KSPCORE_CMD_SET_ACTIVE_VESSEL, bay_vessel, 0, 0.0, 0.0, NULL);
    CHECK(part_with_button(bay_vessel, "Toggle", 0) != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bay_vessel, "Toggle", 0), 0, 0.0, 0.0, "Toggle");
}

/* open_at / close_at: the frame (50 a second) after the release at which the doors are asked to move; -1: never; open_first: opened before the release */
static void run(const bay_case* b, const char* name, int open_first, int open_at, int close_at) {
    double p[3], q[3], along = -1e9, across = 0.0, fastest = 0.0, last = 0.0;
    uint32_t i;
    int n, k;
    fly("orbit", -1);
    frames(50);
    bay_vessel = active()->id;
    if (open_first) {
        toggle();
        frames(500);
    }
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bay_vessel, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    frames(4);
    CHECK(snap()->vessel_count == 2);
    for (i = 0; i < 2; ++i)
        if (snap()->vessels[i].id != bay_vessel) probe_vessel = snap()->vessels[i].id;
    place(q);
    for (n = 0; n < 3000; ++n) {
        double a = 0.0, r = 0.0, s = 0.0;
        if (n == open_at || n == close_at) {
            toggle();
            place(q);
        }
        frames(1);
        place(p);
        for (k = 0; k < 3; ++k) a += p[k] * b->direction[k];
        for (k = 0; k < 3; ++k) r += (p[k] - a * b->direction[k]) * (p[k] - a * b->direction[k]), s += (p[k] - q[k]) * (p[k] - q[k]);
        if (a > along) along = a;
        if (sqrt(r) > across) across = sqrt(r);
        if (sqrt(s) * 50.0 > fastest) fastest = sqrt(s) * 50.0;
        last = a;
        memcpy(q, p, sizeof q);
    }
    printf("| %-42s | %-46s | %7.2f | %7.2f | %6.2f | %5.2f |\n", b->what, name, along, last, across, fastest);
}

/* make_orbit_save of the shared header with a named save: a quicksave is refused while the bay rocks on the pad, and an old one would be taken */
static void into_orbit(const char* craft) {
    kspcore_confignode* root;
    int32_t id;
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    save("pad");
    id = active()->id;
    root = load_save("pad");
    put_into_orbit(vessel_node(root, id, NULL), 1, 800000.0, 0.0);
    store_save(root, "orbit");
    kspcore_confignode_release(root);
}

#define H 10.0 /* the bay's axis over the VAB floor; the launch sets the craft on the ground */
#define TILT 0.4188 /* atan 0.4451, the closed ramp's slope, rising aft */
static void on_ramp(double at[3], double x, double up, double aft) {
    at[0] = x;
    at[1] = H - 0.714 + 0.4451 * 0.5 + up * cos(TILT) + aft * sin(TILT);
    at[2] = 0.5 - up * sin(TILT) + aft * cos(TILT);
}
static void write_rover_craft(const char* path) {
    static const double level[4] = {0.0, 0.70710678, -0.70710678, 0.0}, none[4] = {0.0, 0.0, 0.0, 1.0}, slope[4] = {-0.207873, 0.0, 0.0, 0.978155}, /* TILT about -x */
                        slope_down[4] = {0.0, 0.207873, 0.978155, 0.0}, slope_round[4] = {0.0, 0.978155, -0.207873, 0.0}; /* after half a turn about z; about y */
    /* level: z down, aft (-y) to +z */
    static const double feet[4][2] = {{-2.1, -5.0}, {2.1, -5.0}, {-2.1, 3.5}, {2.1, 3.5}} /* the tank is heavy */, wheels[4][2] = {{-0.55, -0.45}, {0.55, -0.45}, {-0.55, 0.45}, {0.55, 0.45}};
    double at[3] = {0.0, H, 0.0};
    char id[64];
    int k;
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Ramp\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    part(f, "mk3CargoRamp_100", at, level, -1,
         "\tlink = mk3FuselageLF.25_101\n\tlink = probeCoreOcto.v2_102\n\tlink = trussPiece3x_110\n\tlink = trussPiece3x_111\n\tlink = trussPiece3x_112\n\tlink = trussPiece3x_113\n"
         "\tlink = Decoupler.0_103\n\tattN = top,mk3FuselageLF.25_101_0|3|0\n",
         "\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = False\n\t\tanimTime = 1\n\t\tanimSpeed = 1\n\t}\n");
    at[2] = -4.25;
    part(f, "mk3FuselageLF.25_101", at, level, -1, "\tattN = bottom,mk3CargoRamp_100_0|-1.25|0\n", "");
    at[1] = H + 2.1, at[2] = -1.0;
    part(f, "probeCoreOcto.v2_102", at, none, -1, "\tsrfN = srfAttach,mk3CargoRamp_100\n", "");
    for (k = 0; k < 4; ++k) {
        at[0] = feet[k][0], at[1] = H - 2.9, at[2] = feet[k][1];
        snprintf(id, sizeof id, "trussPiece3x_%d", 110 + k);
        part(f, id, at, none, -1, "\tsrfN = srfAttach,mk3CargoRamp_100\n", "");
    }
    /* the rover, parallel to the slope: `up` along its normal from the ramp's surface at 0.5 m aft */
    on_ramp(at, 0.0, 0.75 + 0.1870818 + 0.0325, 0.0);
    part(f, "Decoupler.0_103", at, slope_down, 0, "\tlink = probeCoreOcto.v2_104\n\tattN = bottom,mk3CargoRamp_100_0|-0.0325|0\n\tattN = top,probeCoreOcto.v2_104_0|0.0325|0\n",
         "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    on_ramp(at, 0.0, 0.75, 0.0);
    part(f, "probeCoreOcto.v2_104", at, slope, -1,
         "\tlink = roverWheel2_120\n\tlink = roverWheel2_121\n\tlink = roverWheel2_122\n\tlink = roverWheel2_123\n\tattN = top,Decoupler.0_103_0|0.1870818|0\n", "");
    for (k = 0; k < 4; ++k) {
        on_ramp(at, wheels[k][0], 0.55, wheels[k][1]);
        snprintf(id, sizeof id, "roverWheel2_%d", 120 + k);
        part(f, id, at, k % 2 ? slope_round : slope, -1, "\tsrfN = srfAttach,probeCoreOcto.v2_104\n", "");
    }
    fclose(f);
}

static void phase(const char* name, int n) {
    double p[3], q[3], a[3], fastest = 0.0, now = 0.0;
    int i, k;
    place(q);
    memcpy(a, q, sizeof a);
    for (i = 0; i < n; ++i) {
        double s = 0.0;
        frames(1);
        place(p);
        for (k = 0; k < 3; ++k) s += (p[k] - q[k]) * (p[k] - q[k]);
        now = sqrt(s) * 50.0;
        if (now > fastest) fastest = now;
        if (getenv("BAYS_PATH") != NULL && (i % 10 == 9 || i < 20)) printf("    %4d %7.3f %7.3f %7.3f  %6.3f m/s %6.1f deg\n", i, p[0], -p[1], -p[2], now, pitch());
        memcpy(q, p, sizeof q);
    }
    printf("| %-40s | %6.2f %6.2f | %6.2f %6.2f | %5.2f | %5.3f |\n", name, -a[1], -a[2], -q[1], -q[2], fastest, now);
}

static void rover_on_ramp(const char* craft) {
    uint32_t i;
    write_rover_craft(craft);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder = "ramp") == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(150);
    bay_vessel = active()->id;
    command(KSPCORE_CMD_ACTION_GROUP, 0x20, 0, 0.0, 0.0, NULL); /* the brakes */
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bay_vessel, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    frames(4);
    CHECK(snap()->vessel_count == 2);
    for (i = 0; i < 2; ++i)
        if (snap()->vessels[i].id != bay_vessel) probe_vessel = snap()->vessels[i].id;
    printf("\n| rover on the ramp | from: aft, over the axis m | to | fastest m/s | at the end m/s |\n|---|---|---|---|---|\n");
    phase("falls onto the closed ramp, stands", 200);
    toggle();
    phase("the ramp goes down", 500);
    phase("then", 250);
    toggle();
    phase("the ramp comes up", 500);
    phase("then", 250);
    printf("  the bay: %.1f mm/s, parts: bay %u, rover %u\n", (double)vessel(bay_vessel)->surface_speed * 1000.0, vessel(bay_vessel)->part_count, vessel(probe_vessel)->part_count);
}

int main(int argc, char** argv) {
    char craft[1024], saves[1024];
    char* args[6];
    size_t i;
    if (argc != 4 && argc != 5) {
        printf("usage: %s <KSP install> <core/data> <work dir> [rover]\n", argv[0]);
        return 2;
    }
    MAKE_DIR(argv[3]);
    snprintf(saves, sizeof saves, "%s/saves", argv[3]);
    args[0] = argv[0], args[1] = argv[1], args[2] = argv[2], args[3] = NULL, args[4] = saves, args[5] = NULL;
    start_game(6, args, "bays");
    if (argc == 5) { /* only the rover */
        snprintf(craft, sizeof craft, "%s/ramp.craft", argv[3]);
        rover_on_ramp(craft);
        kspcore_game_shutdown();
        return 0;
    }
    printf("| bay | case | furthest out m | at the end m | across m | fastest m/s |\n|---|---|---|---|---|---|\n");
    for (i = 0; i < sizeof bays / sizeof bays[0]; ++i) {
        snprintf(craft, sizeof craft, "%s/bay.craft", argv[3]);
        write_craft(craft, &bays[i], 4.0);
        if (i > 0) CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder = i == 1 ? "bays1" : "bays2") == 1);
        into_orbit(craft);
        run(&bays[i], "closed", 0, -1, -1);
        run(&bays[i], "opened before the release", 1, -1, -1);
        run(&bays[i], "closed, opened at the release", 0, 0, -1);
        run(&bays[i], "open, closed at the release", 1, -1, 0);
    }
    snprintf(craft, sizeof craft, "%s/ramp.craft", argv[3]);
    rover_on_ramp(craft);
    kspcore_game_shutdown();
    return 0;
}
