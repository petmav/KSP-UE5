/*
 * WP-FIX-19: of a part whose model holds several versions at once only the chosen one collides: the variants of a ModulePartVariants (GAMEOBJECTS) and the
 * sizes of a flag part (FlagDecalBackground), chosen in the editor, launched, saved and loaded. Through the C ABI only.
 *
 * SYNTHETIC models (written here at run time, no game data), put under the .mu paths of three stock parts:
 *   liquidEngineMini.v2   a base plate, a tower, and two shelves: "LgMount" (top at 2.05 m) and "BoatTail" (top at 3.05 m). The cfg of the part has three
 *                         variants: Shroud (both objects active), TrussMount (LgMount only), Bare (none)
 *   nuclearEngine         the same base and tower, and as shelves its two shrouds, which never collide while they are on the engine (ModuleJettison.cs:392-420)
 *   flagPartFlat          FlatSmall, a shelf at 1.05 m, and FlatLarge, a shelf at 1.65 m; every other size has nothing
 * A probe hangs over them and is let go: it lies on the highest shelf that is there. The expected heights are the models' own numbers.
 *
 *   capi_switched_colliders <game_root> <data_dir> <work dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "capi_craft.h"

#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_debris.h"
#include "kspcore/kspcore_variants.h"

#define LOW_TOP 2.05
#define HIGH_TOP 3.05
#define SMALL_TOP 1.05
#define LARGE_TOP 1.65
#define BASE_TOP 0.2
#define PROBE_HALF 0.19
#define PROBE_X 0.2
#define PROBE_Y (HIGH_TOP + PROBE_HALF + 0.05)

static void shelf(const char* name, double top) {
    child_begin();
    node(name, 0.2, top - 0.05, 0.0);
    box(1.6, 0.1, 1.6, 0.0, 0.0, 0.0);
    child_end();
}

static void engine_model(const char* path, const char* low, const char* high) {
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore switched collider test");
    node("engine", 0.0, 0.0, 0.0);
    box(4.0, 0.2, 4.0, 0.0, 0.1, 0.0);  /* the base: 0 .. 0.2 */
    box(0.4, 3.0, 1.0, -1.5, 1.6, 0.0); /* the tower */
    shelf(low, LOW_TOP);
    shelf(high, HIGH_TOP);
    fclose(mu);
}

static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/engine.mu", dir);
    engine_model(path, "LgMount", "BoatTail");
    snprintf(path, sizeof path, "%s/shrouds.mu", dir);
    engine_model(path, "fairingL", "fairingR");
    snprintf(path, sizeof path, "%s/flag.mu", dir);
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore switched collider test");
    node("flag", 0.0, 0.0, 0.0);
    shelf("FlatSmall", SMALL_TOP);
    shelf("FlatLarge", LARGE_TOP);
    fclose(mu);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"liquidEngineMini.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Engine/liquidEngine48-7S_v2/SparkV2.mu\"},"
               " \"reduced\": {\"file\": \"engine.mu\"}}, \"nuclearEngine\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Engine/liquidEngineLV-N/model.mu\"},"
               " \"reduced\": {\"file\": \"shrouds.mu\"}}, \"flagPartFlat\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/flags/flagFlat/flagFlatMeshes.mu\"},"
               " \"reduced\": {\"file\": \"flag.mu\"}}}}\n");
    fclose(f);
}

/* `flag_size` < 0: without a flag; `root`: the engine */
static void write_craft_on(const char* path, const char* root, const char* variant, int flag_size) {
    char engine[256], flag_module[512], links[512], id[64], att[256];
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Switched\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    snprintf(engine, sizeof engine, "\tMODULE\n\t{\n\t\tname = ModulePartVariants\n\t\tselectedVariant = %s\n\t}\n", variant != NULL ? variant : "");
    snprintf(links, sizeof links, "\tlink = Decoupler.1_101\n\tlink = probeCoreOcto.v2_103\n%s\tattN = top,Decoupler.1_101_0|0.3|0\n"
             "\tattN = bottom,probeCoreOcto.v2_103_0|-0.3|0\n", flag_size >= 0 ? "\tlink = flagPartFlat_104\n" : "");
    snprintf(id, sizeof id, "%s_100", root);
    craft_part(f, id, 0.0, 0.0, -1, links, variant != NULL ? engine : "");
    snprintf(att, sizeof att, "\tlink = probeCoreOcto.v2_102\n\tattN = bottom,%s_100_0|-0.05|0\n\tattN = top,probeCoreOcto.v2_102_0|0.05|0\n", root);
    craft_part(f, "Decoupler.1_101", PROBE_X, PROBE_Y + 3.0, 0, att,
               "\tMODULE\n\t{\n\t\tname = ModuleDecouple\n\t\tejectionForcePercent = 0\n\t\tisDecoupled = False\n\t}\n");
    craft_part(f, "probeCoreOcto.v2_102", PROBE_X, PROBE_Y, -1, "\tattN = bottom,Decoupler.1_101_0|-0.1870818|0\n", "");
    snprintf(att, sizeof att, "\tattN = top,%s_100_0|0.1870818|0\n", root);
    craft_part(f, "probeCoreOcto.v2_103", -1.5, 3.4, -1, att, ""); /* the engine's own core, on the tower */
    if (flag_size >= 0) {
        snprintf(flag_module, sizeof flag_module,
                 "\tMODULE\n\t{\n\t\tname = FlagDecalBackground\n\t\tdisplayingPortrait = True\n\t\tflagSize = %d\n\t}\n"
                 "\tMODULE\n\t{\n\t\tname = ModulePartVariants\n\t\tselectedVariant = White\n\t}\n",
                 flag_size);
        craft_part(f, "flagPartFlat_104", 0.0, 0.0, -1, "\tsrfN = srfAttach,liquidEngineMini.v2_100\n", flag_module);
    }
    fclose(f);
}

static void write_craft(const char* path, const char* variant, int flag_size) { write_craft_on(path, "liquidEngineMini.v2", variant, flag_size); }

static int32_t bed, probe;

/* the probe's height over the engine's part origin, along the engine's up axis */
static double probe_height(void) {
    const kspcore_vessel_state *b = vessel(bed), *p = vessel(probe);
    double up[3], x, y, z, w;
    CHECK(b != NULL && p != NULL);
    x = b->root_rotation[0], y = b->root_rotation[1], z = b->root_rotation[2], w = b->root_rotation[3];
    up[0] = 2.0 * (x * y - w * z), up[1] = 1.0 - 2.0 * (x * x + z * z), up[2] = 2.0 * (y * z + w * x);
    return (p->root_position[0] - b->root_position[0]) * up[0] + (p->root_position[1] - b->root_position[1]) * up[1] +
           (p->root_position[2] - b->root_position[2]) * up[2];
}

static int failures;
static void expect_on(const char* when, double top) {
    const double h = probe_height();
    const int ok = h > top + 0.05 && h < top + PROBE_HALF + 0.05;
    printf("%-62s probe at %.3f m, the shelf's top %.3f%s\n", when, h, top, ok ? "" : "   WRONG");
    if (!ok) ++failures;
}

static void let_go(void) {
    uint32_t i;
    bed = active()->id;
    probe = 0;
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(bed, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    frames(2);
    CHECK(craft_in(snap()) == 2);
    for (i = 0; i < snap()->vessel_count; ++i)
        if (snap()->vessels[i].vessel_type != KSPCORE_VESSELTYPE_SPACE_OBJECT && snap()->vessels[i].id != bed) probe = snap()->vessels[i].id;
}

static void drop(const char* what, double top) {
    static int n;
    char text[128], name[32];
    let_go();
    frames(250);
    snprintf(text, sizeof text, "%s", what);
    expect_on(text, top);
    snprintf(name, sizeof name, "dropped%d", ++n);
    save(name);
    fly(name, -1);
    frames(200);
    snprintf(text, sizeof text, "%s, saved and loaded", what);
    expect_on(text, top);
}

static void scene(int kind) {
    int i;
    n_seen = 0;
    for (i = 0; i < 8; ++i) {
        frames(1);
        if (requested_scene() == kind) break;
    }
    CHECK(requested_scene() == kind);
    CHECK(kspcore_scene_loaded(sim, kind) == 1);
}

static void leave_flight(void) {
    n_seen = 0;
    command(KSPCORE_CMD_LOAD_SCENE, KSPCORE_SCENE_SPACECENTER, 0, 0.0, 0.0, NULL);
    frames(3);
    CHECK(requested_scene() == KSPCORE_SCENE_SPACECENTER);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    frames(3);
}

/* WP-UE-62: kspcore_part_variants_shown says which variant the engine has now */
static void check_shown(const char* variant) {
    const kspcore_part_variant_shown* shown = NULL;
    const size_t n = kspcore_part_variants_shown(sim, &shown);
    size_t i, hits = 0;
    for (i = 0; i < n; ++i) {
        kspcore_part_variant_look look;
        if (strcmp(kspcore_game_model_name(shown[i].model_id), "liquidEngineMini.v2") != 0) continue;
        memset(&look, 0, sizeof look);
        look.struct_size = sizeof look;
        CHECK(kspcore_game_part_variant_look(shown[i].model_id, shown[i].variant, &look) == 1);
        CHECK(strcmp(look.name, variant) == 0);
        ++hits;
    }
    CHECK(hits == 1);
}

/* the craft goes through the editor; `variant` is chosen there with the part's selector (NULL: left as it is) */
static void edit_and_launch(const char* craft, const char* variant) {
    const kspcore_editor_variant* list = NULL;
    kspcore_editor_view v;
    uint32_t i, engine = 0;
    size_t n, k;
    int r;
    leave_flight();
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    scene(KSPCORE_SCENE_EDITOR);
    frames(5);
    CHECK(kspcore_editor_load_craft(sim, craft, 0) == 1);
    frames(5);
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_editor_get(sim, &v) == 1 && v.valid == 1);
    for (i = 0; i < v.editor_part_count; ++i)
        if (strcmp(v.parts[i].name, "liquidEngineMini.v2") == 0) engine = v.parts[i].id;
    CHECK(engine != 0);
    n = kspcore_editor_part_variants(sim, engine, &list);
    CHECK(n == 3);
    for (k = 0; k < n; ++k)
        if (variant != NULL && strcmp(list[k].name, variant) == 0) {
            command(KSPCORE_CMD_EDITOR_VARIANT, (int)engine, list[k].index, 0.0, 0.0, NULL);
            break;
        }
    CHECK(variant == NULL || k < n);
    frames(3);
    if (variant != NULL) check_shown(variant); /* in the editor */
    r = kspcore_editor_launch(sim, "LaunchPad");
    while (r == 2) r = kspcore_editor_check_answer(sim, 1);
    CHECK(r == 1);
    scene(KSPCORE_SCENE_FLIGHT);
    frames(100);
    if (variant != NULL) check_shown(variant); /* in flight */
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
}

static void throw_off_shroud(const char* craft) {
    const kspcore_debris_piece* pieces = NULL;
    const kspcore_snapshot_view* s;
    uint32_t engine = 0, i, serial;
    double first[3], moved;

    size_t n;
    launch(craft);
    s = snap();
    for (i = 0; i < s->part_count; ++i)
        if (strcmp(kspcore_game_model_name(s->parts[i].model_id), "nuclearEngine") == 0) engine = s->parts[i].id;
    CHECK(engine != 0);
    CHECK(kspcore_debris_pieces(sim, &pieces) == 0);
    command(KSPCORE_CMD_PART_EVENT, (int)engine, 0, 0.0, 0.0, "Jettison");
    frames(3);
    n = kspcore_debris_pieces(sim, &pieces);
    printf("pieces after Jettison: %u\n", (unsigned)n);
    CHECK(n >= 1);
    if (n == 0) return;
    serial = pieces[0].serial;
    CHECK(strcmp(kspcore_game_model_name(pieces[0].model_id), "nuclearEngine") == 0);
    for (i = 0; i < 3; ++i) first[i] = pieces[0].position[i];
    frames(100);
    n = kspcore_debris_pieces(sim, &pieces);
    CHECK(n >= 1 && pieces[0].serial == serial);
    moved = 0.0;
    for (i = 0; i < 3 && n >= 1; ++i) moved += (pieces[0].position[i] - first[i]) * (pieces[0].position[i] - first[i]);
    printf("moved %.3f m in 2 s\n", sqrt(moved));
    CHECK(moved > 1.0);
}

int main(int argc, char** argv) {
    char shroud[1024], truss[1024], small_flag[1024], large_flag[1024], no_flag[1024], nuclear[1024], models[1024];
    char* args[6];
    int i;
    CHECK(argc >= 5);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    snprintf(shroud, sizeof shroud, "%s/shroud.craft", argv[3]);
    snprintf(truss, sizeof truss, "%s/truss.craft", argv[3]);
    snprintf(small_flag, sizeof small_flag, "%s/small.craft", argv[3]);
    snprintf(large_flag, sizeof large_flag, "%s/large.craft", argv[3]);
    snprintf(no_flag, sizeof no_flag, "%s/medium.craft", argv[3]);
    write_craft(shroud, "Shroud", -1);
    write_craft(truss, "TrussMount", -1);
    write_craft(small_flag, "Bare", 0);
    write_craft(large_flag, "Bare", 2);
    write_craft(no_flag, "Bare", 1);
    snprintf(nuclear, sizeof nuclear, "%s/nuclear.craft", argv[3]);
    write_craft_on(nuclear, "nuclearEngine", NULL, -1);
    for (i = 0; i < 6; ++i) args[i] = i < argc ? argv[i] : NULL;
    args[3] = models;
    start_game(6, args, "switched");

    launch(shroud);
    drop("variant Shroud: both shelves", HIGH_TOP);
    launch(truss);
    drop("variant TrussMount: the lower shelf", LOW_TOP);

    /* chosen in the editor: a shelf less, a shelf more, none */
    edit_and_launch(shroud, "TrussMount");
    drop("Shroud changed to TrussMount in the editor", LOW_TOP);
    edit_and_launch(truss, "Shroud");
    drop("TrussMount changed to Shroud in the editor", HIGH_TOP);
    edit_and_launch(truss, "Bare");
    drop("TrussMount changed to Bare in the editor", BASE_TOP);

    /* a flag on the engine: small, large, and a size without a shelf here */
    launch(small_flag);
    drop("a small flag", SMALL_TOP);
    launch(large_flag);
    drop("a large flag", LARGE_TOP);
    launch(no_flag);
    drop("a medium flag", BASE_TOP);

    /* the two shrouds are on the engine and seen, but their colliders are off until they are thrown away */
    launch(nuclear);
    drop("an engine with its shrouds on", BASE_TOP);

    /* WP-UE-62: the shroud thrown off is a body of its own (kspcore_debris.h): it falls and, after 1 km or in warp, is gone */
    throw_off_shroud(nuclear);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    if (failures != 0) {
        printf("FAIL: %d\n", failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
