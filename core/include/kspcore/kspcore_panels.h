/*
 * WP-43d: the flight information panels as view models: the map view's knowledge base panels, the action groups panel, the temperature
 * gauges, the crew portraits and the time warp / date read-outs. Core decides which panel exists, what every line says and what every
 * button does; the shell draws. Flight only. Additions only: KSPCORE_ABI_VERSION stays 2.
 *
 * Texts are KSP's, localised, TextMeshPro colour tags included. Pointers are valid until the next call of the same function on the thread.
 * Every query returns 0 (or an empty list) outside flight.
 */
#ifndef KSPCORE_PANELS_H
#define KSPCORE_PANELS_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- knowledge base (KnowledgeBase.cs, KbApp_*.cs): the panels at the side of the map view ------------------------------------- */

#define KSPCORE_KB_NONE 0 /* KbApp.KbTargetType */
#define KSPCORE_KB_VESSEL 1
#define KSPCORE_KB_BODY 2
#define KSPCORE_KB_UNOWNED 3

#define KSPCORE_KB_APP_PLANET_INFO 1
#define KSPCORE_KB_APP_PLANET_PARAMETERS 2
#define KSPCORE_KB_APP_PLANET_RESOURCES 3
#define KSPCORE_KB_APP_VESSEL_INFO 4
#define KSPCORE_KB_APP_VESSEL_CREW 5
#define KSPCORE_KB_APP_UNOWNED_INFO 6

typedef struct kspcore_kb_app {
    uint32_t struct_size;
    int32_t id;             /* KSPCORE_KB_APP_* */
    const char* name;       /* the prefab's appName, e.g. "Vessel Info" */
    const char* title;      /* the frame's title, localised */
} kspcore_kb_app;

typedef struct kspcore_kb_view {
    uint32_t struct_size;
    int32_t shown;          /* the map view is shown and something is focused */
    int32_t target_type;    /* KSPCORE_KB_* of the map's focus */
    uint32_t vessel_id;     /* snapshot vessel id, 0: none */
    int32_t body_id;        /* snapshot body id, -1: none */
    uint32_t app_count;     /* the buttons of this focus, in the toolbar's order */
    const kspcore_kb_app* apps;
} kspcore_kb_view;

/* 1 with *out filled in flight, 0 otherwise. */
int kspcore_kb(kspcore_sim* sim, kspcore_kb_view* out);

#define KSPCORE_KB_ROW_NAME 0      /* label: the frame's heading (the focused object's name) */
#define KSPCORE_KB_ROW_SECTION 1   /* label: a collapsible section's heading */
#define KSPCORE_KB_ROW_PAIR 2      /* label, value */
#define KSPCORE_KB_ROW_TEXT 3      /* label: a block of text */
#define KSPCORE_KB_ROW_BOX 4       /* label: the type line, icon: the icon's state name */
#define KSPCORE_KB_ROW_FLAG 5      /* value: the flag texture's url */
#define KSPCORE_KB_ROW_CREW 6      /* label: name, value: seat, extra: trait, number: experience level (stars), icon: texture name */
#define KSPCORE_KB_ROW_SIGNAL 7    /* label, number: signal strength 0..1 (the slider) */
#define KSPCORE_KB_ROW_RESOURCE 8  /* label: resource, value: percentage, number: abundance fraction, share: its part of the pie */

typedef struct kspcore_kb_row {
    uint32_t struct_size;
    int32_t kind;           /* KSPCORE_KB_ROW_* */
    const char* label;
    const char* value;
    const char* extra;
    const char* icon;
    double number;
    double share;
} kspcore_kb_row;

/* The lines of one panel of the current focus, top to bottom, as KSP builds and updates them; 0 for a panel the focus does not have. */
size_t kspcore_kb_panel(kspcore_sim* sim, int32_t app_id, const kspcore_kb_row** out);

/* Planet resources: i0: 0 surface, 1 ocean, 2 atmosphere (the tabs). */
#define KSPCORE_CMD_KB_RESOURCE_TAB 430
/* i0: 0 sort by name, 1 by abundance; i1: 1 ascending, 0 descending */
#define KSPCORE_CMD_KB_RESOURCE_SORT 431

/* ---- action groups (ActionGroupsApp.cs, ActionGroupsPanel.cs, ActionGroupsFlightController.cs) -------------------------------- */

typedef struct kspcore_action_app {
    uint32_t struct_size;
    int32_t available;         /* the launcher button exists (the building's level unlocks action groups) */
    int32_t group_override;    /* 0..4: the set the action keys fire */
    int32_t additional;        /* GameSettings.ADDITIONAL_ACTION_GROUPS: 5 buttons, else 1 */
    int32_t button_count;
    const char* override_text; /* the number on the launcher button, "" for 0 */
    const char* buttons[5];    /* the set buttons' texts; group_override's one is on */
    const char* edit_text;     /* "Edit Action Groups"; hidden in the map view */
    int32_t edit_shown;
    int32_t editor_open;       /* the action group editor (below) is open */
    uint32_t groups_on;        /* the vessel's action groups that are on, KSPActionGroup flags */
} kspcore_action_app;

/* 1 with *out filled in flight, 0 otherwise. */
int kspcore_action_groups_app(kspcore_sim* sim, kspcore_action_app* out);

#define KSPCORE_CMD_ACTION_SET_SELECT 432 /* i0: 0..4, the panel's buttons (Vessel.SetGroupOverride) */
#define KSPCORE_CMD_ACTION_SET_STEP 433   /* i0: +1 SelectNext, -1 SelectPrev */
/* i0: 1 open ("Edit Action Groups"), 0 close. While open: staging, vessel switching and the map are locked, half a second later the
 * game stands still, and the KSPCORE_CMD_EDITOR_ACTION_* commands and kspcore_editor_action_* queries of kspcore_editor.h work on the
 * active vessel (part ids are snapshot part ids). The pause key closes it. */
#define KSPCORE_CMD_ACTION_EDITOR 434

/* ---- temperature gauges (TemperatureGaugeSystem.cs, TemperatureGauge.cs, FlightOverlays.cs) ----------------------------------- */

typedef struct kspcore_temperature_gauge {
    uint32_t struct_size;
    uint32_t part_id;
    int32_t gauge_shown;    /* draw the bar at the part's screen position, nearest to the camera first */
    int32_t highlight;      /* edge highlight on the part (kspcore_part_state carries the rim colour too) */
    float value;            /* max(skin / skinMax, core / max), 0..1 */
    float color[4];         /* the bar's fill */
    float highlight_color[4];
} kspcore_temperature_gauge;

typedef struct kspcore_temperature_view {
    uint32_t struct_size;
    int32_t active;         /* gauges exist: mode >= 1 and the flight camera */
    int32_t mode;           /* GameSettings.TEMPERATURE_GAUGES_MODE: bit 0 gauges, bit 1 highlights (F10) */
    int32_t overlay;        /* the temperature colour overlay (F11) */
    uint32_t gauge_count;   /* one per part with a thermal mass */
    const kspcore_temperature_gauge* gauges;
} kspcore_temperature_view;

int kspcore_temperature(kspcore_sim* sim, kspcore_temperature_view* out);

#define KSPCORE_CMD_TEMPERATURE_GAUGES 435  /* as F10: the next mode, saved, with KSP's screen message */
#define KSPCORE_CMD_TEMPERATURE_OVERLAY 436 /* as F11 */

/* ---- crew portraits (KerbalPortraitGallery.cs, KerbalPortrait.cs) ------------------------------------------------------------- */

#define KSPCORE_PORTRAITS_IVA 0 /* KerbalPortraitGallery.GalleryMode */
#define KSPCORE_PORTRAITS_EVA 1

#define KSPCORE_KERBAL_BAILED_OUT 0 /* Kerbal.States */
#define KSPCORE_KERBAL_DEAD 1
#define KSPCORE_KERBAL_NO_SIGNAL 2
#define KSPCORE_KERBAL_ALIVE 3

typedef struct kspcore_portrait {
    uint32_t struct_size;
    uint32_t part_id;
    const char* name;
    const char* role;           /* experienceTrait.TypeName */
    int32_t level;
    int32_t state;              /* KSPCORE_KERBAL_*: the static picture while not alive (NO_SIGNAL for 3 s after the vessel appears) */
    int32_t visible;            /* inside the gallery's window */
    int32_t buttons_shown;      /* the IVA and EVA buttons exist (IVA gallery; shown on hover) */
    int32_t iva_enabled, eva_enabled; /* the clicks are KSPCORE_CMD_IVA_CAMERA and the EVA command of kspcore_eva.h */
    const char* iva_tooltip;    /* "" while disabled */
    const char* eva_tooltip;    /* the reason it is locked while disabled */
    int32_t gee_shown;          /* the difficulty setting "kerbal G limits" */
    float gee_fill;             /* 0..1 */
    const char* gee_tooltip;
} kspcore_portrait;

typedef struct kspcore_portrait_view {
    uint32_t struct_size;
    int32_t mode;               /* KSPCORE_PORTRAITS_* */
    int32_t capacity, max_capacity, first;
    int32_t arrows_shown, left_enabled, right_enabled;
    int32_t add_shown, remove_shown;       /* the slot buttons while the pointer is over the gallery */
    int32_t add_shown_idle, remove_shown_idle; /* and while it is not */
    int32_t add_enabled, remove_enabled;
    int32_t picture_enabled;    /* EVA gallery: GameSettings.EVA_SHOW_PORTRAIT */
    uint32_t portrait_count;
    const kspcore_portrait* portraits;
} kspcore_portrait_view;

/* Builds the vessel's interiors on the first call, as KSP has them for the active vessel. */
int kspcore_portraits(kspcore_sim* sim, kspcore_portrait_view* out);

#define KSPCORE_CMD_PORTRAIT_SCROLL 437 /* i0: -1 left, +1 right */
#define KSPCORE_CMD_PORTRAIT_SLOTS 438  /* i0: +1 add slot, -1 remove slot */

/* ---- time warp and the clocks (UITimeWarpController.cs, METDisplay.cs, UIPlanetariumDateTime.cs) ------------------------------- */

#define KSPCORE_CLOCK_GREEN 0
#define KSPCORE_CLOCK_YELLOW 1
#define KSPCORE_CLOCK_RED 2
#define KSPCORE_CLOCK_PAUSED 3

typedef struct kspcore_time_view {
    uint32_t struct_size;
    int32_t mode;              /* 0 rails, 1 physics */
    int32_t rate_index;        /* which arrow image is lit */
    float rate;
    int32_t high_shown;        /* the rails arrows; else the physics arrows */
    int32_t max_rails_index;   /* the highest rails rate TimeWarp.setRate would give here (getMaxOnRailsRateIdx with its look ahead) */
    const char* tooltips[8];   /* of the eight buttons in this mode */
    int32_t met_mode;          /* 0 mission time, 1 universal time */
    const char* clock_text;
    const char* clock_button_text;
    int32_t clock_color;       /* KSPCORE_CLOCK_*: red and yellow when the frame took too long */
    const char* date_text;     /* "Year 1, Day 1 - 0h, 00m" (the space centre's and tracking station's readout) */
} kspcore_time_view;

int kspcore_time_readout(kspcore_sim* sim, kspcore_time_view* out);

#define KSPCORE_CMD_TIME_WARP_BUTTON 439  /* i0: 0..7, one of the eight arrow buttons */
#define KSPCORE_CMD_CLOCK_MODE 440        /* the button beside the clock: mission time / universal time */

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_PANELS_H */
