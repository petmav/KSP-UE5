/* kspcore C ABI v2, domain header "lamps" (WP-48a): the Light components of the parts' models and the colours their materials were given,
 * as ModuleLight, ModuleColorChanger and ModuleStatusLight leave them. For a flight and for the editor.
 *
 * Both lists are complete whenever they are read and follow the rule of kspcore_node_pose: what is not listed is as the part's model file
 * has it (kspcore_model_get_light, kspcore_model_get_material). A lamp a module controls is listed, on or off; a colour is listed once a
 * module wrote it. Additions only: KSPCORE_ABI_VERSION stays 2. */
#ifndef KSPCORE_LAMPS_H
#define KSPCORE_LAMPS_H

#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_LAMP_ON 1u      /* the module's own switch: ModuleLight.isOn, ModuleStatusLight.IsOn. A lamp switched off still fades. */
#define KSPCORE_LAMP_ENABLED 2u /* Light.enabled. Draw the lamp when this is set and `intensity` is above zero. */

typedef struct kspcore_lamp {
    uint32_t struct_size;
    uint32_t part_id;  /* flight: kspcore_part_state.id; editor: the ids of kspcore_editor.h */
    int32_t node;      /* rig node of the Light's GameObject (kspcore_game_part_rig_node; its pose may be in kspcore_snapshot_view.nodes) */
    uint32_t flags;    /* KSPCORE_LAMP_* */
    int32_t type;      /* UnityEngine.LightType: 0 spot, 1 directional, 2 point */
    float color[4];    /* Light.color, KSP's gamma space */
    float intensity;   /* Light.intensity */
    float range;       /* metres */
    float spot_angle;  /* degrees, the full cone */
    const char* transform_name;
} kspcore_lamp;

#define KSPCORE_MATERIAL_COLOR_BLOCK 1u /* Renderer.SetPropertyBlock: it wins over the value of the renderer's own material */

typedef struct kspcore_material_color {
    uint32_t struct_size;
    uint32_t part_id;
    int32_t node;   /* rig node of the renderer (every renderer on the node) */
    uint32_t flags; /* KSPCORE_MATERIAL_COLOR_* */
    float color[4]; /* gamma space; for _EmissiveColor the alpha is what KSP writes (the shader adds rgb * emissive map) */
    const char* transform_name;
    const char* property; /* the shader property: _EmissiveColor, _TintColor, _BurnColor */
} kspcore_material_color;

/* The count, and in *out the array (NULL when empty), valid with its strings until the next call of the same function or the next
 * kspcore_frame. 0 outside a flight and editor scene. */
size_t kspcore_lamps(kspcore_sim* sim, const kspcore_lamp** out);
size_t kspcore_material_colors(kspcore_sim* sim, const kspcore_material_color** out);

/* The part window's colour picker (UIPartActionColorPicker.cs:128): i0 = part id, i1 = module index, text = "r,g,b" (0..1, gamma). The
 * module and every module of the symmetry counterparts get the colour. Refused unless the window of the part lists the module's
 * "colorChanger" field (lights with disableColorPicker = false). Black keeps the colour, as in the game. */
#define KSPCORE_CMD_PART_COLOR 360

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_LAMPS_H */
