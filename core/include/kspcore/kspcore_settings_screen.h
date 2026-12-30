/*
 * kspcore C ABI, domain header "settings screen" (WP-50b): KSP's settings screen (main menu "Settings") and the pause menu's
 * "Settings" (MiniSettings), as a model a shell draws: tabs, screens, rows with title, kind, range and value text, the binding
 * dialog, the keyboard layout page and the buttons. The rules of kspcore_game.h apply (struct_size first, no exceptions, 0 / NULL
 * and kspcore_last_error on failure). The model is ksp/ui/settings_screen.hpp.
 *
 *     kspcore_settings_use_file(path)                 once: the settings.cfg the shell owns (read now if a game is up, and at the
 *                                                     next game start); never a file of the game folder
 *     kspcore_settings_screen_open(sim, &params)      one screen at a time
 *       page_count / page_get / page_show             a tab (or sub tab) screen; rows exist once the page has been shown
 *       section_get / page_row / row_get / choice_text
 *       set_value / press / axis_* / bind_* / popup_*
 *       apply / accept / revert / cancel / reset      then change_count / change_get: what the shell has to hand to the engine
 *     kspcore_settings_screen_close(sim)
 *
 * Returned strings are UTF-8 and stay valid until the next call of the same function.
 */
#ifndef KSPCORE_SETTINGS_SCREEN_H
#define KSPCORE_SETTINGS_SCREEN_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"
#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* row kinds (ksp::ui::SettingsRowKind) */
#define KSPCORE_ROW_TOGGLE 0         /* press or set_value 0/1 */
#define KSPCORE_ROW_BIT_TOGGLE 1
#define KSPCORE_ROW_PPFX_TOGGLE 2
#define KSPCORE_ROW_TRACKIR_TOGGLE 3
#define KSPCORE_ROW_FLOAT_SLIDER 4   /* set_value: the slider position, min..max */
#define KSPCORE_ROW_INT_SLIDER 5
#define KSPCORE_ROW_CHOICE_SLIDER 6  /* set_value: the choice index */
#define KSPCORE_ROW_CHOICE_BUTTONS 7 /* press -1 / +1 */
#define KSPCORE_ROW_AXIS_SCALE 8
#define KSPCORE_ROW_LABEL 9
#define KSPCORE_ROW_GROUP_TITLE 10
#define KSPCORE_ROW_KEY_BINDING 11   /* bind_begin, variant 0 primary / 1 secondary */
#define KSPCORE_ROW_AXIS_BINDING 12  /* bind_begin; axis_invert / axis_sensitivity / axis_deadzone */
#define KSPCORE_ROW_LAYOUT_OS 13
#define KSPCORE_ROW_LAYOUT_SELECT 14 /* press -1 / +1 (may open a popup) */
#define KSPCORE_ROW_LAYOUT_APPLY 15  /* press (opens a popup) */
#define KSPCORE_ROW_BUTTON 16        /* press */

#define KSPCORE_SETTINGS_SCREEN_MAIN 0
#define KSPCORE_SETTINGS_SCREEN_MINI 1

#define KSPCORE_SETTINGS_POPUP_NONE 0
#define KSPCORE_SETTINGS_POPUP_LAYOUT_CHANGE 1
#define KSPCORE_SETTINGS_POPUP_LAYOUT_REBIND 2

typedef struct kspcore_settings_screen_params {
    uint32_t struct_size;
    int32_t kind;                  /* KSPCORE_SETTINGS_SCREEN_* */
    const char* data_dir;          /* holds settings_screen.cfg (core/data); NULL: kspcore_game_config.data_dir */
    const char* settings_cfg_path; /* the file apply / accept / reset write */
    const int32_t* resolutions;    /* width, height pairs: Screen.resolutions */
    uint32_t resolution_count;     /* pairs */
    int32_t screen_width;
    int32_t screen_height;
    int32_t ui_camera_width;       /* UIMasterController.uiCamera.pixelWidth; 0: screen_width */
    const char* locale_name;       /* the system layout's native name; NULL: the OS answer */
    const char* const* joystick_names;
    uint32_t joystick_count;
    int32_t in_flight;             /* the pause menu in flight shows the flight UI scales */
    int32_t making_history;        /* the Making History expansion is installed */
} kspcore_settings_screen_params;

typedef struct kspcore_settings_page {
    uint32_t struct_size;
    int32_t tab, sub_tab;       /* sub_tab -1: the tab has none */
    const char* tab_title;
    const char* sub_tab_title;  /* "" without sub tabs */
    const char* window;         /* the prefab window class, e.g. "SettingsInput" */
    int32_t columns;
    int32_t section_count;
    int32_t row_count;
    int32_t shown;
} kspcore_settings_page;

typedef struct kspcore_settings_section {
    uint32_t struct_size;
    const char* title;
    int32_t column;
    int32_t use_modes;
} kspcore_settings_section;

typedef struct kspcore_settings_row {
    uint32_t struct_size;
    int32_t kind;              /* KSPCORE_ROW_* */
    int32_t page, section, column;
    const char* title;
    const char* title_tag;     /* the #autoLOC tag, "" for the pause menu's rows */
    const char* setting;       /* the GameSettings field (path) behind the row, "" none */
    const char* value_text;
    const char* second_text;   /* the secondary binding */
    double value;              /* toggles 0/1, sliders the value, choices the index */
    double min, max, step;     /* step 0: continuous */
    int32_t choice_count;
    int32_t enabled;
    int32_t initialised;       /* 0 until the page has been shown */
    int32_t highlighted;       /* the UI scale above the suggested maximum (drawn red) */
    /* axis binding rows, [0] primary [1] secondary */
    int32_t inverted[2];
    float sensitivity[2];      /* slider positions 0..1 */
    float deadzone[2];
    const char* sensitivity_text[2];
    const char* deadzone_text[2];
    /* labels */
    const char* color;         /* "#RRGGBB" as the prefab writes it, "" default */
    int32_t font_size;
} kspcore_settings_row;

typedef struct kspcore_settings_binding {
    uint32_t struct_size;
    int32_t active, axis_type, secondary;
    int32_t modes_shown;       /* the Staging / Docking toggles are there */
    int32_t mode;              /* InputBindingModes: 1 staging, 2 docking translation, 4 docking rotation, -1 any */
    const char* title;
    const char* description;
    const char* current;       /* "current assignment" text */
} kspcore_settings_binding;

typedef struct kspcore_settings_change {
    uint32_t struct_size;
    const char* name;  /* the settings.cfg value or node */
    const char* value; /* "" for a node */
    int32_t engine;    /* GameSettings.ApplySettings hands it to the engine: the shell applies it */
} kspcore_settings_change;

typedef struct kspcore_settings_text {
    uint32_t struct_size;
    const char* group;  /* SCREEN, REBIND_POPUP, LAYOUT_POPUP, AXIS_ROW, BINDING_DIALOG, MINI */
    const char* object; /* the prefab object name (MINI: the tag) */
    const char* text;
} kspcore_settings_text;

int kspcore_settings_use_file(const char* settings_cfg_path);

int kspcore_settings_screen_open(kspcore_sim* sim, const kspcore_settings_screen_params* params);
int kspcore_settings_screen_close(kspcore_sim* sim);
int kspcore_settings_screen_closed(kspcore_sim* sim); /* 1: none open, or accept / cancel / reset closed it */

uint32_t kspcore_settings_screen_page_count(kspcore_sim* sim);
int kspcore_settings_screen_page_get(kspcore_sim* sim, uint32_t page, kspcore_settings_page* out);
int kspcore_settings_screen_page_show(kspcore_sim* sim, uint32_t page);
int kspcore_settings_screen_section_get(kspcore_sim* sim, uint32_t page, uint32_t section, kspcore_settings_section* out);
/* the screen-wide row index of the page's i-th row; -1 none */
int32_t kspcore_settings_screen_page_row(kspcore_sim* sim, uint32_t page, uint32_t i);
uint32_t kspcore_settings_screen_row_count(kspcore_sim* sim);
int kspcore_settings_screen_row_get(kspcore_sim* sim, uint32_t row, kspcore_settings_row* out);
const char* kspcore_settings_screen_choice_text(kspcore_sim* sim, uint32_t row, int32_t choice);

int kspcore_settings_screen_set_value(kspcore_sim* sim, uint32_t row, double value);
int kspcore_settings_screen_press(kspcore_sim* sim, uint32_t row, int32_t direction);
int kspcore_settings_screen_axis_invert(kspcore_sim* sim, uint32_t row, int32_t variant, int32_t inverted);
int kspcore_settings_screen_axis_sensitivity(kspcore_sim* sim, uint32_t row, int32_t variant, float position);
int kspcore_settings_screen_axis_deadzone(kspcore_sim* sim, uint32_t row, int32_t variant, float position);

int kspcore_settings_screen_bind_begin(kspcore_sim* sim, uint32_t row, int32_t variant);
int kspcore_settings_screen_bind_get(kspcore_sim* sim, kspcore_settings_binding* out);
int kspcore_settings_screen_bind_mode(kspcore_sim* sim, int32_t mode_bit);
/* one frame of the dialog (keys down / held, axes, typed text); 1: the assignment changed. Do not also feed the game this frame. */
int kspcore_settings_screen_bind_update(kspcore_sim* sim, const kspcore_input_frame* input);
int kspcore_settings_screen_bind_clear(kspcore_sim* sim);
int kspcore_settings_screen_bind_accept(kspcore_sim* sim);
int kspcore_settings_screen_bind_cancel(kspcore_sim* sim);

int kspcore_settings_screen_popup(kspcore_sim* sim, const char** text); /* KSPCORE_SETTINGS_POPUP_* */
int kspcore_settings_screen_popup_answer(kspcore_sim* sim, int32_t yes);

int kspcore_settings_screen_apply(kspcore_sim* sim);
int kspcore_settings_screen_accept(kspcore_sim* sim);
int kspcore_settings_screen_revert(kspcore_sim* sim);
int kspcore_settings_screen_cancel(kspcore_sim* sim);
int kspcore_settings_screen_reset(kspcore_sim* sim); /* the shell asks its "are you sure" first */

uint32_t kspcore_settings_screen_change_count(kspcore_sim* sim);
int kspcore_settings_screen_change_get(kspcore_sim* sim, uint32_t i, kspcore_settings_change* out);
uint32_t kspcore_settings_screen_text_count(kspcore_sim* sim);
int kspcore_settings_screen_text_get(kspcore_sim* sim, uint32_t i, kspcore_settings_text* out);

#ifdef __cplusplus
}
#endif

#endif
