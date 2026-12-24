/* The vessels of a snapshot that are not asteroids or comets. ScenarioDiscoverableObjects runs in every game (KSPScenario AddToAllGames) and
 * makes objects at its first update and every spawnInterval after it (ScenarioDiscoverableObjects.cs:183-219), so a flight holds more
 * vessels than the craft a test put there. A test of craft counts them with these, exactly. */
#ifndef CAPI_CRAFT_H
#define CAPI_CRAFT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_frame.h"

static inline uint32_t craft_in(const kspcore_snapshot_view* s) {
    uint32_t i, n = 0;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].vessel_type != KSPCORE_VESSELTYPE_SPACE_OBJECT) ++n;
    return n;
}

/* the k-th of them; NULL past the end */
static inline const kspcore_vessel_state* craft_at(const kspcore_snapshot_view* s, uint32_t k) {
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].vessel_type != KSPCORE_VESSELTYPE_SPACE_OBJECT && k-- == 0) return &s->vessels[i];
    return 0;
}

/* Takes the VESSEL nodes of asteroids and comets out of a save file. A test that builds its fleet from a flight's quicksave, and addresses
 * the vessels by their place in FLIGHTSTATE, does this first. 0: the file could not be rewritten. */
static inline int drop_space_objects(const char* path) {
    FILE* f = fopen(path, "rb");
    char *text, *out, *at, *o, *block = NULL;
    long size;
    int object = 0, ok;
    if (f == NULL) return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    text = (char*)malloc((size_t)size + 1);
    out = (char*)malloc((size_t)size + 1);
    if (text == NULL || out == NULL || fread(text, 1, (size_t)size, f) != (size_t)size) return fclose(f), free(text), free(out), 0;
    fclose(f);
    text[size] = 0;
    for (at = text, o = out; *at != 0;) {
        char* end = strchr(at, '\n');
        const size_t n = end != NULL ? (size_t)(end - at) + 1 : strlen(at);
        if (block == NULL && strncmp(at, "\t\tVESSEL", 8) == 0 && (at[8] == '\r' || at[8] == '\n')) block = o, object = 0;
        if (block != NULL && strncmp(at, "\t\t\ttype = SpaceObject", 21) == 0) object = 1;
        memcpy(o, at, n);
        o += n;
        if (block != NULL && strncmp(at, "\t\t}", 3) == 0) {
            if (object) o = block;
            block = NULL;
        }
        at += n;
    }
    f = fopen(path, "wb");
    ok = f != NULL && fwrite(out, 1, (size_t)(o - out), f) == (size_t)(o - out);
    if (f != NULL) fclose(f);
    free(text);
    free(out);
    return ok;
}

#endif
