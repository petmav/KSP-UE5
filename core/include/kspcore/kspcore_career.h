/* C ABI v2, what a career asks the player in flight, in the editor and after a recovery (WP-46c): the data behind KSP's experiment
 * result dialog and its questions, the entry purchase of a part, and the mission summary of a recovery. A front end only shows these and
 * answers with the commands below (kspcore_command of kspcore_frame.h, applied in the next kspcore_frame; a command without its dialog
 * does nothing). Command numbers 112-127 are this header's.
 *
 * Every string and list is valid until the next call of the same function. */
#ifndef KSPCORE_CAREER_H
#define KSPCORE_CAREER_H

#include "kspcore/kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- commands ------------------------------------------------------------------------------------------------------------------- */
#define KSPCORE_CMD_SCIENCE_KEEP 112           /* ExperimentsResultDialog.onBtnKeep */
#define KSPCORE_CMD_SCIENCE_DISCARD 113        /* onBtnDiscard, or onBtnReset when the page has show_reset */
#define KSPCORE_CMD_SCIENCE_TRANSMIT 114       /* onBtnTransmit: a page with a warning asks first (question) */
#define KSPCORE_CMD_SCIENCE_LAB 115            /* onBtnLab (only with lab_available) */
#define KSPCORE_CMD_SCIENCE_PAGE 116           /* i0: -1 the previous page, else the next */
#define KSPCORE_CMD_SCIENCE_ANSWER 117         /* i0: 1 proceed, 0 cancel; i1: 1 the "do not show again" option is on */
#define KSPCORE_CMD_SCIENCE_CLOSE 118          /* Dismiss: the data of every page is kept */
#define KSPCORE_CMD_RECOVERY_DISMISS 119       /* the mission summary's last button */
#define KSPCORE_CMD_EDITOR_PURCHASE_PART 120   /* text: a part name (PartListTooltipController.onPurchase) */
#define KSPCORE_CMD_FLIGHT_AUTOSAVE 121        /* i0: 1 on, 0 off (the default): FlightAutoSave. KSP has it on. A save marks
                                                * landed debris at the KSC, which then vanishes once unloaded, as in KSP
                                                * (FlightState.cs:57); nothing else changes (core/STATUS.md, WP-FIX-14) */

/* ---- the experiment result dialog ------------------------------------------------------------------------------------------------ */
#define KSPCORE_SCIENCE_QUESTION_NONE 0
#define KSPCORE_SCIENCE_QUESTION_TRANSMIT 1    /* transmitting a non-rerunnable experiment's data */
#define KSPCORE_SCIENCE_QUESTION_OVERWRITE 2   /* deploying over stored data (no dialog needs to be open) */
#define KSPCORE_SCIENCE_QUESTION_COLLECT 3     /* taking a non-rerunnable experiment's data (has an option_text) */

typedef struct kspcore_science_dialog {
    uint8_t open;                  /* 1: there is a page; 0: a question only */
    uint8_t show_reset;            /* the Reset button in place of Discard */
    uint8_t has_lab;               /* the lab button exists */
    uint8_t lab_available;         /* and can be pressed */
    int32_t page_index, page_count;
    uint32_t part_id;              /* the snapshot id of the page's part, 0 without one */
    const char* title;             /* "[1/2] <experiment title>" */
    const char* result_text;
    const char* data_text;         /* the data size line */
    const char* recovery_text;
    const char* transmit_text;
    const char* warning;           /* "" without the transmit warning */
    float data_size;               /* mits */
    float recovery_value;          /* science if recovered */
    float transmit_value;          /* science if transmitted (with the signal bonus) */
    float reference_value;         /* the experiment's full value: the scale of the two bars */
    float remaining_science;
    float value_after_recovery, value_after_transmit;
    float comm_bonus;
    float recovery_bar, recovery_bar_secondary; /* 0..1 */
    float transmit_bar, transmit_bar_secondary;
    const char* transmit_percent;  /* "35%" */
    const char* signal_text;       /* "+20%" */
    const char* transmit_tooltip;
    const char* lab_text;          /* "+5" or "---"; "" without a lab */
    const char* lab_tooltip;
    int32_t question;              /* KSPCORE_SCIENCE_QUESTION_* */
    const char* question_title;
    const char* question_text;
    const char* proceed_text;
    const char* cancel_text;
    const char* option_text;       /* "" without an option */
} kspcore_science_dialog;

/* NULL: no dialog and no question. */
const kspcore_science_dialog* kspcore_science_dialog_get(kspcore_sim* sim);

/* ---- the entry purchase of a part ------------------------------------------------------------------------------------------------- */
typedef struct kspcore_part_purchase {
    uint8_t required;              /* researched and not yet bought: the editor shows the part grey with a purchase button */
    uint8_t affordable;
    float entry_cost;              /* funds, before modifiers */
    const char* button_text;       /* "" when not required */
} kspcore_part_purchase;

/* 0 and *out filled, or -1 (no editor, no such part: kspcore_last_error). */
int kspcore_editor_part_purchase(kspcore_sim* sim, const char* part_name, kspcore_part_purchase* out);

/* ---- the mission summary after a recovery ----------------------------------------------------------------------------------------- */
typedef struct kspcore_recovery_science {
    const char* subject_id;        /* "" for a lab's stored science */
    const char* title;
    float data_gathered, science;
} kspcore_recovery_science;

typedef struct kspcore_recovery_part {
    const char* name;
    const char* title;
    int32_t count;
    float part_value, resources_value, total_value;
} kspcore_recovery_part;

typedef struct kspcore_recovery_resource {
    const char* name;
    const char* title;
    float amount, unit_value, total_value;
} kspcore_recovery_resource;

typedef struct kspcore_recovery_crew {
    const char* name;
    const char* trait;
    uint8_t tourist, veteran, female;
    float xp_gained;
    int32_t levels_gained, new_level;
} kspcore_recovery_crew;

typedef struct kspcore_recovery_dialog {
    const char* window_title;
    const char* recovery_location; /* "" when unknown */
    const char* recovery_factor;
    double funds_earned, funds_total;
    float science_earned, science_total;
    float reputation_earned, reputation_total;
    uint32_t science_count;
    const kspcore_recovery_science* science;
    uint32_t part_count;
    const kspcore_recovery_part* parts;
    uint32_t resource_count;
    const kspcore_recovery_resource* resources;
    uint32_t crew_count;
    const kspcore_recovery_crew* crew;
} kspcore_recovery_dialog;

/* NULL: nothing to show. Kept until KSPCORE_CMD_RECOVERY_DISMISS or the next scene. */
const kspcore_recovery_dialog* kspcore_recovery_dialog_get(kspcore_sim* sim);

#ifdef __cplusplus
}
#endif
#endif
