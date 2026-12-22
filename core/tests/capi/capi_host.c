/*
 * WP-UE-02 ctest capi.host: what a flyable flight needs of the game host, through the pure-C ABI only, on the stock Kerbal X:
 * staging through the whole stack, the pointer over the UI, the SAS / throttle gauges, the map key, per-stage delta-v against the
 * values derived from the in-game C5 capture (tests/data/wpue02_kerbal_x_stages.csv), maneuver nodes and the map's conic patches.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_view.h"

static int failures = 0;
#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                               \
        }                                                             \
    } while (0)

/* UnityEngine.KeyCode */
#define KEY_SPACE 32
#define KEY_M 109
#define KEY_T 116
#define KEY_X 120
#define KEY_Z 122

static int frame_no = 0;

static void frame(kspcore_sim* sim, int key, int hover, float wheel) {
    kspcore_input_frame in;
    kspcore_axis_value axis;
    int32_t down[1];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.mouse_position[0] = 640.0;
    in.mouse_position[1] = 360.0;
    in.has_focus = 1;
    in.ui_hover_lock = hover;
    in.real_time_since_startup = (float)++frame_no * 0.02f;
    if (key) {
        down[0] = key;
        in.keys_down = down;
        in.keys_down_count = 1;
    }
    if (wheel != 0.0f) {
        axis.name = "Mouse ScrollWheel";
        axis.value = wheel;
        in.axes = &axis;
        in.axis_count = 1;
        in.mouse_wheel = wheel;
    }
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, 0.02)) {
        printf("kspcore_frame failed: %s\n", kspcore_last_error());
        ++failures;
    }
}

static void frames(kspcore_sim* sim, int n) {
    while (n-- > 0) frame(sim, 0, 0, 0.0f);
}

static void command(kspcore_sim* sim, int kind, int i0, int i1, double d0) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.i1 = i1;
    c.d0 = d0;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
}

static void launch(kspcore_sim* sim, const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
}

/* distance of the flight camera from the active vessel */
static double camera_distance(kspcore_sim* sim) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == s->frame.active_vessel_id) {
            const double dx = s->camera.position[0] - s->vessels[i].com[0], dy = s->camera.position[1] - s->vessels[i].com[1],
                         dz = s->camera.position[2] - s->vessels[i].com[2];
            return sqrt(dx * dx + dy * dy + dz * dz);
        }
    return -1.0;
}

/* The first map view from the LaunchPad (MapView.cs:296-304): distance PlanetariumCamera.startDistance (30), heading
 * -(ship longitude + 90) degrees, pitch 0.5; the settled camera is outside the dominant body. The ship longitude is taken from the
 * snapshot: the vessel's position in the body's axes, CelestialBody.GetLongitude. */
static void first_map_pose(kspcore_sim* sim) {
    const kspcore_snapshot_view* s;
    kspcore_camera_info cam;
    double q[4], v[3] = {0, 0, 0}, t[3], local[3], radius = 0.0, rot_len, lon, heading, turn;
    uint32_t i;
    frames(sim, 60);
    s = kspcore_snapshot(sim);
    memset(&cam, 0, sizeof cam);
    cam.struct_size = sizeof cam;
    CHECK(kspcore_camera_get(sim, &cam) == 1);
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == s->frame.active_vessel_id) memcpy(v, s->vessels[i].com, sizeof v);
    for (i = 0; i < s->body_count; ++i)
        if (s->bodies[i].id == s->frame.dominant_body_id) {
            memcpy(q, s->bodies[i].rotation, sizeof q);
            radius = s->bodies[i].radius;
        }
    CHECK(radius > 0.0);
    if (radius <= 0.0) return;
    /* local = conjugate(q) * v */
    q[0] = -q[0];
    q[1] = -q[1];
    q[2] = -q[2];
    t[0] = 2.0 * (q[1] * v[2] - q[2] * v[1]);
    t[1] = 2.0 * (q[2] * v[0] - q[0] * v[2]);
    t[2] = 2.0 * (q[0] * v[1] - q[1] * v[0]);
    local[0] = v[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]);
    local[1] = v[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]);
    local[2] = v[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0]);
    lon = atan2(local[2], local[0]) * 180.0 / 3.14159265358979323846;
    heading = -(lon + 90.0) * 3.14159265358979323846 / 180.0;
    turn = remainder(cam.map_heading - heading, 2.0 * 3.14159265358979323846);
    rot_len = sqrt(s->camera.map_position[0] * s->camera.map_position[0] + s->camera.map_position[1] * s->camera.map_position[1] +
                   s->camera.map_position[2] * s->camera.map_position[2]);
    printf("map: longitude %.4f, distance %.9g, heading %.9g (expected %.9g), pitch %.9g, camera %.3f scaled units from the centre (radius %.3f)\n",
           lon, cam.map_distance, cam.map_heading, heading, cam.map_pitch, rot_len, radius / 6000.0);
    CHECK(rot_len > radius / 6000.0);
    CHECK(cam.map_distance == 30.0f);
    CHECK(fabs(turn) < 1e-4);
    CHECK(cam.map_pitch == 0.5f);
}

static uint32_t active_parts(kspcore_sim* sim) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == s->frame.active_vessel_id) return s->vessels[i].part_count;
    return 0;
}

/* the whole stack, one press per stage; a second press inside StagingCooldownTimer is refused */
static void stage_through(kspcore_sim* sim) {
    const kspcore_staging_view* sv;
    int start, expected;
    uint32_t parts0, stage_count0;
    frames(sim, 60);
    sv = kspcore_view_staging(sim);
    CHECK(sv != NULL && sv->valid == 1);
    start = sv->current_stage;
    stage_count0 = sv->stage_count;
    parts0 = active_parts(sim);
    printf("staging: current stage %d, %u stages, %u parts\n", start, stage_count0, parts0);
    CHECK(start >= 5 && stage_count0 >= 5 && parts0 == 73);
    frame(sim, KEY_Z, 0, 0.0f); /* full throttle: at the initial half throttle the stack settles back onto the pad and breaks up */
    for (expected = start - 1; expected >= 0; --expected) {
        const uint32_t before = active_parts(sim);
        frame(sim, KEY_SPACE, 0, 0.0f);
        sv = kspcore_view_staging(sim);
        CHECK(sv->current_stage == expected);
        if (expected > 0) {
            frame(sim, KEY_SPACE, 0, 0.0f);
            CHECK(kspcore_view_staging(sim)->current_stage == expected);
        }
        frames(sim, 60);
        sv = kspcore_view_staging(sim);
        printf("  stage %d: %u stages in the stack, parts %u -> %u\n", expected, sv->stage_count, before, active_parts(sim));
        CHECK(sv->current_stage == expected);
    }
    sv = kspcore_view_staging(sim);
    CHECK(sv->stage_count < stage_count0); /* the stack was re-sorted: the emptied stages are gone */
    CHECK(active_parts(sim) < parts0 / 2);
}

/*
 * The stages against the C5 capture (editor VesselDeltaV). A hosted vessel's parts do not carry their crew's mass (Part.FixedUpdate,
 * Part.cs:4175, is not ported: see STATUS.md), so every mass is short by exactly the three kerbals the capture's manifest has. Burn
 * time does not depend on it (exact); masses, vacuum TWR and vacuum delta-v follow from the capture's values and that offset.
 */
static void delta_v(kspcore_sim* sim, const char* csv) {
    const kspcore_staging_view* sv = kspcore_view_staging(sim);
    FILE* f = fopen(csv, "r");
    char line[512];
    int rows = 0;
    double crew = 0.0;
    CHECK(f != NULL);
    CHECK(sv != NULL && sv->delta_v_ready == 1);
    if (f == NULL || sv == NULL) return;
    while (fgets(line, sizeof line, f) != NULL) {
        int stage;
        unsigned int dv, twr, m0, m1;
        unsigned long long burn;
        float v[4];
        double b, m0f, m1f, dv_expected, twr_expected;
        uint32_t i;
        const kspcore_staging_stage* s = NULL;
        if (sscanf(line, "crew,%lf", &crew) == 1) continue;
        if (line[0] == '#' || sscanf(line, "%d,%x,%x,%x,%x,%llx", &stage, &dv, &twr, &m0, &m1, &burn) != 6) continue;
        for (i = 0; i < sv->stage_count; ++i)
            if (sv->stages[i].inverse_stage == stage) s = &sv->stages[i];
        ++rows;
        CHECK(s != NULL && s->has_delta_v == 1);
        if (s == NULL) continue;
        memcpy(&v[0], &dv, 4);
        memcpy(&v[1], &twr, 4);
        memcpy(&v[2], &m0, 4);
        memcpy(&v[3], &m1, 4);
        memcpy(&b, &burn, 8);
        m0f = v[2] - crew;
        m1f = v[3] - crew;
        dv_expected = v[0] * log(m0f / m1f) / log((double)v[2] / v[3]);
        twr_expected = v[1] * v[2] / m0f;
        printf("  stage %d: dv_vac %.9g (expected %.9g) twr_vac %.9g (%.9g) mass %.9g/%.9g (%.9g/%.9g) burn %.17g (%.17g) actual dv %.9g\n",
               stage, s->dv_vac, dv_expected, s->twr_vac, twr_expected, s->start_mass, s->end_mass, m0f, m1f, s->burn_time, b, s->dv_actual);
        CHECK(crew > 0.0);
        CHECK(fabs(s->start_mass - m0f) < 3e-5); /* float32 sums of up to 73 parts near 128 t */
        CHECK(fabs(s->end_mass - m1f) < 3e-5);
        CHECK(fabs(s->dv_vac - dv_expected) < 1e-5 * dv_expected);
        CHECK(fabs(s->twr_vac - twr_expected) < 1e-5 * twr_expected);
        CHECK(memcmp(&s->burn_time, &b, 8) == 0);
    }
    fclose(f);
    CHECK(rows >= 4);
    printf("delta-v: %d stages, total vac %.17g, actual %.17g\n", rows, sv->total_dv_vac, sv->total_dv_actual);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    const kspcore_flight_view* fv;
    const kspcore_patch_view* patches = NULL;
    const kspcore_maneuver_view* nodes = NULL;
    double d0, d1;
    uint32_t n, i;
    int k, escape = 0;

    if (argc < 7) {
        printf("usage: capi_host game_root data_dir reduced_model_dir saves_dir craft stages_csv\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_view_flight(NULL) == NULL);
    CHECK(kspcore_view_patches(NULL, &patches) == 0 && patches == NULL);
    CHECK(kspcore_view_maneuvers(NULL, &nodes) == 0 && nodes == NULL);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "host_gate") == 1);

    launch(sim, argv[5]);
    stage_through(sim);

    /* a new game: the roster hands out its first kerbals again, so the pod has a pilot (without one there is no SAS) */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "host_gate_2") == 1);
    launch(sim, argv[5]);
    frames(sim, 100);
    fv = kspcore_view_flight(sim);
    CHECK(fv != NULL && fv->valid == 1 && fv->struct_size == sizeof *fv);
    CHECK(fv->sas_enabled == 0 && fv->sas_ui_visible == 0);
    delta_v(sim, argv[6]);

    /* the pointer over a UI panel: keys reach the vessel, the wheel does not reach the camera */
    frame(sim, KEY_Z, 1, 0.0f);
    frames(sim, 2);
    CHECK(kspcore_view_flight(sim)->throttle == 1.0f);
    frame(sim, KEY_X, 1, 0.0f);
    frames(sim, 2);
    CHECK(kspcore_view_flight(sim)->throttle == 0.0f);
    d0 = camera_distance(sim);
    for (k = 0; k < 5; ++k) frame(sim, 0, 1, 0.1f);
    frames(sim, 20);
    d1 = camera_distance(sim);
    CHECK(fabs(d1 - d0) < 0.05);
    for (k = 0; k < 5; ++k) frame(sim, 0, 0, 0.1f);
    frames(sim, 20);
    printf("camera distance %.3f, hovered wheel %.3f, wheel %.3f\n", d0, d1, camera_distance(sim));
    CHECK(fabs(camera_distance(sim) - d1) > 1.0);

    /* SAS */
    frame(sim, KEY_T, 0, 0.0f);
    frames(sim, 2);
    fv = kspcore_view_flight(sim);
    printf("sas: ui %d shown %x usable %x lit %x mode %d\n", fv->sas_ui_visible, fv->sas_shown, fv->sas_usable, fv->sas_lit, fv->sas_mode);
    CHECK(fv->sas_enabled == 1 && fv->sas_ui_visible == 1 && (fv->sas_usable & 1u) != 0 && (fv->sas_lit & 1u) != 0);
    CHECK((fv->sas_usable & (1u << 9)) == 0); /* no maneuver node */

    /* the map key (MapView.Update) and the command */
    frame(sim, KEY_M, 0, 0.0f);
    CHECK(kspcore_snapshot(sim)->camera.map_valid == 1);
    first_map_pose(sim);
    CHECK(kspcore_view_patches(sim, &patches) == 0); /* landed: PatchedConicRenderer draws nothing */
    frame(sim, KEY_M, 0, 0.0f);
    CHECK(kspcore_snapshot(sim)->camera.map_valid == 0);
    command(sim, KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0);
    frames(sim, 1);
    CHECK(kspcore_snapshot(sim)->camera.map_valid == 1);
    command(sim, KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0);
    frames(sim, 1);
    CHECK(kspcore_snapshot(sim)->camera.map_valid == 0);

    /* up and away, then the map's conics and a maneuver node that leaves Kerbin */
    frame(sim, KEY_Z, 0, 0.0f);
    frame(sim, KEY_SPACE, 0, 0.0f);
    frames(sim, 500);
    fv = kspcore_view_flight(sim);
    printf("climb: g %.3f, delta-v actual %.3f\n", fv->g_force, kspcore_view_staging(sim)->total_dv_actual);
    CHECK(fv->g_force > 1.0);
    command(sim, KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0);
    frames(sim, 2);
    n = kspcore_view_patches(sim, &patches);
    CHECK(n >= 1 && patches[0].flight_plan == 0 && patches[0].index == 0 && patches[0].point_count == 48 && patches[0].reference_body_id == 1);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 0);
    command(sim, KSPCORE_CMD_MANEUVER_ADD, 0, 0, kspcore_snapshot(sim)->frame.ut + 600.0);
    frames(sim, 1);
    command(sim, KSPCORE_CMD_MANEUVER_SET_DV, 0, 2, 4000.0);
    frames(sim, 3);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 1 && nodes[0].delta_v[2] == 4000.0 && nodes[0].time_to > 500.0);
    CHECK(kspcore_view_navball(sim)->maneuver_active == 1 && kspcore_view_navball(sim)->maneuver_dv_remaining > 1000.0);
    CHECK((kspcore_view_flight(sim)->sas_usable & (1u << 9)) != 0 || (kspcore_view_flight(sim)->sas_shown & (1u << 9)) == 0);
    n = kspcore_view_patches(sim, &patches);
    for (i = 0; i < n; ++i) {
        printf("  patch %d%s body %d transitions %d -> %d next %d nodes %x relativity %d [%s]\n", patches[i].index, patches[i].flight_plan ? " (plan)" : "",
               patches[i].reference_body_id, patches[i].start_transition, patches[i].end_transition, patches[i].next_body_id,
               patches[i].nodes_visible, patches[i].relativity, patches[i].end_caption);
        if (patches[i].end_transition == 3) escape = (patches[i].nodes_visible & KSPCORE_PATCH_NODE_END) != 0 && patches[i].next_body_id == 0;
    }
    CHECK(escape); /* the SOI marker of the planned escape, into the Sun's sphere */
    command(sim, KSPCORE_CMD_MANEUVER_REMOVE, 0, 0, 0.0);
    frames(sim, 2);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 0);
    CHECK(kspcore_view_navball(sim)->maneuver_active == 0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.host: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
