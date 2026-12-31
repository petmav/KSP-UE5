/*
 * WP-33d: building with the mouse in EVA construction. Additions only: KSPCORE_ABI_VERSION stays 2.
 *
 * The panel itself is kspcore_construction_open / kspcore_construction_get_state (kspcore_inventory.h). With it open in flight:
 *
 *   camera    kspcore_construction_set_camera, before every kspcore_frame: the pose every ray is cast from. Without it nothing is picked.
 *   pointer   the mouse of kspcore_input_set_frame: position, button 0 down / held / up, ui_hover_lock. The keys are KSP's bindings
 *             (GameSettings.Editor_*: tools 1-3, angle snap, coordinate space, the rotation keys W S A D Q E and space).
 *   view      kspcore_construction_get_view after the frame: what is held and where its ghost stands, whether a click attaches it, the
 *             gizmo, the attach node markers, the part to highlight.
 *
 * A click on a part that hangs on the ship takes it off; on a dropped part or debris it picks it up; with a part held, on a part or node
 * it bolts it on, on the ground or in space it lets it go as a vessel of its own. A slot click (kspcore_inventory_put) stores the held
 * part, kspcore_inventory_pick takes one out of a slot onto the cursor.
 *
 * Positions are those of the snapshot: relative to the reference body's centre.
 */
#ifndef KSPCORE_CONSTRUCTION_H
#define KSPCORE_CONSTRUCTION_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_editor.h" /* kspcore_editor_gizmo_handle, kspcore_editor_node, KSPCORE_EDITOR_GIZMO_*, _SPACE_* */
#include "kspcore/kspcore_inventory.h"

#ifdef __cplusplus
extern "C" {
#endif

/* `position` is relative to kspcore_construction_view.origin (the active vessel), core's world axes, so that it stays right in orbit.
 * `vertical_fov` in degrees; the screen size is the input frame's. near_clip 0: rays start at the camera. */
int kspcore_construction_set_camera(kspcore_sim* sim, const double position[3], const float rotation[4], float vertical_fov, float near_clip);
/* The tool buttons: 0 place, 1 offset, 2 rotate (kspcore_construction_state.mode). 0: refused (a part is held: offset and rotate work on
 * an attached part). */
int kspcore_construction_set_mode(kspcore_sim* sim, int mode);
/* The angle snap button, and the coordinate space button of the offset / rotate gizmo. */
int kspcore_construction_snap(kspcore_sim* sim);
int kspcore_construction_coord_space(kspcore_sim* sim);

/* A rotation key as a button, taken on the next frame. */
#define KSPCORE_CONSTRUCTION_YAW_LEFT 1
#define KSPCORE_CONSTRUCTION_YAW_RIGHT 2
#define KSPCORE_CONSTRUCTION_ROLL_LEFT 3
#define KSPCORE_CONSTRUCTION_ROLL_RIGHT 4
#define KSPCORE_CONSTRUCTION_PITCH_UP 5
#define KSPCORE_CONSTRUCTION_PITCH_DOWN 6
#define KSPCORE_CONSTRUCTION_ROTATE_RESET 7
int kspcore_construction_rotate(kspcore_sim* sim, int key);

typedef struct kspcore_construction_view {
    uint32_t struct_size;      /* in */
    uint32_t open;             /* the construction panel is up */
    int32_t mode;              /* 0 place, 1 offset, 2 rotate */
    uint32_t welding;          /* the kerbal welds (the last part bolted on) */

    /* the part on the cursor (place) */
    uint32_t held;
    uint32_t held_id;          /* 0: the part is in no vessel, so the snapshot does not list it */
    const char* held_part_name; /* "" when nothing is held; texts are valid until the next kspcore_construction_get_view */
    const char* held_title;
    uint32_t held_model_id;    /* kspcore_game_model_name */
    double held_position[3];
    float held_rotation[4];
    float held_mass;           /* t: what the weight limit weighs */
    uint32_t too_heavy;        /* over the weight limit: no click places it */

    uint32_t valid;            /* a click does something with it here */
    uint32_t attach;           /* ... and that is bolting it on to attach_parent_id */
    uint32_t on_ground;        /* ... it stands on the ground */
    uint32_t attach_parent_id;
    int32_t attach_mode;       /* 0 stack, 1 surface */

    uint32_t selected_id;      /* offset / rotate: the part the gizmo works on; 0: none */
    uint32_t hovered_id;       /* the part under the mouse; 0: none */
    uint32_t highlight_id;     /* the part KSP lights up (0: the held part) */
    const char* highlight;     /* "", "editorAttached", "editorDetached", "constructionPartDropAsNewVessel" (Highlighter's colour names) */

    uint32_t angle_snap;
    int32_t space;             /* KSPCORE_EDITOR_SPACE_* of the gizmo */
    int32_t gizmo;             /* KSPCORE_EDITOR_GIZMO_* */
    double gizmo_position[3];
    float gizmo_rotation[4];
    double origin[3];          /* what the float positions of the handles and nodes are relative to */
    uint32_t gizmo_handle_count;
    const kspcore_editor_gizmo_handle* gizmo_handles; /* position: relative to origin */
    uint32_t node_count;
    const kspcore_editor_node* nodes;                 /* position: relative to origin */
} kspcore_construction_view;
/* 1 with *out filled, 0: not in flight. */
int kspcore_construction_get_view(kspcore_sim* sim, kspcore_construction_view* out);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_CONSTRUCTION_H */
