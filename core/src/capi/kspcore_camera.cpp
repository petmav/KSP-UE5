// C ABI v2, "camera" domain (include/kspcore/kspcore_camera.h, WP-UE-03). Every entry point catches all C++ exceptions.
#include <cstring>
#include <stdexcept>

#include "capi_internal.hpp"
#include "ksp/host/game_host.hpp"
#include "kspcore/kspcore_camera.h"

namespace {

using kspcore_capi::Guard;
using kspcore_capi::SetError;

ksp::host::GameHost* Host(kspcore_sim* sim, const char* where) {
    if (sim == nullptr || !sim->host) {
        SetError(where, sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
        return nullptr;
    }
    return sim->host.get();
}

}  // namespace

extern "C" {

int kspcore_camera_get(kspcore_sim* sim, kspcore_camera_info* out) {
    return Guard("kspcore_camera_get", 0, [&]() -> int {
        ksp::host::GameHost* h = Host(sim, "kspcore_camera_get");
        if (h == nullptr) return 0;
        if (out == nullptr) throw std::invalid_argument("out is NULL");
        const uint32_t callerSize = out->struct_size;
        if (callerSize < sizeof(uint32_t)) throw std::invalid_argument("out->struct_size is not set");
        kspcore_camera_info info{};
        h->CameraInfo(info);
        // the struct_size rule: the fields that fit in the caller's struct
        const size_t n = callerSize < sizeof(kspcore_camera_info) ? callerSize : sizeof(kspcore_camera_info);
        std::memcpy(out, &info, n);
        out->struct_size = static_cast<uint32_t>(n);
        return 1;
    });
}

size_t kspcore_camera_map_targets(kspcore_sim* sim, const char** names, size_t capacity) {
    return Guard("kspcore_camera_map_targets", static_cast<size_t>(0), [&]() -> size_t {
        ksp::host::GameHost* h = Host(sim, "kspcore_camera_map_targets");
        return h != nullptr ? h->CameraMapTargets(names, capacity) : 0;
    });
}

int kspcore_scene_camera_enable(kspcore_sim* sim, int enabled) {
    return Guard("kspcore_scene_camera_enable", 0, [&]() -> int {
        ksp::host::GameHost* h = Host(sim, "kspcore_scene_camera_enable");
        if (h == nullptr) return 0;
        h->EnableSceneCamera(enabled != 0);
        return 1;
    });
}

int kspcore_scene_camera_get(kspcore_sim* sim, kspcore_scene_camera_info* out) {
    return Guard("kspcore_scene_camera_get", 0, [&]() -> int {
        ksp::host::GameHost* h = Host(sim, "kspcore_scene_camera_get");
        if (h == nullptr) return 0;
        if (out == nullptr) throw std::invalid_argument("out is NULL");
        const uint32_t callerSize = out->struct_size;
        if (callerSize < sizeof(uint32_t)) throw std::invalid_argument("out->struct_size is not set");
        kspcore_scene_camera_info info{};
        h->SceneCameraInfo(info);
        const size_t n = callerSize < sizeof info ? callerSize : sizeof info;
        std::memcpy(out, &info, n);
        out->struct_size = static_cast<uint32_t>(n);
        return 1;
    });
}

}  // extern "C"
