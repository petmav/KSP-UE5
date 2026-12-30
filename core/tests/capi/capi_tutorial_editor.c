/*
 * WP-57b: the first construction lesson (TutorialEditor.cs, training set A_VesselConstruction) through the C ABI only: the briefing, the
 * space center, the VAB; the parts are picked from the list and put on with the mouse, as capi_editor does it. No condition is forced.
 *
 *   capi_tutorial_editor <game root> <data dir> <reduced model dir> <saves dir> [mid | advanced]   (WP-57c: the later two lessons)
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_tutorial.h"

#define SCREEN_W 1280
#define SCREEN_H 720
static double cam_pos[3] = {0.0, 15.0, -14.0};
static float cam_rot[4] = {0.0f, 0.0f, 0.0f, 1.0f};
static const double cam_fov = 60.0;
static double mouse[2] = {640.0, 360.0};
static int prev_buttons;

/* ---- the frame: the camera, the mouse, the keys ---------------------------------------------------------------------------------- */

static void frame_all(int buttons, const int32_t* held, int n_held, const int32_t* down, int n_down) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = SCREEN_W;
    in.screen_height = SCREEN_H;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_held = held;
    in.keys_held_count = (uint32_t)n_held;
    in.keys_down = down;
    in.keys_down_count = (uint32_t)n_down;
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
    for (i = 0; i < n; ++i) frame_all(0, NULL, 0, NULL, 0);
}

static kspcore_editor_view v;
static void look(void) {
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_editor_get(sim, &v) == 1);
    CHECK(v.valid == 1);
}
static void ecmd(int kind, int i0, int i1, double d0, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    eframes(3);
}

/* the camera's projection, computed here from the pose the test gives */
static void aim(const double p[3]) {
    const double x = cam_rot[0], y = cam_rot[1], z = cam_rot[2], w = cam_rot[3];
    const double r[3] = {p[0] - cam_pos[0], p[1] - cam_pos[1], p[2] - cam_pos[2]};
    /* inverse rotation: q* r q */
    const double tx = 2.0 * (-y * r[2] + z * r[1]), ty = 2.0 * (-z * r[0] + x * r[2]), tz = 2.0 * (-x * r[1] + y * r[0]);
    const double cx = r[0] + w * tx + (-y * tz + z * ty), cy = r[1] + w * ty + (-z * tx + x * tz), cz = r[2] + w * tz + (-x * ty + y * tx);
    const double t = tan(cam_fov * 3.14159265358979323846 / 360.0);
    mouse[0] = (cx / (cz * t * ((double)SCREEN_W / SCREEN_H)) + 1.0) * 0.5 * SCREEN_W;
    mouse[1] = (cy / (cz * t) + 1.0) * 0.5 * SCREEN_H;
}
static void move_to(double x, double y, double z) {
    double p[3];
    p[0] = x, p[1] = y, p[2] = z;
    aim(p);
    eframes(2);
}
/* the button is down in two frames: KSP forgets the last drag only in the second one (Mouse.cs:50-60) */
static void click(void) {
    frame_all(1, NULL, 0, NULL, 0);
    frame_all(1, NULL, 0, NULL, 0);
    eframes(3);
}

static double cross_and_norm(const double a[3], const double b[3], double o[3]) {
    double l;
    int i;
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
    l = sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
    for (i = 0; i < 3 && l > 1e-9; ++i) o[i] /= l;
    return l;
}
/* the camera at `target + from`, looking at the target, no roll */
static void camera(const double target[3], double fx, double fy, double fz) {
    const double up[3] = {0.0, 1.0, 0.0};
    double f[3], r[3], u[3], l = sqrt(fx * fx + fy * fy + fz * fz), m[3][3], t, q[4];
    int i;
    f[0] = -fx / l, f[1] = -fy / l, f[2] = -fz / l;
    cam_pos[0] = target[0] + fx, cam_pos[1] = target[1] + fy, cam_pos[2] = target[2] + fz;
    if (cross_and_norm(up, f, r) < 1e-6) r[0] = 1.0, r[1] = 0.0, r[2] = 0.0;
    cross_and_norm(f, r, u);
    for (i = 0; i < 3; ++i) m[i][0] = r[i], m[i][1] = u[i], m[i][2] = f[i];
    t = m[0][0] + m[1][1] + m[2][2];
    if (t > 0.0) {
        const double k = sqrt(t + 1.0) * 2.0;
        q[3] = 0.25 * k, q[0] = (m[2][1] - m[1][2]) / k, q[1] = (m[0][2] - m[2][0]) / k, q[2] = (m[1][0] - m[0][1]) / k;
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double k = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0;
        q[3] = (m[2][1] - m[1][2]) / k, q[0] = 0.25 * k, q[1] = (m[0][1] + m[1][0]) / k, q[2] = (m[0][2] + m[2][0]) / k;
    } else if (m[1][1] > m[2][2]) {
        const double k = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0;
        q[3] = (m[0][2] - m[2][0]) / k, q[0] = (m[0][1] + m[1][0]) / k, q[1] = 0.25 * k, q[2] = (m[1][2] + m[2][1]) / k;
    } else {
        const double k = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0;
        q[3] = (m[1][0] - m[0][1]) / k, q[0] = (m[0][2] + m[2][0]) / k, q[1] = (m[1][2] + m[2][1]) / k, q[2] = 0.25 * k;
    }
    for (i = 0; i < 4; ++i) cam_rot[i] = (float)q[i];
}
/* ---- the lesson's window ------------------------------------------------------------------------------------------------------------ */

static kspcore_tutorial_state tut;
static kspcore_tutorial_window win;
static char pages[2048];
static char last_page[64];
static void read_tutorial(void) {
    memset(&tut, 0, sizeof tut);
    memset(&win, 0, sizeof win);
    tut.struct_size = sizeof tut;
    win.struct_size = sizeof win;
    CHECK(kspcore_tutorial_get_state(sim, &tut) == 1);
    kspcore_tutorial_get_window(sim, &win);
    if (tut.page && tut.page[0] && strcmp(tut.page, last_page) != 0) {
        snprintf(last_page, sizeof last_page, "%s", tut.page);
        snprintf(pages + strlen(pages), sizeof pages - strlen(pages), "%s%s", pages[0] ? " " : "", tut.page);
        printf("page %s\n", tut.page);
    }
}
static int enabled_button(void) {
    int i, found = -1;
    if (!win.shown) return -1;
    for (i = 0; i < (int)win.item_count; ++i)
        if (win.items[i].kind == KSPCORE_TUTORIAL_ITEM_BUTTON && win.items[i].enabled) found = i; /* "next" is the last */
    return found;
}
/* waits for the page to show */
static void expect(const char* page) {
    int i;
    for (i = 0; i < 60; ++i) {
        eframes(1);
        read_tutorial();
        if (strcmp(last_page, page) == 0) return;
    }
    printf("still on %s, wanted %s\n", last_page, page);
    CHECK(0);
}
/* the page waits: 30 frames without the player, then its condition has to be the reason it moves on */
static void stays(void) {
    char page[64];
    snprintf(page, sizeof page, "%s", last_page);
    eframes(30);
    read_tutorial();
    CHECK(strcmp(page, last_page) == 0);
}
static void press(void) {
    int i = enabled_button(), k;
    for (k = 0; k < 30 && i < 0; ++k) {
        eframes(1);
        read_tutorial();
        i = enabled_button();
    }
    CHECK(i >= 0);
    ecmd(KSPCORE_CMD_TUTORIAL_PRESS, i, (int)win.serial, 0.0, NULL);
}
/* the next button is not enabled until the player has done the page's work */
static void no_next(int buttons_allowed) {
    int i, n = 0;
    eframes(10);
    read_tutorial();
    for (i = 0; i < (int)win.item_count; ++i)
        if (win.items[i].kind == KSPCORE_TUTORIAL_ITEM_BUTTON && win.items[i].enabled) ++n;
    CHECK(n <= buttons_allowed);
}

/* ---- the parts ---------------------------------------------------------------------------------------------------------------------- */

static size_t listed(void) {
    kspcore_editor_part_query q;
    const kspcore_editor_part_info* parts = NULL;
    const kspcore_editor_part_resource_info* res = NULL;
    memset(&q, 0, sizeof q);
    q.struct_size = sizeof q;
    q.group = -1; /* every part that has a category */
    return kspcore_editor_parts(sim, &q, &parts, &res);
}
static uint32_t ship_part(const char* name) {
    uint32_t i;
    look();
    for (i = 0; i < v.editor_part_count; ++i)
        if (strcmp(v.parts[i].name, name) == 0 && (v.parts[i].flags & KSPCORE_EDITOR_PART_IN_SHIP) != 0) return v.parts[i].id;
    return 0;
}
static void where(uint32_t id, double out[3]) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    int k;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) {
            for (k = 0; k < 3; ++k) out[k] = s->parts[i].position[k];
            return;
        }
    CHECK(0);
}
/* picks the part in the list and takes it below (dir -1) or above (dir 1) the root until it snaps to the root's node, then clicks */
static uint32_t attach(const char* name, int dir) {
    double root[3], p[3];
    int i;
    look();
    where(v.root_id, root);
    camera(root, 0.0, 0.0, -14.0);
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, name);
    look();
    CHECK(v.held == 1);
    for (i = 1; i < 60; ++i) {
        p[0] = root[0], p[1] = root[1] + dir * 0.1 * i, p[2] = root[2];
        aim(p);
        eframes(3);
        look();
        if (v.attach_possible == 1 && v.attach_parent_id == v.root_id && v.attach_mode == 0) break;
    }
    CHECK(i < 60);
    click();
    look();
    CHECK(v.held == 0);
    return ship_part(name);
}
static void set_field(uint32_t id, const char* name, double value) {
    kspcore_part_window_item it[64];
    size_t n = kspcore_part_window(sim, id, it, 64), i;
    for (i = 0; i < n && i < 64; ++i)
        if (it[i].kind == KSPCORE_PART_ITEM_FIELD && strcmp(it[i].name, name) == 0) {
            ecmd(KSPCORE_CMD_PART_FIELD, (int)id, it[i].module_index, value, name);
            return;
        }
    printf("no field %s\n", name);
    CHECK(0);
}
static int stage_of(uint32_t id) {
    uint32_t i;
    look();
    for (i = 0; i < v.editor_part_count; ++i)
        if (v.parts[i].id == id) return v.parts[i].stage;
    return -99;
}


/* ---- WP-57c: the second and third lessons ------------------------------------------------------------------------------------------- */

#define KEY_Q 113

static void key(int32_t k) {
    frame_all(0, &k, 1, &k, 1);
    eframes(3);
}
static void amount(uint32_t id, const char* resource, double value) { ecmd(KSPCORE_CMD_EDITOR_RESOURCE_AMOUNT, (int)id, 1, value, resource); }

/* picks `name` from the list and takes it from `parent` down (dir -1) or up (1) until it snaps to one of the parent's nodes */
static uint32_t stack_on(uint32_t parent, const char* name, int dir) {
    double at[3], p[3];
    int i;
    uint32_t id;
    where(parent, at);
    camera(at, 0.0, 0.0, -14.0);
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, name);
    look();
    CHECK(v.held == 1);
    id = v.selected_id;
    for (i = 1; i < 80; ++i) {
        p[0] = at[0], p[1] = at[1] + dir * 0.1 * i, p[2] = at[2];
        aim(p);
        eframes(3);
        look();
        if (v.attach_possible == 1 && v.attach_parent_id == parent && v.attach_mode == 0) break;
    }
    if (i >= 80) printf("no node of part %u for %s\n", parent, name);
    CHECK(i < 80);
    click();
    look();
    CHECK(v.held == 0);
    return id;
}
static void symmetry(int count) {
    int i;
    for (i = 0; i < 10; ++i) {
        look();
        if (v.symmetry_count == count) return;
        ecmd(KSPCORE_CMD_EDITOR_SYMMETRY, 0, 0, 0.0, NULL);
    }
    CHECK(0);
}
/* puts `name` on the side of `parent`: seen from `degrees` around the axis, `dy` above the parent's origin, `count` in symmetry */
static uint32_t side_on(uint32_t parent, const char* name, double degrees, double dy, int count) {
    double at[3];
    const double a = degrees * 3.14159265358979323846 / 180.0;
    uint32_t id;
    where(parent, at);
    at[1] += dy;
    camera(at, sin(a) * 7.0, 0.0, -cos(a) * 7.0);
    symmetry(count);
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, name);
    look();
    CHECK(v.held == 1);
    id = v.selected_id;
    aim(at);
    eframes(3);
    look();
    if (!(v.attach_possible == 1 && v.attach_parent_id == parent && v.attach_mode == 1))
        printf("%s: possible %d parent %u mode %d, wanted %u\n", name, v.attach_possible, v.attach_parent_id, v.attach_mode, parent);
    CHECK(v.attach_possible == 1 && v.attach_parent_id == parent && v.attach_mode == 1);
    click();
    look();
    CHECK(v.held == 0);
    symmetry(1);
    return id;
}
/* the list shows a category of the function filter, as the shell's query does */
static void show_category(const char* name) {
    const kspcore_editor_category* c = NULL;
    const kspcore_editor_part_info* parts = NULL;
    const kspcore_editor_part_resource_info* res = NULL;
    kspcore_editor_part_query q;
    size_t i, n = kspcore_editor_categories(sim, KSPCORE_EDITOR_GROUP_FUNCTION, &c);
    for (i = 0; i < n; ++i)
        if (strcmp(c[i].name, name) == 0) break;
    CHECK(i < n);
    memset(&q, 0, sizeof q);
    q.struct_size = sizeof q;
    q.group = KSPCORE_EDITOR_GROUP_FUNCTION;
    q.category = c[i].index;
    kspcore_editor_parts(sim, &q, &parts, &res);
}
/* from the training list into the editor */
static void begin(const char* training) {
    int i, n, found = 0;
    kspcore_training t;
    n = kspcore_training_count(sim, KSPCORE_TRAINING_TUTORIALS);
    for (i = 0; i < n; ++i)
        if (kspcore_training_get(sim, KSPCORE_TRAINING_TUTORIALS, i, &t) == 1 && strcmp(t.name, training) == 0) found = t.supported;
    CHECK(found);
    CHECK(kspcore_training_start(sim, KSPCORE_TRAINING_TUTORIALS, training, 1) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    expect("welcome");
    stays();
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frame_all(0, NULL, 0, NULL, 0);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    last_page[0] = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    expect("overview");
}
static void done(const char* wanted) {
    press();
    eframes(5);
    read_tutorial();
    CHECK(tut.completed == 1);
    CHECK(strcmp(pages, wanted) == 0);
}

static void lesson_mid(void) {
    uint32_t pod, chute, last, tank, i;
    const kspcore_craft_file* crafts = NULL;
    char path[1024];
    size_t n, k;
    double at[3];
    begin("B_fmidEditor");
    press();
    expect("newLoad");
    no_next(0);
    n = kspcore_editor_crafts(sim, KSPCORE_FACILITY_VAB, &crafts);
    path[0] = 0;
    for (k = 0; k < n; ++k)
        if (!crafts[k].stock && strstr(crafts[k].path, "Hopper") != NULL) snprintf(path, sizeof path, "%s", crafts[k].path);
    CHECK(path[0] != 0);
    CHECK(kspcore_editor_load_craft(sim, path, 0) == 1);
    eframes(10);
    no_next(0); /* the craft has a booster under the pod, the page wants it off */
    look();
    pod = v.root_id;
    last = ship_part("solidBooster.sm");
    if (last == 0) last = ship_part("solidBooster.sm.v2");
    CHECK(last != 0);
    where(last, at);
    camera(at, 0.0, 0.0, -14.0);
    aim(at);
    eframes(3);
    click();
    look();
    CHECK(v.held == 1);
    ecmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, 0.0, NULL);
    press();
    expect("fixChute");
    no_next(0);
    chute = ship_part("parachuteSingle");
    set_field(chute, "minAirPressureToOpen", 0.75);
    press();
    expect("rename");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_SHIP_NAME, 0, 0, 0.0, "Hopper II");
    press();
    expect("addGoo");
    no_next(0);
    show_category("Science");
    press();
    expect("gooTest");
    no_next(0);
    side_on(pod, "GooExperiment", 90.0, 0.05, 2);
    press();
    expect("addDecoupler");
    no_next(0);
    last = stack_on(pod, "Decoupler.1", -1);
    press();
    expect("autostageExplain");
    press();
    expect("placeTanks");
    no_next(0);
    for (i = 0; i < 5; ++i) {
        if (i == 4) no_next(0); /* four tanks are not enough */
        last = stack_on(last, "fuelTankSmallFlat", -1);
    }
    tank = last;
    press();
    expect("placeEngine");
    no_next(0);
    stack_on(tank, "liquidEngine2.v2", -1);
    press();
    expect("placeFins");
    no_next(0);
    side_on(tank, "basicFin", 0.0, 0.0, 4);
    press();
    expect("conclusion");
    CHECK(tut.completed == 0);
    done("welcome overview newLoad fixChute rename addGoo gooTest addDecoupler autostageExplain placeTanks placeEngine placeFins conclusion");
}

static void lesson_advanced(void) {
    uint32_t pod, chute, dec, mono, flat, tank, upper, lowdec, low1, low2, t45, radial, solid;
    const kspcore_editor_action_item* items = NULL;
    size_t n, k;
    int added = 0;
    begin("B_gadvancedConstr");
    press();
    expect("undoRedo");
    press();
    expect("grabPod");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, "mk1pod.v2");
    look();
    pod = v.root_id;
    press();
    expect("addChute");
    no_next(0);
    chute = stack_on(pod, "parachuteSingle", 1);
    press();
    expect("chuteParams");
    no_next(0);
    set_field(chute, "minAirPressureToOpen", 0.75);
    press();
    expect("overviewUpper");
    press();
    expect("addDecoupler");
    no_next(0);
    dec = stack_on(pod, "Decoupler.1", -1);
    press();
    expect("addRCSTank");
    no_next(0);
    mono = stack_on(dec, "RCSFuelTank", -1);
    press();
    expect("tweakRCSTank");
    no_next(0);
    amount(mono, "MonoPropellant", 100.0);
    press();
    expect("addT100");
    no_next(0);
    flat = stack_on(mono, "fuelTankSmallFlat", -1);
    no_next(0);
    tank = stack_on(flat, "fuelTank", -1);
    press();
    expect("add909");
    no_next(0);
    upper = stack_on(tank, "liquidEngine3.v2", -1);
    press();
    expect("turnOnCoM");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_COM_MARKER, 0, 0, 0.0, NULL);
    press();
    expect("moveCoM");
    no_next(0);
    amount(flat, "LiquidFuel", 0.0), amount(flat, "Oxidizer", 0.0);
    amount(tank, "LiquidFuel", 0.0), amount(tank, "Oxidizer", 0.0);
    press();
    expect("refillTank");
    no_next(0);
    amount(flat, "LiquidFuel", 1.0e6), amount(flat, "Oxidizer", 1.0e6);
    amount(tank, "LiquidFuel", 1.0e6), amount(tank, "Oxidizer", 1.0e6);
    press();
    expect("placeRCS");
    press();
    expect("placeRCS2");
    no_next(0);
    side_on(mono, "RCSBlock.v2", 0.0, 0.0, 4);
    no_next(0); /* the centre of mass marker is still on */
    ecmd(KSPCORE_CMD_EDITOR_COM_MARKER, 0, 0, 0.0, NULL);
    press();
    expect("placeElec");
    press();
    expect("placeElec2");
    no_next(0);
    side_on(tank, "batteryPack", 45.0, 0.5, 4);
    no_next(0);
    side_on(tank, "solarPanels5", 45.0, -0.3, 4);
    press();
    expect("summaryUpper");
    press();
    expect("addDecouplerLower");
    no_next(0);
    lowdec = stack_on(upper, "Decoupler.1", -1);
    press();
    expect("addLowerTanks");
    no_next(0);
    low1 = stack_on(lowdec, "fuelTank", -1);
    no_next(0);
    low2 = stack_on(low1, "fuelTank", -1);
    press();
    expect("addT45");
    no_next(0);
    t45 = stack_on(low2, "liquidEngine2.v2", -1);
    press();
    expect("tweakT45");
    no_next(0);
    set_field(t45, "thrustPercentage", 65.0);
    press();
    expect("addRadials");
    no_next(0);
    radial = side_on(low2, "radialDecoupler", 90.0, 0.0, 2);
    press();
    expect("addRT10s");
    no_next(0);
    {
        double at[3];
        where(radial, at);
        camera(at, at[0] > 0.0 ? 7.0 : -7.0, 0.0, 0.0);
        symmetry(2);
        ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, "solidBooster.v2");
        look();
        CHECK(v.held == 1);
        solid = v.selected_id;
        aim(at);
        eframes(3);
        look();
        if (!(v.attach_possible == 1 && v.attach_parent_id == radial)) printf("booster: possible %d parent %u wanted %u\n", v.attach_possible, v.attach_parent_id, radial);
        CHECK(v.attach_possible == 1 && v.attach_parent_id == radial);
        click();
        symmetry(1);
    }
    press();
    expect("tweakRT10s");
    no_next(0);
    set_field(solid, "thrustPercentage", 50.0);
    press();
    expect("addNosecones");
    no_next(0);
    symmetry(2);
    stack_on(solid, "noseCone", 1);
    symmetry(1);
    press();
    expect("addFins");
    no_next(0);
    side_on(low2, "R8winglet", 45.0, -0.4, 4);
    press();
    expect("changeStaging");
    look();
    printf("stages: t45 %d, radial %d, solid %d\n", stage_of(t45), stage_of(radial), stage_of(solid));
    if (!(stage_of(solid) == stage_of(t45) && stage_of(solid) > stage_of(radial))) {
        no_next(0);
        look();
        for (k = 0; k < v.editor_part_count; ++k)
            if (strcmp(v.parts[k].name, "solidBooster.v2") == 0) {
                const uint32_t id = v.parts[k].id;
                ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)id, stage_of(t45), 0.0, NULL);
                look();
            }
        no_next(0); /* the radial decouplers still fire before the boosters they carry are lit */
        look();
        for (k = 0; k < v.editor_part_count; ++k)
            if (strcmp(v.parts[k].name, "radialDecoupler") == 0) {
                const uint32_t id = v.parts[k].id;
                ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)id, stage_of(t45) - 1, 0.0, NULL);
                look();
            }
        printf("stages now: t45 %d, radial %d, solid %d\n", stage_of(t45), stage_of(radial), stage_of(solid));
    }
    press();
    expect("rotateVessel");
    no_next(0);
    {
        double at[3];
        where(pod, at);
        camera(at, 0.0, 0.0, -14.0);
        aim(at);
        eframes(3);
        click();
        look();
        CHECK(v.held == 1);
        key(KEY_Q);
        click();
        look();
        CHECK(v.held == 0);
    }
    press();
    expect("actionEditor");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_SCREEN, KSPCORE_EDITOR_SCREEN_ACTIONS, 0, 0.0, NULL);
    press();
    expect("actionGroups");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_ACTION_GROUP, KSPCORE_ACTION_TYPE_ACTION, 0x40, 0.0, NULL);
    press();
    expect("actionAbort");
    no_next(0);
    {
        /* the two decouplers of the stack and the radial ones, and the two engines */
        uint32_t ids[5];
        const char* wanted[5] = {"DecoupleAction", "DecoupleAction", "DecoupleAction", "ShutdownAction", "ShutdownAction"};
        int j;
        ids[0] = dec, ids[1] = radial, ids[2] = 0, ids[3] = upper, ids[4] = t45;
        look();
        for (k = 0; k < v.editor_part_count; ++k)
            if (strcmp(v.parts[k].name, "radialDecoupler") == 0 && v.parts[k].id != radial) ids[2] = v.parts[k].id;
        CHECK(ids[2] != 0);
        for (j = 0; j < 5; ++j) {
            if (j == 4) no_next(0);
            ecmd(KSPCORE_CMD_EDITOR_ACTION_PART, (int)ids[j], 0, 0.0, NULL);
            n = kspcore_editor_actions_of_part(sim, ids[j], &items);
            for (k = 0; k < n; ++k)
                if (items[k].kind == KSPCORE_ACTION_ITEM_ACTION && strcmp(items[k].name, wanted[j]) == 0) break;
            CHECK(k < n);
            if ((items[k].groups & 0x40) == 0) {
                char name[64];
                const int module = items[k].module_index;
                snprintf(name, sizeof name, "%s", items[k].name);
                ecmd(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)ids[j], module, 0.0, name);
                ++added;
            }
        }
        CHECK(added >= 4);
    }
    press();
    expect("summary");
    CHECK(tut.completed == 0);
    done("welcome overview undoRedo grabPod addChute chuteParams overviewUpper addDecoupler addRCSTank tweakRCSTank addT100 add909 turnOnCoM moveCoM refillTank placeRCS placeRCS2 placeElec placeElec2 summaryUpper addDecouplerLower addLowerTanks addT45 tweakT45 addRadials addRT10s tweakRT10s addNosecones addFins changeStaging rotateVessel actionEditor actionGroups actionAbort summary");
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    uint32_t pod, chute, booster;
    int i, n, found = 0;
    kspcore_training t;
    double at[3];
    if (argc < 5) {
        printf("usage: capi_tutorial_editor game_root data_dir reduced_model_dir saves_dir\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (argc > 5) {
        if (strcmp(argv[5], "mid") == 0)
            lesson_mid();
        else
            lesson_advanced();
        kspcore_game_shutdown();
        printf("OK\n");
        return 0;
    }
    n = kspcore_training_count(sim, KSPCORE_TRAINING_TUTORIALS);
    for (i = 0; i < n; ++i)
        if (kspcore_training_get(sim, KSPCORE_TRAINING_TUTORIALS, i, &t) == 1 && strcmp(t.name, "A_VesselConstruction") == 0) found = t.supported;
    CHECK(found);
    CHECK(kspcore_training_start(sim, KSPCORE_TRAINING_TUTORIALS, "A_VesselConstruction", 1) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);

    expect("welcome");
    press();
    expect("overview");
    press();
    expect("spaceCenter");
    stays();
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frame_all(0, NULL, 0, NULL, 0);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    last_page[0] = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    expect("insideVAB");
    CHECK(listed() == 0);
    press();
    expect("selectPod");
    CHECK(listed() == 1);
    stays();
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, "mk1pod.v2");
    expect("camControls");
    CHECK(listed() == 0);
    look();
    pod = v.root_id;
    press();
    expect("addParachute");
    CHECK(listed() == 1);
    no_next(1);
    chute = attach("parachuteSingle", 1);
    CHECK(chute != 0);
    press();
    expect("parachuteParams");
    no_next(0);
    set_field(chute, "deployAltitude", 500.0); /* the slider starts at the 1000 m the page wants */
    set_field(chute, "minAirPressureToOpen", 0.2);
    no_next(0);
    set_field(chute, "deployAltitude", 1000.0);
    press();
    expect("addBacc");
    no_next(0);
    booster = attach("solidBooster1-1", -1);
    CHECK(booster != 0);
    press();
    expect("removeBACC");
    no_next(0);
    where(booster, at);
    camera(at, 0.0, 0.0, -14.0);
    aim(at);
    eframes(3);
    click();
    look();
    CHECK(v.held == 1);
    ecmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, 0.0, NULL);
    press();
    expect("addFlea");
    no_next(0);
    booster = attach("solidBooster.sm.v2", -1);
    CHECK(booster != 0);
    press();
    expect("staging");
    /* the parachute and the booster start in one stage: the page asks for two */
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_STAGE_ADD, 0, 0, 0.0, NULL);
    ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)booster, 1, 0.0, NULL);
    press();
    expect("staging2");
    CHECK(stage_of(chute) == 0 && stage_of(booster) == 1);
    press();
    expect("nameSave1");
    no_next(0);
    ecmd(KSPCORE_CMD_EDITOR_SHIP_NAME, 0, 0, 0.0, "My Rocket");
    press();
    expect("conclusion");
    CHECK(tut.completed == 0);
    press();
    eframes(5);
    read_tutorial();
    CHECK(tut.completed == 1);
    CHECK(listed() == 4);
    CHECK(strcmp(pages, "welcome overview spaceCenter insideVAB selectPod camControls addParachute parachuteParams addBacc removeBACC addFlea staging staging2 nameSave1 conclusion") == 0);
    CHECK(pod != 0);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
