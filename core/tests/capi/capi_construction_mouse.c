/*
 * WP-33d: building with the mouse in EVA construction, through the C ABI alone (kspcore_construction.h).
 *
 *   capi_construction_mouse game_root data_dir reduced_model_dir saves_dir work_dir
 *
 * A craft written here (a Mk1-3 pod with an FL-T400 on top, so that the hatch is near the ground, a Z-100 battery on the pod and a second one on the first) stands on the pad. The engineer
 * climbs out, opens the construction panel and, with the camera and the mouse: is refused the parts KSP refuses, takes the outer battery
 * off, puts it into his pocket, saves and loads, takes it out again and bolts it onto the tank; turns and offsets it; lets it go as a vessel
 * of its own; then the same again in orbit. Part counts, the containers, the screen messages and the centre of mass are checked: the latter
 * against m dp / M, m the battery's 0.005 t (PhysicsSignificance 1: its mass is its parent's, Part.cs:3027), dp the move of its parent and M
 * the sum of the save's part masses, resources and crew.
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_construction.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_eva.h"

#define BATTERY_T 0.005
#define KEY_ESC 27

static double cam_pos[3];
static float cam_rot[4];
static int camera_on;

/* ---- vectors ------------------------------------------------------------------------------------------------------------------- */

static void rotate(const float* q, const double* v, double* out) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = v[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = v[2] + w * t[2] + x * t[1] - y * t[0];
}

static void normalize(double* v) {
    const double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    int i;
    for (i = 0; i < 3; ++i) v[i] /= l;
}

static void cross(const double* a, const double* b, double* o) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

/* Quaternion.LookRotation(forward, up) */
static void look_rotation(const double* forward, const double* up, float* q) {
    double f[3] = {forward[0], forward[1], forward[2]}, r[3], u[3], m[3][3], t, s;
    normalize(f);
    cross(up, f, r);
    normalize(r);
    cross(f, r, u);
    m[0][0] = r[0], m[0][1] = u[0], m[0][2] = f[0];
    m[1][0] = r[1], m[1][1] = u[1], m[1][2] = f[1];
    m[2][0] = r[2], m[2][1] = u[2], m[2][2] = f[2];
    t = m[0][0] + m[1][1] + m[2][2];
    if (t > 0) {
        s = sqrt(t + 1.0) * 2;
        q[3] = (float)(s / 4), q[0] = (float)((m[2][1] - m[1][2]) / s), q[1] = (float)((m[0][2] - m[2][0]) / s), q[2] = (float)((m[1][0] - m[0][1]) / s);
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        s = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q[3] = (float)((m[2][1] - m[1][2]) / s), q[0] = (float)(s / 4), q[1] = (float)((m[0][1] + m[1][0]) / s), q[2] = (float)((m[0][2] + m[2][0]) / s);
    } else if (m[1][1] > m[2][2]) {
        s = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q[3] = (float)((m[0][2] - m[2][0]) / s), q[0] = (float)((m[0][1] + m[1][0]) / s), q[1] = (float)(s / 4), q[2] = (float)((m[1][2] + m[2][1]) / s);
    } else {
        s = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q[3] = (float)((m[1][0] - m[0][1]) / s), q[0] = (float)((m[0][2] + m[2][0]) / s), q[1] = (float)((m[1][2] + m[2][1]) / s), q[2] = (float)(s / 4);
    }
}

/* ---- the mouse ------------------------------------------------------------------------------------------------------------------- */

static void mouse_frame(double x, double y, uint32_t held, uint32_t down, uint32_t up) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.mouse_position[0] = x;
    in.mouse_position[1] = y;
    in.mouse_buttons_held = held;
    in.mouse_buttons_down = down;
    in.mouse_buttons_up = up;
    if (camera_on) CHECK(kspcore_construction_set_camera(sim, cam_pos, cam_rot, 40.0f, 0.0f) == 1);
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
}

static void hover(int n) {
    int i;
    for (i = 0; i < n; ++i) mouse_frame(640, 360, 0, 0, 0);
}

static void click(void) {
    hover(3);
    mouse_frame(640, 360, 1, 1, 0);
    mouse_frame(640, 360, 0, 0, 1);
    hover(3);
}

static const kspcore_construction_view* view(void) {
    static kspcore_construction_view v;
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    CHECK(kspcore_construction_get_view(sim, &v) == 1);
    return &v;
}

/* the camera `back` metres out along `from` (unit, world) from `at`, looking at it */
static void aim(const double* at, const double* from, double back) {
    double up[3], f[3];
    int i;
    for (i = 0; i < 3; ++i) cam_pos[i] = at[i] - view()->origin[i] + from[i] * back, f[i] = -from[i], up[i] = at[i];
    normalize(up); /* away from the body's centre */
    look_rotation(f, up, cam_rot);
    camera_on = 1;
}

/* ---- the ship ---------------------------------------------------------------------------------------------------------------- */

static const kspcore_part_state* part(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    return NULL;
}

/* the k-th part named `name` of the vessel; 0: none */
static uint32_t find_part(int32_t vessel_id, const char* name, int k) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].vessel_id == vessel_id && strcmp(kspcore_game_model_name(s->parts[i].model_id), name) == 0 && k-- == 0) return s->parts[i].id;
    return 0;
}

static int parts_of(int32_t vessel_id) {
    const kspcore_vessel_state* v = vessel(vessel_id);
    CHECK(v != NULL);
    return (int)v->part_count;
}

/* `local` of the pod's frame in the world */
static void in_world(uint32_t pod, const double* local, double* world) {
    const kspcore_part_state* p = part(pod);
    int i;
    CHECK(p != NULL);
    rotate(p->rotation, local, world);
    for (i = 0; i < 3; ++i) world[i] += p->position[i];
}

static void dir_world(uint32_t pod, const double* local, double* world) {
    const kspcore_part_state* p = part(pod);
    CHECK(p != NULL);
    rotate(p->rotation, local, world);
}

static void in_pod(uint32_t pod, const double* world, double* local) {
    const kspcore_part_state* p = part(pod);
    float inv[4];
    double d[3];
    int i;
    CHECK(p != NULL);
    for (i = 0; i < 3; ++i) inv[i] = -p->rotation[i], d[i] = world[i] - p->position[i];
    inv[3] = p->rotation[3];
    rotate(inv, d, local);
}

static void com_in_pod(int32_t ship, uint32_t pod, double* local) { in_pod(pod, vessel(ship)->com, local); }


static void aim_part(uint32_t pod, uint32_t id, const double* from_local, double back) {
    const kspcore_part_state* p = part(id);
    double from[3], at[3];
    int i;
    CHECK(p != NULL);
    for (i = 0; i < 3; ++i) at[i] = p->position[i];
    dir_world(pod, from_local, from);
    normalize(from);
    aim(at, from, back);
}

/* the point `local` of the pod, seen from `from_local` */
static void aim_point(uint32_t pod, const double* local, const double* from_local, double back) {
    double at[3], from[3];
    in_world(pod, local, at);
    dir_world(pod, from_local, from);
    normalize(from);
    aim(at, from, back);
}

/* ---- the save file's mass ------------------------------------------------------------------------------------------------------- */

static double resource_density(const char* name) {
    if (strcmp(name, "LiquidFuel") == 0 || strcmp(name, "Oxidizer") == 0) return 0.005;
    if (strcmp(name, "MonoPropellant") == 0) return 0.004;
    return 0.0; /* ElectricCharge */
}

/* t: the parts, resources and crew of the vessel named `name` in the save */
static double saved_mass(const char* path, const char* name) {
    FILE* f = fopen(path, "rb");
    char line[512], res[64] = "", key[64], value[256];
    int inside = 0;
    double m = 0.0;
    CHECK(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        if (sscanf(line, " %63s = %255[^\r\n]", key, value) != 2) continue;
        if (strcmp(key, "name") == 0 && strncmp(line, "\t\t\tname", 7) == 0) inside = strcmp(value, name) == 0;
        if (!inside) continue;
        if (strcmp(key, "mass") == 0 && strncmp(line, "\t\t\t\tmass", 8) == 0) m += atof(value);
        if (strcmp(key, "modMass") == 0 && strncmp(line, "\t\t\t\tmodMass", 11) == 0) m += atof(value);
        if (strcmp(key, "crew") == 0 && strncmp(line, "\t\t\t\tcrew", 8) == 0) m += 0.045; /* Physics.cfg kerbalCrewMass */
        if (strcmp(key, "name") == 0 && strncmp(line, "\t\t\t\t\tname", 9) == 0) snprintf(res, sizeof res, "%s", value);
        if (strcmp(key, "amount") == 0 && strncmp(line, "\t\t\t\t\tamount", 11) == 0) m += atof(value) * resource_density(res);
    }
    fclose(f);
    return m;
}

/* ---- the craft ------------------------------------------------------------------------------------------------------------------- */

static void write_part(FILE* f, const char* name, int id, const double* pos, const char* rot, const char* extra) {
    fprintf(f, "PART\n{\n\tpart = %s_%d\n\tpartName = Part\n\tpersistentId = %d\n\tpos = %.6f,%.6f,%.6f\n\tattPos = 0,0,0\n\tattPos0 = %.6f,%.6f,%.6f\n", name, id,
            id + 1000, pos[0], pos[1], pos[2], pos[0], pos[1], pos[2]);
    fprintf(f, "\trot = %s\n\tattRot = 0,0,0,1\n\tattRot0 = %s\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = -1\n\tsqor = -1\n\tsepI = -1\n", rot, rot);
    fprintf(f, "%s}\n", extra);
}

static void write_craft(const char* path) {
    const double pod[3] = {0, 5, 0}, tank[3] = {0, 5 + 1.19319 + 0.9125, 0}, near_[3] = {1.45, 5.0, 0}, far_[3] = {2.05, 5.0, 0};
    const char* out = "0,0.7071068,0,0.7071068"; /* the battery's -z (its surface node) into the pod */
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Builder\nversion = 1.12.5\ntype = VAB\nsize = 3,5,3\n");
    write_part(f, "mk1-3pod", 100, pod, "0,0,0,1", "\tlink = fuelTank_101\n\tlink = batteryPack_102\n\tattN = top,fuelTank_101\n");
    write_part(f, "fuelTank", 101, tank, "0,0,0,1", "\tattm = 0\n\tattN = bottom,mk1-3pod_100\n");
    write_part(f, "batteryPack", 102, near_, out, "\tattm = 1\n\tsrfN = srfAttach,mk1-3pod_100\n\tlink = batteryPack_103\n");
    write_part(f, "batteryPack", 103, far_, out, "\tattm = 1\n\tsrfN = srfAttach,batteryPack_102\n");
    fclose(f);
}

/* ---- the scenes -------------------------------------------------------------------------------------------------------------- */

static void launch(const char* craft) {
    int i;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    frames(5);
    CHECK(kspcore_editor_load_craft(sim, craft, 0) == 1);
    frames(10);
    n_seen = 0;
    CHECK(kspcore_editor_launch(sim, "LaunchPad") != 0);
    for (i = 0; i < 20 && requested_scene() < 0; ++i) {
        kspcore_editor_check c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        if (kspcore_editor_check_get(sim, &c) == 1) CHECK(kspcore_editor_check_answer(sim, 1) == 1);
        frames(1);
    }
    enter_flight();
    frames(120);
}

/* holds `key` until the kerbal's state is `state` */
static void until(const char* state, int32_t key, uint32_t kerbal, int limit) {
    kspcore_eva_state eva;
    int i;
    for (i = 0;; ++i) {
        memset(&eva, 0, sizeof eva);
        eva.struct_size = sizeof eva;
        CHECK(kspcore_eva_get_state(sim, kerbal, &eva) == 1);
        if (strcmp(eva.fsm_state, state) == 0) return;
        if (i >= limit) break;
        frame_keys(key != 0 ? &key : NULL, key != 0 ? 1 : 0);
    }
    printf("kerbal in %s, wanted %s\n", eva.fsm_state, state);
    CHECK(0);
}

/* the engineer climbs out and lets go (no quicksave on a ladder) */
static uint32_t eva_engineer(uint32_t pod, int landed) {
    kspcore_eva_crew_member m[8];
    const size_t n = kspcore_eva_crew(sim, pod, m, 8);
    size_t i;
    uint32_t kerbal;
    for (i = 0; i < n; ++i)
        if (strcmp(m[i].name, "Bill Kerman") == 0) break;
    CHECK(i < n);
    kerbal = kspcore_eva_start(sim, pod, (int)i, KSPCORE_EVA_ANY_HATCH);
    CHECK(kerbal != 0);
    for (i = 0; i < 300 && snap()->frame.active_vessel_id != (int32_t)kerbal; ++i) frames(1);
    CHECK(snap()->frame.active_vessel_id == (int32_t)kerbal);
    frames(150);
    if (landed) {
        tap(32);
        until("Idle (Grounded)", 0, kerbal, 2000);
    } else {
        tap(32);
        until("Idle (Floating)", 0, kerbal, 600);
    }
    return kerbal;
}

static uint32_t kerbal_self(void) {
    kspcore_inventory_container c[16];
    const size_t n = kspcore_inventory_containers(sim, c, 16);
    size_t i;
    for (i = 0; i < n && i < 16; ++i)
        if ((c[i].flags & KSPCORE_INVENTORY_KERBAL) != 0 && c[i].kerbal[0] == '\0') return c[i].part_id;
    CHECK(0);
    return 0;
}

static int pocket_battery(uint32_t self) {
    kspcore_inventory_slot s[8];
    const size_t n = kspcore_inventory_slots(sim, self, "", s, 8);
    size_t i;
    for (i = 0; i < n && i < 8; ++i)
        if (strcmp(s[i].part_name, "batteryPack") == 0) return (int)i;
    return -1;
}

static int sound(const char* clip) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SOUND_CUE && strcmp(seen[i].text, clip) == 0) return 1;
    return 0;
}

/* KSP's message of `key`, whatever it names */
static int said(const char* key) {
    const char* text = kspcore_game_localize(key, NULL);
    const char* hole;
    size_t head;
    int i;
    CHECK(text != NULL && text[0] != '#');
    hole = strstr(text, "<<");
    head = hole != NULL ? (size_t)(hole - text) : strlen(text);
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strncmp(seen[i].text, text, head) == 0 && (head > 0 || strstr(seen[i].text, hole + 5) != NULL)) return 1;
    return 0;
}

/* the pockets (40 L; the parachute and the jetpack are in them) go into the pod: the battery alone takes 35 L */
static void empty_pockets(uint32_t self, uint32_t pod) {
    int i, j;
    for (i = 0; i < 2; ++i) {
        kspcore_inventory_slot s[8];
        const size_t n = kspcore_inventory_slots(sim, self, "", s, 8);
        int done = 0;
        if ((size_t)i >= n || s[i].part_name == NULL || s[i].part_name[0] == '\0') continue;
        CHECK(kspcore_inventory_pick(sim, self, "", i, 0) == 1);
        for (j = 0; j < 8 && !done; ++j) {
            const int r = kspcore_inventory_put(sim, pod, "", j, 0);
            printf("pocket %d into pod %d: %d reason %d\n", i, j, r, kspcore_inventory_reason(sim));
            done = r == 1;
        }
        CHECK(done);
    }
}

/* the battery leaves or joins the mass of the part at `parent_local`: the centre of mass moves by m (p - c) / M */
static void check_com(const char* tag, const double* before, const double* after, const double* from, const double* to, double total) {
    double want[3], err = 0.0, size = 0.0;
    int i;
    for (i = 0; i < 3; ++i) {
        want[i] = BATTERY_T * (to[i] - from[i]) / total;
        err += (after[i] - before[i] - want[i]) * (after[i] - before[i] - want[i]);
        size += want[i] * want[i];
    }
    err = sqrt(err), size = sqrt(size);
    printf("%s: com moved %.6f,%.6f,%.6f, expected %.6f,%.6f,%.6f (M %.4f t)\n", tag, after[0] - before[0], after[1] - before[1], after[2] - before[2], want[0], want[1],
           want[2], total);
    CHECK(err < 0.15 * size + 5e-5);
}

static void quiet(int32_t ship) {
    double a[3], b[3];
    uint32_t pod = find_part(ship, "mk1-3pod", 0);
    com_in_pod(ship, pod, a);
    frames(100);
    com_in_pod(ship, pod, b);
    CHECK(dist3(a, b) < 0.002);
}

/* take the outer battery off, pocket it, bolt it onto the tank; returns the new battery's id */
static uint32_t move_battery(const char* tag, int32_t ship, uint32_t* pod_id, int save_between) {
    uint32_t pod = *pod_id, tank = find_part(ship, "fuelTank", 0), inner = find_part(ship, "batteryPack", 0), outer = find_part(ship, "batteryPack", 1), self, held;
    const double side[3] = {0, 0, -1}, plus_x[3] = {1, 0, 0};
    double com0[3], com1[3], com2[3], total, pod_local[3] = {0, 0, 0}, tank_local[3], inner_local[3], outer_local[3];
    int before, slot, i;
    const kspcore_construction_view* v;
    char path[1200], name[128];
    const int orbit = strcmp(tag, "orbit") == 0;

    CHECK(pod && tank && inner && outer);
    in_pod(pod, part(tank)->position, tank_local);
    in_pod(pod, part(inner)->position, inner_local);
    in_pod(pod, part(outer)->position, outer_local);
    snprintf(name, sizeof name, "%s", vessel(ship)->name);
    empty_pockets(kerbal_self(), pod);
    hover(20);
    CHECK(kspcore_game_quicksave(sim) == 1);
    snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save_folder);
    total = saved_mass(path, name);
    CHECK(total > 4.0 && total < 7.0);
    printf("%s: %d parts, %.4f t\n", tag, parts_of(ship), total);

    /* refusals: the root says nothing; a part with a part on it, a part over the weight limit (not in orbit: nothing weighs there) */
    n_seen = 0;
    before = parts_of(ship);
    aim_part(pod, pod, side, 3.0);
    click();
    CHECK(view()->held == 0 && parts_of(ship) == before);
    aim_part(pod, inner, side, 1.5);
    hover(3);
    if (view()->hovered_id != inner) printf("hovered %u; pod %u tank %u inner %u outer %u\n", view()->hovered_id, pod, tank, inner, outer);
    CHECK(view()->hovered_id == inner);
    click();
    CHECK(view()->held == 0 && parts_of(ship) == before && said("#autoLOC_6006096"));
    if (!orbit) {
        aim_part(pod, tank, side, 3.0);
        click();
        CHECK(view()->held == 0 && parts_of(ship) == before && said("#autoLOC_8012062"));
    }

    /* off the ship */
    com_in_pod(ship, pod, com0);
    n_seen = 0;
    aim_part(pod, outer, side, 1.5);
    click();
    v = view();
    CHECK(v->held == 1 && strcmp(v->held_part_name, "batteryPack") == 0 && v->held_id == 0 && v->held_mass > 0.0049f && v->held_mass < 0.0051f && v->too_heavy == 0);
    CHECK(parts_of(ship) == before - 1 && part(outer) == NULL && sound("partGrabClip"));
    hover(10);
    com_in_pod(ship, pod, com1);
    check_com("detach", com0, com1, pod_local, com0, total); /* physicsless on a physicsless part: the mass was the pod's */

    /* into the pocket */
    self = kerbal_self();
    slot = -1;
    for (i = 0; i < 2 && slot < 0; ++i) {
        const int r = kspcore_inventory_put(sim, self, "", i, 0);
        printf("put %d: %d reason %d\n", i, r, kspcore_inventory_reason(sim));
        if (r == 1) slot = i;
    }
    CHECK(slot >= 0 && pocket_battery(self) == slot);
    hover(5);
    CHECK(view()->held == 0);

    if (save_between) {
        CHECK(kspcore_game_quicksave(sim) == 1);
        CHECK(kspcore_game_quickload(sim) == 1);
        frames(2);
        camera_on = 0;
        enter_flight();
        frames(120);
        pod = find_part(ship, "mk1-3pod", 0);
        CHECK(pod != 0 && parts_of(ship) == before - 1);
        self = kerbal_self();
        CHECK(pocket_battery(self) == slot);
        CHECK(kspcore_construction_open(sim, 1) == 1);
        frames(5);
        tank = find_part(ship, "fuelTank", 0);
    }
    *pod_id = pod;
    com_in_pod(ship, pod, com1);

    /* out of the pocket and onto the tank: against empty space it is no attachment */
    CHECK(kspcore_inventory_pick(sim, self, "", slot, 0) == 1);
    hover(3);
    v = view();
    CHECK(v->held == 1 && pocket_battery(self) == -1);
    {
        const double empty[3] = {3.0, -1.4, 0};
        aim_point(pod, empty, side, 3.0);
        hover(5);
        v = view();
        CHECK(v->attach == 0 && v->valid == 1 && v->attach_parent_id == 0);
    }
    {
        /* the tank's side */
        double surface[3] = {0.625, 0, 0};
        surface[1] = tank_local[1];
        aim_point(pod, surface, plus_x, 2.0);
    }
    hover(5);
    v = view();
    printf("%s: over the tank held %u valid %u attach %u parent %u (tank %u) mode %d\n", tag, v->held, v->valid, v->attach, v->attach_parent_id, tank, v->attach_mode);
    CHECK(v->attach == 1 && v->valid == 1 && v->attach_parent_id == tank && v->attach_mode == 1);
    n_seen = 0;
    click();
    CHECK(view()->held == 0 && sound("attachClip"));
    CHECK(parts_of(ship) == before);
    held = find_part(ship, "batteryPack", 1);
    CHECK(held != 0);
    hover(100);
    CHECK(part(held) != NULL);
    com_in_pod(ship, pod, com2);
    {
        double at[3];
        in_pod(pod, part(held)->position, at);
        printf("%s: battery now at %.3f,%.3f,%.3f of the pod (was %.3f,%.3f,%.3f)\n", tag, at[0], at[1], at[2], outer_local[0], outer_local[1], outer_local[2]);
        CHECK(fabs(sqrt(at[0] * at[0] + at[2] * at[2]) - 0.625) < 0.25 && fabs(at[1] - tank_local[1]) < 0.3);
    }
    check_com("attach", com1, com2, com1, tank_local, total);
    quiet(ship);
    return held;
}

int main(int argc, char** argv) {
    char craft[1200], fake[64] = "-";
    char* args[6];
    int32_t ship, i;
    uint32_t pod, kerbal, battery;
    const double side[3] = {0, 0, -1}, plus_x[3] = {1, 0, 0};

    if (argc < 6) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir work_dir\n", argv[0]);
        return 2;
    }
    for (i = 0; i < 5; ++i) args[i] = argv[i];
    args[5] = fake;
    extraction_root = argv[3]; /* the stand-in kerbal prefab data (core/tools/wp32b) */
    start_game(6, args, "wp33d");
    snprintf(craft, sizeof craft, "%s/builder.craft", argv[5]);
    write_craft(craft);
    launch(craft);
    ship = snap()->frame.active_vessel_id;
    pod = find_part(ship, "mk1-3pod", 0);
    CHECK(pod != 0 && parts_of(ship) == 4);

    /* not on foot: no panel */
    CHECK(kspcore_construction_open(sim, 1) == 0);
    kerbal = eva_engineer(pod, 1);
    (void)kerbal;
    CHECK(kspcore_construction_open(sim, 1) == 1);
    frames(5);
    CHECK(view()->open == 1);

    battery = move_battery("pad", ship, &pod, 1);

    /* rotate and offset the part just bolted on */
    CHECK(kspcore_construction_set_mode(sim, 2) == 1);
    aim_part(pod, battery, plus_x, 1.5);
    click();
    {
        const kspcore_construction_view* v = view();
        float before[4], q_dot;
        double at0[3], at1[3];
        int h = -1, f;
        CHECK(v->mode == 2 && v->selected_id == battery && v->gizmo == KSPCORE_EDITOR_GIZMO_ROTATE && v->gizmo_handle_count == 3);
        memcpy(before, part(battery)->rotation, sizeof before);
        /* the ring the camera looks along is a circle on the screen: drag a point of it a quarter round */
        {
            const double radius_px = 0.12 * 1.5 / (1.5 * tan(20.0 * 3.14159265358979323846 / 180.0)) * 360.0;
            double along[3], best = 0.0;
            const double r = radius_px * 0.70710678;
            const double px[4] = {640 + r, 640 - r, 640 - r, 640 + r}, py[4] = {360 + r, 360 + r, 360 - r, 360 - r};
            int ring = 0;
            dir_world(pod, plus_x, along);
            for (f = 0; f < 3; ++f) {
                const float* d = v->gizmo_handles[f].direction;
                const double a = fabs(d[0] * along[0] + d[1] * along[1] + d[2] * along[2]);
                if (a > best) best = a, ring = f;
            }
            CHECK(best > 0.9);
            for (h = 0; h < 4; ++h) {
                mouse_frame(px[h], py[h], 0, 0, 0);
                if (view()->gizmo_handles[ring].hovered) break;
            }
            CHECK(h < 4);
            mouse_frame(px[h], py[h], 1, 1, 0);
            mouse_frame(px[(h + 1) % 4], py[(h + 1) % 4], 1, 0, 0);
            mouse_frame(px[(h + 1) % 4], py[(h + 1) % 4], 0, 0, 1);
        }
        hover(20);
        q_dot = fabsf(before[0] * part(battery)->rotation[0] + before[1] * part(battery)->rotation[1] + before[2] * part(battery)->rotation[2] +
                      before[3] * part(battery)->rotation[3]);
        printf("rotate: |q.q'| = %.4f\n", q_dot);
        CHECK(q_dot < 0.99f);

        CHECK(kspcore_construction_set_mode(sim, 1) == 1);
        hover(5);
        v = view();
        CHECK(v->gizmo == KSPCORE_EDITOR_GIZMO_OFFSET && v->gizmo_handle_count == 6);
        for (f = 0; f < 3; ++f) at0[f] = part(battery)->position[f];
        {
            /* the first arrow head the camera can see that is not at its centre */
            double hx = 0, hy = 0, x, y;
            h = -1;
            for (y = 180; y <= 540 && h < 0; y += 8)
                for (x = 400; x <= 880 && h < 0; x += 8) {
                    mouse_frame(x, y, 0, 0, 0);
                    v = view();
                    for (f = 0; f < 6; ++f)
                        if (v->gizmo_handles[f].hovered && (fabs(x - 640) > 30 || fabs(y - 360) > 30)) h = f, hx = x, hy = y;
                }
            CHECK(h >= 0);
            mouse_frame(hx, hy, 1, 1, 0);
            mouse_frame(hx + (hx - 640) * 0.5, hy + (hy - 360) * 0.5, 1, 0, 0);
            mouse_frame(hx + (hx - 640) * 0.5, hy + (hy - 360) * 0.5, 0, 0, 1);
        }
        hover(20);
        for (f = 0; f < 3; ++f) at1[f] = part(battery)->position[f];
        {
            double a[3], b[3];
            in_pod(pod, at0, a);
            in_pod(pod, at1, b);
            printf("offset: moved %.3f m\n", dist3(a, b));
            CHECK(dist3(a, b) > 0.02 && dist3(a, b) < 1.0);
        }
    }
    CHECK(kspcore_construction_set_mode(sim, 0) == 1);
    hover(20);
    CHECK(view()->gizmo == 0 && view()->selected_id == 0 && parts_of(ship) == 4);
    quiet(ship);
    CHECK(kspcore_game_quicksave(sim) == 1);
    CHECK(kspcore_game_quickload(sim) == 1);
    frames(2);
    camera_on = 0;
    enter_flight();
    frames(120);
    pod = find_part(ship, "mk1-3pod", 0);
    CHECK(pod != 0 && parts_of(ship) == 4);

    /* off again and let go beside the ship: a vessel of its own */
    CHECK(kspcore_construction_open(sim, 1) == 1);
    frames(5);
    battery = find_part(ship, "batteryPack", 1);
    aim_part(pod, battery, plus_x, 1.5);
    click();
    CHECK(view()->held == 1 && parts_of(ship) == 3);
    {
        const double beside[3] = {2.5, -1.0, -0.5};
        const uint32_t vessels = snap()->vessel_count;
        aim_point(pod, beside, side, 2.5);
        hover(5);
        CHECK(view()->valid == 1 && view()->attach == 0);
        click();
        hover(30);
        CHECK(view()->held == 0 && snap()->vessel_count == vessels + 1);
    }
    CHECK(kspcore_construction_open(sim, 0) == 1);
    frames(5);
    CHECK(view()->open == 0);

    /* in orbit: the same ship from the pad's save */
    snprintf(craft, sizeof craft, "%s/builder2.craft", argv[5]);
    write_craft(craft);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "wp33d_orbit") == 1);
    save_folder = "wp33d_orbit";
    camera_on = 0;
    launch(craft);
    ship = snap()->frame.active_vessel_id;
    {
        const char* text = NULL;
        CHECK(kspcore_console_execute(sim, "/setorbit Kerbin 800000 0 0 0 0 0 force", &text) == KSPCORE_CONSOLE_OK);
    }
    frames(200);
    CHECK((active()->situation & 32) != 0);
    pod = find_part(ship, "mk1-3pod", 0);
    kerbal = eva_engineer(pod, 0);
    CHECK(kspcore_construction_open(sim, 1) == 1);
    frames(5);
    battery = move_battery("orbit", ship, &pod, 0);
    CHECK((vessel(ship)->situation & 32) != 0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_construction_mouse: done\n");
    return 0;
}
