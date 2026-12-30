/*
 * WP-FIX-28 ctest capi.sas_hold: a light upper stage holds its nose under SAS and thrust in vacuum. The ship is the upper stage of the stock training
 * "Go For Orbit" (tools/wpfix28/stage_save.py) in a 150 km orbit; its engine part has a rotation in the save that is no unit quaternion. SAS in a mode, time
 * to turn there, a short pull on the stick, then a throttle setting; the loop is noted link by link (sas_probe.h).
 *
 *   capi_sas_hold <game_root> <data_dir> <reduced_model_dir> <saves_dir> <case.sfs> <engine part> <dump.tsv or -> [<attitude>/<SAS mode>/<throttle> ...]
 * With a .craft file in place of the save that craft flies in a 200 km orbit and nothing is judged: the state hashes tell two builds apart.
 */
#include "capi_followups_common.h"
#include "sas_probe.h"

#define KEY_W 119
#define SETTLE 1500 /* ticks to turn to the mode's direction */
#define BURN 1000

static FILE* dump;
static int craft;          /* a craft file is flown, not judged */
static int32_t craft_id;

/* Vessel rotations (the save's `rot`): the nose along four directions, the last between the axes. The fault depended on the ship's attitude. */
static const char* const attitudes[4] = {"0,0,0,1", "0.70710678,0,0,0.70710678", "0,0,0.70710678,0.70710678", "0.18150087,0.49586960,0.18150087,0.82959627"};

/* one throttle setting from a fresh load; the largest angle off the SAS's direction, turning rate and thrust angle of the last quarter */
static void hold(kspcore_confignode* root, int attitude, int mode, const char* engine, double throttle, double* error, double* rate, double* aim) {
    const int32_t key = KEY_W;
    sas_note n;
    int i;
    *error = *rate = *aim = 0.0;
    memset(&n, 0, sizeof n);
    set_value(craft ? vessel_node(root, craft_id, NULL) : child(flight_state(root), "VESSEL", 0), "rot", attitudes[attitude]);
    store_save(root, "case");
    fly("case", -1);
    frames(100);
    command(KSPCORE_CMD_SAS_ENABLE, 1, 0, 0.0, 0.0, NULL);
    frames(10);
    if (mode != 0) command(KSPCORE_CMD_SAS_MODE, mode, 0, 0.0, 0.0, NULL);
    tap(KEY_SPACE); /* the engine */
    frames(mode != 0 ? SETTLE : 150);
    CHECK(kspcore_view_flight(sim)->sas_mode == mode);
    CHECK(sas_arm(engine) == 1);
    command(KSPCORE_CMD_THROTTLE, 0, 0, throttle, 0.0, NULL);
    for (i = 0; i < BURN; ++i) {
        if (i < 5) frame_keys(&key, 1);
        else frames(1);
        if (!sas_read(&n)) continue;
        CHECK(!n.packed);
        if (dump != NULL)
            fprintf(dump, "%d/%d/%.2f\t%d\t%.5f\t%.5f\t%.5f\t%.5f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.6f\t%.6f\n",
                    attitude, mode, throttle, i, n.error, n.rate[0], n.rate[1], n.rate[2], n.ctrl[0], n.ctrl[1], n.ctrl[2], n.gimbal[0], n.gimbal[1], n.thrust,
                    n.force, n.force_angle, n.engine_torque[0], n.engine_torque[1], n.engine_torque[2], n.wheel_torque[0], n.wheel_torque[1], n.wheel_torque[2],
                    n.potential[0], n.potential[2], n.moi[0], n.moi[2], n.accel_max[0], n.accel_max[2], n.rotation_length, n.worst_length);
        if (i >= BURN - BURN / 4) {
            const double r = sqrt(n.rate[0] * n.rate[0] + n.rate[1] * n.rate[1] + n.rate[2] * n.rate[2]);
            /* the thrust against the nose, less what the gimbal turned it */
            const double turned = sqrt(n.gimbal[0] * n.gimbal[0] + n.gimbal[1] * n.gimbal[1]);
            if (n.error > *error) *error = n.error;
            if (r > *rate) *rate = r;
            if (n.force > 0.0 && fabs(n.force_angle - turned) > *aim) *aim = fabs(n.force_angle - turned);
        }
    }
    printf("attitude %d mode %d throttle %.2f: off the SAS direction %8.3f deg, rate %.4f rad/s, thrust %.2f of %.2f kN and off its gimbal angle by %.3f deg, |engine rotation| %.6f\n",
           attitude, mode, throttle, *error, *rate, n.force, n.thrust, *aim, n.rotation_length);
    printf("  state hash %016llx\n", (unsigned long long)kspcore_snapshot_hash(snap()));
    if (craft) return;
    /* the thrust along the turned nozzle and as strong as the engine says, whatever the ship's attitude (the gimbal answers one tick later: < 0.2 deg) */
    CHECK(n.thrust > 0.0 && fabs(n.force - n.thrust) < 1e-3 * n.thrust && *aim < 0.5);
    CHECK(fabs(n.rotation_length - 1.0) < 1e-5 && n.worst_length < 1e-5);
    /* the nose stays: before the fix 2.7 deg at throttle 0.1, 85 to 165 deg and up to 2.3 rad/s from 0.2 on */
    CHECK(*error < 1.5 && *rate < 0.03);
}

int main(int argc, char** argv) {
    static const char* const cases[] = {"0/0/0.2", "3/0/1.0", "0/1/0.1", "0/1/0.2", "0/1/0.5", "0/1/1.0", "0/3/1.0", "0/5/1.0"};
    const char* const* todo = argc > 8 ? (const char* const*)argv + 8 : cases;
    const int count = argc > 8 ? argc - 8 : (int)(sizeof cases / sizeof cases[0]);
    kspcore_confignode* root;
    int i;
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir case.sfs engine_part dump.tsv [attitude/mode/throttle ...]\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "sas");
    craft = strstr(argv[5], ".craft") != NULL;
    if (craft) {
        make_orbit_save(argv[5]);
        craft_id = active()->id;
        root = load_save("orbit");
    } else {
        root = kspcore_confignode_load(argv[5]);
    }
    CHECK(root != NULL);
    if (strcmp(argv[7], "-") != 0) dump = fopen(argv[7], "w");
    for (i = 0; i < count; ++i) {
        int attitude, mode;
        double throttle, error, rate, aim;
        CHECK(sscanf(todo[i], "%d/%d/%lf", &attitude, &mode, &throttle) == 3 && attitude >= 0 && attitude < 4);
        hold(root, attitude, mode, argv[6], throttle, &error, &rate, &aim);
    }
    kspcore_confignode_release(root);
    if (dump != NULL) fclose(dump);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_sas_hold: OK\n");
    return 0;
}
