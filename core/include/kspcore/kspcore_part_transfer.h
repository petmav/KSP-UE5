/*
 * WP-43b: moving resources and crew between the parts of the active vessel. Additions only: KSPCORE_ABI_VERSION stays 2. Flight only.
 *
 * Resources (UIPartActionResourceTransfer.cs): KSP offers the In / Out buttons in the part windows while two or more of them are open and
 * every open one has that resource. Core therefore has to know which windows the player has open: kspcore_part_windows. A transfer runs
 * until the source is empty, the target full, a window is closed or the player stops it: a twentieth of the target's maximum per second,
 * shared by the sources.
 *
 * Crew (CrewTransfer.cs, PartItemTransfer.cs): started for one kerbal (the Transfer button of the hatch dialog), ends with the click on a
 * part that has a free seat. While it runs the lock "itemTransfer" holds everything but the camera; Escape cancels.
 */
#ifndef KSPCORE_PART_TRANSFER_H
#define KSPCORE_PART_TRANSFER_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- resources ------------------------------------------------------------------------------------------------------------- */

/* The part windows that are open now, by snapshot part id, in the order they were opened; to be called when that changes (between frames).
 * A window that is closed and opened again keeps its row's state, as KSP hides and shows it. In the map and inside the ship KSP hides them
 * all (UIPartActionController.cs:93): leave them in the list, core stops what flows by itself. 1, or 0 on an error. */
int kspcore_part_windows(kspcore_sim* sim, const uint32_t* part_ids, size_t count);

#define KSPCORE_RESOURCE_TRANSFER_NONE 0
#define KSPCORE_RESOURCE_TRANSFER_OUT 1
#define KSPCORE_RESOURCE_TRANSFER_IN 2

/* A transfer button (UIPartActionResourceTransfer.cs:184-243). i0: part id, i1: KSPCORE_RESOURCE_TRANSFER_* (NONE: the stop button), text:
 * resource name. The other open windows take the opposite direction. Nothing happens for a row that is not there (kspcore_resource_transfers)
 * or while TWEAKABLES_ANYCONTROL is locked. */
#define KSPCORE_CMD_RESOURCE_TRANSFER 407

typedef struct kspcore_resource_transfer {
    uint32_t struct_size;
    uint32_t part_id;
    int32_t resource_id;
    int32_t state;    /* KSPCORE_RESOURCE_TRANSFER_*: NONE shows the In and Out buttons, the others the stop button */
    const char* name; /* valid until the next call */
} kspcore_resource_transfer;

/* The rows with transfer buttons in the window of a part, 0: of every open window. Returns their number, at most `capacity` are written. */
size_t kspcore_resource_transfers(kspcore_sim* sim, uint32_t part_id, kspcore_resource_transfer* out, size_t capacity);

/* ---- crew ------------------------------------------------------------------------------------------------------------------- */

/* i0: part id, text: the kerbal's name (kspcore_eva_crew): the Transfer button of the hatch dialog. Nothing while another one runs. */
#define KSPCORE_CMD_CREW_TRANSFER_START 408
/* i0: part id: the click on a part. One with a free seat takes the kerbal; a full one and the kerbal's own answer with a
 * KSPCORE_EVENT_SCREEN_MESSAGE; any other does nothing. */
#define KSPCORE_CMD_CREW_TRANSFER_PICK 409
#define KSPCORE_CMD_CREW_TRANSFER_CANCEL 410 /* as Escape, which core reads itself */

typedef struct kspcore_crew_transfer {
    uint32_t struct_size;        /* in: sizeof(kspcore_crew_transfer) */
    uint32_t part_id;            /* the part the kerbal is in */
    const char* crew_name;       /* texts and arrays: valid until the next call */
    const char* instruction;     /* "Select a Part to transfer ... to": KSP shows it for 15 seconds */
    const uint32_t* free_parts;  /* the parts that can take the kerbal (highlighted) */
    const uint32_t* full_parts;  /* crewed parts without a free seat (highlighted in the colour of the kerbal's own part) */
    size_t free_count, full_count;
} kspcore_crew_transfer;

/* 1 with *out filled while a transfer runs, 0 when none does, -1 on an error. */
int kspcore_crew_transfer_state(kspcore_sim* sim, kspcore_crew_transfer* out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_PART_TRANSFER_H */
