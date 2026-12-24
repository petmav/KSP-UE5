/* The vessels of a snapshot that are not asteroids or comets. ScenarioDiscoverableObjects runs in every game (KSPScenario AddToAllGames) and
 * makes objects at its first update and every spawnInterval after it (ScenarioDiscoverableObjects.cs:183-219), so a flight holds more
 * vessels than the craft a test put there. A test of craft counts them with these, exactly. */
#ifndef CAPI_CRAFT_H
#define CAPI_CRAFT_H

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

#endif
