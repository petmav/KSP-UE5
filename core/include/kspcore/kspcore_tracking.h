/*
 * kspcore C ABI v2, domain header "tracking" (WP-44c): a tracking station of our own design. Core owns the list (search, filters, sorting),
 * the vessel and body panels, what can be done with the selected vessel and why not, and every text; the shell lays them out.
 *
 * The scene: kspcore_game_load_scene(KSPCORE_SCENE_TRACKSTATION) + kspcore_scene_loaded. It reads "persistent" of the game's save folder
 * (save a running flight with kspcore_game_save first), puts its vessels on rails at the saved time and writes "persistent" after every
 * change and when the scene is left (kspcore_game_load_scene of another scene, fly, exit to the main menu).
 *
 * Per frame: kspcore_input_set_frame, kspcore_commands_submit, kspcore_frame, then kspcore_snapshot (bodies, vessels, map camera in
 * camera.map_*), kspcore_view_orbits (every vessel's and body's line, as on the open map), kspcore_tracking_get.
 * Time warp: KSPCORE_CMD_TIME_WARP_INDEX (kspcore_frame.h) and the warp keys; KSPCORE_CMD_TRACKING_WARP_TO. The map camera reads the
 * mouse of the input frame as the map of a flight does.
 *
 * Lifetime: every pointer is valid until the next kspcore_frame, kspcore_scene_loaded or kspcore_sim_destroy.
 * Numbers are raw (metres, seconds, tonnes, degrees); the shell formats them. Structs grow by appended fields only (struct_size).
 */
#ifndef KSPCORE_TRACKING_H
#define KSPCORE_TRACKING_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- commands (kspcore_commands_submit; this domain's kinds are 150..169) ----------------------------------------------------- */

#define KSPCORE_CMD_TRACKING_SELECT 150        /* i0: vessel id, 0: none. A tracked vessel is also focused. */
#define KSPCORE_CMD_TRACKING_SEARCH 151        /* text: part of a name, "" or NULL: all */
#define KSPCORE_CMD_TRACKING_FILTER_TYPES 152  /* i0: the KSPCORE_FILTER_* bits (kspcore_view.h) that are shown */
#define KSPCORE_CMD_TRACKING_FILTER_BODY 153   /* i0: body id, -1: all */
#define KSPCORE_CMD_TRACKING_SORT 154          /* i0: KSPCORE_TRACKING_SORT_*, i1: 1 reversed */
#define KSPCORE_CMD_TRACKING_FOCUS 155         /* i0: KSPCORE_TRACKING_FOCUS_*, i1: vessel id or body id */
#define KSPCORE_CMD_TRACKING_WARP_TO 156       /* d0: universal time (TimeWarp.WarpTo); warp index 0 cancels */
#define KSPCORE_CMD_TRACKING_FLY 157           /* i0: vessel id */
#define KSPCORE_CMD_TRACKING_RENAME 158        /* i0: vessel id, text: the new name */
#define KSPCORE_CMD_TRACKING_SET_TYPE 159      /* i0: vessel id, i1: VesselType */
#define KSPCORE_CMD_TRACKING_RECOVER 160       /* i0: vessel id */
#define KSPCORE_CMD_TRACKING_END 161           /* i0: vessel id, i1: 0 ask (confirm_vessel is set), 1 confirmed */
#define KSPCORE_CMD_TRACKING_CANCEL 162        /* drops the question of KSPCORE_CMD_TRACKING_END */
#define KSPCORE_CMD_TRACKING_TRACK 163         /* i0: vessel id, i1: 1 start tracking an unknown object, 0 stop */

#define KSPCORE_TRACKING_SORT_NAME 0
#define KSPCORE_TRACKING_SORT_NEWEST 1
#define KSPCORE_TRACKING_SORT_NEXT_EVENT 2
#define KSPCORE_TRACKING_SORT_DISTANCE 3

#define KSPCORE_TRACKING_FOCUS_VESSEL 0
#define KSPCORE_TRACKING_FOCUS_BODY 1

#define KSPCORE_TRACKING_EVENT_NONE 0
#define KSPCORE_TRACKING_EVENT_MANEUVER 1
#define KSPCORE_TRACKING_EVENT_PERIAPSIS 2
#define KSPCORE_TRACKING_EVENT_APOAPSIS 3

#define KSPCORE_TRACKING_ROW_SELECTED 0x1u
#define KSPCORE_TRACKING_ROW_FOCUSED 0x2u
#define KSPCORE_TRACKING_ROW_UNKNOWN 0x4u      /* an untracked object: only its name line, place and size class are known */
#define KSPCORE_TRACKING_ROW_RECOVERABLE 0x8u

/* actions, the index into kspcore_tracking_vessel.refusal */
#define KSPCORE_TRACKING_ACTION_FLY 0
#define KSPCORE_TRACKING_ACTION_RENAME 1
#define KSPCORE_TRACKING_ACTION_CHANGE_TYPE 2
#define KSPCORE_TRACKING_ACTION_RECOVER 3
#define KSPCORE_TRACKING_ACTION_END 4
#define KSPCORE_TRACKING_ACTION_TRACK 5
#define KSPCORE_TRACKING_ACTION_STOP_TRACKING 6
#define KSPCORE_TRACKING_ACTION_COUNT 7

typedef struct kspcore_tracking_row {
    uint32_t struct_size;
    uint32_t vessel_id;       /* the snapshot vessel id */
    uint32_t flags;           /* KSPCORE_TRACKING_ROW_* */
    int32_t type;             /* VesselType */
    int32_t body_id;          /* -1: none */
    int32_t situation;        /* Vessel.Situations */
    int32_t crew_count;
    int32_t next_event;       /* KSPCORE_TRACKING_EVENT_* */
    double mission_time;      /* seconds since launch */
    double launch_time;       /* UT */
    double next_maneuver_ut;  /* -1: no manoeuvre ahead */
    double next_event_ut;     /* valid when next_event != 0 */
    double distance;          /* metres from the home world's centre, -1 unknown */
    const char* name;
    const char* type_text;
    const char* place_text;   /* body and situation in plain words */
    const char* body_name;
} kspcore_tracking_row;

typedef struct kspcore_tracking_view {
    uint32_t struct_size;
    int32_t valid;            /* 1 in the tracking station */
    double ut;
    uint32_t row_count;
    uint32_t total_count;     /* vessels of the save, before search and filters */
    const kspcore_tracking_row* rows;
    int32_t filter_types, filter_body, sort_key, sort_descending;
    const char* search;
    uint32_t selected_vessel; /* 0: none */
    uint32_t focus_vessel;    /* 0: the focus is a body */
    int32_t focus_body;       /* -1: the focus is a vessel */
    uint32_t confirm_vessel;  /* not 0: ask confirm_text, answer END with i1 1 or CANCEL */
    const char* confirm_text;
    int32_t last_command;     /* the last KSPCORE_CMD_TRACKING_* action and whether it worked */
    int32_t last_ok;
    const char* message;      /* what happened, or why not */
    uint32_t message_serial;  /* counts the messages */
} kspcore_tracking_view;

typedef struct kspcore_tracking_resource {
    const char* name;
    const char* title;
    double amount, max_amount;
} kspcore_tracking_resource;

typedef struct kspcore_tracking_crew {
    const char* name;
    const char* trait;        /* "Pilot", "Engineer", "Scientist", "Tourist" */
} kspcore_tracking_crew;

/* the panel of the selected vessel */
typedef struct kspcore_tracking_vessel {
    uint32_t struct_size;
    int32_t valid;            /* 0: nothing is selected */
    kspcore_tracking_row row;
    int32_t has_orbit;        /* 0: landed, or unknown */
    int32_t part_count;
    double apoapsis_altitude, periapsis_altitude, inclination, eccentricity, semi_major_axis;
    double period;            /* infinite for an open orbit */
    double time_to_apoapsis, time_to_periapsis;
    double latitude, longitude, altitude;
    double mass;              /* tonnes */
    double maneuver_delta_v;  /* of row.next_maneuver_ut */
    int32_t object_size_class; /* 0 = A ..; -1: one of your craft */
    uint32_t crew_count, resource_count;
    const kspcore_tracking_crew* crew;
    const kspcore_tracking_resource* resources;
    uint32_t allowed_types;   /* bit per VesselType it may be given */
    const char* refusal[KSPCORE_TRACKING_ACTION_COUNT]; /* "" : allowed; else the reason in words */
} kspcore_tracking_vessel;

typedef struct kspcore_tracking_body {
    uint32_t struct_size;
    int32_t body_id;
    int32_t parent_id;        /* -1: the root body */
    int32_t vessel_count;     /* tracked vessels around or on it */
    const char* name;
    const char* description;
    double radius, mass, surface_gravity;          /* m, kg, m/s^2 */
    int32_t rotates, tidally_locked, atmosphere, atmosphere_oxygen;
    double rotation_period, solar_day_length;      /* s */
    double atmosphere_depth;                       /* m */
    double sphere_of_influence;                    /* m, infinite for the root */
    int32_t has_orbit, moon_count;
    double semi_major_axis, orbit_period, inclination, eccentricity, apoapsis_altitude, periapsis_altitude;
    const int32_t* moons;     /* body ids */
} kspcore_tracking_body;

/* ---- calls -------------------------------------------------------------------------------------------------------------------- */

/* NULL without a sim (kspcore_last_error); outside the tracking station valid = 0 and everything empty. */
const kspcore_tracking_view* kspcore_tracking_get(const kspcore_sim* sim);
const kspcore_tracking_vessel* kspcore_tracking_selected(const kspcore_sim* sim);
/* 1 and *out filled; 0 outside the tracking station or for an unknown body id. The strings are valid until the next call of this. */
int kspcore_tracking_body_info(const kspcore_sim* sim, int32_t body_id, kspcore_tracking_body* out);

/* The one table of texts (the screen's labels, places, reasons, messages), by key; "{0}" and "{1}" are filled in by core. A translation
 * replaces entries. kspcore_tracking_text returns "" for an unknown key, kspcore_tracking_set_text 0. */
const char* kspcore_tracking_text(const char* key);
int kspcore_tracking_set_text(const char* key, const char* value);
int kspcore_tracking_text_count(void);
const char* kspcore_tracking_text_key(int index);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_TRACKING_H */
