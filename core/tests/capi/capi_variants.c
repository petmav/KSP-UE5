/* WP-UE-62: the part variants of every part type through kspcore_variants.h, dumped for tools/wpue62/variants_reference.py.
 *   capi_variants <game_root> <data_dir> <dump.tsv> <saves_dir> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_variants.h"

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    const uint32_t* ids = NULL;
    size_t n, i;
    FILE* out;
    if (argc < 5) return 2;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.saves_dir = argv[4];
    if (kspcore_game_init(&cfg) != 1 || kspcore_game_load_database(NULL, NULL) != 1) {
        printf("FAIL: %s\n", kspcore_last_error());
        return 1;
    }
    out = fopen(argv[3], "w");
    if (out == NULL) return 1;
    n = kspcore_game_variant_parts(&ids);
    for (i = 0; i < n; ++i) {
        const char* part = kspcore_game_model_name(ids[i]);
        const int count = kspcore_game_part_variant_count(ids[i]);
        int v;
        fprintf(out, "part\t%s\t%d\n", part, count);
        for (v = 0; v < count; ++v) {
            kspcore_part_variant_look look;
            uint32_t k;
            memset(&look, 0, sizeof look);
            look.struct_size = sizeof look;
            if (kspcore_game_part_variant_look(ids[i], v, &look) != 1) return 1;
            fprintf(out, "variant\t%s\t%d\t%s\t%d\n", part, v, look.name, look.is_default);
            for (k = 0; k < look.command_count; ++k) {
                const kspcore_variant_command* c = &look.commands[k];
                const int found = c->kind != KSPCORE_VARIANT_TEXTURE || kspcore_game_texture_file(c->url) != NULL;
                fprintf(out, "cmd\t%s\t%d\t%d\t%s\t%s\t%s\t%s\t%.9g\t%.9g\t%.9g\t%.9g\t%d\n", part, v, c->kind, c->material, c->shader, c->property, c->url,
                        c->value[0], c->value[1], c->value[2], c->value[3], found);
            }
            for (k = 0; k < look.object_count; ++k) fprintf(out, "object\t%s\t%d\t%s\t%d\n", part, v, look.objects[k].name, look.objects[k].shown);
        }
        if (kspcore_game_part_variant_look(ids[i], count, NULL) != 0) return 1;
    }
    fclose(out);
    printf("%u part types with variants\n", (unsigned)n);
    kspcore_game_shutdown();
    return n > 0 ? 0 : 1;
}
