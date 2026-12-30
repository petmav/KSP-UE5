/* kspcore C ABI v2, domain header "variants" (WP-UE-62): what a part variant (ModulePartVariants) does to the part's model, for drawing: the
 * material commands of the variant's TEXTURE nodes (PartMaterialInfo), the objects its GAMEOBJECTS node switches, and which variant a part has
 * now. The shown objects of a presented part already come in the node list (kspcore_frame.h); the objects here are for pictures of a part
 * type (the part list's icons). Additions only: KSPCORE_ABI_VERSION stays 2. */
#ifndef KSPCORE_VARIANTS_H
#define KSPCORE_VARIANTS_H

#include "kspcore_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_VARIANT_TEXTURE 0 /* SetTexture(property, GameDatabase texture `url`; an url without a texture sets none) */
#define KSPCORE_VARIANT_COLOR 1   /* SetColor(property, value) */
#define KSPCORE_VARIANT_FLOAT 2   /* SetFloat(property, value[0]) */
#define KSPCORE_VARIANT_SHADER 3  /* only the shader changes (a TEXTURE node without a property) */

/* One command of a TEXTURE node, in the order KSP applies them (PartVariant.cs:381). It applies to the materials of the part's renderers whose
 * name ("<model's name> (Instance)") starts with `material`; an empty `material` means all. Materials with "flag" or "auto truss" in their name
 * are never changed (ModulePartVariants.cs:356). */
typedef struct kspcore_variant_command {
    uint32_t struct_size;
    int32_t kind;         /* KSPCORE_VARIANT_* */
    const char* material; /* "" all */
    const char* shader;   /* the TEXTURE node's shader, "" unchanged */
    const char* property; /* "_MainTex", "_Color" ... */
    const char* url;      /* KSPCORE_VARIANT_TEXTURE: the value as the config has it, "" otherwise */
    float value[4];       /* colour: r g b a in gamma space; float: value[0] */
} kspcore_variant_command;

typedef struct kspcore_variant_object {
    uint32_t struct_size;
    int32_t shown;    /* SetActive(shown) */
    const char* name; /* the first transform of the model with this name, inactive ones included (PartVariant.cs:485) */
} kspcore_variant_object;

typedef struct kspcore_part_variant_look {
    uint32_t struct_size;
    int32_t is_default; /* the variant the part type has before anyone chooses one */
    const char* name;
    uint32_t command_count;
    uint32_t object_count;
    const kspcore_variant_command* commands;
    const kspcore_variant_object* objects;
} kspcore_part_variant_look;

typedef struct kspcore_part_variant_shown {
    uint32_t struct_size;
    uint32_t part_id;  /* flight: kspcore_part_state.id; editor: the ids of kspcore_editor.h */
    uint32_t model_id; /* kspcore_part_state.model_id */
    int32_t variant;   /* index for kspcore_game_part_variant_look */
} kspcore_part_variant_shown;

/* The model ids of every part type with ModulePartVariants; the count, and in *model_ids the array, valid for the process lifetime.
 * 0 before the part database is loaded. */
size_t kspcore_game_variant_parts(const uint32_t** model_ids);
/* Variants of a part type, 0 when it has none. */
int kspcore_game_part_variant_count(uint32_t model_id);
/* Variant `variant` of a part type; every pointer is valid for the process lifetime. 1 on success. */
int kspcore_game_part_variant_look(uint32_t model_id, int variant, kspcore_part_variant_look* out);
/* Every presented part with variants and the one it has now, for a flight and for the editor; the count, and in *out the array (NULL when
 * empty), valid until the next call or the next kspcore_frame. */
size_t kspcore_part_variants_shown(kspcore_sim* sim, const kspcore_part_variant_shown** out);

#ifdef __cplusplus
}
#endif
#endif /* KSPCORE_VARIANTS_H */
