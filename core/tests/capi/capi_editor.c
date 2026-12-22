/*
 * WP-41a: the editor scene through the C ABI only (kspcore_editor.h), as a shell would drive it: mouse, keys, buttons. Pure C.
 *
 *   capi_editor <game root> <data dir> <reduced model dir> <saves dir> <reference file> [<stock craft> <craft reference>]
 *
 * <reference file> comes from core/tools/wp41/editor_reference.py, which reads the part .cfg files itself (python, no kspcore): part list, masses, costs, node
 * positions, the expected stack and the delta-v of the rocket this program builds.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_editor.h"

#define KEY_LCTRL 306
#define KEY_LSHIFT 304
#define KEY_DELETE 127
#define KEY_LALT 308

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
/* one command between two frames, without the common header's keyless frame */
static void ecmd(int kind, int i0, int i1, const char* text) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.text = text;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
    eframes(1);
}
static void key(int32_t k) {
    frame_all(0, &k, 1, &k, 1);
    eframes(1);
}
static void key_with(int32_t modifier, int32_t k) {
    int32_t held[2];
    held[0] = modifier;
    held[1] = k;
    frame_all(0, held, 1, held, 1);
    frame_all(0, held, 2, held + 1, 1);
    eframes(1);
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
static void click(void) {
    frame_all(1, NULL, 0, NULL, 0);
    eframes(3);
}

/* ---- the view -------------------------------------------------------------------------------------------------------------------- */

static kspcore_editor_view v;
static void look(void) {
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_editor_get(sim, &v) == 1);
    CHECK(v.valid == 1);
}
static const kspcore_part_state* state_of(uint32_t id) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    return NULL;
}
static void dump(const char* what) {
    uint32_t i;
    look();
    printf("-- %s: state %s mode %d parts %u root %u sel %u hover %u held %d possible %d parent %u sym %d/%d undo %d/%d mass %.6f cost %.3f\n", what, v.state, v.mode, v.part_count,
           v.root_id, v.selected_id, v.hovered_id, v.held, v.attach_possible, v.attach_parent_id, v.symmetry_count, v.symmetry_method, v.undo_level, v.undo_count, v.mass, v.cost);
    for (i = 0; i < v.editor_part_count; ++i) {
        const kspcore_editor_part* p = &v.parts[i];
        const kspcore_part_state* s = state_of(p->id);
        printf("   %u %-20s parent %u flags %03x stage %d mass %.4f cost %.2f pos %.4f %.4f %.4f rot %.4f %.4f %.4f %.4f\n", p->id, p->name, p->parent_id, p->flags, p->stage, p->mass, p->cost,
               s->position[0], s->position[1], s->position[2], s->rotation[0], s->rotation[1], s->rotation[2], s->rotation[3]);
    }
}

int main(int argc, char** argv) {
    const char* root = argv[1];
    if (argc < 6) return 2;
    (void)root;
    start_game(argc, argv, "wp41a");
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    eframes(3);
    dump("empty");
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, "mk1pod.v2");
    eframes(3);
    dump("pod");
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, "fuelTankSmall");
    dump("tank in hand");
    move_to(3.0, 14.0, 0.0);
    dump("tank moved");
    move_to(0.0, 14.0, 0.0);
    dump("tank below");
    return 0;
}
