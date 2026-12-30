/* kspcore C ABI v2, domain header "debris" (WP-UE-62): the pieces that came off parts and fall: an engine's thrown-off shroud (ModuleJettison)
 * and the pieces of a broken solar panel, radiator or antenna (ModuleDeployablePart.breakPanels). The part's own node list hides what left it
 * (kspcore_frame.h); these entries say where it went. The list is complete whenever it is read; a piece that is not in it is gone.
 * Additions only: KSPCORE_ABI_VERSION stays 2. */
#ifndef KSPCORE_DEBRIS_H
#define KSPCORE_DEBRIS_H

#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* a mesh node of the part type's rig (kspcore_game_part_rig_node) as the piece carries it: its transform relative to the piece */
typedef struct kspcore_debris_node {
    uint32_t struct_size;
    int32_t node;
    float position[3];
    float rotation[4]; /* x y z w */
    float scale[3];    /* accumulated down the part's hierarchy: not to be multiplied with the parents' again */
} kspcore_debris_node;

typedef struct kspcore_debris_piece {
    uint32_t struct_size;
    uint32_t serial;    /* one piece keeps it for its whole life */
    uint32_t model_id;  /* the part type it came off */
    int32_t variant;    /* that part's ModulePartVariants variant, -1 none (kspcore_variants.h) */
    double position[3]; /* the piece's origin, as kspcore_part_state.position */
    float rotation[4];  /* x y z w */
    uint32_t node_count;
    uint32_t reserved;
    const kspcore_debris_node* nodes;
} kspcore_debris_piece;

/* The count, and in *out the array (NULL when empty), valid with everything it points to until the next call or the next kspcore_frame. */
size_t kspcore_debris_pieces(kspcore_sim* sim, const kspcore_debris_piece** out);

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_DEBRIS_H */
