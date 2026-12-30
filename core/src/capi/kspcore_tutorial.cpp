// C ABI v2, "tutorial" domain (include/kspcore/kspcore_tutorial.h, WP-57a).
#include <memory>
#include <stdexcept>
#include <string>

#include "../host/tutorial_host.hpp"
#include "capi_internal.hpp"
#include "ksp/host/game_host.hpp"
#include "kspcore/kspcore_tutorial.h"

using kspcore_capi::Guard;

namespace {

ksp::host::GameHost* Host(kspcore_sim* sim, const char* where) {
    if (sim == nullptr) {
        kspcore_capi::SetError(where, "sim is NULL");
        return nullptr;
    }
    if (!sim->host) {  // as kspcore_game.cpp creates it: the list is the first thing a main menu asks for
        if (!ksp::host::GameProcess::DatabaseLoaded()) {
            kspcore_capi::SetError(where, "the game database is not loaded (kspcore_game_init, kspcore_game_load_database)");
            return nullptr;
        }
        sim->host = std::make_unique<ksp::host::GameHost>();
    }
    return sim->host.get();
}

}  // namespace

extern "C" {

int kspcore_training_count(kspcore_sim* sim, int set) {
    return Guard("kspcore_training_count", -1, [&] {
        ksp::host::GameHost* host = Host(sim, "kspcore_training_count");
        if (host == nullptr) return -1;
        const int n = host->TrainingCount(set);
        if (n < 0) kspcore_capi::SetError("kspcore_training_count", host->Error().c_str());
        return n;
    });
}

int kspcore_training_get(kspcore_sim* sim, int set, int index, kspcore_training* out) {
    return Guard("kspcore_training_get", 0, [&] {
        ksp::host::GameHost* host = Host(sim, "kspcore_training_get");
        if (host == nullptr || out == nullptr) return 0;
        kspcore_training v{};
        v.struct_size = sizeof v;
        host->Tutorial().Entry(set, index, v);
        *out = v;
        return 1;
    });
}

int kspcore_training_start(kspcore_sim* sim, int set, const char* name, int restart) {
    return Guard("kspcore_training_start", 0, [&] {
        ksp::host::GameHost* host = Host(sim, "kspcore_training_start");
        if (host == nullptr) return 0;
        if (host->StartTraining(set, name != nullptr ? name : "", restart != 0)) return 1;
        kspcore_capi::SetError("kspcore_training_start", host->Error().c_str());
        return 0;
    });
}

int kspcore_tutorial_get_state(kspcore_sim* sim, kspcore_tutorial_state* out) {
    return Guard("kspcore_tutorial_get_state", 0, [&] {
        ksp::host::GameHost* host = Host(sim, "kspcore_tutorial_get_state");
        if (host == nullptr || out == nullptr) return 0;
        kspcore_tutorial_state v{};
        v.struct_size = sizeof v;
        if (!host->Tutorial().State(v)) return 0;
        *out = v;
        return 1;
    });
}

int kspcore_tutorial_get_window(kspcore_sim* sim, kspcore_tutorial_window* out) {
    return Guard("kspcore_tutorial_get_window", 0, [&] {
        ksp::host::GameHost* host = Host(sim, "kspcore_tutorial_get_window");
        if (host == nullptr || out == nullptr) return 0;
        kspcore_tutorial_window v{};
        v.struct_size = sizeof v;
        if (!host->Tutorial().Window(v)) return 0;
        *out = v;
        return 1;
    });
}

}  // extern "C"
