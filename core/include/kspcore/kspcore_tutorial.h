/*
 * WP-57a: the tutorials ("Training" in the main menu) and the stock scenarios. The list is the main menu's load dialog
 * (ScenarioLoadDialog), a start goes the menu's way (MainMenu.OnScenarioLoadDismiss: the stock save through the upgrade pipeline,
 * a resume folder <saves_dir>/<training|scenarios>/<name>/), and a training's lesson runs as the ScenarioModule its save names.
 * Core decides which page shows, what it says and when it is done; the shell draws the window and the instructor. Additions
 * only: KSPCORE_ABI_VERSION stays 2.
 *
 * Texts are KSP's, localised. Pointers are valid until the next call of the same function on the thread.
 */
#ifndef KSPCORE_TUTORIAL_H
#define KSPCORE_TUTORIAL_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the list (ScenarioLoadDialog) and the start ----------------------------------------------------------------------------- */

#define KSPCORE_TRAINING_SCENARIOS 0 /* ScenarioLoadDialog.ScenarioSet: <game_root>/saves/scenarios */
#define KSPCORE_TRAINING_TUTORIALS 1 /* <game_root>/saves/training */

typedef struct kspcore_training {
    uint32_t struct_size;
    int32_t supported;       /* a training: its lesson is ported (else it loads without one); a scenario: 1 */
    int32_t compatible;      /* 0: the dialog greys it out */
    int32_t resumable;       /* <saves_dir>/<set>/<name>/persistent.sfs exists: a start continues it unless restart is asked */
    const char* name;        /* the file name without .sfs */
    const char* title;
    const char* description; /* the game's, line breaks and TextMeshPro tags included */
    const char* banner;      /* <game_root>-relative .png (default.png when the save has none); "" when neither exists */
    const char* lesson;      /* the save's SCENARIO class Tutorial*, "" none */
    const char* link_caption;
    const char* link_url;
} kspcore_training;

/* Reads the set's saves (not the files of the SCENARIO_BLACKLIST) in file name order; the count. -1: error. */
int kspcore_training_count(kspcore_sim* sim, int set);
int kspcore_training_get(kspcore_sim* sim, int set, int index, kspcore_training* out);
/* The dialog's Load (restart != 0: the resume folder is deleted first, its Restart button). The flight scene load is pending. */
int kspcore_training_start(kspcore_sim* sim, int set, const char* name, int restart);

/* ---- the lesson's window and instructor -------------------------------------------------------------------------------------- */

#define KSPCORE_TUTORIAL_ITEM_LABEL 0
#define KSPCORE_TUTORIAL_ITEM_BOX 1       /* a label drawn in the skin's box style (values that change every frame) */
#define KSPCORE_TUTORIAL_ITEM_IMAGE 2
#define KSPCORE_TUTORIAL_ITEM_BUTTON 3
#define KSPCORE_TUTORIAL_ITEM_ROW_BEGIN 4 /* DialogGUIHorizontalLayout ... */
#define KSPCORE_TUTORIAL_ITEM_ROW_END 5   /* ... DialogGUILayoutEnd */

typedef struct kspcore_tutorial_item {
    uint32_t struct_size;
    int32_t kind;          /* KSPCORE_TUTORIAL_ITEM_* */
    const char* text;      /* label, button caption */
    const char* image;     /* texture url or asset name */
    float width, height;   /* picture size in UI units */
    float u, v, uw, vh;    /* picture uv rectangle */
    float r, g, b, a;      /* picture tint */
    int32_t enabled;       /* button: can be pressed now */
    int32_t reserved;
} kspcore_tutorial_item;

typedef struct kspcore_tutorial_window {
    uint32_t struct_size;
    int32_t shown;
    uint32_t serial;       /* a new window (even of the same page) has a new serial */
    uint32_t item_count;
    const char* title;
    const char* page;      /* the page's state name */
    /* MultiOptionDialog.dialogRect as PopupDialog uses it: x, y are fractions of the screen (from its bottom left) for the
     * window's anchor, width and height are UI units. The window's content starts with the instructor's portrait and name. */
    float x, y, width, height;
    const kspcore_tutorial_item* items;
} kspcore_tutorial_window;

typedef struct kspcore_tutorial_state {
    uint32_t struct_size;
    int32_t active;               /* a lesson is running and its window has not been closed */
    int32_t completed;            /* CompleteTutorial was called */
    int32_t instructor_shown;
    const char* lesson;           /* class name */
    const char* page;             /* current state, "" after the window closed */
    const char* instructor;       /* prefab name: Instructor_Gene, Instructor_Wernher */
    const char* character_name;   /* localised */
    const char* animation;        /* KerbalInstructor's field: anim_idle, anim_true_thumbUp ... */
    const char* animation_clip;
    uint32_t animation_serial;    /* goes up with every play */
    uint32_t sound_serial;        /* goes up with every voice clip */
    const char* sound;            /* voice clip name, "" none; played at the voice volume */
    uint64_t locked;              /* ControlTypes the lesson's input locks hold */
    int32_t navball_shown;        /* NavBallToggle: the map view's navball is open */
    int32_t navball_maneuver;     /* ... and in maneuver mode */
} kspcore_tutorial_state;

/* 1 with *out filled; 0 when the scene has no lesson. After a lesson has closed itself the state says which, and whether it was
 * completed (active 0, the strings ""). */
int kspcore_tutorial_get_state(kspcore_sim* sim, kspcore_tutorial_state* out);
int kspcore_tutorial_get_window(kspcore_sim* sim, kspcore_tutorial_window* out);

/* Commands (kspcore_command through the frame input, as every command). */
#define KSPCORE_CMD_TUTORIAL_PRESS 450  /* i0: the item's index, i1: the window's serial */
#define KSPCORE_CMD_TUTORIAL_NAVBALL 451 /* the map view's navball button (NavBallToggle) */
/* WP-57b. The shell tells which panel of the space center it shows, for the Science lesson (core has no panel state of its own).
 * i0: 0 none, 1 the R&D building is open (RnDBuilding.OnClicked: onGUIRnDComplexSpawn, if the game lets the player in), 2 its science
 * archives are shown. */
#define KSPCORE_CMD_TUTORIAL_PANEL 452

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_TUTORIAL_H */
