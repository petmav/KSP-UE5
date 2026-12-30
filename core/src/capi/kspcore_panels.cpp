// C ABI v2, "panels" domain (include/kspcore/kspcore_panels.h, WP-43d).
#include "../host/panels_host.hpp"
#include "capi_internal.hpp"
#include "kspcore/kspcore_panels.h"

using kspcore_capi::Guard;
using ksp::host::PanelsHost;

namespace {

PanelsHost* Host(kspcore_sim* sim, const char* where) {
    if (sim == nullptr) {
        kspcore_capi::SetError(where, "null handle");
        return nullptr;
    }
    PanelsHost* host = sim->host ? sim->host->Panels() : nullptr;
    if (host == nullptr) kspcore_capi::SetError(where, "no flight scene");
    return host;
}

template <class T>
int Query(kspcore_sim* sim, const char* where, T* out, bool (PanelsHost::*query)(T&)) {
    return Guard(where, 0, [&] {
        PanelsHost* host = Host(sim, where);
        if (host == nullptr) return 0;
        if (out == nullptr) {
            kspcore_capi::SetError(where, "null argument");
            return 0;
        }
        return (host->*query)(*out) ? 1 : 0;
    });
}

}  // namespace

extern "C" {

int kspcore_kb(kspcore_sim* sim, kspcore_kb_view* out) { return Query(sim, "kspcore_kb", out, &PanelsHost::Kb); }

size_t kspcore_kb_panel(kspcore_sim* sim, int32_t app_id, const kspcore_kb_row** out) {
    return Guard("kspcore_kb_panel", static_cast<size_t>(0), [&]() -> size_t {
        PanelsHost* host = Host(sim, "kspcore_kb_panel");
        if (host == nullptr) return 0;
        if (out == nullptr) {
            kspcore_capi::SetError("kspcore_kb_panel", "null argument");
            return 0;
        }
        return host->KbPanel(app_id, out);
    });
}

int kspcore_action_groups_app(kspcore_sim* sim, kspcore_action_app* out) {
    return Query(sim, "kspcore_action_groups_app", out, &PanelsHost::ActionGroupsApp);
}

int kspcore_temperature(kspcore_sim* sim, kspcore_temperature_view* out) {
    return Query(sim, "kspcore_temperature", out, &PanelsHost::Temperature);
}

int kspcore_portraits(kspcore_sim* sim, kspcore_portrait_view* out) { return Query(sim, "kspcore_portraits", out, &PanelsHost::Portraits); }

int kspcore_time_readout(kspcore_sim* sim, kspcore_time_view* out) {
    return Query(sim, "kspcore_time_readout", out, &PanelsHost::TimeReadout);
}

}  // extern "C"
