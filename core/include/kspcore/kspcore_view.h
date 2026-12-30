/*
 * kspcore C ABI v2, domain header "view" (ue5/DESIGN.md 1.3 and 6.3, WP-UE-04): the view-models of the flight HUD and of the map view.
 * Core owns the models (ksp/ui/flight_hud.hpp, ported from KSP's UI MonoBehaviours); the shell only draws what these structs hold.
 *
 * Lifetime: every pointer below is core-owned, refreshed once per kspcore_frame and valid until the next kspcore_frame,
 * kspcore_scene_loaded or kspcore_sim_destroy. Reading a view never changes the simulation. The getters answer NULL without a sim or a
 * game (kspcore_last_error); without a flight scene (or before its first frame) the struct is returned with valid = 0.
 *
 * Positions and rotations are in KSP's UI space for the navball (NavBall units, the ball's radius 112 = NavBall.vectorUnitScale; x / y / z,
 * quaternions x, y, z, w) and in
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
#define KSPCORE_CMD_MANEUVER_ADD 51    /* d0: UT (PatchedConicSolver.AddManeuverNode); only while the solver is attached */
#define KSPCORE_CMD_MANEUVER_SET_DV 52 /* i0: node index, i1: 0 radial / 1 normal / 2 prograde, d0: m/s (ManeuverNode.OnGizmoUpdated) */
#define KSPCORE_CMD_MANEUVER_REMOVE 53 /* i0: node index (ManeuverNode.RemoveSelf) */
#define KSPCORE_CMD_RESOURCE_MODE 50    /* the resource panel's options button: vessel totals <-> current stage (ResourceDisplay.cs:465) */
/* WP-UE-04c */
#define KSPCORE_CMD_SET_TARGET_VESSEL 54  /* i0: snapshot vessel id (FlightGlobals.SetVesselTarget and its rules) */
#define KSPCORE_CMD_SET_TARGET_BODY 55    /* i0: snapshot body id */
#define KSPCORE_CMD_CLEAR_TARGET 56
#define KSPCORE_CMD_BURN_PERCENT 57       /* i0 < 0 / > 0: the burn-before - / + button (NavBallBurnVector.cs:560) */
#define KSPCORE_CMD_BURN_EXTENDED 58      /* i0: GameSettings.EXTENDED_BURNTIME (SetAdvancedMode) */
#define KSPCORE_CMD_BURN_DISMISS 59       /* the accept / delete button of the burn gauge */
#define KSPCORE_CMD_WARP_TO_MANEUVER 60   /* its warp-to button (TimeWarp.WarpTo) */
#define KSPCORE_CMD_MAP_FILTER_TOGGLE 61  /* i0: a KSPCORE_FILTER_* bit (a filter button's left click) */
#define KSPCORE_CMD_MAP_FILTER_SOLO 62    /* i0: a KSPCORE_FILTER_* bit (right click) */

/* MapViewFiltering.VesselTypeFilter */
#define KSPCORE_FILTER_DEBRIS 0x1
#define KSPCORE_FILTER_UNKNOWN 0x2
#define KSPCORE_FILTER_SPACE_OBJECTS 0x4
#define KSPCORE_FILTER_PROBES 0x8
#define KSPCORE_FILTER_ROVERS 0x10
#define KSPCORE_FILTER_LANDERS 0x20
#define KSPCORE_FILTER_SHIPS 0x40
#define KSPCORE_FILTER_STATIONS 0x80
#define KSPCORE_FILTER_BASES 0x100
#define KSPCORE_FILTER_EVAS 0x200
#define KSPCORE_FILTER_FLAGS 0x400
#define KSPCORE_FILTER_PLANES 0x800
#define KSPCORE_FILTER_RELAYS 0x1000
#define KSPCORE_FILTER_DEPLOYED_SCIENCE 0x4000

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
    /* Appended (WP-UE-04c). The icon flags above follow MapViewFiltering and the renderer's drawIcons (OBJ: no Ap / Pe / AN / DN on
     * another orbit; the active and the target vessel's come from their patches and the target markers). */
    float line_opacity;     /* OrbitRendererBase.lineOpacity, 0 .. 1 */
    uint8_t opacity_known;  /* 0: a body without camera ratios (kspcore_view_set_body_orbit_ratios): the opacity stays 1 */
    uint8_t line_active;    /* draw the line (OrbitRenderer.GetActive); false outside the map and for a vessel with patched conics */
    uint8_t icon_visible;   /* the object's own icon */
    int32_t vessel_type;     /* KSPCORE_VESSELTYPE_* of a vessel's orbit, -1 for a body's; appended (WP-UE-04d) */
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
    /* Appended (WP-UE-02): DeltaVStageInfo of VesselDeltaV.GetStage(inverse_stage); all zero while has_delta_v is 0. */
    uint8_t has_delta_v;        /* the calculations are ready and have this stage */
    float dv_vac, dv_asl, dv_actual;    /* m/s (deltaVinVac, deltaVatASL, deltaVActual) */
    float twr_vac, twr_asl, twr_actual;
    float start_mass, end_mass; /* t */
    double burn_time;           /* s (stageBurnTime) */
} kspcore_staging_stage;

typedef struct kspcore_staging_view {
    uint32_t struct_size;
    uint8_t valid;
    int32_t current_stage;      /* StageManager.CurrentStage */
    uint32_t stage_count;
    const kspcore_staging_stage* stages; /* in StageManager.Stages order (index = stage number; stage 0 is the bottom of the stack) */
    uint32_t icon_count;
    const kspcore_staging_icon* icons;
    /* Appended (WP-UE-02): the vessel totals of VesselDeltaV. */
    uint8_t delta_v_ready;      /* VesselDeltaV.IsReady */
    double total_dv_vac, total_dv_asl, total_dv_actual; /* m/s */
    double total_burn_time;     /* s */
} kspcore_staging_view;

/* ---- throttle and G gauges, SAS and RCS (ThrottleGauge.cs, GeeGauge.cs, VesselAutopilotUI.cs) --------------------------------- */

/* The gauge needles' ranges are prefab values that are not extracted: the fields are the values the gauges receive, unclamped.
 * The three masks are indexed by VesselAutopilot.AutopilotMode (bit 0 StabilityAssist .. bit 9 Maneuver), the KSPCORE_CMD_SAS_MODE
 * values. A click (the command) reaches a mode only while sas_ui_visible and its bits in sas_shown and sas_usable are set. */
typedef struct kspcore_flight_view {
    uint32_t struct_size;
    uint8_t valid;
    float throttle;        /* FlightCtrlState.mainThrottle of the active vessel */
    double g_force;        /* Vessel.geeForce */
    uint8_t sas_enabled;   /* ActionGroups[SAS] */
    uint8_t rcs_enabled;   /* ActionGroups[RCS] */
    uint8_t sas_ui_visible;
    int32_t sas_mode;      /* VesselAutopilot.Mode */
    uint32_t sas_shown;    /* the button exists for the pilot / probe core */
    uint32_t sas_usable;   /* and can be set now (a target, a maneuver node ...) */
    uint32_t sas_lit;
    /* appended (WP-UE-72): what the control gauges and the atmosphere gauge receive */
    float ctrl_pitch, ctrl_yaw, ctrl_roll; /* FlightCtrlState of the active vessel (LinearControlGauges.cs:43) */
    float ctrl_x, ctrl_y, ctrl_z;          /* translation */
    uint8_t precision_mode;                /* FlightInputHandler.precisionMode: the pointers turn from orange to cyan */
    float atmosphere;                      /* LinearAtmosphereGauge: the air's density over that at the body's sea level, at most 1; 0 without air */
} kspcore_flight_view;

/* ---- patched conics and maneuver nodes (PatchedConicRenderer.cs, PatchRendering.cs) ------------------------------------------- */

#define KSPCORE_PATCH_NODE_AP 1
#define KSPCORE_PATCH_NODE_PE 2
#define KSPCORE_PATCH_NODE_END 4      /* SOI encounter / escape: end */
#define KSPCORE_PATCH_NODE_REF_BODY 8

typedef struct kspcore_patch_view {
    uint32_t struct_size;
    int32_t index;            /* position in the solver's patches (flight_plan 0) or flight plan */
    uint8_t flight_plan;      /* 1: after a maneuver node (dotted line) */
    uint8_t visible;
    int32_t color_index;      /* MapView.PatchColors index (the colours are prefab values that are not extracted) */
    int32_t reference_body_id;
    int32_t next_body_id;     /* the next patch's body for an encounter / escape, else -1 */
    int32_t start_transition; /* Orbit.PatchTransitionType: INITIAL 0, FINAL 1, ENCOUNTER 2, ESCAPE 3, MANEUVER 4, IMPACT 5 */
    int32_t end_transition;
    int32_t relativity;       /* PatchRendering.RelativityMode */
    double start_ut, end_ut;
    uint32_t point_count;
    const double* points;     /* 3 per point, dominant body frame, metres */
    double ap[3], pe[3], start[3], end[3], ref_body[3];
    uint32_t nodes_visible;   /* KSPCORE_PATCH_NODE_* */
    char ap_caption[96], pe_caption[96], end_caption[96], ref_body_caption[96]; /* header and time line, '\n' between */
} kspcore_patch_view;

typedef struct kspcore_maneuver_view {
    uint32_t struct_size;
    double ut;
    double delta_v[3];        /* radial, normal, prograde (ManeuverNode.DeltaV) */
    double burn_dv;           /* |GetBurnVector| */
    double time_to;           /* ut - now */
} kspcore_maneuver_view;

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

/* ---- maneuver burn read-outs (NavBallBurnVector.cs) --------------------------------------------------------------------------- */

typedef struct kspcore_burn_stage_marker {
    uint32_t struct_size;
    int32_t stage;
    double stage_dv;        /* cumulated delta-v down to this stage */
    double value;           /* the marker's position on the gauge's 0 .. max_value scale, unclamped */
    float max_value;
    uint8_t offset_marker;  /* draw the stage label */
    const char* label;
} kspcore_burn_stage_marker;

typedef struct kspcore_burn_view {
    uint32_t struct_size;
    uint8_t valid;
    uint8_t shown;                       /* there is a maneuver node; nothing below is meaningful otherwise */
    float gauge_value, gauge_max;        /* remaining delta-v bar (deltaVGauge) */
    uint8_t red_gauge_active;            /* the vessel has less delta-v than the node needs */
    float red_gauge_value, red_gauge_max;
    double dv_remaining;
    double estimated_burn_time, start_burn_time, start_burn_in; /* s */
    float accuracy;
    uint8_t enough_dv;
    uint8_t start_burn_shown, burn_before_shown, percent_buttons_enabled; /* GameSettings.EXTENDED_BURNTIME */
    uint8_t accept_shown, dismiss_shown, dismiss_enabled, warp_to_enabled;
    int32_t burn_before_percent;
    char percent_text[64];
    char burn_time_text[96];             /* ebtText, TextMeshPro colour tags included */
    char node_time_text[96];             /* TdnText */
    char start_burn_text[96];            /* sbtText */
    uint32_t marker_count;
    const kspcore_burn_stage_marker* markers; /* core-owned */
} kspcore_burn_view;

/* ---- target markers of the map view (OrbitTargeter.cs) ------------------------------------------------------------------------ */

#define KSPCORE_TARGET_ASCENDING_NODE 0
#define KSPCORE_TARGET_DESCENDING_NODE 1
#define KSPCORE_TARGET_INTERSECT1_OWN 2
#define KSPCORE_TARGET_INTERSECT1_TARGET 3
#define KSPCORE_TARGET_INTERSECT2_OWN 4
#define KSPCORE_TARGET_INTERSECT2_TARGET 5
#define KSPCORE_TARGET_APPROACH_OWN 6
#define KSPCORE_TARGET_APPROACH_TARGET 7

typedef struct kspcore_target_marker {
    uint32_t struct_size;
    int32_t kind;               /* KSPCORE_TARGET_* */
    double pos[3], pos2[3];     /* dominant body frame, metres; pos2: the other end of the dotted line when line != 0 */
    uint8_t line;
    double separation;          /* km */
    double rel_speed;           /* m/s */
    double ut;
    double relative_inclination; /* degrees */
    char header[96], line1[96], line2[96], line3[96];
} kspcore_target_marker;

typedef struct kspcore_target_view {
    uint32_t struct_size;
    uint8_t valid;
    int32_t target_vessel_id;   /* 0: none or a body */
    int32_t target_body_id;     /* -1: none or a vessel */
    int32_t map_filter;         /* MapViewFiltering.vesselTypeFilter, KSPCORE_FILTER_* bits */
    uint32_t marker_count;
    const kspcore_target_marker* markers;
} kspcore_target_view;

/* ---- calls -------------------------------------------------------------------------------------------------------------------- */

const kspcore_navball_view* kspcore_view_navball(const kspcore_sim* sim);
const kspcore_readouts_view* kspcore_view_readouts(const kspcore_sim* sim);

/* The orbit lines: the active vessel's first, always; while the map is shown also every other vessel's and every orbiting body's.
 * Returns the count (0 outside flight and the tracking station, WP-44c) and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_orbits(const kspcore_sim* sim, const kspcore_orbit_view** out);

/* The active screen messages, oldest post first. Returns the count and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_screen_messages(const kspcore_sim* sim, const kspcore_screen_message** out);

const kspcore_staging_view* kspcore_view_staging(const kspcore_sim* sim);

/* The rows of the resource panel in its list order. Returns the count and sets *out (NULL when the count is 0). */
uint32_t kspcore_view_resources(const kspcore_sim* sim, const kspcore_resource_row** out);

const kspcore_flight_view* kspcore_view_flight(const kspcore_sim* sim);

/* The active vessel's conic patches and flight plan while the map is shown (empty otherwise). While there are patches KSP draws them
 * instead of the vessel's orbit line: patch 0 is the current orbit. */
uint32_t kspcore_view_patches(const kspcore_sim* sim, const kspcore_patch_view** out);

/* WP-UE-04c */
const kspcore_burn_view* kspcore_view_burn(const kspcore_sim* sim);
const kspcore_target_view* kspcore_view_target(const kspcore_sim* sim);

/* The number on a map filter button (MapViewFiltering.cs:194-263): the vessels of the game that count for `filter_bit`, one
 * KSPCORE_FILTER_* bit. The launch site button's number (the map's site nodes) has no source in this library and is 0. */
int32_t kspcore_view_map_filter_count(const kspcore_sim* sim, int32_t filter_bit);
/* A body orbit's OrbitRendererData lowerCamVsSmaRatio / upperCamVsSmaRatio (prefab values that are not extracted). */
void kspcore_view_set_body_orbit_ratios(int32_t body_id, float lower, float upper);

/* The maneuver nodes, by time. */
uint32_t kspcore_view_maneuvers(const kspcore_sim* sim, const kspcore_maneuver_view** out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_VIEW_H */
