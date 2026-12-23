/*
 * WP-46c: what capi.career_dialogs and capi.career_real share (as capi_career_earn.c's helpers): scenes, the career's numbers in a save,
 * a new career loaded from the main menu, a launch and the part window. SYNTHETIC: the funds written into the new game's save.
 */
#ifndef CAPI_CAREER_COMMON_H
#define CAPI_CAREER_COMMON_H

#include "capi_followups_common.h"

#include "kspcore/kspcore_space_center.h"

#define SCENE_MAINMENU 2
#define SCENE_SPACECENTER 5
#define SCENE_EDITOR 6
static void scene(int s) {
    CHECK(kspcore_scene_loaded(sim, s) == 1);
    frames(5);
}

static void go(int s) {
    CHECK(kspcore_game_load_scene(sim, s) == 1);
    frames(1);
    scene(s);
}

/* capi.career_real: the prefab data read from the extracted file, in place of the synthetic one */
static const char* prefab_text;

static void prefab(void) {
    static char text[16384];
    static const char* tables[4] = {"KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale"};
    size_t at = 0;
    int g, i;
    if (prefab_text != NULL) {
        CHECK(kspcore_sc_set_prefab_data(sim, prefab_text) == 0);
        return;
    }
    at += (size_t)snprintf(text + at, sizeof text - at, "CREW_NAMES\n{\n lastName = Testman\n");
    for (g = 0; g < 4; ++g) {
        at += (size_t)snprintf(text + at, sizeof text - at, " %s\n {\n", tables[g]);
        for (i = 0; i < 40; ++i)
            at += (size_t)snprintf(text + at, sizeof text - at, "  Element = Syn%c%c%c\n", "MFST"[g], 'a' + i / 26, 'a' + i % 26);
        at += (size_t)snprintf(text + at, sizeof text - at, " }\n");
    }
    at += (size_t)snprintf(text + at, sizeof text - at,
                           "}\nREPUTATION_CURVES\n{\n addition\n {\n  key = 0 1\n }\n subtraction\n {\n  key = 0 1\n }\n}\n");
    CHECK(at < sizeof text);
    CHECK(kspcore_sc_set_prefab_data(sim, text) == 0);
}

/* ---- the save ----------------------------------------------------------------------------------------------------------------- */

static kspcore_confignode* scenario(const kspcore_confignode* root, const char* name) {
    const kspcore_confignode* game = child(root, "GAME", 0);
    kspcore_confignode* s;
    int i;
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
        if (strcmp(text_of(s, "name"), name) == 0) return s;
    CHECK(0 && "no such SCENARIO");
    return NULL;
}

typedef struct career {
    double funds, science, reputation;
    int vessels;
} career;

static career read_career(const char* file) {
    career c;
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* state = flight_state(root);
    c.funds = number(scenario(root, "Funding"), "funds");
    c.science = number(scenario(root, "ResearchAndDevelopment"), "sci");
    c.reputation = number(scenario(root, "Reputation"), "rep");
    for (c.vessels = 0; kspcore_confignode_get_node(state, "VESSEL", c.vessels) != NULL; ++c.vessels) {
    }
    kspcore_confignode_release(root);
    return c;
}

/* the save of the game as it is now (the scene's modules write themselves) */
static career saved(const char* file) {
    save(file);
    return read_career(file);
}

static void value(const char* name, double v) { printf("value %s %.6f\n", name, v); }

/* the roster entry of `kerbal` in the save: "<state>" */
static void roster_state(const char* file, const char* kerbal, char* out, size_t size) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* roster = child(child(root, "GAME", 0), "ROSTER", 0);
    const kspcore_confignode* k;
    int i;
    out[0] = 0;
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL; ++i)
        if (strcmp(text_of(k, "name"), kerbal) == 0) snprintf(out, size, "%s", text_of(k, "state"));
    kspcore_confignode_release(root);
}

/* a new career with 500000 funds, loaded from the main menu */
static void new_career(const char* folder) {
    kspcore_confignode* root;
    save_folder = folder;
    printf("-- %s\n", folder);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_CAREER, folder) == 1);
    prefab();
    go(SCENE_SPACECENTER);
    frames(1500); /* the contract system offers its first contracts */
    save("persistent");
    go(SCENE_MAINMENU);
    root = load_save("persistent");
    set_value(scenario(root, "Funding"), "funds", "500000");
    store_save(root, "persistent");
    kspcore_confignode_release(root);
    CHECK(kspcore_game_load(sim, folder, "persistent") == 1);
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(100);
}

/* runs the part window's event `name` on the first part that shows it and, when `title` is given, shows it with that name */
static void part_event(const char* name, const char* title) {
    kspcore_part_window_item items[64];
    int skip;
    for (skip = 0; skip < 32; ++skip) {
        const uint32_t id = part_with_button(0, name, skip);
        size_t k, count;
        CHECK(id != 0);
        count = kspcore_part_window(sim, id, items, 64);
        for (k = 0; k < count && k < 64; ++k)
            if (items[k].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[k].name, name) == 0 &&
                (title == NULL || strcmp(items[k].gui_name, title) == 0)) {
                command(KSPCORE_CMD_PART_EVENT, (int)id, items[k].module_index + 1, 0.0, 0.0, name);
                return;
            }
    }
    CHECK(0 && "no part with that event");
}

/* the space center the flight asked for is loaded; the recovery runs KSCFrameDelay frames later */
static void arrive(void) {
    CHECK(requested_scene() == SCENE_SPACECENTER);
    scene(SCENE_SPACECENTER);
    frames(20);
}

#endif
