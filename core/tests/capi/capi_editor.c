/*
 * WP-41a: the editor scene through the C ABI only (kspcore_editor.h), as a shell would drive it: mouse, keys, buttons. Pure C.
 *
 *   capi_editor <game root> <data dir> <reduced model dir> <saves dir> <steps file> <dump file> <stock craft>
 *
 * The steps (where the mouse goes) come from core/tools/wp41/editor_reference.py, which reads the part .cfg files and the stock craft itself (Python,
 * nothing of kspcore). This program writes what it sees into the dump, and the same script checks it: poses, masses, costs, stages, delta-v, the part
 * list, the crew, the saved files.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_editor.h"
#include "capi_craft.h"

#define KEY_LCTRL 306
#define KEY_LSHIFT 304
#define KEY_DELETE 127
#define KEY_C 99
#define KEY_R 114
#define KEY_X 120
#define KEY_Y 121
#define KEY_Z 122
#define KEY_A 97
#define KEY_D 100
#define KEY_E 101
#define KEY_Q 113
#define KEY_S 115
#define KEY_W 119
#define KEY_1 49
#define KEY_2 50
#define KEY_3 51
#define KEY_4 52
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
/* the button is down in two frames: KSP forgets the last drag only in the second one (Mouse.cs:50-60) */
static void click(void) {
    frame_all(1, NULL, 0, NULL, 0);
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
static const kspcore_editor_part* part_of(uint32_t id) {
    uint32_t i;
    for (i = 0; i < v.editor_part_count; ++i)
        if (v.parts[i].id == id) return &v.parts[i];
    return NULL;
}
/* the n-th part of the ship named `name` */
static uint32_t ship_part(const char* name, int n) {
    uint32_t i;
    look();
    for (i = 0; i < v.editor_part_count; ++i)
        if (strcmp(v.parts[i].name, name) == 0 && (v.parts[i].flags & KSPCORE_EDITOR_PART_IN_SHIP) != 0 && n-- == 0) return v.parts[i].id;
    return 0;
}
static void where(uint32_t id, double out[3]) {
    const kspcore_part_state* s = state_of(id);
    int i;
    CHECK(s != NULL);
    for (i = 0; i < 3; ++i) out[i] = s->position[i];
}

/* ---- the dump the reference checks -------------------------------------------------------------------------------------------------- */

static FILE* out;
static void mark(const char* label) {
    const kspcore_snapshot_view* s;
    const kspcore_staging_view* g;
    uint32_t i;
    look();
    if (v.part_count > 0) { /* the delta-v simulation runs over several frames after a change of the ship */
        eframes(20); /* (a ship without engines never gets a result: VesselDeltaV.cs:872) */
        for (i = 0; i < 100 && !kspcore_view_staging(sim)->delta_v_ready; ++i) eframes(1);
    }
    look();
    s = kspcore_snapshot(sim);
    CHECK(v.editor_part_count == s->part_count);
    fprintf(out, "mark\t%s\n", label);
    fprintf(out, "camera\t%.17g\t%.17g\t%.17g\n", cam_pos[0], cam_pos[1], cam_pos[2]);
    fprintf(out, "view\t%s\t%d\t%u\t%u\t%u\t%u\t%d\t%d\t%u\t%d\t%d\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g\t%d\t%d\n", v.state, v.mode, v.part_count, v.root_id, v.selected_id, v.hovered_id,
            v.held, v.attach_possible, v.attach_parent_id, v.symmetry_count, v.symmetry_method, v.mass, v.mass_dry, v.mass_fuel, v.cost, v.cost_dry, v.cost_fuel, v.undo_level,
            v.undo_count);
    for (i = 0; i < v.editor_part_count; ++i) {
        const kspcore_editor_part* p = &v.parts[i];
        const kspcore_part_state* t = &s->parts[i];
        CHECK(t->id == p->id);
        CHECK(strcmp(kspcore_game_model_name(t->model_id), p->name) == 0);
        fprintf(out, "part\t%u\t%s\t%u\t%u\t%d\t%.9g\t%.9g\t%u\t%d\t%.17g\t%.17g\t%.17g\t%.9g\t%.9g\t%.9g\t%.9g\n", p->id, p->name, p->parent_id, p->flags, p->stage, p->mass, p->cost,
                p->symmetry_count, p->variant, t->position[0], t->position[1], t->position[2], t->rotation[0], t->rotation[1], t->rotation[2], t->rotation[3]);
    }
    g = kspcore_view_staging(sim);
    CHECK(g != NULL);
    for (i = 0; i < g->stage_count; ++i) {
        const kspcore_staging_stage* k = &g->stages[i];
        uint32_t j;
        fprintf(out, "stage\t%d\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.17g\n", k->inverse_stage, k->has_delta_v, k->dv_vac, k->dv_asl, k->twr_vac, k->twr_asl, k->start_mass, k->end_mass,
                k->burn_time);
        for (j = 0; j < k->icon_count; ++j)
            fprintf(out, "icon\t%d\t%u\t%s\t%u\n", k->inverse_stage, g->icons[k->first_icon + j].part_id, g->icons[k->first_icon + j].icon, g->icons[k->first_icon + j].grouped_count);
    }
}

/* ---- the camera and the parts ------------------------------------------------------------------------------------------------------- */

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
static void point_at(const double p[3]) {
    aim(p);
    eframes(3);
}
static void press_icon(const char* part) {
    ecmd(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, part);
    look();
}
static void symmetry(int count, int method) {
    int i;
    look();
    if (v.symmetry_method != method) {
        const int32_t k = KEY_R;
        kspcore_input_frame in;
        frame_all(0, &k, 1, &k, 1);
        /* the method changes when the key goes up (EditorLogic.cs:1151) */
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = SCREEN_W, in.screen_height = SCREEN_H, in.has_focus = 1;
        in.real_time_since_startup = real_time;
        in.keys_up = &k, in.keys_up_count = 1;
        in.mouse_position[0] = mouse[0], in.mouse_position[1] = mouse[1];
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        look();
        CHECK(v.symmetry_method == method);
    }
    for (i = 0; i < 9 && v.symmetry_count != count; ++i) {
        key(KEY_X);
        look();
    }
    CHECK(v.symmetry_count == count);
}
static void angle_snap(int on) {
    look();
    if (v.angle_snap != on) key(KEY_C);
    look();
    CHECK(v.angle_snap == on);
}

#define MAX_STEPS 64
static struct step {
    char kind[16], part[64];
    double p[3], n[3];
    int parent, sym, method, snap;
    uint32_t id;
} steps[MAX_STEPS];
static int n_steps;

static void read_steps(const char* file, const char* craft) {
    char line[512], name[64];
    int in = 0;
    FILE* f = fopen(file, "r");
    CHECK(f != NULL);
    n_steps = 0;
    while (fgets(line, sizeof line, f) != NULL) {
        struct step* s = &steps[n_steps];
        if (sscanf(line, "craft\t%63s", name) == 1) {
            in = strcmp(name, craft) == 0;
            continue;
        }
        if (!in) continue;
        CHECK(n_steps < MAX_STEPS);
        memset(s, 0, sizeof *s);
        if (sscanf(line, "root\t%63s", s->part) == 1) {
            strcpy(s->kind, "root");
        } else {
            CHECK(sscanf(line, "%15s %63s %lf %lf %lf %lf %lf %lf %d %d %d %d", s->kind, s->part, &s->p[0], &s->p[1], &s->p[2], &s->n[0], &s->n[1], &s->n[2], &s->parent, &s->sym,
                         &s->method, &s->snap) == 12);
        }
        ++n_steps;
    }
    fclose(f);
    CHECK(n_steps > 1);
}

/* the held part goes where the step says; the click follows separately */
static void hold(struct step* s) {
    if (strcmp(s->kind, "surface") == 0)
        camera(s->p, s->n[0] * 7.0, s->n[1] * 7.0, s->n[2] * 7.0);
    else
        camera(s->p, 0.0, 0.0, -14.0);
    symmetry(s->sym, s->method);
    angle_snap(s->snap);
    press_icon(s->part);
    CHECK(v.held == 1 && strcmp(part_of(v.selected_id)->name, s->part) == 0);
    s->id = v.selected_id;
    point_at(s->p);
    look();
}
static void build(const char* file, const char* craft) {
    int i;
    read_steps(file, craft);
    angle_snap(0);
    for (i = 0; i < n_steps; ++i) {
        struct step* s = &steps[i];
        if (i == 0) {
            press_icon(s->part);
            eframes(3);
            look();
            CHECK(v.part_count == 1 && v.held == 0);
            s->id = v.root_id;
            continue;
        }
        hold(s);
        if (!(v.attach_possible == 1 && v.attach_parent_id == steps[s->parent].id)) printf("step %d (%s): possible %d, parent %u, wanted %u\n", i, s->part, v.attach_possible, v.attach_parent_id, steps[s->parent].id);
        CHECK(v.attach_possible == 1 && v.attach_parent_id == steps[s->parent].id);
        CHECK(v.attach_mode == (strcmp(s->kind, "surface") == 0 ? 1 : 0));
        click();
        look();
        CHECK(v.held == 0 && part_of(s->id) != NULL && (part_of(s->id)->flags & KSPCORE_EDITOR_PART_IN_SHIP) != 0);
        CHECK(part_of(s->id)->symmetry_count == (uint32_t)(s->sym - 1));
    }
}

/* the camera in front of a point of a part (its origin plus an offset), the mouse on it */
static void look_at_part_from(uint32_t id, double dy, double fx, double fz) {
    double p[3];
    where(id, p);
    p[1] += dy;
    camera(p, fx, 0.0, fz);
    point_at(p);
    look();
}
static void look_at_part(uint32_t id, double dy) { look_at_part_from(id, dy, 0.0, -9.0); }
static void hovers(uint32_t id) {
    if (v.hovered_id != id)
        printf("the mouse is over %u %s, not %u %s\n", v.hovered_id, v.hovered_id != 0 ? part_of(v.hovered_id)->name : "", id, part_of(id) != NULL ? part_of(id)->name : "?");
    CHECK(v.hovered_id == id);
}
static void hold_key_and_click(int32_t k) {
    frame_all(0, &k, 1, &k, 1);
    frame_all(1, &k, 1, NULL, 0);
    frame_all(1, &k, 1, NULL, 0);
    frame_all(0, &k, 1, NULL, 0);
    eframes(3);
    look();
}
static void undo(int n) {
    while (n-- > 0) {
        key_with(KEY_LCTRL, KEY_Z);
        eframes(3);
    }
}
static void redo(int n) {
    while (n-- > 0) {
        key_with(KEY_LCTRL, KEY_Y);
        eframes(3);
    }
}

/* the gizmo's handle for `axis` (or the first visible one) dragged by `d` metres (offset) or along its circle (rotate) */
static void drag_handle(int axis, double d) {
    const kspcore_editor_gizmo_handle* h = NULL;
    double p[3], q[3];
    uint32_t i;
    int k;
    look();
    for (i = 0; i < v.gizmo_handle_count && h == NULL; ++i)
        if (v.gizmo_handles[i].axis == axis && v.gizmo_handles[i].visible) h = &v.gizmo_handles[i];
    CHECK(h != NULL);
    for (k = 0; k < 3; ++k) p[k] = h->position[k], q[k] = h->position[k] + d * h->direction[k];
    point_at(p);
    look();
    frame_all(1, NULL, 0, NULL, 0);
    for (k = 1; k <= 10; ++k) {
        double r[3];
        int j;
        for (j = 0; j < 3; ++j) r[j] = p[j] + (q[j] - p[j]) * k / 10.0;
        aim(r);
        frame_all(1, NULL, 0, NULL, 0);
    }
    frame_all(1, NULL, 0, NULL, 0);
    eframes(3);
}

/* the ring of the rotate gizmo about `axis` (0..2), dragged by about `degrees` */
static void drag_ring(int axis, double degrees) {
    const kspcore_editor_gizmo_handle* h = NULL;
    double c[3], u[3], w[3], n[3], r;
    uint32_t i;
    int k, j;
    look();
    for (i = 0; i < v.gizmo_handle_count && h == NULL; ++i)
        if (v.gizmo_handles[i].axis == axis && v.gizmo_handles[i].visible) h = &v.gizmo_handles[i];
    CHECK(h != NULL);
    r = h->radius;
    for (k = 0; k < 3; ++k) c[k] = h->position[k], n[k] = h->direction[k];
    /* the point of the ring nearest to the camera, and the direction of a positive turn there */
    for (k = 0; k < 3; ++k) u[k] = cam_pos[k] - c[k];
    {
        const double d = u[0] * n[0] + u[1] * n[1] + u[2] * n[2];
        double l;
        for (k = 0; k < 3; ++k) u[k] -= d * n[k];
        l = sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        for (k = 0; k < 3; ++k) u[k] /= l;
    }
    cross_and_norm(n, u, w);
    for (k = 0; k <= 12; ++k) {
        const double t = degrees * k / 12.0 * 3.14159265358979323846 / 180.0;
        double p[3];
        for (j = 0; j < 3; ++j) p[j] = c[j] + r * (cos(t) * u[j] + sin(t) * w[j]);
        if (k == 0) point_at(p);
        aim(p);
        frame_all(1, NULL, 0, NULL, 0);
        if (k == 0) {
            look();
            CHECK(v.gizmo_handles[axis].dragged == 1);
        }
    }
    frame_all(1, NULL, 0, NULL, 0);
    eframes(3);
}

/* a click beside the ship lets go of the selected part */
static void click_away(void) {
    const double p[3] = {-6.0, 20.0, 0.0};
    camera(p, 0.0, 0.0, -9.0);
    point_at(p);
    click();
    look();
    if (v.selected_id != 0) printf("still selected: %u, %s, gizmo %d, hovered %u\n", v.selected_id, v.state, v.gizmo, v.hovered_id);
    CHECK(v.selected_id == 0 && v.gizmo == KSPCORE_EDITOR_GIZMO_NONE);
}

/* the offset, rotate and root tools (keys 2, 3, 4), each step undone again */
static void tools(void) {
    uint32_t id = ship_part("liquidEngine3.v2", 0);
    key(KEY_2);
    look();
    CHECK(v.mode == KSPCORE_EDITOR_MODE_OFFSET && strcmp(v.state, "st_offset_select") == 0);
    look_at_part(id, -0.3);
    hovers(id);
    click();
    look();
    CHECK(strcmp(v.state, "st_offset_tweak") == 0 && v.gizmo == KSPCORE_EDITOR_GIZMO_OFFSET && v.selected_id == id && v.gizmo_handle_count == 6);
    drag_handle(0, 0.25); /* +x */
    mark("offset_engine");
    click_away();
    id = ship_part("basicFin", 0);
    look_at_part(id, 0.1);
    hovers(id);
    click();
    look();
    CHECK(v.selected_id == id);
    drag_handle(2, 0.2); /* +y */
    mark("offset_fins");
    key(KEY_1);
    undo(2);
    mark("offset_undone");

    id = ship_part("basicFin", 0);
    angle_snap(1);
    key(KEY_3);
    look();
    CHECK(v.mode == KSPCORE_EDITOR_MODE_ROTATE && strcmp(v.state, "st_rotate_select") == 0);
    look_at_part(id, 0.1);
    hovers(id);
    click();
    look();
    CHECK(strcmp(v.state, "st_rotate_tweak") == 0 && v.gizmo == KSPCORE_EDITOR_GIZMO_ROTATE && v.gizmo_handle_count == 3);
    camera(cam_pos, 3.0, 2.0, -2.0); /* off the axes: every ring can be grabbed */
    {
        double p[3];
        where(id, p);
        camera(p, 5.0, 4.0, -7.0);
        eframes(2);
    }
    drag_ring(0, 33.0);
    mark("rotate_fins");
    key(KEY_1);
    undo(1);
    mark("rotate_undone");

    key(KEY_4);
    look();
    CHECK(v.mode == KSPCORE_EDITOR_MODE_ROOT);
    id = ship_part("mk1pod.v2", 0);
    look_at_part(id, 0.0);
    hovers(id);
    click(); /* the present root: the tool asks for a new one */
    look();
    CHECK(strcmp(v.state, "st_root_select") == 0 && v.selected_id == id && (part_of(id)->flags & KSPCORE_EDITOR_PART_ROOT_CANDIDATE) == 0);
    id = ship_part("fuelTankSmall", 0);
    CHECK((part_of(id)->flags & KSPCORE_EDITOR_PART_ROOT_CANDIDATE) != 0);
    look_at_part_from(id, 0.3, 6.4, -6.4); /* between two fins */
    hovers(id);
    eframes(40); /* the root tool takes a single click, not the second of a double click (PartSelector.cs:81) */
    click();
    look();
    CHECK(strcmp(v.state, "st_place") == 0 && v.mode == KSPCORE_EDITOR_MODE_PLACE && v.root_id == id && v.held == 1);
    {
        double p[3];
        where(id, p);
        p[0] += 1.0, p[2] += 1.0;
        point_at(p); /* the whole ship hangs at the mouse */
        mark("reroot_in_hand");
        click();
    }
    mark("reroot");
    key(KEY_1);
    undo(1);
    mark("reroot_undone");
    angle_snap(0);
}

/* one part in the hand, away from the ship: every rotation key once, coarse and fine */
static void rotation_keys(void) {
    static const struct { const char* label; int32_t key; int shift; } keys[] = {
        {"rot:pitchUp", KEY_S, 0}, {"rot:pitchDown", KEY_W, 1}, {"rot:yawLeft", KEY_A, 0}, {"rot:yawRight", KEY_D, 1}, {"rot:rollLeft", KEY_Q, 0},
        {"rot:rollRight", KEY_E, 1}, {"rot:reset", KEY_SPACE, 0}};
    const double p[3] = {4.0, 14.0, 0.0};
    size_t i;
    camera(p, 0.0, 0.0, -14.0);
    symmetry(1, 0);
    press_icon("fuelTankSmall");
    point_at(p);
    mark("rot:start");
    CHECK(v.held == 1 && v.attach_possible == 0);
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        if (keys[i].shift)
            key_with(KEY_LSHIFT, keys[i].key);
        else
            key(keys[i].key);
        eframes(2);
        mark(keys[i].label);
    }
    ecmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, NULL);
    eframes(2);
    look();
    CHECK(v.held == 0 && v.part_count == v.editor_part_count);
}

/* ---- the part list ---------------------------------------------------------------------------------------------------------------- */

static void write_names(const kspcore_editor_part_query* q) {
    const kspcore_editor_part_info* p;
    size_t i, n = kspcore_editor_parts(sim, q, &p, NULL);
    for (i = 0; i < n; ++i) fprintf(out, "%s%s", i == 0 ? "" : ",", p[i].name);
    fprintf(out, "\n");
}
static void part_list(void) {
    static const char* const words[] = {"decoupler", "mk1 pod", "fin", "engine liquid", "xyzzy"};
    kspcore_editor_part_query q;
    const kspcore_editor_part_info* p;
    const kspcore_editor_part_resource_info* r;
    size_t i, n;
    int group;
    memset(&q, 0, sizeof q);
    q.struct_size = sizeof q;
    fprintf(out, "mark\tpart_list\n");
    for (group = 0; group < 4; ++group) {
        const kspcore_editor_category* c;
        static kspcore_editor_category copy[64];
        static char names[64][64];
        n = kspcore_editor_categories(sim, group, &c);
        CHECK(n > 0 && n <= 64);
        for (i = 0; i < n; ++i) {
            copy[i] = c[i];
            snprintf(names[i], sizeof names[i], "%s", c[i].name);
            CHECK(c[i].title != NULL && c[i].title[0] != '\0' && c[i].title[0] != '#');
        }
        for (i = 0; i < n; ++i) {
            q.group = group, q.category = copy[i].index, q.search = NULL;
            fprintf(out, "category\t%d\t%d\t%s\t%d\t", group, copy[i].index, names[i], copy[i].part_count);
            write_names(&q);
        }
    }
    q.group = -1;
    for (i = 0; i < sizeof words / sizeof words[0]; ++i) {
        q.search = words[i];
        fprintf(out, "search\t%s\t", words[i]);
        write_names(&q);
    }
    q.search = NULL;
    for (i = KSPCORE_EDITOR_SORT_NAME; i <= KSPCORE_EDITOR_SORT_COST; ++i) {
        q.sort = (int32_t)i;
        fprintf(out, "sorted\t%d\t", (int)i);
        write_names(&q);
    }
    q.sort = KSPCORE_EDITOR_SORT_NAME;
    n = kspcore_editor_parts(sim, &q, &p, &r);
    CHECK(n > 300);
    for (i = 0; i < n; ++i) {
        uint32_t k;
        fprintf(out, "info\t%s\t%s\t%.9g\t%.9g\t%.9g\t%d\t%s\t", p[i].name, p[i].title, p[i].cost, p[i].mass, p[i].mass_dry, p[i].crew_capacity, p[i].tech_required);
        for (k = 0; k < p[i].resource_count; ++k) fprintf(out, "%s%s:%.9g", k == 0 ? "" : ",", r[p[i].first_resource + k].name, r[p[i].first_resource + k].amount);
        fprintf(out, "\n");
    }
}

/* ---- crew, report, stages --------------------------------------------------------------------------------------------------------- */

static void crew(const char* label) {
    const kspcore_editor_seat* s;
    const kspcore_editor_kerbal* k;
    size_t i, n;
    mark(label);
    n = kspcore_editor_crew(sim, &s);
    for (i = 0; i < n; ++i) fprintf(out, "seat\t%s\t%d\t%s\t%s\t%d\n", part_of(s[i].part_id)->name, s[i].seat, s[i].kerbal, s[i].trait, s[i].attached);
    n = kspcore_editor_crew_available(sim, &k);
    for (i = 0; i < n; ++i) fprintf(out, "available\t%s\t%s\n", k[i].name, k[i].trait);
}
static void report(void) {
    const kspcore_editor_concern* c;
    size_t i, n;
    uint32_t k;
    eframes(5);
    look();
    n = kspcore_editor_report(sim, &c);
    for (i = 0; i < n; ++i) {
        fprintf(out, "concern\t%s\t%d\t", c[i].type, c[i].severity);
        for (k = 0; k < c[i].part_count; ++k) fprintf(out, "%s%s", k == 0 ? "" : ",", part_of(c[i].part_ids[k])->name);
        fprintf(out, "\n");
        CHECK(c[i].title[0] != '\0' && c[i].title[0] != '#');
    }
}
static void stage_edits(void) {
    const uint32_t chute = ship_part("parachuteSingle", 0);
    ecmd(KSPCORE_CMD_EDITOR_STAGE_ADD, 0, 0, NULL);
    mark("stage_added");
    ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)chute, 1, NULL);
    mark("stage_moved");
    ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)chute, 0, NULL);
    ecmd(KSPCORE_CMD_EDITOR_STAGE_REMOVE, 1, 0, NULL);
    mark("stage_restored");
}
static int window_has(uint32_t part, const char* name, int kind) {
    static kspcore_part_window_item items[128];
    const size_t n = kspcore_part_window(sim, part, items, 128);
    size_t i;
    CHECK(n <= 128);
    for (i = 0; i < n; ++i)
        if (strcmp(items[i].name, name) == 0) return items[i].kind == kind && items[i].gui_name[0] != '\0' && items[i].gui_name[0] != '#';
    return 0;
}
/* the part window in the editor: values, resources and the button that takes the decoupler out of the staging */
/* a switch or slider of the part window: its value now, or -1 when the player cannot change it */
static double field_value(uint32_t id, const char* name, int kind, int* module) {
    kspcore_part_window_item it[64];
    size_t n = kspcore_part_window(sim, id, it, 64), i;
    for (i = 0; i < n && i < 64; ++i) {
        kspcore_part_field_control c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        if (it[i].kind != KSPCORE_PART_ITEM_FIELD || strcmp(it[i].name, name) != 0) continue;
        if (kspcore_part_field(sim, id, it[i].module_index, name, &c) != 1) continue;
        CHECK(c.kind == kind);
        if (module != NULL) *module = it[i].module_index;
        return c.value;
    }
    return -1.0;
}
static void put_field(uint32_t id, const char* name, double value, int kind, double want) {
    int module = -1;
    CHECK(field_value(id, name, kind, &module) >= 0.0);
    command(KSPCORE_CMD_PART_FIELD, (int)id, module, value, 0.0, name);
    eframes(3);
    CHECK(field_value(id, name, kind, NULL) == want);
}
static void part_window(void) {
    kspcore_part_resource res[8];
    const uint32_t decoupler = ship_part("Decoupler.1", 0), tank = ship_part("fuelTankSmall", 0), engine = ship_part("liquidEngine3.v2", 0);
    CHECK(kspcore_part_resources(sim, tank, res, 8) == 2);
    CHECK(strcmp(res[0].name, "LiquidFuel") == 0 && res[0].amount == 90.0 && res[0].max_amount == 90.0);
    CHECK(strcmp(res[1].name, "Oxidizer") == 0 && res[1].amount == 110.0 && res[1].max_amount == 110.0);
    CHECK(window_has(engine, "thrustPercentage", KSPCORE_PART_ITEM_FIELD));
    put_field(engine, "thrustPercentage", 49.8, KSPCORE_PART_CONTROL_FLOAT_RANGE, 50.0); /* snaps to the step of 0.5 */
    mark("limited");
    put_field(engine, "thrustPercentage", 100.0, KSPCORE_PART_CONTROL_FLOAT_RANGE, 100.0);
    mark("unlimited");
    CHECK(!window_has(decoupler, "ToggleStaging", KSPCORE_PART_ITEM_EVENT));
    CHECK(kspcore_settings_set("ADVANCED_TWEAKABLES", "True") == 1); /* "Advanced Tweakables" of the settings screen */
    CHECK(window_has(decoupler, "ToggleStaging", KSPCORE_PART_ITEM_EVENT));
    command(KSPCORE_CMD_PART_EVENT, (int)decoupler, 0, 0.0, 0.0, "ToggleStaging");
    eframes(3);
    mark("staging_off");
    command(KSPCORE_CMD_PART_EVENT, (int)decoupler, 0, 0.0, 0.0, "ToggleStaging");
    eframes(3);
    mark("staging_on");
    ecmd(KSPCORE_CMD_EDITOR_STAGE_ADD, 0, 0, NULL);
    ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)decoupler, 1, NULL);
    mark("staging_restored");
    CHECK(kspcore_settings_set("ADVANCED_TWEAKABLES", "False") == 1);
}
static void crew_edits(void) {
    const uint32_t pod = ship_part("mk1pod.v2", 0);
    crew("crew_default");
    CHECK(kspcore_editor_crew_action(sim, KSPCORE_EDITOR_CREW_CLEAR) == 1);
    eframes(3);
    crew("crew_cleared");
    report();
    CHECK(kspcore_editor_crew_assign(sim, pod, 0, "Valentina Kerman") == 1);
    eframes(3);
    crew("crew_valentina");
    CHECK(kspcore_editor_crew_action(sim, KSPCORE_EDITOR_CREW_DEFAULT) == 1);
    eframes(3);
    crew("crew_reset");
    report();
}

/* ---- the scenes ------------------------------------------------------------------------------------------------------------------- */

static void turn(const float q[4], const double a[3], double o[3]) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double t0 = 2 * (y * a[2] - z * a[1]), t1 = 2 * (z * a[0] - x * a[2]), t2 = 2 * (x * a[1] - y * a[0]);
    o[0] = a[0] + w * t0 + y * t2 - z * t1, o[1] = a[1] + w * t1 + z * t0 - x * t2, o[2] = a[2] + w * t2 + x * t1 - y * t0;
}
/* a pod on a booster whose real colliders are in the repository; two fins in mirror symmetry, clicked `degrees` around the booster with angle snap */
static void snap_and_mirror(const char* file, double degrees) {
    uint32_t booster;
    int i;
    double d[3], p[3];
    const double local[3] = {sin(degrees * 3.14159265358979323846 / 180.0), 0.0, cos(degrees * 3.14159265358979323846 / 180.0)};
    read_steps(file, "stock");
    press_icon("mk1pod.v2");
    eframes(3);
    look();
    CHECK(v.part_count == 1);
    for (i = 1; i < n_steps && strcmp(steps[i].part, "solidBooster.sm.v2") != 0; ++i) {}
    CHECK(i < n_steps);
    {
        double q[3];
        const double below[3] = {steps[i].p[0], steps[i].p[1] - 15.0, steps[i].p[2]}; /* from the pod; the steps are written for the VAB's spawn point */
        turn(state_of(v.root_id)->rotation, below, d);                                /* new parts lie along +z in the SPH */
        where(v.root_id, q);
        p[0] = q[0] + d[0], p[1] = q[1] + d[1], p[2] = q[2] + d[2];
    }
    camera(p, 14.0, 0.0, 0.0);
    symmetry(1, 1 /* mirror */);
    press_icon("solidBooster.sm.v2");
    point_at(p);
    look();
    CHECK(v.attach_possible == 1 && v.attach_mode == 0);
    click();
    booster = ship_part("solidBooster.sm.v2", 0);
    where(booster, p);
    turn(state_of(booster)->rotation, local, d);
    camera(p, d[0] * 7.0, d[1] * 7.0, d[2] * 7.0);
    angle_snap(1);
    symmetry(2, 1 /* mirror */);
    press_icon("basicFin");
    point_at(p); /* the ray goes to the axis and meets the booster's side on the way */
    look();
    CHECK(v.held == 1 && v.attach_possible == 1 && v.attach_mode == 1 && v.attach_parent_id == booster);
    click();
    eframes(2);
    mark("snap_mirror");
    /* two control surfaces in symmetry on the free side: a switch of one also turns the other's (UI_Control.affectSymCounterparts, UI_Scene.Editor) */
    camera(p, -d[0] * 7.0, -d[1] * 7.0, -d[2] * 7.0);
    press_icon("R8winglet");
    point_at(p);
    look();
    CHECK(v.held == 1 && v.attach_possible == 1 && v.attach_mode == 1 && v.attach_parent_id == booster);
    click();
    eframes(2);
    CHECK(field_value(ship_part("R8winglet", 0), "ignorePitch", KSPCORE_PART_CONTROL_TOGGLE, NULL) == 0.0);
    CHECK(field_value(ship_part("R8winglet", 1), "ignorePitch", KSPCORE_PART_CONTROL_TOGGLE, NULL) == 0.0);
    put_field(ship_part("R8winglet", 0), "ignorePitch", 1.0, KSPCORE_PART_CONTROL_TOGGLE, 1.0);
    CHECK(field_value(ship_part("R8winglet", 1), "ignorePitch", KSPCORE_PART_CONTROL_TOGGLE, NULL) == 1.0);
    angle_snap(0);
}
static void scene(int to) {
    int i;
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frame_all(0, NULL, 0, NULL, 0);
    CHECK(requested_scene() == to);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, to) == 1);
    CHECK(kspcore_game_current_scene(sim) == to);
    frame_all(0, NULL, 0, NULL, 0);
}
static void open_editor(int facility, int startup, const char* craft) {
    n_seen = 0;
    CHECK(kspcore_editor_open(sim, facility, startup, craft) == 1);
    scene(KSPCORE_SCENE_EDITOR);
    eframes(3);
    look();
    CHECK(v.facility == facility);
}
/* the craft files of an earlier run in the same work folder: the editor would restore the last ship and ask before it writes over a file */
static void remove_crafts(const char* saves) {
    static const char* const files[] = {"VAB/Gate Rocket", "VAB/Gate Stock", "VAB/Auto-Saved Ship", "SPH/Auto-Saved Ship"};
    char path[1200];
    size_t i;
    for (i = 0; i < sizeof files / sizeof files[0]; ++i) {
        snprintf(path, sizeof path, "%s/wp41a/Ships/%s.craft", saves, files[i]);
        remove(path);
    }
}
static void save_craft(const char* name, const char* description) {
    ecmd(KSPCORE_CMD_EDITOR_SHIP_NAME, 0, 0, name);
    ecmd(KSPCORE_CMD_EDITOR_DESCRIPTION, 0, 0, description);
    look();
    CHECK(strcmp(v.ship_name, name) == 0 && strcmp(v.ship_description, description) == 0 && v.can_save == 1 && v.unsaved_changes == 1);
    CHECK(kspcore_editor_save(sim, 0) == 1);
    look();
    CHECK(v.unsaved_changes == 0);
}
/* launch, answering the pre-flight checks with "proceed"; the names of the failed ones go into the dump */
static void launch(const char* site) {
    int r, i;
    n_seen = 0;
    r = kspcore_editor_launch(sim, site);
    CHECK(r != 0);
    for (i = 0; i < 20 && requested_scene() < 0; ++i) {
        kspcore_editor_check c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        if (kspcore_editor_check_get(sim, &c) == 1) {
            fprintf(out, "check\t%s\t%s\n", c.type, c.title);
            CHECK(c.proceed != NULL);
            CHECK(kspcore_editor_check_answer(sim, 1) != 0);
        }
        eframes(1);
    }
    scene(KSPCORE_SCENE_FLIGHT);
    frames(10);
}
static void flight_mark(const char* label) {
    const kspcore_vessel_state* a = active();
    const kspcore_staging_view* g = kspcore_view_staging(sim);
    CHECK(a != NULL);
    fprintf(out, "mark\t%s\nflight\t%s\t%u\t%d\t%d\t%u\t%.17g\t%.17g\n", label, a->name, a->part_count, a->situation, g->current_stage, craft_in(snap()),
            a->altitude, snap()->frame.ut);
}

int main(int argc, char** argv) {
    uint32_t id;
    int levels, facility;
    static char craft_file[1024];
    const kspcore_craft_file* crafts;
    size_t n;
    if (argc != 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir steps.tsv dump.tsv stock.craft\n", argv[0]);
        return 2;
    }
    remove_crafts(argv[4]);
    start_game(argc, argv, "wp41a");
    out = fopen(argv[6], "w");
    CHECK(out != NULL);

    open_editor(KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL);
    CHECK(kspcore_editor_can_revert(sim, &facility) == 0);
    CHECK(v.facility == KSPCORE_FACILITY_VAB && v.part_count == 0 && strcmp(v.state, "st_podSelect") == 0);

    build(argv[5], "rocket");
    mark("rocket");

    /* undo to the pod, redo to the rocket (Ctrl+Z, Ctrl+Y) */
    levels = v.undo_count;
    undo(levels - 1);
    mark("undone");
    CHECK(v.can_undo == 0 && v.can_redo == 1);
    redo(levels - 1);
    mark("redone");
    CHECK(v.can_undo == 1 && v.can_redo == 0);

    /* take the engine off, let it go in the air, take it again, throw it away on the part list */
    id = ship_part("liquidEngine3.v2", 0);
    look_at_part(id, -0.3);
    hovers(id);
    click();
    mark("engine_in_hand");
    {
        const double away[3] = {4.0, 13.0, 0.0};
        camera(away, 0.0, 0.0, -14.0);
        point_at(away);
        click();
        mark("engine_loose");
        id = 0;
        look();
        {
            uint32_t i;
            for (i = 0; i < v.editor_part_count; ++i)
                if (v.parts[i].flags & KSPCORE_EDITOR_PART_DETACHED) id = v.parts[i].id;
        }
        CHECK(id != 0);
        look_at_part(id, -0.3);
        hovers(id);
        click();
        look();
        CHECK(v.held == 1 && v.selected_id == id);
        ecmd(KSPCORE_CMD_EDITOR_LIST_CLICK, 0, 0, NULL);
        eframes(2);
        mark("engine_deleted");
    }
    undo(2); /* taking a part off and throwing it away are two steps */
    mark("engine_back");

    /* a copy of the tank and everything below it (Alt + click), deleted with the key */
    id = ship_part("fuelTankSmall", 0);
    look_at_part_from(id, 0.3, 6.4, -6.4); /* between two fins */
    hovers(id);
    hold_key_and_click(KEY_LALT);
    {
        const double away[3] = {4.0, 14.0, 0.0};
        camera(away, 0.0, 0.0, -14.0);
        point_at(away);
    }
    mark("copy_in_hand");
    key(KEY_DELETE);
    eframes(2);
    mark("copy_deleted");

    rotation_keys();
    mark("after_rotation_keys");
    tools();
    stage_edits();
    part_window();
    crew_edits();
    part_list();

    save_craft("Gate Rocket", "built with the mouse");
    snprintf(craft_file, sizeof craft_file, "%s", kspcore_editor_saved_path(sim));
    n = kspcore_editor_crafts(sim, KSPCORE_FACILITY_VAB, &crafts);
    CHECK(n >= 1);
    CHECK(strcmp(crafts[0].name, "Gate Rocket") == 0 && crafts[0].part_count == 9 && crafts[0].stage_count == 3 && crafts[0].compatible == 1 && crafts[0].stock == 0);

    /* a new ship, the rocket from its file again, a second copy of it into the hand and away */
    CHECK(kspcore_editor_new_ship(sim, 0) == 1);
    eframes(3);
    look();
    CHECK(v.part_count == 0 && v.editor_part_count == 0 && strcmp(v.state, "st_podSelect") == 0);
    CHECK(kspcore_editor_load_craft(sim, craft_file, 0) == 1);
    eframes(3);
    mark("loaded");
    CHECK(strcmp(v.ship_name, "Gate Rocket") == 0 && strcmp(v.ship_description, "built with the mouse") == 0);
    CHECK(kspcore_editor_load_craft(sim, craft_file, 1) == 1);
    {
        const double away[3] = {4.0, 14.0, 0.0};
        camera(away, 0.0, 0.0, -14.0);
        point_at(away);
    }
    mark("merged");
    CHECK(v.held == 1);
    key(KEY_DELETE);
    eframes(3);

    /* launch, stage twice, back to the editor */
    fprintf(out, "mark\tlaunch\n");
    launch("LaunchPad");
    flight_mark("pad");
    save("launched");
    frames(100); /* the craft settles on the pad; its physics start late */
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    tap(32); /* space: the engine */
    frames(3);
    flight_mark("engine_on");
    frames(150);
    flight_mark("burning"); /* an upper stage engine: it does not lift the craft off the pad */
    save("burning");
    tap(32); /* the decoupler */
    frames(5);
    flight_mark("decoupled");
    CHECK(kspcore_editor_can_revert(sim, &facility) == 1 && facility == KSPCORE_FACILITY_VAB);
    n_seen = 0;
    CHECK(kspcore_editor_revert(sim) == 1);
    scene(KSPCORE_SCENE_EDITOR);
    eframes(3);
    crew("reverted");
    CHECK(kspcore_editor_can_revert(sim, &facility) == 0);

    /* the stock craft, part by part */
    CHECK(kspcore_editor_new_ship(sim, 1) == 1);
    eframes(3);
    build(argv[5], "stock");
    mark("stock_built");
    ecmd(KSPCORE_CMD_EDITOR_STAGE_ADD, 0, 0, NULL); /* its author put the booster into a stage of its own (sqor = 1 in the file) */
    ecmd(KSPCORE_CMD_EDITOR_STAGE_MOVE_PART, (int)ship_part("solidBooster.sm.v2", 0), 1, NULL);
    mark("stock");
    ecmd(KSPCORE_CMD_EDITOR_SHIP_NAME, 0, 0, "Gate Rocket"); /* another ship's file: the editor asks (EditorLogic.cs:4456) and writes nothing */
    CHECK(kspcore_editor_save(sim, 0) == 2);
    save_craft("Gate Stock", "");
    n_seen = 0;
    CHECK(kspcore_editor_exit(sim, 0) == 1);
    scene(KSPCORE_SCENE_SPACECENTER);
    {
        kspcore_editor_view none;
        memset(&none, 0, sizeof none);
        none.struct_size = sizeof none;
        CHECK(kspcore_editor_get(sim, &none) == 0);
        CHECK(kspcore_snapshot(sim)->part_count == 0);
    }

    /* the other building; the stock file itself, from the runway */
    open_editor(KSPCORE_FACILITY_SPH, KSPCORE_EDITOR_START_BUILDING, NULL);
    CHECK(v.part_count == 0);
    snap_and_mirror(argv[5], 38.0);
    CHECK(kspcore_editor_load_craft(sim, argv[7], 0) == 1);
    eframes(3);
    mark("sph");
    launch("Runway");
    flight_mark("runway");
    n_seen = 0;
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    scene(KSPCORE_SCENE_MAINMENU);
    fprintf(out, "mark\tevents\n");
    {
        const char* e = kspcore_game_scene_events(sim);
        fprintf(out, "events\t");
        for (; *e != '\0'; ++e) fputc(*e == '\n' ? ' ' : *e, out);
        fprintf(out, "\n");
    }

    fclose(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_editor: ok\n");
    return 0;
}
