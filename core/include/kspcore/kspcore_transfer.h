/*
 * kspcore C ABI v2, domain header "transfer" (WP-07b): the numbers behind KSP's maneuver tool (the transfer to another planet or moon).
 * Core owns the target list, the search, every text of KSP's window, the Create button and its questions, and the maneuver node; the
 * shell lays them out.
 *
 * Flight scene only, and only when `available` (tracking station and mission control upgraded far enough).
 * Per frame: kspcore_commands_submit, kspcore_frame, then kspcore_transfer_get. The search runs in kspcore_frame, a slice per frame.
 *
 * Lifetime: every pointer is valid until the next kspcore_transfer_get, kspcore_frame or kspcore_sim_destroy.
 * Numbers are raw (metres, m/s, seconds of universal time, radians); the *_text fields are what KSP's window writes.
 */
#ifndef KSPCORE_TRANSFER_H
#define KSPCORE_TRANSFER_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- commands (kspcore_commands_submit; this domain's kinds are 340..359) ----------------------------------------------------- */

#define KSPCORE_CMD_TRANSFER_OPEN 340        /* i0: 1 open the window, 0 close it (which stops a search) */
#define KSPCORE_CMD_TRANSFER_TARGET 341      /* i0: body id of a row of `targets`; the selected one again recalculates */
#define KSPCORE_CMD_TRANSFER_POSITION 342    /* i0: 0 current position, n: the position after maneuver node n (positions dropdown) */
#define KSPCORE_CMD_TRANSFER_CANCEL 343      /* stop the running search */
#define KSPCORE_CMD_TRANSFER_RECALCULATE 344 /* calculate the selected target again */
#define KSPCORE_CMD_TRANSFER_CREATE 345      /* the Create button */
#define KSPCORE_CMD_TRANSFER_ANSWER 346      /* i0: KSPCORE_TRANSFER_ANSWER_*; only while `question` */
#define KSPCORE_CMD_TRANSFER_WARP 347        /* warp to the departure (not a button of KSP's window) */

#define KSPCORE_TRANSFER_ANSWER_CANCEL 0
#define KSPCORE_TRANSFER_ANSWER_OK 1
#define KSPCORE_TRANSFER_ANSWER_LEAVE 2      /* "leave the following maneuvers" (second question only) */

#define KSPCORE_TRANSFER_WAITING 0
#define KSPCORE_TRANSFER_CALCULATING 1
#define KSPCORE_TRANSFER_FAILED 2
#define KSPCORE_TRANSFER_COMPLETE 3

#define KSPCORE_TRANSFER_QUESTION_NONE 0
#define KSPCORE_TRANSFER_QUESTION_PRIOR 1     /* maneuvers before the departure would be deleted */
#define KSPCORE_TRANSFER_QUESTION_FOLLOWING 2 /* there are maneuvers after the departure */

typedef struct kspcore_transfer_target {
    uint32_t struct_size;
    int32_t body_id;
    int32_t selected;
    int32_t reserved;
    double window_start; /* seconds from now to the next launch window (the phase-angle estimate of the top panel) */
    double window_end;
    const char* label; /* "* " marks a moon of the body the vessel orbits */
    const char* window_start_text;
    const char* window_end_text;
} kspcore_transfer_target;

typedef struct kspcore_transfer_view {
    uint32_t struct_size;
    int32_t valid;     /* 0: no flight */
    int32_t available; /* GameVariables.ManeuverToolAvailable and UnlockedFlightPlanning */
    int32_t open;
    int32_t state;   /* KSPCORE_TRANSFER_* */
    int32_t running; /* a search is under way */
    int32_t progress; /* percent */
    int32_t error_state; /* the vessel's situation allows no transfer: show error_text instead of the panel */
    int32_t found_intercept; /* 0 with state COMPLETE: KSP's own search found no encounter (help_text says so) */
    int32_t create_enabled;
    int32_t node_created; /* the node of the last Create is on the flight plan */
    int32_t question;     /* KSPCORE_TRANSFER_QUESTION_* */
    int32_t position_index;
    int32_t source_body; /* -1 none */
    int32_t target_body; /* -1 none */
    int32_t searches;    /* searches started since the flight began */

    uint32_t target_count;
    uint32_t position_count;
    const kspcore_transfer_target* targets;
    const char* const* positions;

    const char* error_text;
    const char* help_text;
    const char* state_text; /* "Calculating: n%" */
    const char* question_title;
    const char* question_message;
    const char* question_ok;
    const char* question_leave; /* "" for the first question */
    const char* question_cancel;
    const char* header_target; /* the column headers of the top panel */
    const char* header_window_start;
    const char* header_window_end;
    const char* label_departure;
    const char* label_departure_dv;
    const char* label_arrival;
    const char* label_arrival_dv;
    const char* label_duration;

    /* the result (zero / "" unless state is COMPLETE) */
    double departure_ut;
    double time_to_departure;
    double transfer_time;
    double arrival_ut;
    double phase_angle_current;
    double phase_angle_target;
    double ejection_angle;
    int32_t ejection_angle_retrograde;
    int32_t correction_required; /* a second (correction) node is made */
    double ejection_inclination;
    double ejection_velocity;
    double capture_velocity;
    double transfer_dv[3];  /* radial, normal, prograde, as searched */
    double node_dv[3];      /* what the departure node gets */
    double departure_dv;    /* |transfer_dv| + |correction_dv| */
    double correction_ut;
    double correction_dv[3];
    double low_circularization_dv;
    double low_circularization_altitude;
    double high_circularization_dv;
    double high_circularization_altitude;
    const char* departure_text;
    const char* arrival_text;
    const char* duration_text;
    const char* departure_offset_text; /* KSP's "time from now" display, which prints the absolute time */
    const char* arrival_offset_text;
    const char* departure_dv_text;
    const char* low_circularization_text;
    const char* high_circularization_text;
} kspcore_transfer_view;

/* The window's state; NULL on a bad handle (kspcore_last_error). */
KSPCORE_API const kspcore_transfer_view* kspcore_transfer_get(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_TRANSFER_H */
