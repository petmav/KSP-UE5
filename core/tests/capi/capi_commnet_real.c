/*
 * WP-39d: the hosted network with the ground stations of the game, as tools/wp39c/extract_commnet_homes.py wrote them (never committed;
 * tools/wp39d/commnet_real.py skips without them). A probe on three orbits of Kerbin; every sample writes its place and every link.
 *
 *   capi_commnet_real game_root data_dir reduced_model_dir saves_dir probe.craft stations.cfg samples.tsv
 *
 * The expected links and strengths are not the code's: tools/wp39d/commnet_real.py recomputes them.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_commnet.h"
#include "kspcore/kspcore_debug.h"

static const kspcore_body_state* body(const char* name) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->body_count; ++i)
        if (strcmp(s->bodies[i].name, name) == 0) return &s->bodies[i];
    CHECK(0);
    return NULL;
}

static void sample(FILE* out) {
    static kspcore_commnet_line lines[256];
    const kspcore_body_state *kerbin = body("Kerbin"), *mun = body("Mun");
    const kspcore_vessel_state* v = active();
    const int n = kspcore_commnet_get_lines(sim, 0, lines, 256);
    int i, k;
    CHECK(n >= 0 && n <= 256);
    fprintf(out, "S");
    for (k = 0; k < 3; ++k) fprintf(out, "\t%.17g", v->com[k] - kerbin->position[k]);
    for (k = 0; k < 3; ++k) fprintf(out, "\t%.17g", mun->position[k] - kerbin->position[k]);
    for (k = 0; k < 4; ++k) fprintf(out, "\t%.17g", kerbin->rotation[k]);
    fprintf(out, "\n");
    for (i = 0; i < n; ++i) {
        fprintf(out, "L\t%s\t%s", lines[i].from_name, lines[i].to_name);
        for (k = 0; k < 3; ++k) fprintf(out, "\t%.17g", lines[i].from[k]);
        for (k = 0; k < 3; ++k) fprintf(out, "\t%.17g", lines[i].to[k]);
        fprintf(out, "\t%.17g\n", lines[i].strength);
    }
}

int main(int argc, char** argv) {
    static const int inclination[3] = {0, 60, 90};
    kspcore_commnet_state st;
    FILE *in, *out;
    static char text[65536];
    size_t length;
    int orbit, step, k, expected;

    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir probe.craft stations.cfg samples.tsv\n", argv[0]);
        return 2;
    }
    expected = argc > 8 ? atoi(argv[8]) : 0;
    in = fopen(argv[6], "rb");
    CHECK(in != NULL);
    length = fread(text, 1, sizeof text - 1, in);
    fclose(in);
    text[length] = 0;
    out = fopen(argv[7], "w");
    CHECK(out != NULL);
    start_game(argc, argv, "commnet_real");
    CHECK(kspcore_commnet_available(sim) == 0);
    CHECK(kspcore_commnet_set_stations(sim, text) == 0);
    CHECK(kspcore_commnet_available(sim) == 1);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SCIENCE_SANDBOX, "commnet_real") == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(20);
    memset(&st, 0, sizeof st);
    st.struct_size = sizeof st;
    CHECK(kspcore_commnet_get_state(sim, &st) == 0);
    printf("stations in the network: %d of %d expected\n", st.stations, expected);
    CHECK(st.running == 1 && st.connected_home == 1 && (expected == 0 || st.stations == expected));

    for (orbit = 0; orbit < 3; ++orbit) {
        for (step = 0; step < 12; ++step) {
            char line[160];
            const char* reply = NULL;
            snprintf(line, sizeof line, "/setorbit Kerbin 1800000 0 %d 0 0 %.6f force", inclination[orbit], step * 0.5235987755982988);
            k = kspcore_console_execute(sim, line, &reply);
            CHECK(k == 0);
            frames(155); /* the set-position cheat holds the vessel on rails and eases it in */
            sample(out);
        }
    }
    fclose(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_commnet_real: ok\n");
    return 0;
}
