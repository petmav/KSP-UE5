/*
 * WP-UE-02 ctest capi.host: what a flyable flight needs of the game host, through the pure-C ABI only, on the stock Kerbal X:
 * staging through the whole stack, the pointer over the UI, the SAS / throttle gauges, the map key, per-stage delta-v against the
 * values of the in-game C5 capture (tests/data/wpue02_kerbal_x_stages.csv), maneuver nodes and the map's conic patches.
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
    frame(sim, KEY_Z, 0, 0.0f); /* full throttle: the initial throttle is 0 (GameSettings.cs:1226), and the stack would fall 5 m onto the pad */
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
 * The stages against the C5 capture (editor VesselDeltaV with the three kerbals of its manifest aboard), value for value: the hosted
 * vessel carries the same three kerbals (Part.FixedUpdate, Part.cs:4165-4190), so no value is adjusted.
 */
static void delta_v(kspcore_sim* sim, const char* csv) {
    const kspcore_staging_view* sv = kspcore_view_staging(sim);
    FILE* f = fopen(csv, "r");
    char line[512];
    int rows = 0;
    CHECK(f != NULL);
    CHECK(sv != NULL && sv->delta_v_ready == 1);
    if (f == NULL || sv == NULL) return;
    while (fgets(line, sizeof line, f) != NULL) {
        int stage;
        unsigned int bits[4];
        unsigned long long burn;
        float v[4];
        double b;
        uint32_t i;
        const kspcore_staging_stage* s = NULL;
        if (line[0] == '#' || sscanf(line, "%d,%x,%x,%x,%x,%llx", &stage, &bits[0], &bits[1], &bits[2], &bits[3], &burn) != 6) continue;
        for (i = 0; i < sv->stage_count; ++i)
            if (sv->stages[i].inverse_stage == stage) s = &sv->stages[i];
        ++rows;
        CHECK(s != NULL && s->has_delta_v == 1);
        if (s == NULL) continue;
        memcpy(v, bits, sizeof v);
        memcpy(&b, &burn, 8);
        printf("  stage %d: dv_vac %.9g (captured %.9g) twr_vac %.9g (%.9g) mass %.9g/%.9g (%.9g/%.9g) burn %.17g (%.17g) actual dv %.9g\n",
               stage, s->dv_vac, v[0], s->twr_vac, v[1], s->start_mass, s->end_mass, v[2], v[3], s->burn_time, b, s->dv_actual);
        CHECK(fabs(s->start_mass - v[2]) < 3e-5); /* float32 sums of up to 73 parts near 128 t */
        CHECK(fabs(s->end_mass - v[3]) < 3e-5);
        CHECK(fabs(s->dv_vac - v[0]) < 1e-5 * v[0]);
        CHECK(fabs(s->twr_vac - v[1]) < 1e-5 * v[1]);
        CHECK(memcmp(&s->burn_time, &b, 8) == 0);
    }
    fclose(f);
    CHECK(rows >= 4);
    printf("delta-v: %d stages, total vac %.17g, actual %.17g\n", rows, sv->total_dv_vac, sv->total_dv_actual);
}

static void print_markers(const kspcore_target_view* tv) {
    uint32_t i;
    for (i = 0; i < tv->marker_count; ++i)
        printf("  target marker %d sep %.3f km [%s | %s | %s | %s]\n", tv->markers[i].kind, tv->markers[i].separation,
               tv->markers[i].header, tv->markers[i].line1, tv->markers[i].line2, tv->markers[i].line3);
}

static int has_marker(const kspcore_target_view* tv, int kind) {
    uint32_t i;
    for (i = 0; i < tv->marker_count; ++i)
        if (tv->markers[i].kind == kind) return 1;
    return 0;
}

/* WP-UE-04c: the burn read-outs and the target markers of the hosted flight (their values are gated by the unit tests; here the
 * wiring: the maneuver node at UT + 600 s with 4,000 m/s of the caller, a second node, a body target, a vessel target) */
static void burn_and_target(kspcore_sim* sim) {
    const kspcore_burn_view* bv;
    const kspcore_target_view* tv;
    const kspcore_maneuver_view* nodes = NULL;
    const kspcore_orbit_view* orbits = NULL;
    uint32_t i, n;
    int mun_line = 0;
    double start_in, node_in;

    bv = kspcore_view_burn(sim);
    CHECK(bv != NULL && bv->valid == 1 && bv->struct_size == sizeof *bv && bv->shown == 1);
    printf("burn: %d%% estimated %.2f s start in %.2f s gauge %.1f/%.1f red %d markers %u [%s] [%s] [%s]\n", bv->burn_before_percent,
           bv->estimated_burn_time, bv->start_burn_in, bv->gauge_value, bv->gauge_max, bv->red_gauge_active, bv->marker_count,
           bv->burn_time_text, bv->node_time_text, bv->start_burn_text);
    CHECK(bv->burn_before_percent == 50 && bv->gauge_max == 4000.0f && bv->gauge_value > 3999.0f && bv->estimated_burn_time > 0.0);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 1);
    node_in = nodes[0].time_to;
    CHECK(fabs(bv->start_burn_in - (node_in - bv->start_burn_time)) < 0.1 && bv->start_burn_time > 0.0);
    CHECK(bv->warp_to_enabled == 1 && bv->dismiss_shown == 1 && bv->accept_shown == 0 && bv->marker_count >= 1);
    start_in = bv->start_burn_in;
    command(sim, KSPCORE_CMD_BURN_PERCENT, -1, 0, 0.0);
    frames(sim, 1);
    bv = kspcore_view_burn(sim);
    CHECK(bv->burn_before_percent == 40 && bv->start_burn_in > start_in - 1.0);
    command(sim, KSPCORE_CMD_BURN_PERCENT, 1, 0, 0.0);
    command(sim, KSPCORE_CMD_BURN_EXTENDED, 1, 0, 0.0);
    frames(sim, 1);
    bv = kspcore_view_burn(sim);
    CHECK(bv->burn_before_percent == 50 && bv->start_burn_shown == 1 && bv->percent_buttons_enabled == 1);
    command(sim, KSPCORE_CMD_BURN_EXTENDED, 0, 0, 0.0);
    /* a second node behind the first: nothing changes while the first is the nearer one */
    command(sim, KSPCORE_CMD_MANEUVER_ADD, 0, 0, kspcore_snapshot(sim)->frame.ut + 2000.0);
    frames(sim, 2);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 2 && kspcore_view_burn(sim)->shown == 1);
    command(sim, KSPCORE_CMD_MANEUVER_REMOVE, 1, 0, 0.0);
    command(sim, KSPCORE_CMD_MANEUVER_SET_DV, 0, 2, 860.0);
    frames(sim, 3);

    /* the Mun as target */
    tv = kspcore_view_target(sim);
    CHECK(tv != NULL && tv->valid == 1 && tv->target_body_id == -1 && tv->marker_count == 0);
    command(sim, KSPCORE_CMD_SET_TARGET_BODY, 2, 0, 0.0);
    frames(sim, 3);
    tv = kspcore_view_target(sim);
    printf("target body %d, %u markers, navball target %d/%d speed mode %u\n", tv->target_body_id, tv->marker_count,
           kspcore_view_navball(sim)->markers[KSPCORE_MARKER_TARGET].active, kspcore_view_navball(sim)->markers[KSPCORE_MARKER_ANTITARGET].active,
           kspcore_view_readouts(sim)->speed_mode);
    print_markers(tv);
    CHECK(tv->target_body_id == 2);
    CHECK(has_marker(tv, KSPCORE_TARGET_ASCENDING_NODE) || has_marker(tv, KSPCORE_TARGET_DESCENDING_NODE));
    n = kspcore_view_orbits(sim, &orbits);
    for (i = 0; i < n; ++i) {
        CHECK(orbits[i].ap_visible == 0 && orbits[i].pe_visible == 0);
        if (orbits[i].body_id == 2) mun_line = orbits[i].line_active && orbits[i].line_opacity == 1.0f && orbits[i].icon_visible;
    }
    CHECK(mun_line);
    command(sim, KSPCORE_CMD_CLEAR_TARGET, 0, 0, 0.0);
    frames(sim, 2);
    CHECK(kspcore_view_target(sim)->target_body_id == -1 && kspcore_view_target(sim)->marker_count == 0);

}

/* WP-UE-04c: a dropped stage that is still loaded as target (right after stage_through), and the vessel type filter on it. The
 * hosted flight gives a vessel made by staging no orbit (semi-major axis 0, obt_velocity 0), so the values of its markers and
 * relative speed are printed, not checked. */
static void vessel_target(kspcore_sim* sim) {
    const kspcore_target_view* tv;
    const kspcore_orbit_view* orbits = NULL;
    const kspcore_snapshot_view* s;
    uint32_t i, n, debris = 0;

    command(sim, KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0);
    frames(sim, 3);
    s = kspcore_snapshot(sim);
    for (i = 0; i < s->vessel_count; ++i) {
        printf("  vessel %d flags %u situation %d alt %.0f\n", s->vessels[i].id, s->vessels[i].flags, s->vessels[i].situation, s->vessels[i].altitude);
        if (s->vessels[i].id != s->frame.active_vessel_id && (s->vessels[i].flags & KSPCORE_VESSEL_LOADED) && s->vessels[i].situation != 1)
            debris = s->vessels[i].id;
    }
    CHECK(debris != 0);
    command(sim, KSPCORE_CMD_SET_TARGET_VESSEL, (int)debris, 0, 0.0);
    frames(sim, 4);
    tv = kspcore_view_target(sim);
    printf("target vessel %d, %u markers, speed mode %u '%s', navball target %d/%d\n", tv->target_vessel_id, tv->marker_count,
           kspcore_view_readouts(sim)->speed_mode, kspcore_view_readouts(sim)->speed_text,
           kspcore_view_navball(sim)->markers[KSPCORE_MARKER_TARGET].active, kspcore_view_navball(sim)->markers[KSPCORE_MARKER_ANTITARGET].active);
    print_markers(tv);
    /* WP-UE-02e: the dropped stage has its own orbit, so the relative speed and the markers are numbers: the separation speed of a
     * stage a moment old is metres per second, not the orbital speed a vessel without an orbit would give */
    CHECK(kspcore_view_readouts(sim)->speed_mode == 2);
    CHECK(atof(kspcore_view_readouts(sim)->speed_text) > 0.0 && atof(kspcore_view_readouts(sim)->speed_text) < 100.0);
    for (i = 0; i < tv->marker_count; ++i) CHECK(tv->markers[i].separation == tv->markers[i].separation && tv->markers[i].separation < 1000.0);
    CHECK(tv->target_vessel_id == (int32_t)debris);
    CHECK(kspcore_view_navball(sim)->markers[KSPCORE_MARKER_TARGET].active || kspcore_view_navball(sim)->markers[KSPCORE_MARKER_ANTITARGET].active);
    command(sim, KSPCORE_CMD_CYCLE_SPEED_MODE, 0, 0, 0.0);
    command(sim, KSPCORE_CMD_CYCLE_SPEED_MODE, 0, 0, 0.0);
    frames(sim, 2);
    printf("speed mode %u '%s' %s\n", kspcore_view_readouts(sim)->speed_mode, kspcore_view_readouts(sim)->speed_title,
           kspcore_view_readouts(sim)->speed_text);
    /* the vessel type filter: the debris leaves the map unless it is the target */
    command(sim, KSPCORE_CMD_CLEAR_TARGET, 0, 0, 0.0);
    frames(sim, 2);
    CHECK(kspcore_view_target(sim)->target_vessel_id == 0 && kspcore_view_target(sim)->marker_count == 0);
    n = kspcore_view_orbits(sim, &orbits);
    for (i = 0; i < n; ++i)
        if (orbits[i].vessel_id == (int32_t)debris) CHECK(orbits[i].icon_visible == 0 && orbits[i].line_active == 0);
    CHECK((kspcore_view_target(sim)->map_filter & KSPCORE_FILTER_DEBRIS) == 0);
    command(sim, KSPCORE_CMD_MAP_FILTER_TOGGLE, KSPCORE_FILTER_DEBRIS, 0, 0.0);
    frames(sim, 2);
    CHECK((kspcore_view_target(sim)->map_filter & KSPCORE_FILTER_DEBRIS) != 0);
    n = kspcore_view_orbits(sim, &orbits);
    for (i = 0; i < n; ++i)
        if (orbits[i].vessel_id == (int32_t)debris) CHECK(orbits[i].icon_visible == 1 && orbits[i].line_active == 0); /* debris line: hover only */
    command(sim, KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0);
    frames(sim, 1);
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
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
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
    vessel_target(sim);

    /* a new game: the roster hands out its first kerbals again, so the pod has a pilot (without one there is no SAS) */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "host_gate_2") == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_snapshot(sim)->vessel_count == 0 && kspcore_snapshot(sim)->part_count == 0); /* WP-UE-02e: the flight ended */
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
    burn_and_target(sim);

    command(sim, KSPCORE_CMD_MANEUVER_REMOVE, 0, 0, 0.0);
    frames(sim, 2);
    CHECK(kspcore_view_maneuvers(sim, &nodes) == 0);
    CHECK(kspcore_view_navball(sim)->maneuver_active == 0);

    /* WP-FIX-23: a save of zero bytes, as a power cut leaves it, is refused by name and the flight stays */
    {
        char path[1024];
        static const char zeros[4096];
        FILE* f;
        CHECK(kspcore_game_save(sim, "host_gate", "cut") == 1);
        CHECK(kspcore_game_quicksave(sim) == 0 || kspcore_game_has_quicksave(sim) == 1);
        snprintf(path, sizeof path, "%s/host_gate/quicksave.sfs", cfg.saves_dir);
        f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f != NULL) {
            fwrite(zeros, 1, sizeof zeros, f);
            fclose(f);
        }
        CHECK(kspcore_game_quickload(sim) == 0);
        printf("quickload of zeros: %s\n", kspcore_last_error());
        CHECK(strstr(kspcore_last_error(), "host_gate/quicksave.sfs holds zero bytes") != NULL);
        CHECK(kspcore_game_load(sim, "host_gate", "quicksave") == 0);
        CHECK(strstr(kspcore_last_error(), "holds zero bytes") != NULL);
        CHECK(kspcore_game_resume_flight(sim, "host_gate", "quicksave") == 0);
        CHECK(strstr(kspcore_last_error(), "holds zero bytes") != NULL);
        frames(sim, 2);
        CHECK(kspcore_view_flight(sim) != NULL);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.host: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
