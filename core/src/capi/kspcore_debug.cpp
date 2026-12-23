// WP-58a: the C ABI of the debug console (kspcore_debug.h)
#include <string>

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

}  // extern "C"
