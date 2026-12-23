/*
 * WP-46c: kspcore_sc_set_prefab_data with the prefab values extracted from the user's game copy (ue5/Tools/extract_career.py, local
 * only): the nine facilities and their levels, a hire, an upgrade and the reputation of a recovery, through the pure-C ABI. The numbers
 * are printed as "value <name> <number>"; core/tools/wp46c/career_real.py computes them from the same file at run time, and skips the
 * test where the file is not (CI).
 *
 * SYNTHETIC: the funds written into the new game's save.
 *
 *   capi_career_real <game_root> <data_dir> <reduced_model_dir> <saves_dir> <pad craft> <prefab file>
 */
#include "capi_career_common.h"

static const char* FACILITIES[9] = {"Administration",  "AstronautComplex",          "FlagPole",
                                    "LaunchPad",       "MissionControl",            "ResearchAndDevelopment",
                                    "Runway",          "SpaceplaneHangar",          "TrackingStation"};
static const char* VAB = "VehicleAssemblyBuilding";

static char* read_text(const char* path) {
    FILE* f = fopen(path, "rb");
    char* text;
    long size;
    CHECK(f != NULL);
    CHECK(fseek(f, 0, SEEK_END) == 0);
    size = ftell(f);
    CHECK(size > 0 && fseek(f, 0, SEEK_SET) == 0);
    text = (char*)malloc((size_t)size + 1);
    CHECK(text != NULL && fread(text, 1, (size_t)size, f) == (size_t)size);
    text[size] = 0;
    fclose(f);
    return text;
}

/* the facility as the space center shows it: levels and the price of the next one */
static void facility(const char* name, const char* tag) {
    const kspcore_facility_view* v = kspcore_sc_facility(sim, name);
    char key[96];
    CHECK(v != NULL && v->has_facility == 1);
    snprintf(key, sizeof key, "%s.%s.max_level", tag, name);
    value(key, v->max_level);
    snprintf(key, sizeof key, "%s.%s.level", tag, name);
    value(key, v->level);
    if (v->level < v->max_level) {
        snprintf(key, sizeof key, "%s.%s.upgrade_cost", tag, name);
        value(key, v->upgrade_cost);
    }
}

static double funds_now(void) { return kspcore_sc_get_status(sim)->funds; }

static void send(int kind, const char* text) {
    command(kind, 0, 0, 0.0, 0.0, text);
    frames(2);
}

int main(int argc, char** argv) {
    int i;
    double before;
    char name[64] = "";
    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir pad_craft prefab_file\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "real_sandbox");
    prefab_text = read_text(argv[6]);
    new_career("real_career");
    go(SCENE_SPACECENTER);
    for (i = 0; i < 9; ++i) facility(i == 2 ? VAB : FACILITIES[i], "start");

    /* a hire */
    {
        const kspcore_crew_view* v = kspcore_sc_astronauts(sim);
        uint32_t k;
        for (k = 0; k < v->count && name[0] == 0; ++k)
            if (v->rows[k].list == KSPCORE_CREW_APPLICANTS) snprintf(name, sizeof name, "%s", v->rows[k].name);
        CHECK(name[0] != 0);
    }
    before = funds_now();
    send(KSPCORE_CMD_CREW_HIRE, name);
    value("hire.cost", before - funds_now());

    /* an upgrade */
    before = funds_now();
    send(KSPCORE_CMD_FACILITY_UPGRADE, VAB);
    value("upgrade.cost", before - funds_now());
    facility(VAB, "after");

    /* a crewed recovery: reputation through the file's curves */
    go(SCENE_MAINMENU);
    CHECK(kspcore_game_load(sim, "real_career", "persistent") == 1);
    launch(argv[5]);
    value("recovery.reputation_before", saved("on_pad").reputation);
    n_seen = 0;
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    arrive();
    value("recovery.reputation_after", read_career("persistent").reputation);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_career_real: ok\n");
    return 0;
}
