// C ABI v2, "debris" domain (include/kspcore/kspcore_debris.h, WP-UE-62)
#include "capi_internal.hpp"
#include "ksp/host/game_host.hpp"
#include "kspcore/kspcore_debris.h"

size_t kspcore_debris_pieces(kspcore_sim* sim, const kspcore_debris_piece** out) {
    return kspcore_capi::Guard("kspcore_debris_pieces", static_cast<size_t>(0), [&]() -> size_t {
        if (out != nullptr) *out = nullptr;
        if (sim == nullptr || !sim->host) {
            kspcore_capi::SetError("kspcore_debris_pieces", sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
            return 0;
        }
        return sim->host->DebrisPieces(out);
    });
}
