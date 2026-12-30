/*
 * WP-FIX-28 ctest capi.sas_hold: a light upper stage holds its nose under SAS and thrust in vacuum. The ship is the upper stage of the stock training
 * "Go For Orbit" (tools/wpfix28/stage_save.py) in a 100 km orbit; its engine part has a rotation in the save that is no unit quaternion. SAS stability
 * assist, a short pull on the stick, then a throttle setting; the loop is noted link by link (sas_probe.h).
 *
 *   capi_sas_hold <game_root> <data_dir> <reduced_model_dir> <saves_dir> <case.sfs> <engine part> [<dump.tsv>]
 */
#include "capi_followups_common.h"
#include "sas_probe.h"

#define KEY_W 119

static FILE* dump;

/* one throttle setting from a fresh load; the largest angle off the start attitude and the largest turning rate of the last quarter */
static void hold(const char* label, const char* engine, double throttle, int ticks, double* error, double* rate, double* aim) {
    const int32_t key = KEY_W;
    sas_note n;
    int i;
    *error = *rate = *aim = 0.0;
    fly("case", -1);
    frames(100);
    command(KSPCORE_CMD_SAS_ENABLE, 1, 0, 0.0, 0.0, NULL);
    tap(KEY_SPACE); /* the engine */
    frames(150);
    CHECK(sas_arm(engine) == 1);
    command(KSPCORE_CMD_THROTTLE, 0, 0, throttle, 0.0, NULL);
    for (i = 0; i < ticks; ++i) {
        if (i < 5) frame_keys(&key, 1);
        else frames(1);
        if (!sas_read(&n)) continue;
        CHECK(!n.packed);
        if (dump != NULL)
            fprintf(dump, "%s\t%.2f\t%d\t%.5f\t%.5f\t%.5f\t%.5f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%.6f\t%.6f\n",
                    label, throttle, i, n.error, n.rate[0], n.rate[1], n.rate[2], n.ctrl[0], n.ctrl[1], n.ctrl[2], n.gimbal[0], n.gimbal[1], n.thrust, n.force,
                    n.force_angle, n.engine_torque[0], n.engine_torque[1], n.engine_torque[2], n.wheel_torque[0], n.wheel_torque[1], n.wheel_torque[2], n.potential[0],
                    n.potential[2], n.moi[0], n.moi[2], n.accel_max[0], n.accel_max[2], n.rotation_length, n.worst_length);
        if (i >= ticks - ticks / 4) {
            const double r = sqrt(n.rate[0] * n.rate[0] + n.rate[1] * n.rate[1] + n.rate[2] * n.rate[2]);
            /* the thrust against the nose, less what the gimbal turned it */
            const double turned = sqrt(n.gimbal[0] * n.gimbal[0] + n.gimbal[1] * n.gimbal[1]);
            if (n.error > *error) *error = n.error;
            if (r > *rate) *rate = r;
            if (n.force > 0.0 && fabs(n.force_angle - turned) > *aim) *aim = fabs(n.force_angle - turned);
        }
    }
    printf("%-12s throttle %.2f: off the start attitude %.3f deg, rate %.4f rad/s, thrust %.2f kN off its gimbal angle by %.3f deg, |engine rotation| %.6f\n", label,
           throttle, *error, *rate, n.thrust, *aim, n.rotation_length);
}

int main(int argc, char** argv) {
    static const double steps[4] = {0.1, 0.2, 0.5, 1.0};
    kspcore_confignode* root;
    int i;
    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir case.sfs engine_part [dump.tsv]\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "sas");
    root = kspcore_confignode_load(argv[5]);
    CHECK(root != NULL);
    store_save(root, "case");
    kspcore_confignode_release(root);
    if (argc > 7) dump = fopen(argv[7], "w");
    for (i = 0; i < 4; ++i) {
        double error, rate, aim;
        hold("stage", argv[6], steps[i], 1000, &error, &rate, &aim);
    }
    if (dump != NULL) fclose(dump);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_sas_hold: OK\n");
    return 0;
}
