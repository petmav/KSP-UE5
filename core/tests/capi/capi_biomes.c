/*
 * WP-FIX-30: the biome maps in the hosted game, through the C ABI. A science game; a pod with a crew report:
 *   on the pad (LaunchPad, the launch site's name, not a biome), in Kerbin's grasslands, in the sea east of the space center, and on the Mun in
 *   two biomes. Each report has its own title and its own science subject with KSP's biome name; after the recovery the R&D archive holds the
 *   five subjects and the science of the game has grown by their sum.
 *
 * The maps are the game's (testdata/biomes, beside the GameData mirror; ue5/Tools/extract_biome_maps.py). The places were picked from them well
 * inside their biomes. SYNTHETIC: the kerbal name tables and reputation curves (capi_career_common.h).
 *
 *   capi_biomes <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft with a crew pod>
 */
#include <math.h>

#include "capi_career_common.h"

#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_debug.h"

#define SITUATION_LANDED 1
#define SITUATION_SPLASHED 2
#define SITUATION_PRELAUNCH 4

static void console(const char* line) {
    const char* text = NULL;
    const int r = kspcore_console_execute(sim, line, &text);
    if (r != KSPCORE_CONSOLE_OK) printf("%s: %d %s\n", line, r, text != NULL ? text : "");
    CHECK(r == KSPCORE_CONSOLE_OK);
}

/* the report of the pod: the window is titled by the experiment (KSP does not name the place there). Transmitted with the craft's
 * Communotron, so that each place counts at once, on the Mun as on Kerbin. */
static void crew_report(const char* place) {
    const kspcore_science_dialog* d;
    part_event("DeployExperiment", "Crew Report");
    frames(50);
    d = kspcore_science_dialog_get(sim);
    CHECK(d != NULL && d->open == 1 && d->page_count == 1);
    printf("%s: %s | %s | transmit %.3f\n", place, d->title, d->result_text, d->transmit_value);
    CHECK(strstr(d->title, "Crew Report") != NULL);
    CHECK(d->transmit_value > 0.0f);
    command(KSPCORE_CMD_SCIENCE_TRANSMIT, 0, 0, 0.0, 0.0, NULL);
    d = kspcore_science_dialog_get(sim);
    if (d != NULL && d->question != 0) command(KSPCORE_CMD_SCIENCE_ANSWER, 1, 0, 0.0, 0.0, NULL);
    frames(1500); /* 30 s: more than the report's packets take */
    CHECK(kspcore_science_dialog_get(sim) == NULL);
}

/* the status of the space center (none in flight) */
static float science_now(void) { return kspcore_sc_get_status(sim)->science; }

static void put(const char* body, double lat, double lon, int situation) {
    char line[160];
    int i;
    snprintf(line, sizeof line, "/setposition %s %.4f %.4f 6", body, lat, lon);
    console(line);
    for (i = 0; i < 60 && active()->situation != situation; ++i) frames(100);
    frames(200);
    printf("-- %s %.2f %.2f: situation %d\n", body, lat, lon, active()->situation);
    CHECK(active()->situation == situation);
}

int main(int argc, char** argv) {
    static const char* const ids[5] = {"crewReport@KerbinSrfLandedLaunchPad", "crewReport@KerbinSrfLandedGrasslands",
                                       "crewReport@KerbinSrfSplashedWater", "crewReport@MunSrfLandedMidlands", "crewReport@MunSrfLandedHighlands"};
    static const char* const places[5] = {"LaunchPad", "Grasslands", "Water", "Midlands", "Highlands"};
    float before, sum = 0.0f;
    uint32_t i, k;

    start_game(argc, argv, "biomes0");
    save_folder = "biomes30";
    go(SCENE_MAINMENU);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SCIENCE_SANDBOX, "biomes30") == 1);
    prefab();
    go(SCENE_SPACECENTER);
    frames(100);
    before = science_now();

    launch(argv[5]);
    console("/cheat nocrashdamage on");
    console("/cheat unbreakablejoints on");
    CHECK(active()->situation == SITUATION_PRELAUNCH);
    crew_report("LaunchPad");
    put("Kerbin", 0.0, -77.5, SITUATION_LANDED);
    crew_report("Grasslands");
    put("Kerbin", 0.0, -73.5, SITUATION_SPLASHED);
    crew_report("Water");
    put("Mun", 0.0, -45.0, SITUATION_LANDED);
    crew_report("Midlands");
    put("Mun", 0.0, -42.0, SITUATION_LANDED);
    crew_report("Highlands");

    put("Kerbin", 0.0, -77.5, SITUATION_LANDED);
    n_seen = 0;
    command(KSPCORE_CMD_RECOVER_VESSEL, 0, 0, 0.0, 0.0, NULL);
    arrive();
    command(KSPCORE_CMD_RECOVERY_DISMISS, 0, 0, 0.0, 0.0, NULL);
    for (i = 0; i < 5; ++i) {
        const kspcore_rd_archive* a = kspcore_sc_rd_archive(sim, "", "", "", "", 0, 1);
        int found = 0;
        for (k = 0; k < a->count; ++k)
            if (strcmp(a->reports[k].id, ids[i]) == 0) {
                printf("%s: %s, biome \"%s\", science %.3f\n", ids[i], a->reports[k].title, a->reports[k].biome, a->reports[k].science);
                CHECK(a->reports[k].science > 0.0f);
                CHECK(strstr(a->reports[k].title, places[i]) != NULL);
                sum += a->reports[k].science;
                found++;
            }
        CHECK(found == 1);
    }
    /* at least the five reports' science: the recovery adds what the flight itself is worth */
    printf("science %.3f -> %.3f, the five reports %.3f\n", before, science_now(), sum);
    CHECK(science_now() - before >= sum - 0.01f);
    printf("capi_biomes passed\n");
    return 0;
}
