/*
 * WP-FIX-20 ctest capi.model_thrust: engines and RCS push where the transforms of their models are, in a hosted flight.
 *
 * SYNTHETIC models (written here at run time, no game data) for two stock parts: the "Spark" (liquidEngineMini.v2), with one thrustTransform at
 * another place than the real one of core/data/engine_thrust_transforms.json: the model of the install wins, the table is for parts without a readable one; and the RCS block RCSBlock.v2 with a pair of nozzles under each of its variants' objects. The craft is a probe core, a monopropellant
 * tank, a fuel tank and the engine in one stack with the RCS block on the fuel tank; all nozzles are placed on the axis of the stack, so nothing turns.
 *
 *   coast     the save of an orbit, 1 s without a key: where the ship is then
 *   engine    the same save, full throttle: it is further along its nose by a t^2 / 2 with a = maxThrust / mass
 *   RCS       H pushes it along its nose, N back, each with the one nozzle of the shown variant ("Angled"): the nozzle under "Orthogonal", which the variant hides, gives nothing
 *   delta-v   the staging stack's vacuum delta-v is the rocket equation's
 *   bare      WP-FIX-21: the same ship with an engine (liquidEngine3.v2) whose model has no thrustTransform: it burns its fuel and does not move the ship, as in KSP
 *             (ModuleEngines.cs:1552 goes over an empty list), and the log names the part in one warning, once
 *
 * Masses, thrusts and Isp are the parts' cfgs'.
 *
 *   capi_model_thrust <game_root> <data_dir> <work dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"

static int bare_warnings;
static void on_log(int level, const char* message, void* user) {
    (void)level, (void)user;
    if (strstr(message, "[PartTransforms]") != NULL && strstr(message, "liquidEngine3.v2") != NULL) {
        printf("log: %s\n", message);
        ++bare_warnings;
        CHECK(strstr(message, "'thrustTransform'") != NULL);
    }
}

#define KEY_H 104 /* translate forward */
#define KEY_N 110 /* translate back */
#define KEY_R 114 /* RCS */
#define KEY_Z 122 /* full throttle */

/* probeCoreOcto_v2.cfg:20, RCSFuelTankR10.cfg:20,34, fuelTankT200.cfg:24,37-45, liquidEngine48-7S_v2.cfg, rcsBlockRV-105.cfg:18; the resources' densities 0.005 and
 * 0.004 (ResourcesGeneric.cfg) */
#define DRY_MASS (0.1 + 0.02 + 0.125 + 0.13 + 0.04)
#define FUEL_MASS (0.005 * (90.0 + 110.0))
#define MONO_MASS (0.004 * 20.0)
#define ENGINE_THRUST 20.0
#define ENGINE_ISP 320.0
#define RCS_THRUST 1.0

/* ---- the models ------------------------------------------------------------------------------------------------------------------------ */

static void turned(const char* name, double x, double y, double z, double qx, double qy, double qz, double qw) {
    str(name);
    vec(x, y, z);
    f32(qx), f32(qy), f32(qz), f32(qw);
    vec(1.0, 1.0, 1.0);
}
static void begin_model(const char* path, const char* root) {
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore thrust test");
    node(root, 0.0, 0.0, 0.0);
}

#define HALF_SQRT 0.70710678118654752
/* where the RCS block sits on the tank, and its nozzles in its model's axes: on the stack's axis. The model is drawn 1.25 times as large (rcsBlockRV-105.cfg gives no
 * rescaleFactor: Part.cs:525) */
#define BLOCK_X 0.7
#define NOZZLE_X (-BLOCK_X / 1.25)

static void nozzle(double push) { /* a nozzle pushes along its -Y (ModuleRCS.cs:321, :357): turned over to push along +Y */
    child_begin();
    turned("RCSthruster", NOZZLE_X, 0.0, 0.0, push > 0.0 ? 1.0 : 0.0, 0.0, 0.0, push > 0.0 ? 0.0 : 1.0);
    child_end();
}

static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/engine.mu", dir);
    begin_model(path, "engine");
    child_begin();
    node("body", 0.0, 0.1, 0.0); /* a parent with a place of its own: the chain is composed */
    child_begin();
    turned("thrustTransform", 0.0, -0.5, 0.0, HALF_SQRT, 0.0, 0.0, HALF_SQRT); /* its +Z is the part's -Y: the exhaust goes down (ModuleEngines.cs, thrust along -forward) */
    child_end();
    child_end();
    fclose(mu);
    snprintf(path, sizeof path, "%s/bare.mu", dir);
    begin_model(path, "engine");
    child_begin();
    node("body", 0.0, 0.1, 0.0);
    child_end();
    fclose(mu);
    snprintf(path, sizeof path, "%s/rcs.mu", dir);
    begin_model(path, "block");
    child_begin();
    node("Angled", 0.0, 0.0, 0.0); /* the cfg's base variant shows this object and hides "Orthogonal" */
    nozzle(1.0);
    nozzle(-1.0);
    child_end();
    child_begin();
    node("Orthogonal", 0.0, 0.0, 0.0);
    nozzle(1.0);
    nozzle(-1.0);
    child_end();
    fclose(mu);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"liquidEngineMini.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Engine/liquidEngine48-7S_v2/SparkV2.mu\"}, \"reduced\": {\"file\": \"engine.mu\"}},"
               " \"RCSBlock.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/rcsBlockRV-105_v2/rcsBlock105.mu\"}, \"reduced\": {\"file\": \"rcs.mu\"}},"
               " \"liquidEngine3.v2\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Engine/liquidEngineLV-909_v2/TerrierV2.mu\"}, \"reduced\": {\"file\": \"bare.mu\"}}}}\n");
    fclose(f);
}

static void write_craft(const char* path, const char* engine) {
    char id[64], text[256];
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Tug\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 2,3,2\n");
    craft_part(f, "probeCoreOcto.v2_100", 0.0, 3.0, -1, "\tlink = rcsTankMini_101\n\tattN = bottom,rcsTankMini_101_0|-0.1870818|0\n", "");
    craft_part(f, "rcsTankMini_101", 0.0, 2.6254182, -1,
               "\tlink = fuelTankSmall_102\n\tattN = top,probeCoreOcto.v2_100_0|0.1875|0\n\tattN = bottom,fuelTankSmall_102_0|-0.1875|0\n", "");
    snprintf(id, sizeof id, "%s_103", engine);
    snprintf(text, sizeof text, "\tlink = %s\n\tlink = RCSBlock.v2_104\n\tattN = top,rcsTankMini_101_0|0.55525|0\n\tattN = bottom,%s_0|-0.55525|0\n", id, id);
    craft_part(f, "fuelTankSmall_102", 0.0, 1.8826682, -1, text, "");
    craft_part(f, id, 0.0, 1.3274182, 0, "\tattN = top,fuelTankSmall_102_0|0|0\n", "");
    craft_part(f, "RCSBlock.v2_104", BLOCK_X, 1.8826682, -1, "\tsrfN = srfAttach,fuelTankSmall_102\n", "");
    fclose(f);
}

/* ---- a second of flight ------------------------------------------------------------------------------------------------------------------ */

#define FRAMES 50

typedef struct place {
    double at[3], nose[3];
    double gee;
} place;

static void hold(int32_t key, int n, double* gee) {
    int i;
    for (i = 0; i < n; ++i) {
        kspcore_input_frame in;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_held = &key;
        in.keys_held_count = key != 0;
        in.keys_down = &key;
        in.keys_down_count = key != 0 && i == 0;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        collect();
        if (i == n / 2) *gee = kspcore_view_flight(sim)->g_force;
    }
}

/* the orbit's save, then `key` held for a second */
static place second(int engine, int rcs, int32_t key) {
    const kspcore_vessel_state* v;
    double x, y, z, w;
    place p;
    fly("orbit", -1);
    frames(20);
    if (engine) tap(KEY_SPACE);
    else frames(2);
    if (rcs) tap(KEY_R);
    else frames(2);
    hold(key, FRAMES, &p.gee);
    v = active();
    memcpy(p.at, v->com, sizeof p.at);
    x = v->root_rotation[0], y = v->root_rotation[1], z = v->root_rotation[2], w = v->root_rotation[3];
    p.nose[0] = 2.0 * (x * y - w * z), p.nose[1] = 1.0 - 2.0 * (x * x + z * z), p.nose[2] = 2.0 * (y * z + w * x);
    return p;
}

/* how far `p` is from `coast` along the nose; the rest must be small */
static double ahead(const char* what, const place* coast, const place* p, double want) {
    const double d[3] = {p->at[0] - coast->at[0], p->at[1] - coast->at[1], p->at[2] - coast->at[2]};
    const double along = d[0] * p->nose[0] + d[1] * p->nose[1] + d[2] * p->nose[2];
    const double side = sqrt(fmax(0.0, d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - along * along));
    printf("%-10s %8.4f m along the nose, %.4f m aside, %.4f g; from the cfgs %.4f m\n", what, along, side, p->gee, want);
    CHECK(side < 0.02 * fabs(along) + 0.002);
    return along;
}

int main(int argc, char** argv) {
    char craft[1024], models[1024];
    char* args[6];
    const double mass = DRY_MASS + FUEL_MASS + MONO_MASS, t = FRAMES * 0.02;
    place coast, p;
    kspcore_confignode* root;
    double want, got;
    int i;
    CHECK(argc >= 5);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    write_models(models);
    snprintf(craft, sizeof craft, "%s/tug.craft", argv[3]);
    write_craft(craft, "liquidEngineMini.v2");
    for (i = 0; i < 6; ++i) args[i] = i < argc ? argv[i] : NULL;
    args[3] = models;
    start_game(6, args, "thrust");
    make_orbit_save(craft);

    /* ---- the staging stack: Tsiolkovsky with the engine's Isp */
    fly("orbit", -1);
    for (i = 0; i < 400 && !(kspcore_view_staging(sim) != NULL && kspcore_view_staging(sim)->delta_v_ready); ++i) frames(1);
    want = ENGINE_ISP * 9.80665 * log(mass / (mass - FUEL_MASS));
    got = kspcore_view_staging(sim)->total_dv_vac;
    printf("%d parts; delta-v %.1f m/s, the rocket equation %.1f m/s\n", (int)active()->part_count, got, want);
    CHECK(active()->part_count == 5);
    CHECK(fabs(got - want) < 0.01 * want);

    coast = second(0, 0, 0);

    p = second(1, 0, KEY_Z);
    want = 0.5 * ENGINE_THRUST / mass * t * t;
    got = ahead("engine", &coast, &p, want);
    CHECK(fabs(got - want) < 0.05 * want);

    want = 0.5 * RCS_THRUST / mass * t * t;
    p = second(0, 1, KEY_H);
    got = ahead("H", &coast, &p, want);
    CHECK(fabs(got - want) < 0.05 * want);
    p = second(0, 1, KEY_N);
    got = ahead("N", &coast, &p, -want);
    CHECK(fabs(got + want) < 0.05 * want);

    /* ---- an engine whose model has no thrust transform */
    write_craft(craft, "liquidEngine3.v2");
    kspcore_set_log_callback(on_log, NULL);
    make_orbit_save(craft);
    coast = second(0, 0, 0);
    p = second(1, 0, KEY_Z);
    got = sqrt(pow(p.at[0] - coast.at[0], 2) + pow(p.at[1] - coast.at[1], 2) + pow(p.at[2] - coast.at[2], 2));
    save("burned");
    root = load_save("burned");
    want = 90.0 - resource_total(vessel_node(root, active()->id, NULL), "LiquidFuel");
    printf("without a thrust transform: %.4f m from the coasting ship, %.3f units of liquid fuel burned, %d warning\n", got, want, bare_warnings);
    CHECK(got < 0.002);
    CHECK(want > 0.5);
    CHECK(bare_warnings == 1);
    kspcore_confignode_release(root);
    kspcore_set_log_callback(NULL, NULL);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
