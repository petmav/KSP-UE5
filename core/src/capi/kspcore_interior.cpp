// WP-34a: the C ABI of the cockpit interiors (include/kspcore/kspcore_interior.h) over ksp::host::GameHost.
#include "kspcore/kspcore_interior.h"

#include <cstring>

#include "../host/interior_host.hpp"
#include "capi_internal.hpp"
#include "ksp/host/game_host.hpp"

using kspcore_capi::Guard;
using kspcore_capi::SetError;

namespace {

ksp::host::InteriorHost* Host(kspcore_sim* sim, const char* where) {
    ksp::host::InteriorHost* h = sim != nullptr && sim->host ? sim->host->Interior() : nullptr;
    if (h == nullptr) SetError(where, "no flight scene is running");
    return h;
}

template <class T, class F>
size_t List(kspcore_sim* sim, const char* where, const T** out, F&& f) {
    return Guard(where, static_cast<size_t>(0), [&]() -> size_t {
        if (out != nullptr) *out = nullptr;
        ksp::host::InteriorHost* h = Host(sim, where);
        if (h == nullptr) return 0;
        const std::vector<T>& v = f(*h);
        if (out != nullptr) *out = v.data();
        return v.size();
    });
}

}  // namespace

extern "C" {

int kspcore_interior_get_state(kspcore_sim* sim, kspcore_interior_state* out) {
    return Guard("kspcore_interior_get_state", 0, [&]() -> int {
        ksp::host::InteriorHost* h = Host(sim, "kspcore_interior_get_state");
        if (h == nullptr || out == nullptr) return 0;
        kspcore_interior_state s{};
        h->State(s);
        const uint32_t n = out->struct_size != 0 && out->struct_size < sizeof(s) ? out->struct_size : static_cast<uint32_t>(sizeof(s));
        std::memcpy(out, &s, n);
        out->struct_size = n;
        return 1;
    });
}

size_t kspcore_interior_models_get(kspcore_sim* sim, const kspcore_interior_model** out) {
    return List(sim, "kspcore_interior_models_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Models(); });
}
size_t kspcore_interior_meshes_get(kspcore_sim* sim, const kspcore_interior_mesh** out) {
    return List(sim, "kspcore_interior_meshes_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Meshes(); });
}
size_t kspcore_interior_props_get(kspcore_sim* sim, const kspcore_interior_prop** out) {
    return List(sim, "kspcore_interior_props_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Props(); });
}
size_t kspcore_interior_seats_get(kspcore_sim* sim, const kspcore_interior_seat** out) {
    return List(sim, "kspcore_interior_seats_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Seats(); });
}
size_t kspcore_interior_outputs_get(kspcore_sim* sim, const kspcore_interior_output** out) {
    return List(sim, "kspcore_interior_outputs_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Outputs(); });
}
size_t kspcore_interior_buttons_get(kspcore_sim* sim, const kspcore_interior_button** out) {
    return List(sim, "kspcore_interior_buttons_get", out, [](ksp::host::InteriorHost& h) -> const auto& { return h.Buttons(); });
}

}  // extern "C"
