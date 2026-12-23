// WP-58a: the C ABI of the debug console (kspcore_debug.h)
#include <string>
#include <vector>

#include "../host/debug_host.hpp"
#include "capi_internal.hpp"
#include "kspcore/kspcore_debug.h"

using kspcore_capi::Guard;
using kspcore_capi::SetError;

namespace {
ksp::host::GameHost* Host(kspcore_sim* sim, const char* where) {
    if (sim != nullptr && sim->host) return sim->host.get();
    SetError(where, "no game on this sim");
    return nullptr;
}
}  // namespace

extern "C" {

int kspcore_console_execute(kspcore_sim* sim, const char* line, const char** text) {
    if (text != nullptr) *text = "";
    ksp::host::GameHost* h = Host(sim, "kspcore_console_execute");
    if (h == nullptr) return KSPCORE_CONSOLE_UNAVAILABLE;
    const int status = Guard("kspcore_console_execute", KSPCORE_CONSOLE_FAILED, [&] { return h->Debug().Execute(line != nullptr ? line : ""); });
    if (text != nullptr) *text = h->Debug().Output().c_str();
    return status;
}

size_t kspcore_console_commands(kspcore_sim* sim, kspcore_console_command* out, size_t capacity) {
    (void)sim;
    return Guard("kspcore_console_commands", static_cast<size_t>(0), [&] {
        const size_t n = ksp::host::DebugHost::CommandCount();
        for (size_t i = 0; out != nullptr && i < n && i < capacity; ++i) {
            const ksp::host::DebugCommandInfo c = ksp::host::DebugHost::Command(i);
            out[i].name = c.name;
            out[i].help = c.help;
        }
        return n;
    });
}

uint32_t kspcore_cheats(kspcore_sim* sim) {
    (void)sim;
    return ksp::host::DebugHost::Cheats();
}

size_t kspcore_debug_values(kspcore_sim* sim, kspcore_debug_value* out, size_t capacity) {
    ksp::host::GameHost* h = Host(sim, "kspcore_debug_values");
    if (h == nullptr) return 0;
    return Guard("kspcore_debug_values", static_cast<size_t>(0), [&] {
        const std::vector<ksp::host::DebugValue> v = h->Debug().Values();
        for (size_t i = 0; out != nullptr && i < v.size() && i < capacity; ++i)
            out[i] = {v[i].group, v[i].name, v[i].isSwitch ? 1 : 0, 0, v[i].value, v[i].original};
        return v.size();
    });
}

int kspcore_debug_set_value(kspcore_sim* sim, const char* group, const char* name, double value) {
    ksp::host::GameHost* h = Host(sim, "kspcore_debug_set_value");
    if (h == nullptr) return KSPCORE_CONSOLE_UNAVAILABLE;
    return Guard("kspcore_debug_set_value", KSPCORE_CONSOLE_FAILED,
                 [&] { return h->Debug().SetValue(group != nullptr ? group : "", name != nullptr ? name : "", value); });
}

size_t kspcore_debug_contracts(kspcore_sim* sim, kspcore_debug_contract* out, size_t capacity) {
    ksp::host::GameHost* h = Host(sim, "kspcore_debug_contracts");
    if (h == nullptr) return 0;
    return Guard("kspcore_debug_contracts", static_cast<size_t>(0), [&] {
        const auto& v = h->Debug().Contracts();
        for (size_t i = 0; out != nullptr && i < v.size() && i < capacity; ++i)
            out[i] = {v[i].type.c_str(), v[i].title.c_str(), v[i].index, v[i].finished, v[i].state, v[i].prestige, v[i].canDecline, v[i].canCancel};
        return v.size();
    });
}

size_t kspcore_debug_kerbals(kspcore_sim* sim, kspcore_debug_kerbal* out, size_t capacity) {
    ksp::host::GameHost* h = Host(sim, "kspcore_debug_kerbals");
    if (h == nullptr) return 0;
    return Guard("kspcore_debug_kerbals", static_cast<size_t>(0), [&] {
        const auto& v = h->Debug().Kerbals();
        for (size_t i = 0; out != nullptr && i < v.size() && i < capacity; ++i)
            out[i] = {v[i].name.c_str(), v[i].trait.c_str(), v[i].type, v[i].status, v[i].gender, v[i].level, v[i].badass, v[i].veteran,
                      v[i].experience, v[i].courage, v[i].stupidity};
        return v.size();
    });
}

}  // extern "C"
