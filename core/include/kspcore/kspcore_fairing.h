/* kspcore C ABI v2, domain header "fairing" (WP-UE-48): the panels of procedural fairings (ModuleProceduralFairing) as meshes to draw, while
 * they are on their part and after they were jettisoned. For a flight and for the editor. The list is complete whenever it is read; a panel that
 * is not in it is gone. Additions only: KSPCORE_ABI_VERSION stays 2. */
#ifndef KSPCORE_FAIRING_H
#define KSPCORE_FAIRING_H

#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_FAIRING_FLYING 1u /* jettisoned: a body of its own, `position` and `rotation` are in the scene's frame */
#define KSPCORE_FAIRING_CAP 2u    /* a nose cone panel: FairingConeMaterial */

typedef struct kspcore_fairing_panel {
    uint32_t struct_size;
    uint32_t id;      /* one panel keeps its id and its mesh, attached and flying */
    uint32_t part_id; /* flight: kspcore_part_state.id; editor: the ids of kspcore_editor.h; 0 when flying */
    uint32_t flags;   /* KSPCORE_FAIRING_* */
    double position[3]; /* metres. On the part: in the part's frame. Flying: as kspcore_part_state.position */
    float rotation[4];  /* x y z w. On the part: identity (relative to the part) */
    uint32_t vertex_count;
    uint32_t index_count;
    const float* positions; /* 3 per vertex, metres about `position`, the part's rescaleFactor applied */
    const float* normals;   /* 3 per vertex */
    const float* uvs;       /* 2 per vertex, Unity's */
    const int32_t* indices; /* triangles, Unity's winding */
    const char* texture;    /* GameDatabase url of _MainTex (variant applied), "" none */
    const char* normal_map; /* GameDatabase url of _BumpMap, "" none */
    /* WP-UE-72: what a part variant sets on a side panel's material (ModuleProceduralFairing.cs:591); "" on a cap and without a variant */
    const char* shader;       /* "shaderName", "" the flight or editor default */
    const char* specular_map; /* GameDatabase url of _SpecMap, "" none */
    const char* parameters;   /* the shader's numbers, "_Shininess=0.82;_Opacity=1.0;" */
} kspcore_fairing_panel;

/* The count, and in *out the array (NULL when empty), valid with everything it points to until the next call or the next kspcore_frame. */
size_t kspcore_fairing_panels(kspcore_sim* sim, const kspcore_fairing_panel** out);

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_FAIRING_H */
