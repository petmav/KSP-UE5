/*
 * WP-FIX-21: every stock engine and every stock RCS thruster pushes, in the hosted flight. The ships and their list are written by
 * tools/wpfix21/push_reference.py --cases; this program launches each from the pad, ignites the engine (or gives the RCS part each of the twelve commands)
 * and dumps the forces that the parts hand to the physics in every tick (push_probe.cpp); push_reference.py --judge recomputes them from the cfg files.
 *
 *   capi_push <game_root> <data_dir> <reduced_model_dir> <saves_dir> <cases dir> <dump> [<case> ...]
 *   capi_push <game_root> <data_dir> <reduced_model_dir> <saves_dir> lift <craft> <seconds> <metres> [<craft> <seconds> <metres> ...]
 *
 * The second form launches whole crafts at full throttle: each has to be that many metres above the pad after that time.
 */
#include "capi_autosave_off.h"
#include "capi_followups_common.h"
#include "push_probe.h"

#define KEY_R 114
#define FULL_TICKS 14
#define HALF_TICKS 6

static void on_log(int level, const char* message, void* user) {
    (void)user;
    if (strstr(message, "FX: Cannot find transform") != NULL) return; /* the effects have no table to stand in for the empty models of the mirror */
    if (level >= KSPCORE_LOG_ERROR || strstr(message, "[PartTransforms]") != NULL || strstr(message, "Exception") != NULL) printf("[log %d] %s\n", level, message);
}

static void held(int32_t key, int n) {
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
        in.keys_held_count = 1;
        in.keys_down = &key;
        in.keys_down_count = i == 0;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        collect();
    }
}

/* a new game each time: a ship that stands on the pad or has just left it would meet the next one there (KSP asks to clear the pad first) */
static void launch(const char* craft) {
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
}

/* a new ship settles on the pad, and staging opens only some frames after the scene started (career and flight data tests wait as long) */
#define SETTLE 100
static void ready(const char* part) {
    int i;
    for (i = 0; i < 600 && !push_arm(part); ++i) frames(1);
    CHECK(i < 600);
    frames(SETTLE);
}

static void press_mode(const char* part) {
    kspcore_part_window_item items[96];
    const kspcore_vessel_state* v = active();
    const uint32_t id = part_with_button(v->id, "ModeEvent", 0);
    size_t n, j;
    (void)part;
    CHECK(id != 0);
    n = kspcore_part_window(sim, id, items, 96);
    for (j = 0; j < n && j < 96; ++j)
        if (items[j].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[j].name, "ModeEvent") == 0) break;
    CHECK(j < n && j < 96);
    command(KSPCORE_CMD_PART_EVENT, (int)id, items[j].module_index + 1, 0.0, 0.0, "ModeEvent");
}

static void burn(FILE* dump, const char* name, const char* label, int ticks) {
    int i;
    for (i = 0; i < ticks; ++i) {
        frames(1);
        push_write(dump, "engine", name, label);
    }
}

static void engine(FILE* dump, const char* name, const char* craft, const char* part, int modes) {
    launch(craft);
    ready(part);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    tap(KEY_SPACE);
    push_write(dump, "engine", name, "stage");
    burn(dump, name, "full", FULL_TICKS);
    push_limit(50.0);
    burn(dump, name, "half", HALF_TICKS);
    if (modes > 1) { /* MultiModeEngine: the other engine of the part */
        push_limit(100.0);
        press_mode(part);
        push_write(dump, "engine", name, "mode");
        burn(dump, name, "second", FULL_TICKS);
    }
}

static void thrusters(FILE* dump, const char* name, const char* craft, const char* part) {
    static const char keys[] = "wsqeadjlikhn";
    const char* k;
    launch(craft);
    ready(part);
    command(KSPCORE_CMD_SAS_ENABLE, 0, 0, 0.0, 0.0, NULL);
    tap(KEY_R);
    for (k = keys; *k != '\0'; ++k) {
        char label[2];
        label[0] = *k;
        label[1] = '\0';
        held(*k, 4);
        CHECK(push_write(dump, "rcs", name, label) == 1);
        frames(3);
    }
}

static int lift(int argc, char** argv) {
    int i, t;
    for (i = 6; i + 2 < argc; i += 3) {
        const double seconds = atof(argv[i + 1]), want = atof(argv[i + 2]);
        double start, climbed;
        launch(argv[i]);
        for (t = 0; t < 600 && !push_arm("-"); ++t) frames(1);
        frames(SETTLE);
        start = active()->altitude;
        command(KSPCORE_CMD_SAS_ENABLE, 1, 0, 0.0, 0.0, NULL);
        command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
        tap(KEY_SPACE);
        frames((int)(seconds / 0.02));
        climbed = active()->altitude - start;
        printf("%s: %d parts, %.1f m up after %.0f s (%.1f wanted)\n", argv[i], (int)active()->part_count, climbed, seconds, want);
        CHECK(climbed >= want);
    }
    return 0;
}

static char* next_field(char* s) {
    s = strchr(s, '\t');
    CHECK(s != NULL);
    *s = '\0';
    return s + 1;
}

int main(int argc, char** argv) {
    char line[512], path[1024];
    char *name, *craft, *part, *modes;
    FILE *f, *dump;
    int i, on, flown = 0;
    if (argc < 7) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir (cases_dir dump [case ...] | lift craft seconds metres ...)\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "push");
    kspcore_set_log_callback(on_log, NULL);
    autosave_off(sim);
    if (strcmp(argv[5], "lift") == 0) {
        i = lift(argc, argv);
        kspcore_sim_destroy(sim);
        kspcore_game_shutdown();
        return i;
    }
    snprintf(path, sizeof path, "%s/cases.txt", argv[5]);
    f = fopen(path, "r");
    CHECK(f != NULL);
    dump = fopen(argv[6], "w");
    CHECK(dump != NULL);
    while (fgets(line, sizeof line, f) != NULL) { /* kind, case, craft, part, number of engines */
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') continue;
        name = next_field(line);
        craft = next_field(name);
        part = next_field(craft);
        modes = next_field(part);
        on = argc <= 7;
        for (i = 7; i < argc; ++i) on = on || strcmp(name, argv[i]) == 0;
        if (!on) continue;
        printf("%s %s\n", line, name);
        snprintf(path, sizeof path, "%s/%s", argv[5], craft);
        if (strcmp(line, "engine") == 0) engine(dump, name, path, part, atoi(modes));
        else thrusters(dump, name, path, part);
        ++flown;
    }
    fclose(f);
    fclose(dump);
    CHECK(flown > 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_push: %d flights\n", flown);
    return 0;
}
