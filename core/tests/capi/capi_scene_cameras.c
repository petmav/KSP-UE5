/*
 * WP-47b ctest capi.scene_cameras: pure C consumer of kspcore_scene_camera_* (kspcore_camera.h) in a sandbox game: the space center
 * camera (SpaceCenterCamera2) and the editor cameras (VABCamera, SPHCamera) through the input frame. The numbers checked are the
 * serialized values of the scene files (tools/wp47b/extract_cameras.py) and KSP's rules (VABCamera.cs, SpaceCenterCamera2.cs), not
 * values read back from the port. The shake (in the flight camera) is covered by the unit gate and runs under capi.camera.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_editor.h"

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                                \
        }                                                              \
    } while (0)

#define FRAME_DT 0.02
#define SCENE_SPACECENTER 5

static kspcore_sim* sim;
static int frame_no = 0;

static void step(uint32_t buttons, float mouse_x, float wheel) {
    kspcore_input_frame in;
    kspcore_axis_value axes[2];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)frame_no * 0.02f;
    in.mouse_buttons_held = buttons;
    axes[0].name = "Mouse X";
    axes[0].value = mouse_x;
    axes[1].name = "Mouse ScrollWheel";
    axes[1].value = wheel;
    in.axes = axes;
    in.axis_count = 2;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, FRAME_DT)) {
        printf("kspcore_frame failed at %d: %s\n", frame_no, kspcore_last_error());
        ++failures;
    }
    ++frame_no;
}

static void idle(int n) {
    int i;
    for (i = 0; i < n; ++i) step(0, 0.0f, 0.0f);
}

static kspcore_scene_camera_info camera(void) {
    kspcore_scene_camera_info c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    CHECK(kspcore_scene_camera_get(sim, &c) == 1);
    return c;
}

static double norm3(const double* p) { return sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); }
static double unit_error(const float* q) { return fabs(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1.0); }

static void space_center(void) {
    kspcore_scene_camera_info a, b;
    CHECK(kspcore_game_load_scene(sim, SCENE_SPACECENTER) == 1);
    idle(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
    idle(2);
    a = camera();
    CHECK(a.valid == 0 && a.kind == KSPCORE_SCENE_CAMERA_NONE); /* not asked for yet */
    CHECK(kspcore_scene_camera_enable(sim, 1) == 1);
    idle(2);
    a = camera();
    CHECK(a.valid == 1 && a.kind == KSPCORE_SCENE_CAMERA_SPACE_CENTER);
    CHECK(a.distance == 683.0f && a.heading_degrees == 41.02f && a.pitch_degrees == 30.0f); /* level5 path id 48 */
    CHECK(a.field_of_view == 60.0f && a.near_clip == 0.21f);
    CHECK(unit_error(a.rotation) < 1e-5);
    CHECK(unit_error(a.body_rotation) < 1e-5 && a.mouse_look_locked == 0);
    /* the camera is above the KSC: Kerbin's radius is 600 km, the zoom 683 m at 30 degrees elevation, the parent scale 0.8 */
    CHECK(norm3(a.position) > 600000.0 && norm3(a.position) < 601000.0);
    printf("space center: radius %.3f m, zoom %.1f, elevation %.2f, heading %.2f\n", norm3(a.position), a.distance, a.pitch_degrees,
           a.heading_degrees);
    /* the right mouse button rotates (CameraMouseLook locks after the button went down), the wheel zooms in */
    for (int i = 0; i < 20; ++i) step(2u, 5.0f, 0.0f);
    b = camera();
    CHECK(b.heading_degrees != a.heading_degrees);
    CHECK(b.mouse_look_locked == 0); /* a held right button turns without locking: CAMERA_MOUSE_TOGGLE locks */
    idle(2);
    a = camera();
    step(0, 0.0f, 0.1f);
    b = camera();
    CHECK(b.distance < a.distance && b.distance >= 50.0f);
    /* the zoom stops at zoomMin 50 */
    for (int i = 0; i < 50; ++i) step(0, 0.0f, 1.0f);
    CHECK(camera().distance == 50.0f);
}

static void editor(int facility, int kind, const char* craft) {
    kspcore_scene_camera_info a, b;
    int i;
    CHECK(kspcore_editor_open(sim, facility, craft ? KSPCORE_EDITOR_START_FILE : KSPCORE_EDITOR_START_CLEAN, craft) == 1);
    idle(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    idle(200); /* the cameras lerp to their pose */
    a = camera();
    CHECK(a.valid == 1 && a.kind == kind);
    CHECK(a.near_clip == 0.0f && a.field_of_view == 60.0f && unit_error(a.rotation) < 1e-5);
    CHECK(a.distance > 0.0f && a.distance <= 100.0f);
    CHECK(isfinite(a.position[0]) && isfinite(a.position[1]) && isfinite(a.position[2]));
    printf("editor %d: distance %.3f, pitch %.3f, heading %.3f, position %.3f %.3f %.3f\n", kind, a.distance, a.pitch_degrees, a.heading_degrees,
           a.position[0], a.position[1], a.position[2]);
    /* an empty editor waits for the root part: EditorLogic_rootPartMode locks the camera controls (EditorLogic.cs:1255) */
    for (i = 0; i < 20; ++i) step(craft ? 0u : 2u, 3.0f, 0.0f);
    idle(2);
    if (!craft) {
        CHECK(camera().heading_degrees == a.heading_degrees);
        return;
    }
    /* with a ship the right mouse button orbits */
    for (i = 0; i < 20; ++i) step(2u, 3.0f, 0.0f);
    idle(100);
    b = camera();
    CHECK(b.heading_degrees != a.heading_degrees);
    CHECK(fabs(b.position[0] - a.position[0]) + fabs(b.position[2] - a.position[2]) > 0.5);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    if (argc < 6) {
        printf("usage: capi_scene_cameras game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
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
    CHECK(kspcore_scene_camera_enable(sim, 1) == 0); /* no game */
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "scene_cameras") == 1);

    space_center();
    /* the camera stays asked for across scene loads */
    editor(KSPCORE_FACILITY_VAB, KSPCORE_SCENE_CAMERA_VAB, argv[5]);
    CHECK(kspcore_editor_exit(sim, 1) == 1);
    idle(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
    idle(2);
    CHECK(camera().kind == KSPCORE_SCENE_CAMERA_SPACE_CENTER);
    editor(KSPCORE_FACILITY_SPH, KSPCORE_SCENE_CAMERA_SPH, argv[5]);
    CHECK(kspcore_editor_exit(sim, 1) == 1);
    idle(1);
    CHECK(kspcore_scene_loaded(sim, SCENE_SPACECENTER) == 1);
    editor(KSPCORE_FACILITY_VAB, KSPCORE_SCENE_CAMERA_VAB, NULL);

    CHECK(kspcore_scene_camera_enable(sim, 0) == 1);
    idle(2);
    CHECK(camera().valid == 0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%d frames, %s\n", frame_no, failures ? "FAILED" : "all checks passed");
    return failures ? 1 : 0;
}
