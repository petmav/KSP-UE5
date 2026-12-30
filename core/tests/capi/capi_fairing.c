/*
 * WP-FIX-19: a craft that stands on its fairing: the fairing (fairingSize1) is upside down, a shell of 1 m radius and 2 m height below it, a probe core on top.
 * Through the C ABI only. The shell carries it, also after a save and a load; when the fairing is deployed the craft drops by the shell's height on its base,
 * where it also is after another save and load.
 *
 * SYNTHETIC model (written here at run time, no game data) for the base: a box 0.4 m high about the part's origin. The expected heights are its numbers and the
 * cross sections'.
 *
 *   capi_fairing <game_root> <data_dir> <work dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "capi_craft.h"

#define HALF_BASE 0.2
#define PIVOT 0.17 /* fairingSize1.cfg */
#define SHELL 2.0

static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/base.mu", dir);
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore fairing test");
    node("base", 0.0, 0.0, 0.0);
    box(1.6, 2.0 * HALF_BASE, 1.6, 0.0, 0.0, 0.0);
    fclose(mu);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"fairingSize1\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Aero/fairings/fairingSize1.mu\"}, \"reduced\": {\"file\": \"base.mu\"}}}}\n");
    fclose(f);
}

static void write_craft(const char* path, int with_shell) {
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Fairing\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    fprintf(f, "PART\n{\n\tpart = fairingSize1_100\n\tpartName = Part\n\tpos = 0,3,0\n\tattPos = 0,0,0\n\tattPos0 = 0,3,0\n\trot = 1,0,0,0\n\tattRot = 0,0,0,1\n"
               "\tattRot0 = 1,0,0,0\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = 0\n\tdstg = 0\n\tsidx = 0\n\tsqor = 0\n\tsepI = 0\n\tattm = 0\n\tmodCost = 0\n"
               "\tmodMass = 0\n\tmodSize = 0,0,0\n\tlink = probeCoreOcto.v2_101\n\tattN = bottom,probeCoreOcto.v2_101_0|-0.2|0\n"
               "\tMODULE\n\t{\n\t\tname = ModuleProceduralFairing\n\t\tinterstageCraftID = 0\n\t\tnArcs = 2\n\t\tejectionForce = 100\n\t\tuseClamshell = False\n\t\tfsm = st_idle\n");
    if (with_shell) fprintf(f, "\t\tXSECTION\n\t\t{\n\t\t\th = 0\n\t\t\tr = 1\n\t\t}\n\t\tXSECTION\n\t\t{\n\t\t\th = %.9g\n\t\t\tr = 1\n\t\t}\n", SHELL);
    fprintf(f, "\t}\n}\n");
    craft_part(f, "probeCoreOcto.v2_101", 0.0, 3.0 + HALF_BASE + 0.1870818, -1, "\tattN = bottom,fairingSize1_100_0|-0.1870818|0\n", "");
    fclose(f);
}

static double base_height; /* the altitude of the root part when the craft lies on its base */
static int failures;

static void expect_at(const char* when, double height) {
    const double h = active()->altitude - base_height;
    const int ok = h > height - 0.06 && h < height + 0.06;
    printf("%-60s %.3f m over its place without a shell, expected %.3f%s\n", when, h, height, ok ? "" : "   WRONG");
    if (!ok) ++failures;
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(200);
    CHECK(craft_in(snap()) == 1);
}

int main(int argc, char** argv) {
    char bare[1024], shell[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 5);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    snprintf(bare, sizeof bare, "%s/bare.craft", argv[3]);
    snprintf(shell, sizeof shell, "%s/shell.craft", argv[3]);
    write_craft(bare, 0);
    write_craft(shell, 1);
    for (i = 0; i < 6; ++i) args[i] = i < argc ? argv[i] : NULL;
    args[3] = models;
    start_game(6, args, "fairing");

    launch(bare);
    base_height = active()->altitude;
    launch(shell);
    expect_at("the shell carries the craft", PIVOT + SHELL - HALF_BASE);
    save("standing");
    fly("standing", -1);
    frames(200);
    expect_at("after a save and load", PIVOT + SHELL - HALF_BASE);
    CHECK(part_with_button(active()->id, "DeployFairing", 0) != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(active()->id, "DeployFairing", 0), 0, 0.0, 0.0, "DeployFairing");
    frames(300);
    CHECK(craft_in(snap()) == 1);
    expect_at("the fairing was deployed", 0.0);
    save("deployed");
    fly("deployed", -1);
    frames(200);
    expect_at("after a save and load", 0.0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures != 0) {
        printf("FAIL: %d\n", failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
