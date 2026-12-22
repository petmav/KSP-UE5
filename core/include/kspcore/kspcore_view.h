/*
 * kspcore C ABI v2, domain header "view" (ue5/DESIGN.md 1.3 and 6.3, WP-UE-04): the view-models of the flight HUD and of the map view.
 * Core owns the models (ksp/ui/flight_hud.hpp, ported from KSP's UI MonoBehaviours); the shell only draws what these structs hold.
 *
 * Lifetime: every pointer below is core-owned, refreshed once per kspcore_frame and valid until the next kspcore_frame,
 * kspcore_scene_loaded or kspcore_sim_destroy. Reading a view never changes the simulation. The getters answer NULL without a sim or a
 * game (kspcore_last_error); without a flight scene (or before its first frame) the struct is returned with valid = 0.
 *
 * Positions and rotations are in KSP's UI space for the navball (unit-ball local positions, x / y / z, quaternions x, y, z, w) and in
 * the dominant body frame of the snapshot (world metres minus the dominant body's position, core's world axes) for the orbit lines.
 * Strings are UTF-8, NUL terminated, truncated at a character boundary when they do not fit.
 *
 * Fields are only ever appended (struct_size rule of kspcore_frame.h). The element sizes of the arrays returned with a count are given by
 * their first member, struct_size.
 *
 * Commands go through kspcore_commands_submit (kspcore_frame.h). This domain's kinds start at 48. KSPCORE_CMD_MAP_VIEW
 * (kspcore_frame.h) switches the map, which the navball's and the orbit lines' views follow.
 */
#ifndef KSPCORE_VIEW_H
#define KSPCORE_VIEW_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_VIEW_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_CMD_CYCLE_SPEED_MODE 48 /* the click on the speed readout: SpeedDisplay.OnChangeMode -> FlightGlobals.CycleSpeedModes */
#define KSPCORE_CMD_ALTIMETER_MODE 49   /* AltitudeTumbler.ChangeAltimeterMode (ASL <-> AGL) */
#define KSPCORE_CMD_RESOURCE_MODE 50    /* the resource panel's options button: vessel totals <-> current stage (ResourceDisplay.cs:465) */

/* ---- navball (NavBall.cs, NavBallBurnVector.cs) ------------------------------------------------------------------------------ */

#define KSPCORE_MARKER_PROGRADE 0
#define KSPCORE_MARKER_RETROGRADE 1
#define KSPCORE_MARKER_NORMAL 2
#define KSPCORE_MARKER_ANTINORMAL 3
#define KSPCORE_MARKER_RADIAL_IN 4
#define KSPCORE_MARKER_RADIAL_OUT 5
#define KSPCORE_MARKER_TARGET 6       /* progradeWaypoint */
#define KSPCORE_MARKER_ANTITARGET 7   /* retrogradeWaypoint */
#define KSPCORE_MARKER_COUNT 8

typedef struct kspcore_navball_marker {
    uint8_t active;           /* GameObject.activeSelf */
    float local_position[3];  /* Transform.localPosition */
    float opacity;            /* the material's _Opacity */
} kspcore_navball_marker;

typedef struct kspcore_navball_view {
    uint32_t struct_size;
    uint8_t valid;
    float rotation[4];        /* navBall.rotation */
    float attitude[4];        /* attitudeGymbal */
    kspcore_navball_marker markers[KSPCORE_MARKER_COUNT];
    char heading[16];
    uint8_t maneuver_active;       /* the burn UI is shown (there is a maneuver node) */
    uint8_t maneuver_vector_active;
    uint8_t maneuver_arrow_active;
    float maneuver_vector[3];
    float maneuver_arrow_position[3];
    float maneuver_arrow_rotation[4];
    double maneuver_dv_remaining;
    char maneuver_readout[64];
} kspcore_navball_view;

/* ---- speed, altimeter, vertical speed (SpeedDisplay.cs, AltitudeTumbler.cs, Tumbler.cs, VerticalSpeedGauge.cs) -------------- */

#define KSPCORE_SPEED_ORBIT 0   /* FlightGlobals.SpeedDisplayModes */
#define KSPCORE_SPEED_SURFACE 1
#define KSPCORE_SPEED_TARGET 2

#define KSPCORE_ALIGN_MIDLINE_LEFT 0
#define KSPCORE_ALIGN_MIDLINE 1
#define KSPCORE_ALIGN_MIDLINE_RIGHT 2

typedef struct kspcore_tumbler_drum {
    double tgt_rot, curr_rot, n;  /* degrees, degrees, digit */
    float local_rotation[4];
} kspcore_tumbler_drum;

#define KSPCORE_MAX_DRUMS 8

typedef struct kspcore_readouts_view {
    uint32_t struct_size;
    uint8_t valid;
    uint32_t speed_mode;       /* KSPCORE_SPEED_* */
    uint32_t speed_alignment;  /* KSPCORE_ALIGN_* */
    char speed_title[64];
    char speed_text[32];
    uint32_t altimeter_mode;   /* AltimeterDisplayState: 0 DEFAULT, 1 ASL, 2 AGL */
    uint8_t altitude_valid;
    double altitude_value;     /* metres, the value the tumbler receives */
    uint32_t drum_count;       /* digit drums (their number is a prefab value that is not extracted: 6 + unit drum) */
    kspcore_tumbler_drum drums[KSPCORE_MAX_DRUMS];
    uint8_t has_unit_drum;
    kspcore_tumbler_drum unit_drum;
    int32_t unit_label_index;
    double unit_label_offset;
    uint8_t negative;
    double vertical_speed;     /* m/s, the value of the vertical speed gauge */
    uint8_t sink_rate_led;
} kspcore_readouts_view;

/* ---- map view orbit lines (OrbitRendererBase.cs) ----------------------------------------------------------------------------- */

typedef struct kspcore_orbit_view {
    uint32_t struct_size;
    int32_t vessel_id;       /* the snapshot vessel id; 0 for a body's orbit */
    int32_t body_id;         /* the snapshot body id of the orbiting body; -1 for a vessel's orbit */
    int32_t reference_body_id; /* the body the orbit is about */
    uint32_t point_count;
    const double* points;    /* 3 per point, dominant body frame */
    const double* sample_e;  /* the eccentric anomaly of each point */
    int32_t draw_end;        /* the last point index the line is drawn to */
    double ap[3], pe[3], an[3], dn[3];
    uint8_t ap_visible, pe_visible; /* the icon flags with every icon type enabled (MapViewFiltering is not ported) */
    char ap_caption[96], pe_caption[96], an_caption[96], dn_caption[96];
    char caption_line1[96], caption_line2[96]; /* the orbiting vessel's caption; empty for a body */
} kspcore_orbit_view;

/* ---- screen messages (ScreenMessages.cs) -------------------------------------------------------------------------------------- */

#define KSPCORE_MESSAGE_UPPER_CENTER 0 /* ScreenMessageStyle */
#define KSPCORE_MESSAGE_UPPER_LEFT 1
#define KSPCORE_MESSAGE_UPPER_RIGHT 2
#define KSPCORE_MESSAGE_LOWER_CENTER 3
#define KSPCORE_MESSAGE_KERBAL_EVA 4

typedef struct kspcore_screen_message {
    uint32_t struct_size;
    int32_t style;      /* KSPCORE_MESSAGE_* */
    float duration;     /* seconds */
    float start_time;   /* kspcore_input_frame.real_time_since_startup when it was (re)posted */
    const char* text;
} kspcore_screen_message;

/* ---- staging stack (StageManager.cs, StageGroup.cs, StageIcon.cs) ------------------------------------------------------------ */

typedef struct kspcore_staging_icon {
    uint32_t struct_size;
    uint32_t part_id;           /* the snapshot part id */
    const char* icon;           /* Part.stagingIcon (a DefaultIcons name, or a custom icon) */
    int32_t inverse_stage;      /* Part.inverseStage */
    uint32_t group_lead_id;     /* the part id of the icon this one is grouped under, 0 when it leads or is alone */
    uint32_t grouped_count;     /* icons grouped under this one */
    uint8_t grouped;            /* hidden in its group lead's counter */
    uint8_t expanded;
    uint8_t active;             /* the icon's GameObject.activeSelf: draw it */
} kspcore_staging_icon;

typedef struct kspcore_staging_stage {
    uint32_t struct_size;
    int32_t inverse_stage;      /* the number of the stage */
    uint32_t first_icon;        /* range into kspcore_staging_view.icons, in the stack's order */
    uint32_t icon_count;
} kspcore_staging_stage;

typedef struct kspcore_staging_view {
    uint32_t struct_size;
    uint8_t valid;
    int32_t current_stage;      /* StageManager.CurrentStage */
    uint32_t stage_count;
    const kspcore_staging_stage* stages; /* in StageManager.Stages order (index = stage number; stage 0 is the bottom of the stack) */
    uint32_t icon_count;
    const kspcore_staging_icon* icons;
} kspcore_staging_view;

/* ---- resource panel (ResourceDisplay.cs, ResourceItem.cs) --------------------------------------------------------------------- */

typedef struct kspcore_resource_row {
    uint32_t struct_size;
    int32_t resource_id;        /* PartResourceDefinition.id */
    uint8_t stage_mode;         /* 1: the current stage's totals */
    double amount, max_amount;
    float bar;                  /* amount / max, as assigned to the Slider */
    float rate;                 /* consumption per second (positive = draining), over the physics steps of the last frame */
    const char* name;
    const char* amount_text;    /* KSP's TextMeshPro strings, colour tags included */
    const char* max_text;
    const char* rate_text;
} kspcore_resource_row;

/* ---- calls -------------------------------------------------------------------------------------------------------------------- */

const kspcore_navball_view* kspcore_view_navball(const kspcore_sim* sim);
const kspcore_readouts_view* kspcore_view_readouts(const kspcore_sim* sim);

/* The orbit lines: the active vessel's first, always; while the map is shown also every other vessel's and every orbiting body's.
 * Returns the count (0 outside flight) and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_orbits(const kspcore_sim* sim, const kspcore_orbit_view** out);

/* The active screen messages, oldest post first. Returns the count and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_screen_messages(const kspcore_sim* sim, const kspcore_screen_message** out);

const kspcore_staging_view* kspcore_view_staging(const kspcore_sim* sim);

/* The rows of the resource panel in its list order. Returns the count and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_resources(const kspcore_sim* sim, const kspcore_resource_row** out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_VIEW_H */
