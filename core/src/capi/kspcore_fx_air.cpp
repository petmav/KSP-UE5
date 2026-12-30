// WP-UE-65: the air and ground effect views of the C ABI (include/kspcore/kspcore_fx_air.h); the data is ksp::host::AirFxHost's.
#include "capi_internal.hpp"
#include "kspcore/kspcore_fx_air.h"

extern "C" const kspcore_fx_aero* kspcore_fx_air(kspcore_sim* sim) {
    return kspcore_capi::Guard("kspcore_fx_air", static_cast<const kspcore_fx_aero*>(nullptr), [&]() -> const kspcore_fx_aero* {
        if (sim == nullptr || !sim->host) {
            kspcore_capi::SetError("kspcore_fx_air", "no sim or no game");
            return nullptr;
        }
        return sim->host->AirFx();
    });
}

extern "C" const kspcore_fx_ground* kspcore_fx_surface_view(kspcore_sim* sim) {
    return kspcore_capi::Guard("kspcore_fx_surface_view", static_cast<const kspcore_fx_ground*>(nullptr), [&]() -> const kspcore_fx_ground* {
        if (sim == nullptr || !sim->host) {
            kspcore_capi::SetError("kspcore_fx_surface_view", "no sim or no game");
            return nullptr;
        }
        return sim->host->GroundFx();
    });
}
