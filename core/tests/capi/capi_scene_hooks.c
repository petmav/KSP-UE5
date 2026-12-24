/*
 * WP-FIX-20 ctest capi.scene_hooks: small things of a hosted flight that did nothing because no one had connected them (src/host/scene_hooks.cpp).
 *
 * A probe core, a battery, a laboratory and an antenna in one stack, in a science game, in an orbit written into the save:
 *   control point   "Control: Forward / Reversed" of the probe core (probeCoreOcto_v2.cfg:41-53) turns what the navball shows by the cfg's angles, the save names
 *                   the control point as KSP's does (PART rTrf), and a loaded save keeps it
 *   laboratory      the science it holds (written into the save: 25.7) is sent: research has it, the laboratory keeps the fraction (ModuleScienceLab.cs:86-104),
 *                   and it can send again
 *   messages        the antenna's progress and a probe core that has no SAS: what the modules say reaches the screen (ShowModuleMessages)
 * Expected values are the cfg's and the save's own numbers.
 *
 *   capi_scene_hooks <game_root> <data_dir> <reduced_model_dir> <saves_dir> <unused>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"

#define HALF_SQRT 0.70710678118654752
#define STORED 25.7

static void write_craft(const char* path) {
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Lab\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 3,6,3\n");
    craft_part(f, "probeCoreOcto.v2_100", 0.0, 6.0, -1, "\tlink = batteryBankLarge_101\n\tattN = bottom,batteryBankLarge_101_0|-0.1870818|0\n", "");
    craft_part(f, "batteryBankLarge_101", 0.0, 5.7029182, -1,
               "\tlink = Large.Crewed.Lab_102\n\tlink = SurfAntenna_103\n\tattN = top,probeCoreOcto.v2_100_0|0.11|0\n\tattN = bottom,Large.Crewed.Lab_102_0|-0.142|0\n", "");
    craft_part(f, "Large.Crewed.Lab_102", 0.0, 3.7359182, -1, "\tattN = top,batteryBankLarge_101_0|1.825|0\n", "");
    craft_part(f, "SurfAntenna_103", 1.25, 5.7029182, -1, "\tsrfN = srfAttach,batteryBankLarge_101\n", "");
    fclose(f);
}

/* ---- quaternions (x, y, z, w) ------------------------------------------------------------------------------------------------- */

static void times(const double* a, const double* b, double* out) {
    double q[4];
    q[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    q[1] = a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2];
    q[2] = a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0];
    q[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    memcpy(out, q, sizeof q);
}

/* the angle in degrees between two rotations */
static double apart(const double* a, const double* b) {
    const double d = fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2.0 * acos(d < 1.0 ? d : 1.0) * 180.0 / 3.14159265358979323846;
}

/* NavBall.cs: attitudeGymbal = offset * Inverse(reference.rotation). `offset` is what the navball adds, from a look at the ship's own axes */
static void attitude(double* out) {
    const kspcore_navball_view* n = kspcore_view_navball(sim);
    int i;
    CHECK(n != NULL && n->valid);
    for (i = 0; i < 4; ++i) out[i] = n->attitude[i];
}

static double off[4]; /* the navball's own offset: attitude * ship, seen with the part's own axes in control */

static void ship(double* out) {
    int i;
    for (i = 0; i < 4; ++i) out[i] = active()->root_rotation[i];
}

/* how far the navball is from showing a craft whose axes are turned by `turn` against the probe core's */
static double navball_error(const double* turn) {
    double a[4], r[4], w[4];
    attitude(a);
    ship(r);
    times(r, turn, r);
    w[0] = -r[0], w[1] = -r[1], w[2] = -r[2], w[3] = r[3];
    times(off, w, w);
    return apart(a, w);
}

/* ---- the save --------------------------------------------------------------------------------------------------------------- */

static kspcore_confignode* part_node(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* v = vessel_node(root, active()->id, NULL);
    kspcore_confignode* p;
    int i;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
        if (strcmp(text_of(p, "name"), name) == 0) return p;
    CHECK(0 && "no such part in the save");
    return NULL;
}

static kspcore_confignode* module_node(const kspcore_confignode* part, const char* name) {
    kspcore_confignode* m;
    int i;
    for (i = 0; (m = kspcore_confignode_get_node(part, "MODULE", i)) != NULL; ++i)
        if (strcmp(text_of(m, "name"), name) == 0) return m;
    CHECK(0 && "no such module in the save");
    return NULL;
}

static void reference_name(const char* file, const char* want) {
    kspcore_confignode* root = load_save(file);
    const char* got = text_of(part_node(root, "probeCoreOcto.v2"), "rTrf");
    printf("%s: rTrf = %s\n", file, got);
    CHECK(strcmp(got, want) == 0);
    kspcore_confignode_release(root);
}

static double science(const char* file, double* stored) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* game = child(root, "GAME", 0);
    const kspcore_confignode* s;
    double v = -1.0;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), "ResearchAndDevelopment") == 0) v = number(s, "sci");
    *stored = number(module_node(part_node(root, "Large.Crewed.Lab"), "ModuleScienceLab"), "storedScience");
    kspcore_confignode_release(root);
    CHECK(v >= 0.0);
    return v;
}

static void press(uint32_t part, const char* event) { command(KSPCORE_CMD_PART_EVENT, (int)part, 0, 0.0, 0.0, event); }

int main(int argc, char** argv) {
    static const double none[4] = {0.0, 0.0, 0.0, 1.0};
    static const double forward[4] = {HALF_SQRT, 0.0, 0.0, HALF_SQRT}; /* orientation = 90,0,0 */
    static const double reverse[4] = {0.0, 0.0, 1.0, 0.0};            /* orientation = 0,0,180 */
    char craft[1024];
    double a[4], r[4], before, after, stored;
    kspcore_confignode* root;
    uint32_t core, lab;
    start_game(argc, argv, "sandbox");
    save_folder = "hooks";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SCIENCE_SANDBOX, "hooks") == 1);
    snprintf(craft, sizeof craft, "%s/lab.craft", argv[4]);
    write_craft(craft);
    make_orbit_save(craft);
    root = load_save("orbit");
    set_number(module_node(part_node(root, "Large.Crewed.Lab"), "ModuleScienceLab"), "storedScience", STORED);
    store_save(root, "orbit");
    kspcore_confignode_release(root);
    fly("orbit", -1);
    frames(10);
    CHECK(active()->part_count == 4);

    /* ---- the control point */
    core = part_with_button(0, "ChangeControlPoint", 0);
    CHECK(core != 0);
    save("cp_default");
    reference_name("cp_default", "_default");
    attitude(a);
    ship(r);
    times(a, r, off);
    press(core, "ChangeControlPoint"); /* the points in the cfg's order, then the default again (ModuleCommand.cs:258-270) */
    frames(2);
    printf("forward:  %.4f degrees off, %.4f from the default\n", navball_error(forward), navball_error(none));
    CHECK(navball_error(forward) < 0.05);
    press(core, "ChangeControlPoint");
    frames(2);
    printf("reversed: %.4f degrees off, %.4f from the default\n", navball_error(reverse), navball_error(none));
    CHECK(navball_error(reverse) < 0.05);
    save("cp_reverse");
    reference_name("cp_reverse", "reverse");
    fly("cp_reverse", -1);
    frames(10);
    printf("loaded:   %.4f degrees off\n", navball_error(reverse));
    CHECK(navball_error(reverse) < 0.05);
    press(core, "ChangeControlPoint");
    frames(2);
    CHECK(navball_error(none) < 0.05);

    /* ---- the laboratory */
    lab = part_with_button(0, "TransmitScience", 0);
    CHECK(lab != 0);
    save("lab_before");
    before = science("lab_before", &stored);
    CHECK(fabs(stored - STORED) < 1e-4);
    n_seen = 0;
    press(lab, "TransmitScience");
    frames(1500); /* 13 packets of 2 at 0.6 s (C16S.cfg) */
    save("lab_after");
    after = science("lab_after", &stored);
    printf("science %.4f -> %.4f, the laboratory keeps %.4f\n", before, after, stored);
    CHECK(fabs(after - before - STORED) < 1e-3);
    CHECK(fabs(stored - (STORED - 25.0)) < 1e-4);
    CHECK(part_with_button(0, "TransmitScience", 0) == lab); /* offered again */
    {
        char want[64];
        int i, said = 0;
        snprintf(want, sizeof want, "25 %s", kspcore_game_localize("#autoLOC_7001032", NULL)); /* the message names what it brought (ModuleScienceLab.cs:96) */
        for (i = 0; i < n_seen; ++i) said += seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strstr(seen[i].text, want) != NULL;
        CHECK(said == 1);
    }
    /* the antenna says how far it is, in one line that is written over (ModuleDataTransmitter.cs:187-189, :404-407), and that it is done (:451) */
    {
        char title[100], done[200], last[200] = "";
        int i, progress = 0, finished = 0;
        snprintf(title, sizeof title, "%s", kspcore_game_localize("#autoLOC_500841", NULL)); /* Communotron 16-S (C16S.cfg) */
        snprintf(done, sizeof done, "%s", kspcore_game_localize("#autoLOC_236594", title));
        for (i = 0; i < n_seen; ++i) {
            if (seen[i].kind != KSPCORE_EVENT_SCREEN_MESSAGE) continue;
            if (seen[i].b == 4) ++progress, snprintf(last, sizeof last, "%s", seen[i].text);
            finished += seen[i].b == 3 && strcmp(seen[i].text, done) == 0;
        }
        printf("the antenna: %d lines on its progress, the last \"%s\", and %d \"%s\"\n", progress, last, finished, done);
        CHECK(progress == 13 && strstr(last, "100") != NULL && finished == 1);
    }

    /* ---- what a module says: a craft without SAS (VesselAutopilot.cs:588) */
    snprintf(craft, sizeof craft, "%s/ball.craft", argv[4]);
    {
        FILE* f = fopen(craft, "wb");
        CHECK(f != NULL);
        fprintf(f, "ship = Ball\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 1,1,1\n");
        craft_part(f, "probeCoreSphere.v2_100", 0.0, 6.0, -1, "", "");
        fclose(f);
    }
    make_orbit_save(craft);
    fly("orbit", -1);
    frames(10);
    CHECK(active()->part_count == 1);
    n_seen = 0;
    tap(116); /* T */
    {
        char want[300];
        int i, said = 0;
        snprintf(want, sizeof want, "<color=orange><b>%s</b></color>", kspcore_game_localize("#autoLOC_6003109", "Ball"));
        for (i = 0; i < n_seen; ++i) said += seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strncmp(seen[i].text, want, sizeof seen[i].text - 1) == 0;
        printf("SAS without SAS: %d time(s) \"%s\"\n", said, want);
        CHECK(said == 1);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
