/*
 * WP-40d: the editor's action groups, part resources, variants, part switches and subassemblies through the C ABI only (kspcore_editor.h). Pure C.
 *
 *   capi_editor_vehicle <game root> <data dir> <reduced model dir> <saves dir> <dump file> <stock craft Kerbal X>
 *
 * It writes what it sees into the dump; core/tools/wp40/vehicle_reference.py reads the stock craft, the part and resource .cfg files itself
 * (Python, nothing of kspcore) and checks the dump and the craft files this program saved.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_editor.h"

#define SCREEN_W 1280
#define SCREEN_H 720

static double cam_pos[3] = {0.0, 15.0, -14.0};
static float cam_rot[4] = {0.0f, 0.0f, 0.0f, 1.0f};
static const double cam_fov = 60.0;
static double mouse[2] = {640.0, 360.0};
static int prev_buttons;
static FILE* out;

static void frame_all(int buttons) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = SCREEN_W;
    in.screen_height = SCREEN_H;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.mouse_position[0] = mouse[0];
    in.mouse_position[1] = mouse[1];
    in.mouse_buttons_held = (uint32_t)buttons;
    in.mouse_buttons_down = (uint32_t)(buttons & ~prev_buttons);
    in.mouse_buttons_up = (uint32_t)(prev_buttons & ~buttons);
    prev_buttons = buttons;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (kspcore_game_current_scene(sim) == KSPCORE_SCENE_EDITOR) CHECK(kspcore_editor_set_camera(sim, cam_pos, cam_rot, (float)cam_fov, 0.0f) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
}
static void eframes(int n) {
    int i;
    for (i = 0; i < n; ++i) frame_all(0);
}
static void cmd(int kind, int i0, int i1, double d0, double d1, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
    c.d1 = d1;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    eframes(1);
}
/* the mouse over a world point (the camera looks along +z) and a click there */
static void click_at(const double p[3]) {
    const double t = tan(cam_fov * 3.14159265358979323846 / 360.0);
    const double cx = p[0] - cam_pos[0], cy = p[1] - cam_pos[1], cz = p[2] - cam_pos[2];
    mouse[0] = (cx / (cz * t * ((double)SCREEN_W / SCREEN_H)) + 1.0) * 0.5 * SCREEN_W;
    mouse[1] = (cy / (cz * t) + 1.0) * 0.5 * SCREEN_H;
    eframes(2);
    frame_all(1);
    frame_all(1);
    eframes(3);
}

static kspcore_editor_view v;
static void look(void) {
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_editor_get(sim, &v) == 1);
    CHECK(v.valid == 1);
}
static uint32_t ship_part(const char* name, int n) {
    uint32_t i;
    look();
    for (i = 0; i < v.editor_part_count; ++i)
        if (strcmp(v.parts[i].name, name) == 0 && (v.parts[i].flags & KSPCORE_EDITOR_PART_IN_SHIP) != 0 && n-- == 0) return v.parts[i].id;
    CHECK(0);
    return 0;
}
/* one line per part of the ship, in the view's order, and the totals */
static void dump_ship(const char* label) {
    const kspcore_snapshot_view* s;
    uint32_t i;
    eframes(2);
    look();
    s = kspcore_snapshot(sim);
    fprintf(out, "ship\t%s\t%u\t%.17g\t%.17g\t%.17g\t%.17g\n", label, v.part_count, v.mass, v.cost, v.mass_dry, v.cost_dry);
    for (i = 0; i < v.editor_part_count; ++i) {
        const kspcore_editor_part* p = &v.parts[i];
        fprintf(out, "part\t%s\t%u\t%s\t%u\t%.9g\t%.9g\t%u\t%.9g\t%.9g\t%.9g\n", label, p->id, p->name, p->flags, p->mass, p->cost, p->symmetry_count,
                s->parts[i].position[0], s->parts[i].position[1], s->parts[i].position[2]);
    }
}
static void item_line(const char* what, const char* label, const kspcore_editor_action_item* a) {
    fprintf(out, "%s\t%s\t%d\t%u\t%d\t%s\t%d\t%d\t%u\t%u\t%.9g\t%s\n", what, label, a->kind, a->part_id, a->module_index, a->name, a->groups, a->default_groups,
            a->inverted, a->incremental, (double)a->speed, a->label);
}
/* every action and axis of every part of the ship */
static void dump_actions(const char* label) {
    uint32_t i, n_parts;
    static uint32_t ids[512];
    look();
    n_parts = v.editor_part_count;
    for (i = 0; i < n_parts; ++i) ids[i] = v.parts[i].id;
    for (i = 0; i < n_parts; ++i) {
        const kspcore_editor_action_item* a = NULL;
        size_t n = kspcore_editor_actions_of_part(sim, ids[i], &a), k;
        for (k = 0; k < n; ++k) item_line("of", label, &a[k]);
    }
}
static void dump_panel(const char* label, int set) {
    const kspcore_editor_action_group* g = NULL;
    const kspcore_editor_action_item* a = NULL;
    kspcore_editor_action_panel p;
    size_t n, i;
    eframes(1);
    n = kspcore_editor_action_groups(sim, &g);
    CHECK(n == 17 + 13 || n == 13 + 7);
    for (i = 0; i < n; ++i) fprintf(out, "group\t%s\t%d\t%d\t%s\t%u\t%u\n", label, g[i].type, g[i].group, g[i].name, g[i].used, g[i].selected);
    memset(&p, 0, sizeof p);
    p.struct_size = sizeof p;
    CHECK(kspcore_editor_action_panel_get(sim, &p) == 1);
    fprintf(out, "panel\t%s\t%u\t%u\t%u\t%d\t%d\t%d\t%u\t%u%u%u%u\t%d,%d,%d,%d\t%s|%s|%s|%s\n", label, p.unlocked, p.additional, p.control_offered, p.type, p.group, p.set,
            p.selected_count, p.override_default[0], p.override_default[1], p.override_default[2], p.override_default[3], p.override_control[0],
            p.override_control[1], p.override_control[2], p.override_control[3], p.set_names[0], p.set_names[1], p.set_names[2], p.set_names[3]);
    n = kspcore_editor_group_actions(sim, set, &a);
    for (i = 0; i < n; ++i) item_line("column", label, &a[i]);
    n = kspcore_editor_part_actions(sim, &a);
    for (i = 0; i < n; ++i) item_line("selected", label, &a[i]);
}
static void dump_resources(const char* label, uint32_t id) {
    kspcore_part_resource r[16];
    size_t n, i;
    for (i = 0; i < 16; ++i) r[i].struct_size = sizeof r[i];
    n = kspcore_part_resources(sim, id, r, 16);
    for (i = 0; i < n; ++i)
        fprintf(out, "resource\t%s\t%u\t%s\t%.17g\t%.17g\t%u\n", label, id, r[i].name, r[i].amount, r[i].max_amount, r[i].flags & KSPCORE_PART_RESOURCE_FLOW_ON);
}
/* the craft goes to <saves>/wp40d/Ships/VAB/<name>.craft */
static void save_as(const char* name) {
    cmd(KSPCORE_CMD_EDITOR_SCREEN, KSPCORE_EDITOR_SCREEN_PARTS, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_SHIP_NAME, 0, 0, 0, 0, name);
    CHECK(kspcore_editor_save(sim, 1) == 1);
    eframes(1);
}
static void actions_screen(void) {
    cmd(KSPCORE_CMD_EDITOR_SCREEN, KSPCORE_EDITOR_SCREEN_ACTIONS, 0, 0, 0, NULL);
    look();
}
static void scene(int to) {
    int i;
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frame_all(0);
    CHECK(requested_scene() == to);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, to) == 1);
    frame_all(0);
}
static void open_vab(void) {
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    scene(KSPCORE_SCENE_EDITOR);
    eframes(5);
    look();
}
static void load_saved(const char* name) {
    char path[1200];
    snprintf(path, sizeof path, "%s/wp40d/Ships/VAB/%s.craft", saves_dir, name);
    CHECK(kspcore_editor_load_craft(sim, path, 0) == 1);
    eframes(5);
}

/* the first action / axis of a part (with a module) that the panel lists, of kind `kind` */
static int first_of(uint32_t id, int kind, int* module, char* name, size_t cap, int skip) {
    const kspcore_editor_action_item* a = NULL;
    size_t n = kspcore_editor_actions_of_part(sim, id, &a), i;
    for (i = 0; i < n; ++i)
        if (a[i].kind == kind && skip-- == 0) {
            *module = a[i].module_index;
            snprintf(name, cap, "%s", a[i].name);
            return 1;
        }
    return 0;
}

static void action_groups(void) {
    uint32_t leg, dish, engine = 0, i;
    int module = -1, module2 = -1;
    char action[128], action2[128];
    actions_screen();
    dump_actions("stock");
    dump_panel("nothing", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 2 /* Gear */, 0, 0, NULL);
    dump_panel("gear", 0);
    leg = ship_part("landingLeg1-2", 1);
    dish = ship_part("mediumDishAntenna", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 0x80 /* Custom01 */, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)leg, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)dish, 1, 0, 0, NULL);
    fprintf(out, "ids\tleg\t%u\tdish\t%u\n", leg, dish);
    dump_panel("two_selected", 0);
    for (i = 0;; ++i) { /* the leg's own extend / retract action (in Gear by default) */
        CHECK(first_of(leg, KSPCORE_ACTION_ITEM_ACTION, &module, action, sizeof action, (int)i));
        if (strcmp(action, "ActionToggle") == 0) break;
    }
    fprintf(out, "added\tleg\t%d\t%s\n", module, action);
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)leg, module, 0, 0, action);
    CHECK(first_of(dish, KSPCORE_ACTION_ITEM_ACTION, &module2, action2, sizeof action2, 0));
    fprintf(out, "added\tdish\t%d\t%s\n", module2, action2);
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)dish, module2, 0, 0, action2);
    dump_panel("added", 0);
    save_as("Gate Added");

    actions_screen();
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 2, 0, 0, NULL);
    leg = ship_part("landingLeg1-2", 2);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)leg, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_REMOVE, (int)leg, module, 0, 0, action);
    dump_panel("removed", 0);
    save_as("Gate Removed");

    /* the saved craft comes back with the same groups */
    load_saved("Gate Removed");
    actions_screen();
    dump_actions("reloaded");

    leg = ship_part("landingLeg1-2", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)leg, 0, 0, 0, NULL);
    dump_panel("before_reset", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_RESET, (int)leg, 0, 0, 0, NULL);
    dump_panel("after_reset", 0);
    save_as("Gate Reset");

    /* an axis group on the symmetric engines: the first part with counterparts that has an axis */
    actions_screen();
    look();
    for (i = 0; i < v.editor_part_count && engine == 0; ++i)
        if (v.parts[i].symmetry_count > 0 && first_of(v.parts[i].id, KSPCORE_ACTION_ITEM_AXIS, &module, action, sizeof action, 0)) engine = v.parts[i].id;
    CHECK(engine != 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_AXIS, 0x200 /* Custom01 */, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)engine, 0, 0, 0, NULL);
    fprintf(out, "ids\taxis\t%u\t%d\t%s\n", engine, module, action);
    dump_panel("axis_selected", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)engine, module, 0, 0, action);
    cmd(KSPCORE_CMD_EDITOR_AXIS_OPTION, (int)engine, module, KSPCORE_AXIS_OPTION_INVERT, 1, action);
    cmd(KSPCORE_CMD_EDITOR_AXIS_OPTION, (int)engine, module, KSPCORE_AXIS_OPTION_INCREMENTAL, 1, action);
    cmd(KSPCORE_CMD_EDITOR_AXIS_OPTION, (int)engine, module, KSPCORE_AXIS_OPTION_SPEED, 3, action);
    dump_panel("axis_added", 0);
    save_as("Gate Axis");

    /* the extra action sets */
    actions_screen();
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADDITIONAL, 1, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 0x10 /* SAS */, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_SET, 2, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_SET_NAME, 2, 0, 0, 0, "Landing");
    cmd(KSPCORE_CMD_EDITOR_ACTION_SET_OVERRIDE, 2, 1, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_SET_CONTROL, 2, 1, 0, 0, NULL);
    dish = ship_part("mediumDishAntenna", 0);
    cmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)dish, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)dish, module2, 0, 0, action2);
    dump_panel("set2", 2);
    save_as("Gate Sets");
    load_saved("Gate Sets");
    actions_screen();
    cmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 0x10, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_ACTION_SET, 2, 0, 0, 0, NULL);
    dump_panel("set2_reloaded", 2);
    cmd(KSPCORE_CMD_EDITOR_ACTION_ADDITIONAL, 0, 0, 0, 0, NULL);
    cmd(KSPCORE_CMD_EDITOR_SCREEN, KSPCORE_EDITOR_SCREEN_PARTS, 0, 0, 0, NULL);
}

static void resources(void) {
    uint32_t tank = ship_part("fuelTank", 0), big = ship_part("Rockomax32.BW", 1);
    dump_ship("full");
    dump_resources("full", tank);
    fprintf(out, "ids\ttank\t%u\tbig\t%u\n", tank, big);
    cmd(KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT, (int)tank, 0, 0.37, 0, "LiquidFuel");
    cmd(KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT, (int)big, 1, 123.4, 0, "Oxidizer");
    cmd(KSPCORE_CMD_PART_RESOURCE_FLOW, (int)tank, 0, 0, 0, "Oxidizer");
    dump_ship("drained");
    {
        uint32_t i;
        static uint32_t ids[512];
        uint32_t n = v.editor_part_count;
        for (i = 0; i < n; ++i) ids[i] = v.parts[i].id;
        for (i = 0; i < n; ++i) dump_resources("drained", ids[i]);
    }
    /* a number beyond the capacity is cut to it */
    cmd(KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT, (int)big, 1, 1.0e9, 0, "LiquidFuel");
    dump_resources("clamped", big);
    save_as("Gate Resources");
}

static void variants_and_switches(void) {
    const kspcore_editor_variant* list = NULL;
    const kspcore_editor_part_option* opts = NULL;
    uint32_t tank = ship_part("fuelTank", 0), pod = ship_part("mk1-3pod", 0), chute = ship_part("parachuteLarge", 0);
    size_t n, i;
    int k;
    n = kspcore_editor_part_variants(sim, tank, &list);
    CHECK(n > 2);
    k = list[1].selected ? 2 : 1;
    for (i = 0; i < n; ++i)
        fprintf(out, "variant\tbefore\t%u\t%d\t%s\t%s\t%s\t%s\t%.9g\t%.9g\t%u\n", tank, list[i].index, list[i].name, list[i].title, list[i].primary_color,
                list[i].secondary_color, list[i].mass, list[i].cost, list[i].selected);
    cmd(KSPCORE_CMD_EDITOR_VARIANT, (int)tank, k, 0, 0, NULL);
    CHECK(kspcore_editor_part_variants(sim, tank, &list) == n);
    for (i = 0; i < n; ++i)
        if (list[i].selected) fprintf(out, "selected_variant\t%u\t%d\t%s\n", tank, list[i].index, list[i].name);
    fprintf(out, "ids\tvariant\t%u\tpod\t%u\tchute\t%u\n", tank, pod, chute);
    dump_ship("variant");
    CHECK(kspcore_editor_part_variants(sim, pod, &list) == 0);

    {
        size_t k, m = kspcore_editor_part_options(sim, pod, &opts);
        for (k = 0; k < m; ++k)
            fprintf(out, "option\tpod\t%u\t%d\t%s\t%d\t%u\t%.*s\n", pod, opts[k].module_index, opts[k].name, opts[k].index, opts[k].count,
                    (int)strcspn(opts[k].options, "\n"), opts[k].options);
        CHECK(m == 1);
        cmd(KSPCORE_CMD_EDITOR_PART_OPTION, (int)pod, opts[0].module_index, 1, 0, opts[0].name);
        CHECK(kspcore_editor_part_options(sim, pod, &opts) == m && opts[0].index == 1);
        /* ModuleParachute.automateSafeDeploy is an advanced tweakable: not offered without that setting */
        fprintf(out, "options\tchute\t%u\n", (unsigned)kspcore_editor_part_options(sim, chute, &opts));
    }
    save_as("Gate Variant");
}

static void dump_subassemblies(const char* label) {
    const kspcore_craft_file* list = NULL;
    size_t n = kspcore_editor_subassemblies(sim, &list), i;
    fprintf(out, "subassemblies\t%s\t%u\n", label, (unsigned)n);
    for (i = 0; i < n; ++i)
        fprintf(out, "sub\t%s\t%s\t%s\t%d\t%d\t%s\n", label, list[i].name, list[i].description, list[i].part_count, list[i].stage_count, list[i].path);
}

static void subassemblies(const char* stock) {
    const kspcore_snapshot_view* s;
    static char path[1200];
    const kspcore_craft_file* list = NULL;
    uint32_t i, chute;
    double p[3];
    CHECK(kspcore_editor_load_craft(sim, stock, 0) == 1);
    eframes(5);
    dump_subassemblies("none");
    /* nothing in the hand: nothing to save */
    CHECK(kspcore_editor_subassembly_save(sim, "x", "y", 0) == 0);

    /* pick up the large parachute on top of the ship and keep it as a subassembly */
    chute = ship_part("parachuteLarge", 0);
    s = kspcore_snapshot(sim);
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == chute) p[0] = s->parts[i].position[0], p[1] = s->parts[i].position[1], p[2] = s->parts[i].position[2];
    cam_pos[0] = p[0], cam_pos[1] = p[1] + 0.2, cam_pos[2] = p[2] - 8.0;
    p[1] += 0.2;
    eframes(2);
    click_at(p);
    look();
    CHECK(v.held == 1 && v.selected_id == chute);
    CHECK(kspcore_editor_subassembly_save(sim, "Gate: Sub?{1}", "two\nlines <of> text?", 0) == 1);
    CHECK(kspcore_editor_subassembly_save(sim, "Gate: Sub?{1}", "other", 0) == 2);
    CHECK(kspcore_editor_subassembly_save(sim, "Gate: Sub?{1}", "two\nlines <of> text?", 1) == 1);
    dump_subassemblies("one");
    /* a click on the list's background throws the held part away */
    cmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, 0, 0, NULL);
    eframes(3);
    dump_ship("parachute_gone");

    /* a second one: a branch with symmetry (a radial booster stack), by the same way */
    CHECK(kspcore_editor_subassemblies(sim, &list) == 1);
    snprintf(path, sizeof path, "%s", list[0].path);
    CHECK(kspcore_editor_subassembly_load(sim, path) == 1);
    eframes(5);
    look();
    CHECK(v.held == 1);
    fprintf(out, "held\t%u\n", v.selected_id);
    dump_ship("loaded_held");
    /* with a part in the hand a click on an entry asks whether to overwrite it */
    CHECK(kspcore_editor_subassembly_load(sim, path) == 2);
    cmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, 0, 0, NULL);
    eframes(3);
    CHECK(kspcore_editor_subassembly_delete(sim, stock) == 0);
    CHECK(kspcore_editor_subassembly_delete(sim, path) == 1);
    dump_subassemblies("deleted");
}

int main(int argc, char** argv) {
    static char stock[1024];
    if (argc != 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir dump.tsv stock.craft\n", argv[0]);
        return 2;
    }
    {
        static const char* const files[] = {"Ships/VAB/Gate Added",     "Ships/VAB/Gate Removed", "Ships/VAB/Gate Reset", "Ships/VAB/Gate Axis",
                                            "Ships/VAB/Gate Sets",      "Ships/VAB/Gate Resources", "Ships/VAB/Gate Variant",
                                            "Ships/VAB/Auto-Saved Ship", "Subassemblies/Gate  Sub.(1)"};
        char path[1200];
        size_t i;
        for (i = 0; i < sizeof files / sizeof files[0]; ++i) {
            snprintf(path, sizeof path, "%s/wp40d/%s.craft", argv[4], files[i]);
            remove(path);
        }
    }
    start_game(argc, argv, "wp40d");
    out = fopen(argv[5], "w");
    CHECK(out != NULL);
    snprintf(stock, sizeof stock, "%s", argv[6]);

    open_vab();
    CHECK(kspcore_editor_load_craft(sim, stock, 0) == 1);
    eframes(5);
    dump_ship("stock");
    action_groups();

    CHECK(kspcore_editor_load_craft(sim, stock, 0) == 1);
    eframes(5);
    resources();
    CHECK(kspcore_editor_load_craft(sim, stock, 0) == 1);
    eframes(5);
    variants_and_switches();
    subassemblies(stock);

    fclose(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("PASS\n");
    return 0;
}
