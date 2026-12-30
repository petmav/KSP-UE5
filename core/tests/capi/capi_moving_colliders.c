/*
 * WP-FIX-17: a part's colliders follow its model in flight, through the C ABI, in every state that a save, a load and a warp can meet.
 *
 * SYNTHETIC model (written here at run time, no game data): a service bay whose .mu is a base plate, a tower and a shelf. The shelf is a mesh collider on the
 * transform "hinge", which the part's own animation (ServiceBayDoors, the cfg's ModuleAnimateGeneric) turns down by 60 degrees in 2 s. The craft is that part, a
 * decoupler and a probe core that hangs just above the shelf; the probe is let go and is a free body from then on:
 *
 *   closed   the shelf holds the probe; after a save and load, and after a warp, it still does
 *   opened   the shelf goes down under the probe: it slides off and lies more than a metre lower; also when the bay opened during a warp, and after loading a save
 *            made while the shelf had just begun to move
 *   closed again  a bay that was launched open, saved open, loaded and then closed holds the probe; also when it was saved while it was closing (WP-FIX-19)
 *
 * The expected heights are the synthetic model's own numbers (SHELF_TOP, the base plate), never what the core reports about its colliders.
 *
 *   capi_moving_colliders <game_root> <data_dir> <work dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "capi_craft.h"

/* ---- the model, part space, metres ------------------------------------------------------------------------------------------------ */

#define HINGE_X (-1.2)
#define HINGE_Y 2.0
#define SHELF_LENGTH 2.0
#define SHELF_HALF 0.05 /* half its thickness */
#define SHELF_TOP (HINGE_Y + SHELF_HALF)
#define OPEN_ANGLE 1.0471975511965976 /* 60 degrees */
#define CLIP_SECONDS 2.0

static void write_model(const char* path) {
    int i, k;
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore moving collider test");
    node("bay", 0.0, 0.0, 0.0);
    clip("ServiceBayDoors", 4);
    curve("hinge", "m_LocalRotation.x", CLIP_SECONDS, 0.0, 0.0);
    curve("hinge", "m_LocalRotation.y", CLIP_SECONDS, 0.0, 0.0);
    curve("hinge", "m_LocalRotation.z", CLIP_SECONDS, 0.0, -sin(0.5 * OPEN_ANGLE));
    curve("hinge", "m_LocalRotation.w", CLIP_SECONDS, 1.0, cos(0.5 * OPEN_ANGLE));
    clip_end();
    box(4.0, 0.2, 4.0, 0.0, 0.1, 0.0);      /* the base: 0 .. 0.2 */
    box(0.4, 2.6, 1.0, HINGE_X - 0.3, 1.5, 0.0); /* the tower */
    child_begin();
    node("hinge", HINGE_X, HINGE_Y, 0.0);
    i32(25), flag(0), flag(1); /* MeshCollider2: a box of eight corners */
    i32(13), i32(8), i32(0);
    i32(14);
    for (i = 0; i < 8; ++i) vec((i & 1) ? SHELF_LENGTH : 0.0, (i & 2) ? SHELF_HALF : -SHELF_HALF, (i & 4) ? 0.8 : -0.8);
    i32(19), i32(36); /* MeshTriangles */
    {
        static const int faces[36] = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
        for (k = 0; k < 36; ++k) i32(faces[k]);
    }
    i32(22); /* MeshEnd */
    child_end();
    fclose(mu);
}

/* the reduced model folder of the config: the bay's .mu is a zero-byte stub in the mirror, this one answers for it (game_process.cpp ProcessModelFile) */
static void write_model_folder(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/bay.mu", dir);
    write_model(path);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"ServiceBay.125.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/ServiceBay_v2/Assets/ServiceBay_125_v2.mu\"},"
               " \"reduced\": {\"file\": \"bay.mu\"}}}}\n");
    fclose(f);
}

/* ---- the craft --------------------------------------------------------------------------------------------------------------------- */

#define PROBE_X 0.2
#define PROBE_HALF 0.19 /* the probe core's drag cube box: about 0.37 m high */
#define PROBE_Y (SHELF_TOP + PROBE_HALF + 0.05)

static void write_craft(const char* path, int open) {
    char bay[256];
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Shelf\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(bay, sizeof bay, "\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = %s\n\t\tanimTime = %d\n\t\tanimSpeed = 1\n\t}\n",
             open ? "False" : "True", open);
    craft_part(f, "ServiceBay.125.v2_100", 0.0, 0.0, -1, "\tlink = Decoupler.1_101\n\tlink = probeCoreOcto.v2_103\n\tattN = top,Decoupler.1_101_0|0.3|0\n"
               "\tattN = bottom,probeCoreOcto.v2_103_0|-0.3|0\n", bay);
    craft_part(f, "Decoupler.1_101", PROBE_X, PROBE_Y + 3.0, 0,
               "\tlink = probeCoreOcto.v2_102\n\tattN = bottom,ServiceBay.125.v2_100_0|-0.05|0\n\tattN = top,probeCoreOcto.v2_102_0|0.05|0\n",
               "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    craft_part(f, "probeCoreOcto.v2_102", PROBE_X, PROBE_Y, -1, "\tattN = bottom,Decoupler.1_101_0|-0.1870818|0\n", "");
    /* the bay's own probe core, on the tower: a bay without one cannot be opened (UIPartActionWindow.cs:800 wants a controllable vessel) */
    craft_part(f, "probeCoreOcto.v2_103", HINGE_X - 0.3, 3.05, -1, "\tattN = top,ServiceBay.125.v2_100_0|0.1870818|0\n", "");
    fclose(f);
}

/* ---- what is looked at ------------------------------------------------------------------------------------------------------------- */

static int32_t bay_vessel, probe_vessel;

/* the probe's height over the bay's part origin (the bottom of its base plate), along the bay's own up axis */
static double probe_height(void) {
    const kspcore_vessel_state *b = vessel(bay_vessel), *p = vessel(probe_vessel);
    double up[3], x, y, z, w;
    CHECK(b != NULL && p != NULL);
    x = b->root_rotation[0], y = b->root_rotation[1], z = b->root_rotation[2], w = b->root_rotation[3];
    up[0] = 2.0 * (x * y - w * z), up[1] = 1.0 - 2.0 * (x * x + z * z), up[2] = 2.0 * (y * z + w * x);
    return (p->root_position[0] - b->root_position[0]) * up[0] + (p->root_position[1] - b->root_position[1]) * up[1] +
           (p->root_position[2] - b->root_position[2]) * up[2];
}

static void expect_held(const char* when) {
    const double h = probe_height();
    printf("%-58s probe at %.3f m (the shelf's top %.3f + half a probe)\n", when, h, SHELF_TOP);
    CHECK(h > SHELF_TOP + 0.05 && h < SHELF_TOP + PROBE_HALF + 0.05);
}
static void expect_fallen(const char* when) {
    const double h = probe_height();
    printf("%-58s probe at %.3f m\n", when, h);
    CHECK(h < SHELF_TOP - 1.0);
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
    bay_vessel = active()->id;
    probe_vessel = 0;
}

static void let_go(void) {
    uint32_t i;
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bay_vessel, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    frames(2);
    CHECK(craft_in(snap()) == 2);
    for (i = 0; i < snap()->vessel_count; ++i)
        if (snap()->vessels[i].vessel_type != KSPCORE_VESSELTYPE_SPACE_OBJECT && snap()->vessels[i].id != bay_vessel) probe_vessel = snap()->vessels[i].id;
}

static void toggle(void) {
    if (active()->id != bay_vessel) command(KSPCORE_CMD_SET_ACTIVE_VESSEL, bay_vessel, 0, 0.0, 0.0, NULL);
    CHECK(active()->id == bay_vessel);
    CHECK(part_with_button(bay_vessel, "Toggle", 0) != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bay_vessel, "Toggle", 0), 0, 0.0, 0.0, "Toggle");
}

static void warp(int index, int n) {
    command(KSPCORE_CMD_TIME_WARP_INDEX, index, 0, 0.0, 0.0, NULL);
    frames(n);
    CHECK(snap()->frame.warp_index == index);
    command(KSPCORE_CMD_TIME_WARP_INDEX, 0, 0, 0.0, 0.0, NULL);
    frames(100);
    CHECK(snap()->frame.warp_index == 0);
}

int main(int argc, char** argv) {
    char closed_craft[1024], open_craft[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 5);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_model_folder(models);
    snprintf(closed_craft, sizeof closed_craft, "%s/closed.craft", argv[3]);
    snprintf(open_craft, sizeof open_craft, "%s/open.craft", argv[3]);
    write_craft(closed_craft, 0);
    write_craft(open_craft, 1);
    for (i = 0; i < 6; ++i) args[i] = i < argc ? argv[i] : NULL;
    args[3] = models;
    start_game(6, args, "moving");

    /* ---- closed: held; also after a load and after a warp */
    launch(closed_craft);
    let_go();
    frames(200);
    expect_held("the shelf holds the probe");
    save("closed");
    fly("closed", -1);
    frames(200);
    expect_held("after a save and load");
    warp(2, 100);
    expect_held("after a warp");

    /* ---- opened under the probe */
    toggle();
    frames(5);
    save("opening");
    frames(400);
    expect_fallen("the shelf went down");
    save("opened");
    fly("opened", -1);
    frames(200);
    expect_fallen("after a save and load");

    fly("opening", -1);
    frames(400);
    expect_fallen("a save made as the shelf began to move");

    fly("closed", -1);
    frames(100);
    toggle();
    warp(2, 200);
    frames(200);
    expect_fallen("opened during a warp");

    /* ---- launched open, saved, loaded, closed: held */
    launch(open_craft);
    save("open");
    fly("open", -1);
    frames(50);
    toggle();
    frames(150);
    let_go();
    frames(200);
    expect_held("a shelf that was open and came up");

    /* WP-FIX-19: saved halfway up; the probe is let go when the shelf has had the time to close */
    fly("open", -1);
    frames(50);
    toggle();
    frames(50);
    save("closing");
    fly("closing", -1);
    frames(150);
    let_go();
    frames(200);
    expect_held("a save made as the shelf was coming up");
    save("closed_again");
    fly("closed_again", -1);
    frames(200);
    expect_held("after a save and load");

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
