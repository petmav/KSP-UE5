/*
 * WP-34a ctest capi.interior: a pure C consumer of kspcore_interior.h the way the Unreal shell will use it. Kerbal X on the pad:
 * nothing exists until asked; the interiors of the crewed pod; the IVA camera; a drag on the throttle lever; leaving and closing.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_camera.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_interior.h"

static int failures = 0;
#define CHECK(cond)                                                                     \
    do {                                                                                \
        if (!(cond)) {                                                                  \
            printf("CHECK failed %s:%d: %s (%s)\n", __FILE__, __LINE__, #cond, kspcore_last_error()); \
            ++failures;                                                                 \
        }                                                                               \
    } while (0)

static void run(kspcore_sim* sim, int frames) {
    int i;
    for (i = 0; i < frames; ++i) CHECK(kspcore_frame(sim, 0.02) == 1);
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
    run(sim, 1);
}

static kspcore_interior_state state_of(kspcore_sim* sim) {
    kspcore_interior_state s;
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_interior_get_state(sim, &s) == 1);
    CHECK(s.struct_size == sizeof s);
    return s;
}

/* the value of the lever's output, or 1000 when there is none */
static float lever_angle(kspcore_sim* sim) {
    const kspcore_interior_output* o = NULL;
    size_t i, n = kspcore_interior_outputs_get(sim, &o);
    for (i = 0; i < n; ++i)
        if (o[i].kind == KSPCORE_IVA_OUTPUT_ROTATE_FROM_INITIAL && strcmp(o[i].target, "throttleLever") == 0) return o[i].value;
    return 1000.0f;
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    kspcore_interior_state s;
    kspcore_camera_info ci;
    const kspcore_interior_model* models = NULL;
    const kspcore_interior_mesh* meshes = NULL;
    const kspcore_interior_prop* props = NULL;
    const kspcore_interior_seat* seats = NULL;
    const kspcore_interior_output* outputs = NULL;
    const kspcore_interior_button* buttons = NULL;
    size_t n_models, n_meshes, n_props, n_seats, n_outputs, n_buttons, i, crewed = 0, swapped = 0, boxed = 0;
    char first_kerbal[64];
    int lever = -1;

    if (argc != 6) {
        printf("usage: capi_interior game_root data_dir reduced_model_dir saves_dir craft\n");
        return 2;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_interior_models_get(NULL, &models) == 0 && models == NULL);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "interior_test") == 1);
    CHECK(kspcore_interior_models_get(sim, &models) == 0); /* no flight scene */
    CHECK(strlen(kspcore_last_error()) > 0);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    run(sim, 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    run(sim, 3);

    s = state_of(sim);
    CHECK(s.requested == 0 && s.camera_mode == 0 && s.camera_valid == 0 && s.active_part_id == 0);
    CHECK(kspcore_interior_models_get(sim, &models) == 0);
    CHECK(kspcore_interior_seats_get(sim, &seats) == 0);

    command(sim, KSPCORE_CMD_IVA_OPEN, 0, 0, 0, 0, NULL);
    run(sim, 2);
    s = state_of(sim);
    CHECK(s.requested == 1 && s.camera_mode == 0);
    n_models = kspcore_interior_models_get(sim, &models);
    n_seats = kspcore_interior_seats_get(sim, &seats);
    n_props = kspcore_interior_props_get(sim, &props);
    n_meshes = kspcore_interior_meshes_get(sim, &meshes);
    n_outputs = kspcore_interior_outputs_get(sim, &outputs);
    n_buttons = kspcore_interior_buttons_get(sim, &buttons);
    printf("models %zu seats %zu props %zu meshes %zu outputs %zu buttons %zu\n", n_models, n_seats, n_props, n_meshes, n_outputs,
           n_buttons);
    CHECK(n_models >= 1 && n_seats >= 3 && n_props > 10 && n_meshes > 10 && n_outputs > 0 && n_buttons > 0);
    for (i = 0; i < n_models; ++i) CHECK(models[i].struct_size == sizeof *models && models[i].part_id != 0 && models[i].name[0] != 0);
    for (i = 0; i < n_seats; ++i)
        if (seats[i].crew[0] != 0) {
            ++crewed;
            CHECK(seats[i].spawned == 1);
            CHECK(seats[i].display_name != NULL && seats[i].transform[0] != 0); /* Mk1-3 names no seat */
            printf("seat %s female %d veteran %d suit %d\n", seats[i].crew, seats[i].female, seats[i].veteran, seats[i].suit);
            if (strcmp(seats[i].crew, "Jebediah Kerman") == 0) CHECK(seats[i].female == 0 && seats[i].veteran == 1);
            if (strcmp(seats[i].crew, "Valentina Kerman") == 0) CHECK(seats[i].female == 1);
        }
    CHECK(crewed >= 1);
    for (i = 0; i < n_meshes; ++i) {
        CHECK(meshes[i].url[0] != 0 && meshes[i].textures != NULL);
        if (meshes[i].textures[0] != 0) ++swapped;
    }
    for (i = 0; i < n_buttons; ++i)
        if (buttons[i].has_box) {
            ++boxed;
            CHECK(buttons[i].box_size[0] > 0.0f && buttons[i].box_size[1] > 0.0f && buttons[i].box_size[2] > 0.0f);
        }
    /* model urls resolve as far as the data holds the .mu (the committed mirror need not) */
    {
        const char* file = kspcore_game_model_file(meshes[0].url);
        CHECK(file == NULL || strstr(file, ".mu") != NULL);
        printf("mesh textures %zu, boxes %zu, model file %s\n", swapped, boxed, file != NULL ? "found" : "absent");
    }
    CHECK(kspcore_game_model_file("no/such/model") == NULL);
    /* the InternalCamera prefab's serialized values */
    command(sim, KSPCORE_CMD_IVA_CAMERA_LIMITS, 0, 0, 0, 0, "1.5,1,0.125,0.5,-80,45,80,66");
    for (i = 0; i < n_buttons; ++i)
        if (buttons[i].drags && strcmp(buttons[i].target, "throttleLever") == 0) lever = buttons[i].id;

    command(sim, KSPCORE_CMD_IVA_CAMERA, 0, 0, 0, 0, NULL);
    run(sim, 20);
    s = state_of(sim);
    printf("iva: mode %d kerbal %s part %u fov %.3f pos %.3f %.3f %.3f\n", s.camera_mode, s.kerbal, s.active_part_id, s.camera_fov,
           s.camera_position[0], s.camera_position[1], s.camera_position[2]);
    CHECK(s.camera_mode == 3 && s.camera_valid == 1 && s.active_part_id != 0 && s.kerbal[0] != 0 && s.kerbal_index >= 0);
    CHECK(s.camera_fov > 60.0f && s.camera_fov <= 66.0f && s.near_clip == 0.1f);
    CHECK(fabs(s.camera_rotation[0] * s.camera_rotation[0] + s.camera_rotation[1] * s.camera_rotation[1] +
               s.camera_rotation[2] * s.camera_rotation[2] + s.camera_rotation[3] * s.camera_rotation[3] - 1.0f) < 1e-4f);
    memset(&ci, 0, sizeof ci);
    ci.struct_size = sizeof ci;
    CHECK(kspcore_camera_get(sim, &ci) == 1);
    CHECK(ci.camera_manager_mode == KSPCORE_CAMERA_MANAGER_IVA);
    snprintf(first_kerbal, sizeof first_kerbal, "%s", s.kerbal);

    if (lever >= 0) {
        const float before = lever_angle(sim);
        command(sim, KSPCORE_CMD_IVA_BUTTON, lever, KSPCORE_IVA_BUTTON_DOWN, 0, 0, NULL);
        command(sim, KSPCORE_CMD_IVA_BUTTON, lever, KSPCORE_IVA_BUTTON_DRAG, 5.0, 5.0, NULL);
        command(sim, KSPCORE_CMD_IVA_BUTTON, lever, KSPCORE_IVA_BUTTON_UP, 0, 0, NULL);
        printf("lever %d: %.3f -> %.3f\n", lever, before, lever_angle(sim));
        CHECK(lever_angle(sim) < before); /* angleMin -1, angleMax -90: more throttle turns it negative */
    } else {
        printf("no throttle lever in this interior\n");
    }
    command(sim, KSPCORE_CMD_IVA_BUTTON, 99999999, KSPCORE_IVA_BUTTON_DOWN, 0, 0, NULL); /* ignored */

    if (crewed > 1) {
        command(sim, KSPCORE_CMD_IVA_NEXT, 0, 0, 0, 0, NULL);
        s = state_of(sim);
        CHECK(strcmp(s.kerbal, first_kerbal) != 0);
        command(sim, KSPCORE_CMD_IVA_CAMERA, 0, 0, 0, 0, first_kerbal);
        s = state_of(sim);
        CHECK(strcmp(s.kerbal, first_kerbal) == 0);
    }

    command(sim, KSPCORE_CMD_IVA_EXIT, 0, 0, 0, 0, NULL);
    s = state_of(sim);
    CHECK(s.camera_mode == 0 && s.camera_valid == 0 && s.requested == 1);
    command(sim, KSPCORE_CMD_IVA_CLOSE, 0, 0, 0, 0, NULL);
    s = state_of(sim);
    CHECK(s.requested == 0);
    CHECK(kspcore_interior_models_get(sim, &models) == 0);
    /* a flight ended with the camera inside */
    command(sim, KSPCORE_CMD_IVA_CAMERA, 0, 0, 0, 0, NULL);
    run(sim, 5);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
