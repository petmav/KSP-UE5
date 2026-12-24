/*
 * WP-UE-03 ctest capi.camera: pure C consumer of the camera domain (kspcore_camera.h) and the snapshot's camera block
 * (kspcore_frame.h kspcore_camera_state), the way the Unreal shell reads them (ue5/DESIGN.md 1.3, 5.2; WP-UE-09 applies the pose).
 *
 * PhysProf-M2 on the KSC LaunchPad. The flight camera's pose must be present (valid = 1) from the first snapshot on and behave as KSP's
 * camera: it orbits the vessel's centre of mass at the camera distance and looks at it; KSP's own keys and mouse reach it through the
 * input frame (V cycles AUTO -> FREE -> ORBITAL (CHASE on the pad: ORBITAL needs 2 km of radar altitude) -> LOCKED -> AUTO with a screen
 * message each time; the right mouse button orbits by Mouse X * FLT_CAMERA_ORBIT_SENS; the wheel zooms by (1 - wheel)); the camera
 * commands set mode, distance, field of view and angles; MAP_VIEW switches to the map camera (map_valid, scaled units) and back. The
 * numbers checked are KSP's rules (FlightCamera.cs, PlanetariumCamera.cs, GameSettings.cs defaults), not values read back from the port.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path
 */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_light.h"

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                                \
        }                                                              \
    } while (0)

#define KEY_V 118
#define FRAME_DT 0.02

static int frame_no = 0;

static int has_event(const kspcore_snapshot_view* s, int kind) {
    uint32_t i;
    for (i = 0; i < s->event_count; ++i)
        if (s->events[i].kind == kind) return 1;
    return 0;
}

/* one frame with the given keys down (this frame), the right / middle buttons held and the mouse axes */
static const kspcore_snapshot_view* step(kspcore_sim* sim, int key_down, uint32_t buttons, float mouse_x, float mouse_y, float wheel) {
    kspcore_input_frame in;
    kspcore_axis_value axes[3];
    int32_t down[1];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)frame_no * 0.02f;
    if (key_down) {
        down[0] = key_down;
        in.keys_down = down;
        in.keys_down_count = 1;
    }
    in.mouse_buttons_held = buttons;
    axes[0].name = "Mouse X";
    axes[0].value = mouse_x;
    axes[1].name = "Mouse Y";
    axes[1].value = mouse_y;
    axes[2].name = "Mouse ScrollWheel";
    axes[2].value = wheel;
    in.axes = axes;
    in.axis_count = 3;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, FRAME_DT)) {
        printf("kspcore_frame failed at %d: %s\n", frame_no, kspcore_last_error());
        ++failures;
    }
    ++frame_no;
    return kspcore_snapshot(sim);
}

static void command(kspcore_sim* sim, int kind, int i0, int i1, double d0, double d1, const char* text) {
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
}

static kspcore_camera_info info_of(kspcore_sim* sim) {
    kspcore_camera_info ci;
    memset(&ci, 0, sizeof ci);
    ci.struct_size = sizeof ci;
    CHECK(kspcore_camera_get(sim, &ci) == 1);
    CHECK(ci.struct_size == sizeof ci);
    return ci;
}

/* WP-UE-11e, kspcore_light.h: the game state reaches the scene light (the numbers themselves: tests/test_scene_light.cpp) */
static void check_scene_light(kspcore_sim* sim) {
    kspcore_light_config cfg;
    kspcore_scene_light l;
    int k;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    for (k = 0; k < 3; ++k) cfg.vacuum_ambient[k] = 0.06f, cfg.sun_colour[k] = 1.0f;
    cfg.sun_intensity = 0.9f;
    cfg.sun_fade_end = 0.1f;
    cfg.sun_shadow_strength = 0.75f;
    memset(&l, 0, sizeof l);
    l.struct_size = sizeof l;
    CHECK(kspcore_scene_light_get(NULL, &cfg, &l) == 0);
    CHECK(kspcore_scene_light_get(sim, NULL, &l) == 0);
    l.struct_size = sizeof l;
    CHECK(kspcore_scene_light_get(sim, &cfg, &l) == 1);
    CHECK(l.struct_size == sizeof l && l.source == KSPCORE_LIGHT_SOURCE_DYNAMIC);
    /* on the pad: nearly sea level pressure, the ambient close to Kerbin's atmosphericAmbientColor (0.243, 0.251, 0.255) */
    CHECK(l.pressure_fraction > 0.95f && l.pressure_fraction <= 1.0f);
    CHECK(l.ambient[0] > 0.23f && l.ambient[0] < 0.2432f && l.ambient[2] > l.ambient[0]);
    CHECK(l.sun_intensity >= 0.0f && l.sun_intensity <= 0.9f && l.sun_scaled_intensity == 0.9f);
    CHECK(l.sun_local_time >= -1.0f && l.sun_local_time <= 1.0f && l.sun_shadow_strength == 0.75f);
    printf("scene light on the pad: ambient %.4f %.4f %.4f, pressure %.4f, sun %.3f at local time %.3f\n", l.ambient[0], l.ambient[1],
           l.ambient[2], l.pressure_fraction, l.sun_intensity, l.sun_local_time);
    command(sim, KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0, 0.0, NULL);
    step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    CHECK(kspcore_scene_light_get(sim, &cfg, &l) == 1);
    CHECK(l.source == KSPCORE_LIGHT_SOURCE_MAP && l.ambient[0] == 0.06f && l.ambient[2] == 0.06f);
    command(sim, KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0, 0.0, NULL);
    step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
}

static double dist3(const double* a, const double* b) {
    return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/* the camera's forward axis (rotation * (0, 0, 1)) */
static void forward_of(const double* q, double* f) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    f[0] = 2.0 * (x * z + w * y);
    f[1] = 2.0 * (y * z - w * x);
    f[2] = 1.0 - 2.0 * (x * x + y * y);
}

/* the pose checks every flight frame gets: finite, unit rotation, the camera at the pivot's distance looking at it */
static void check_flight_pose(const kspcore_snapshot_view* s, const kspcore_camera_info* ci, double distance_tol) {
    const kspcore_camera_state* c = &s->camera;
    double f[3], to[3], d, n2, look;
    int k;
    CHECK(c->struct_size == sizeof(kspcore_camera_state));
    CHECK(c->valid == 1);
    for (k = 0; k < 3; ++k) CHECK(isfinite(c->position[k]));
    n2 = c->rotation[0] * c->rotation[0] + c->rotation[1] * c->rotation[1] + c->rotation[2] * c->rotation[2] + c->rotation[3] * c->rotation[3];
    CHECK(fabs(n2 - 1.0) < 1e-5);
    d = dist3(c->position, ci->pivot_position);
    CHECK(fabs(d - ci->distance) <= distance_tol * ci->distance + 1e-3);
    forward_of(c->rotation, f);
    for (k = 0; k < 3; ++k) to[k] = (ci->pivot_position[k] - c->position[k]) / d;
    look = f[0] * to[0] + f[1] * to[1] + f[2] * to[2];
    CHECK(look > 0.999); /* no middle-button offset: the camera looks at the pivot */
    CHECK(c->near_clip == 0.21f);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    const kspcore_snapshot_view* s;
    kspcore_camera_info ci, before;
    const kspcore_vessel_state* v = NULL;
    uint32_t i;
    int k, modes_seen[5] = {0, 0, 0, 0, 0};
    const char* names[64];
    size_t n_targets;

    if (argc < 6) {
        printf("usage: capi_camera game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_abi_version() == 2);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);

    /* a sim without a game: the camera call fails with a message; without a flight scene it answers valid = 0 */
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    memset(&ci, 0, sizeof ci);
    ci.struct_size = sizeof ci;
    CHECK(kspcore_camera_get(NULL, &ci) == 0);
    CHECK(strlen(kspcore_last_error()) > 0);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "camera_test") == 1);
    ci = info_of(sim);
    CHECK(ci.valid == 0);
    s = kspcore_snapshot(sim);
    CHECK(s->camera.valid == 0);

    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, FRAME_DT) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    s = kspcore_snapshot(sim);
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) v = &s->vessels[i];
    CHECK(v != NULL);
    if (!v) return 1;

    /* the first snapshot: FlightCamera.Startup ran (AUTO, FoV 60, distance fitted to the craft: >= startDistance 30, the camera at it) */
    ci = info_of(sim);
    CHECK(ci.valid == 1);
    CHECK(ci.camera_manager_mode == KSPCORE_CAMERA_MANAGER_FLIGHT);
    CHECK(ci.mode == KSPCORE_CAMERA_MODE_AUTO && s->camera.mode == KSPCORE_CAMERA_MODE_AUTO);
    CHECK(ci.auto_mode == KSPCORE_CAMERA_MODE_FREE); /* landed (PRELAUNCH on the pad): GetAutoModeForVessel = FREE */
    CHECK(ci.target_mode == KSPCORE_CAMERA_TARGET_VESSEL && ci.target_vessel_id == v->id);
    CHECK(ci.field_of_view == 60.0f && s->camera.field_of_view == 60.0f);
    CHECK(ci.distance >= 30.0f && ci.distance <= 150000.0f);
    CHECK(fabs(ci.pitch - 0.2f) < 1e-6 && fabs(ci.heading - 0.3f) < 1e-6);
    CHECK(dist3(ci.pivot_position, v->com) < 5.0); /* the pivot sits on the vessel's centre of mass */
    check_flight_pose(s, &ci, 1e-5);
    printf("start: distance %.3f m, camera altitude %.1f m, pivot-CoM %.3f m\n", ci.distance, ci.camera_altitude, dist3(ci.pivot_position, v->com));

    /* settle: no input, the pose follows the vessel and keeps looking at the pivot */
    for (k = 0; k < 60; ++k) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    check_flight_pose(s, &ci, 1e-3);
    CHECK(ci.mode == KSPCORE_CAMERA_MODE_AUTO);

    /* the right mouse button orbits: camHdg += Mouse X * FLT_CAMERA_ORBIT_SENS (0.04) per frame */
    before = info_of(sim);
    for (k = 0; k < 10; ++k) s = step(sim, 0, 2u, 5.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    printf("orbit: heading %.4f -> %.4f\n", before.heading, ci.heading);
    CHECK(fabs((ci.heading - before.heading) - 10 * 5.0 * 0.04) < 1e-3);
    /* the wheel zooms in: distance * (1 - wheel) */
    before = ci;
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.1f);
    ci = info_of(sim);
    CHECK(fabs(ci.distance - before.distance * 0.9) < 1e-3 * before.distance);
    for (k = 0; k < 120; ++k) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    check_flight_pose(s, &ci, 1e-3);

    /* V cycles the modes (CameraManager.Update -> FlightCamera.SetNextMode), each change with its screen message */
    {
        const int expect[4] = {KSPCORE_CAMERA_MODE_FREE, KSPCORE_CAMERA_MODE_CHASE, KSPCORE_CAMERA_MODE_LOCKED, KSPCORE_CAMERA_MODE_AUTO};
        for (k = 0; k < 4; ++k) {
            int j;
            s = step(sim, KEY_V, 0, 0.0f, 0.0f, 0.0f);
            CHECK(has_event(s, KSPCORE_EVENT_SCREEN_MESSAGE));
            CHECK(s->camera.mode == expect[k]);
            modes_seen[s->camera.mode] = 1;
            for (j = 0; j < 100; ++j) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f); /* FoRlerp blends to the new frame */
            ci = info_of(sim);
            CHECK(ci.mode == expect[k]);
            check_flight_pose(s, &ci, 1e-2);
            printf("mode %d: frame of reference %d, pitch %.4f heading %.4f distance %.3f\n", ci.mode, ci.frame_of_reference, ci.pitch, ci.heading,
                   ci.distance);
        }
    }
    CHECK(modes_seen[KSPCORE_CAMERA_MODE_FREE] && modes_seen[KSPCORE_CAMERA_MODE_CHASE] && modes_seen[KSPCORE_CAMERA_MODE_LOCKED]);

    /* commands: mode (immediate), distance, field of view, angles */
    command(sim, KSPCORE_CMD_CAMERA_SET_MODE, KSPCORE_CAMERA_MODE_LOCKED, 1, 0.0, 0.0, NULL);
    command(sim, KSPCORE_CMD_CAMERA_SET_DISTANCE, 0, 0, 55.0, 0.0, NULL);
    command(sim, KSPCORE_CMD_CAMERA_SET_FOV, 0, 0, 80.0, 0.0, NULL);
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(ci.mode == KSPCORE_CAMERA_MODE_LOCKED && ci.frame_of_reference == 7 /* SHP_REL */);
    CHECK(fabs(ci.distance - 55.0f) < 1e-3);
    CHECK(s->camera.field_of_view == 80.0f && ci.field_of_view == 80.0f);
    command(sim, KSPCORE_CMD_CAMERA_SET_FOV, 0, 0, 0.0, 0.0, NULL); /* SetDefaultFoV */
    command(sim, KSPCORE_CMD_CAMERA_SET_DISTANCE, 0, 0, 1.0, 0.0, NULL); /* clamped to minDistance 3 */
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(s->camera.field_of_view == 60.0f);
    CHECK(ci.distance == 3.0f);
    command(sim, KSPCORE_CMD_CAMERA_SET_MODE, KSPCORE_CAMERA_MODE_FREE, 1, 0.0, 0.0, NULL);
    command(sim, KSPCORE_CMD_CAMERA_SET_DISTANCE, 0, 0, 40.0, 0.0, NULL);
    command(sim, KSPCORE_CMD_CAMERA_SET_ANGLES, 0, 0, 0.5, -1.0, NULL);
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(ci.mode == KSPCORE_CAMERA_MODE_FREE && ci.frame_of_reference == 0 /* SRF_NORTH */);
    CHECK(fabs(ci.heading - (-1.0f)) < 1e-6 && fabs(ci.pitch - 0.5f) < 1e-6);
    for (k = 0; k < 120; ++k) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    check_flight_pose(s, &ci, 1e-3);

    /* the struct_size rule: an older caller's smaller struct gets only its fields */
    {
        kspcore_camera_info small;
        memset(&small, 0xAB, sizeof small);
        small.struct_size = (uint32_t)offsetof(kspcore_camera_info, distance);
        CHECK(kspcore_camera_get(sim, &small) == 1);
        CHECK(small.struct_size == offsetof(kspcore_camera_info, distance));
        CHECK(small.valid == 1 && small.mode == KSPCORE_CAMERA_MODE_FREE);
        {
            const unsigned char* tail = (const unsigned char*)&small + offsetof(kspcore_camera_info, distance);
            CHECK(tail[0] == 0xAB && tail[1] == 0xAB);
        }
    }

    /* the map: CameraManager.SetCameraMap + PlanetariumCamera.Activate; pose in scaled units; the map objects; back to the flight camera */
    n_targets = kspcore_camera_map_targets(sim, names, 64);
    CHECK(n_targets >= 18); /* 17 bodies and the vessel */
    CHECK(n_targets <= 64 && strcmp(names[0], "Sun") == 0);
    command(sim, KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0, 0.0, NULL);
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(ci.camera_manager_mode == KSPCORE_CAMERA_MANAGER_MAP && ci.map_enabled == 1);
    CHECK(s->camera.valid == 1 && s->camera.map_valid == 1);
    CHECK(ci.map_target_name != NULL && strcmp(ci.map_target_name, v->name) == 0);
    for (k = 0; k < 60; ++k) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    {
        /* the vessel's MapObject sits at its world position / 6000 (relative to Kerbin's scaled position); the map camera is its distance
         * away from it */
        double vessel_scaled[3], d, n2;
        for (k = 0; k < 3; ++k) vessel_scaled[k] = v->root_position[k] / 6000.0;
        d = dist3(s->camera.map_position, vessel_scaled);
        n2 = s->camera.map_rotation[0] * s->camera.map_rotation[0] + s->camera.map_rotation[1] * s->camera.map_rotation[1] +
             s->camera.map_rotation[2] * s->camera.map_rotation[2] + s->camera.map_rotation[3] * s->camera.map_rotation[3];
        printf("map: target %s, distance %.3f (scaled), camera at %.3f from the vessel's scaled position\n", ci.map_target_name, ci.map_distance, d);
        CHECK(fabs(d - ci.map_distance) < 0.01 * ci.map_distance + 0.05);
        CHECK(fabs(n2 - 1.0) < 1e-5);
    }
    before = ci;
    for (k = 0; k < 10; ++k) s = step(sim, 0, 2u, 1.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(fabs((ci.map_heading - before.map_heading) - 10 * 1.0 * 0.5) < 1e-3); /* PlanetariumCamera.orbitSensitivity 0.5 */
    command(sim, KSPCORE_CMD_MAP_SET_TARGET, 0, 0, 0.0, 0.0, "Mun");
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(ci.map_target_name != NULL && strcmp(ci.map_target_name, "Mun") == 0);
    CHECK(ci.map_distance >= 200000.0f / 6000.0f * 2.0f - 1e-3f); /* minRadiusDistance = Radius * InverseScaleFactor * 2 */
    CHECK(has_event(s, KSPCORE_EVENT_SCREEN_MESSAGE));
    command(sim, KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0, 0.0, NULL);
    s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    CHECK(ci.camera_manager_mode == KSPCORE_CAMERA_MANAGER_FLIGHT && ci.map_enabled == 0);
    CHECK(s->camera.valid == 1 && s->camera.map_valid == 0);
    /* MapView.cs:634-636: leaving the map puts the camera at maxDistance and lets it close in on startDistance */
    for (k = 0; k < 120; ++k) s = step(sim, 0, 0, 0.0f, 0.0f, 0.0f);
    ci = info_of(sim);
    check_flight_pose(s, &ci, 1e-3);

    check_scene_light(sim);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%d frames, %s\n", frame_no, failures ? "FAILED" : "all checks passed");
    return failures ? 1 : 0;
}
