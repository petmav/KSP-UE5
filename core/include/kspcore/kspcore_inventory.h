/*
 * WP-33b: inventories, ground parts and the EVA construction mode through the C ABI. Additions only: KSPCORE_ABI_VERSION stays 2.
 *
 * The calls work in the flight scene and in the editors, between frames. The rules are KSP's ported ones (ModuleInventoryPart,
 * UIPartActionInventorySlot): the window holds one part on the cursor, as KSP's does.
 *
 *   containers  every part inventory and every crew member's inventory of the loaded vessels (editor: of the ship)
 *   pick        take a stack (KSPCORE_INVENTORY_MODIFIER) or one part of a slot onto the cursor
 *   preview     what the limits would be with the held part over a slot (the red numbers of KSP's window)
 *   put         click a slot with the held part: store, stack, or swap (the other part is then held)
 *   return      put the held part back where it was picked up
 *
 * A container is named by (part_id, kerbal): `kerbal` NULL or "" is the part's own inventory, else the inventory of that crew member of
 * the part. part_id is the snapshot's part id.
 *
 * Reach in flight: the active vessel's own parts when it is no kerbal (UIPartActionWindow.cs:580), and every container within
 * GameSettings.EVA_INVENTORY_RANGE (5 m) of the active vessel (EVAConstructionModeController.cs:521).
 *
 * A held part is returned to its slot by itself before a quicksave and when the scene ends.
 */
#ifndef KSPCORE_INVENTORY_H
#define KSPCORE_INVENTORY_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_INVENTORY_KERBAL 1u          /* a crew member's inventory (`kerbal` is set), or the part is a kerbal outside */
#define KSPCORE_INVENTORY_IN_REACH 2u
#define KSPCORE_INVENTORY_ACTIVE_VESSEL 4u
#define KSPCORE_INVENTORY_VOLUME_LIMIT 8u    /* volume_limit holds */
#define KSPCORE_INVENTORY_MASS_LIMIT 16u     /* mass_limit holds */

typedef struct kspcore_inventory_container {
    uint32_t struct_size;  /* out: sizeof of the library's struct */
    uint32_t flags;
    uint32_t part_id;
    uint32_t vessel_id;    /* persistentId; 0 in an editor */
    const char* kerbal;    /* "" for the part's own; texts are valid until the next kspcore_inventory_* call */
    const char* title;     /* the part's title, or the crew member's name */
    const char* part_name; /* of the part that holds it */
    int32_t slots, free_slots;
    float volume_occupied, volume_limit; /* litres */
    float mass_occupied, mass_limit;     /* t */
    float distance;                      /* m from the active vessel; 0 in an editor */
} kspcore_inventory_container;

typedef struct kspcore_inventory_slot {
    uint32_t struct_size;
    int32_t slot;
    const char* part_name; /* "" for an empty slot */
    const char* title;
    const char* variant;
    int32_t quantity, stack_capacity;
    float part_mass;       /* t, one piece with its resources */
    float packed_volume;   /* litres, one piece */
    uint32_t deployable;   /* 1: a ground part, kspcore_inventory_place */
} kspcore_inventory_slot;

/* The number of containers / slots; at most `capacity` are written. */
size_t kspcore_inventory_containers(kspcore_sim* sim, kspcore_inventory_container* out, size_t capacity);
size_t kspcore_inventory_slots(kspcore_sim* sim, uint32_t part_id, const char* kerbal, kspcore_inventory_slot* out, size_t capacity);

#define KSPCORE_INVENTORY_MODIFIER 1u /* GameSettings.MODIFIER_KEY is held: the whole stack; in an editor also "fill the stack" */

/* why the last pick / put / hold_new / place answered 0 */
#define KSPCORE_INVENTORY_OK 0
#define KSPCORE_INVENTORY_ERROR 1
#define KSPCORE_INVENTORY_NO_CONTAINER 2
#define KSPCORE_INVENTORY_NO_SLOT 3
#define KSPCORE_INVENTORY_EMPTY_SLOT 4
#define KSPCORE_INVENTORY_ALREADY_HOLDING 5
#define KSPCORE_INVENTORY_NOTHING_HELD 6
#define KSPCORE_INVENTORY_OUT_OF_REACH 7
#define KSPCORE_INVENTORY_VOLUME 8        /* over the packed volume limit (KSP: red number, no message) */
#define KSPCORE_INVENTORY_MASS 9          /* over the mass limit (the same) */
#define KSPCORE_INVENTORY_NOT_STORABLE 10 /* no cargo part, or one that cannot be packed (KSP: no message) */
#define KSPCORE_INVENTORY_HAS_CHILDREN 11 /* KSP's #autoLOC_6005091 */
#define KSPCORE_INVENTORY_WRONG_SCENE 12
#define KSPCORE_INVENTORY_NOT_PLACEABLE 13 /* not a ground part, or the kerbal cannot place now (not on foot on the ground) */
int kspcore_inventory_reason(kspcore_sim* sim);
/* KSP's screen message for that refusal where KSP has one, else "" */
const char* kspcore_inventory_refusal(kspcore_sim* sim);

/* 1: the cursor holds the part, 0: refused. */
int kspcore_inventory_pick(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags);
/* 1: stored or stacked, nothing is held any more. 2: taken, and the cursor still holds a part (the rest of a stack, or the part that was
 * in the slot). 0: refused, nothing changed. -1: error. */
int kspcore_inventory_put(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags);

typedef struct kspcore_inventory_preview {
    uint32_t struct_size; /* in */
    uint32_t volume_over, mass_over;
    float volume, mass;   /* what the container would hold */
} kspcore_inventory_preview;
int kspcore_inventory_get_preview(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags, kspcore_inventory_preview* out);

typedef struct kspcore_inventory_held {
    uint32_t struct_size; /* in */
    int32_t quantity;     /* pieces on the cursor */
    const char* part_name;
    const char* title;
    float part_mass, packed_volume;
} kspcore_inventory_held;
/* 1 with *out filled, 0: the cursor is empty. */
int kspcore_inventory_get_held(kspcore_sim* sim, kspcore_inventory_held* out);
/* 1: the held part is back in its slot (or nothing was held). */
int kspcore_inventory_return(kspcore_sim* sim);
/* Editors only: a new cargo part of the part list on the cursor, and throwing the held part away (both as with the part list). */
int kspcore_inventory_hold_new(kspcore_sim* sim, const char* part_name);
int kspcore_inventory_discard(kspcore_sim* sim);

/* ---- ground parts: a kerbal puts a stored part on the ground ------------------------------------------------------------------ */

/* `part_id`: the active kerbal outside; `slot` of its own inventory with a deployable part (ModuleInventoryPart.DeployInventoryItem).
 * A ghost of the part then stands in front of the kerbal. It follows KSP's keys: the translation keys I K J L H N turn it, the jump key puts it down, the
 * RCS key levels it, the jetpack or Escape ends the placement. */
int kspcore_inventory_place(kspcore_sim* sim, uint32_t part_id, int slot);

typedef struct kspcore_inventory_placement {
    uint32_t struct_size; /* in */
    uint32_t ready;       /* the ghost exists */
    uint32_t ok;          /* it can be put down here */
    uint32_t on_terrain, inside_cap;
    const char* part_name;
    double position[3];   /* relative to the reference body's centre, as the snapshot's */
    float rotation[4];
} kspcore_inventory_placement;
/* 1 with *out filled, 0: no placement runs. */
int kspcore_inventory_get_placement(kspcore_sim* sim, kspcore_inventory_placement* out);
/* The jump key / Escape of a placement by a button; taken on the next frame. */
int kspcore_inventory_place_confirm(kspcore_sim* sim);
int kspcore_inventory_place_cancel(kspcore_sim* sim);

/* Picking a ground part up is its "Retrieve" button in the part window (kspcore_view.h), offered to a kerbal within 4 m
 * (ModuleGroundPart.cs:47). */

/* ---- the EVA construction mode ------------------------------------------------------------------------------------------------- */

typedef struct kspcore_construction_state {
    uint32_t struct_size;      /* in */
    uint32_t open;
    int32_t mode;              /* 0 Place, 1 Move (offset), 2 Rotate */
    int32_t assisting_kerbals;
    double weight_limit;       /* kN: PhysicsGlobals.ConstructionWeightLimit with the assisting kerbals */
    double gravity;            /* m/s^2 at the active vessel */
    double mass_limit;         /* t, the panel's number: weight_limit / gravity */
} kspcore_construction_state;

/* The panel of the active kerbal (EVAConstructionModeController.OpenConstructionPanel / ClosePanel): 1 done, 0 refused (not a kerbal,
 * the map is up, a part is being placed). */
int kspcore_construction_open(kspcore_sim* sim, int open);
int kspcore_construction_get_state(kspcore_sim* sim, kspcore_construction_state* out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_INVENTORY_H */
