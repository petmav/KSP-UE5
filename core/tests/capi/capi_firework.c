/*
 * WP-FIX-24: the firework launcher in the hosted editor. The database load brings the effect definitions (FIREWORKFX_DEFINITION), the part's
 * window offers trail and burst, and a choice is taken. The counts come from the definition file, read here line by line.
 *
 *   capi_firework <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_editor.h"

/* how many definitions of the file are of the burst kind, and how many are not */
static void count_definitions(const char* root, int* trails, int* bursts) {
    char path[1024], line[512];
    FILE* f;
    int all = 0;
    snprintf(path, sizeof path, "%s/GameData/Squad/Resources/FireworkFXDefinitions.cfg", root);
    f = fopen(path, "r");
    CHECK(f != NULL);
    *bursts = 0;
    while (fgets(line, sizeof line, f) != NULL) {
        char* comment = strstr(line, "//");
        if (comment != NULL) *comment = 0;
        if (strstr(line, "FIREWORKFX_DEFINITION") != NULL) ++all;
        if (strstr(line, "fwType") != NULL && strstr(line, "BURST") != NULL) ++*bursts;
    }
    fclose(f);
    *trails = all - *bursts;
}

int main(int argc, char** argv) {
    const kspcore_editor_part_option* options = NULL;
    kspcore_editor_view view;
    uint32_t held = 0, i;
    size_t n, k;
    int trails = 0, bursts = 0, found = 0;

    start_game(argc, argv, "firework24");
    count_definitions(argv[1], &trails, &bursts);
    CHECK(trails > 0 && bursts > 1);

    n_seen = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    frames(5);
    command(KSPCORE_CMD_EDITOR_PART_ICON, 0, 0, 0.0, 0.0, "fireworksLauncherSmall");
    frames(3);
    memset(&view, 0, sizeof view);
    view.struct_size = sizeof view;
    CHECK(kspcore_editor_get(sim, &view) == 1);
    for (i = 0; i < view.editor_part_count; ++i)
        if (strcmp(view.parts[i].name, "fireworksLauncherSmall") == 0) held = view.parts[i].id;
    CHECK(held != 0);

    n = kspcore_editor_part_options(sim, held, &options);
    for (k = 0; k < n; ++k) {
        const int trail = strcmp(options[k].name, "trailType") == 0;
        if (!trail && strcmp(options[k].name, "burstType") != 0) continue;
        ++found;
        CHECK((int)options[k].count == (trail ? trails : bursts));
        CHECK(options[k].options[0] != 0 && options[k].options[0] != '#');
        if (!trail) {
            const int module = options[k].module_index;
            size_t m, again;
            command(KSPCORE_CMD_EDITOR_PART_OPTION, (int)held, module, (double)(bursts - 1), 0.0, "burstType");
            again = kspcore_editor_part_options(sim, held, &options);
            for (m = 0; m < again; ++m)
                if (strcmp(options[m].name, "burstType") == 0) CHECK(options[m].index == bursts - 1);
            break;
        }
    }
    CHECK(found == 2);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.firework ok\n");
    return 0;
}
