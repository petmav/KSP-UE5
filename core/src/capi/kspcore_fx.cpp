// WP-UE-16b: the effects view of the C ABI (include/kspcore/kspcore_fx.h); the data is ksp::host::FxHost's.
#include "capi_internal.hpp"
#include "kspcore/kspcore_fx.h"

extern "C" const kspcore_fx_view* kspcore_fx(kspcore_sim* sim) {
    return kspcore_capi::Guard("kspcore_fx", static_cast<const kspcore_fx_view*>(nullptr), [&]() -> const kspcore_fx_view* {
        if (sim == nullptr || !sim->host) {
            kspcore_capi::SetError("kspcore_fx", "no sim or no game");
            return nullptr;
        }
        return &sim->host->Fx();
    });
}
