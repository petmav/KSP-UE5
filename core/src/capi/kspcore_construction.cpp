// WP-33d: include/kspcore/kspcore_construction.h over src/host/construction_host.cpp.
#include "kspcore/kspcore_construction.h"

#include <stdexcept>

#include "../host/construction_host.hpp"
#include "../host/inventory_host.hpp"
#include "capi_internal.hpp"

using kspcore_capi::Guard;

namespace {

ksp::host::ConstructionHost& Mouse(kspcore_sim* sim) {
    if (sim == nullptr || !sim->host) throw std::invalid_argument("no game");
    ksp::host::ConstructionHost* c = sim->host->Inventory().Construction();
    if (c == nullptr) throw std::logic_error("no flight is running");
    return *c;
}

}  // namespace

extern "C" {

int kspcore_construction_set_camera(kspcore_sim* sim, const double position[3], const float rotation[4], float vertical_fov, float near_clip) {
    return Guard("kspcore_construction_set_camera", 0, [&]() -> int {
        if (position == nullptr || rotation == nullptr) throw std::invalid_argument("position or rotation is NULL");
        Mouse(sim).SetCamera(position, rotation, vertical_fov, near_clip);
        return 1;
    });
}

int kspcore_construction_set_mode(kspcore_sim* sim, int mode) {
    return Guard("kspcore_construction_set_mode", 0, [&]() -> int { return Mouse(sim).SetMode(mode) ? 1 : 0; });
}

int kspcore_construction_snap(kspcore_sim* sim) {
    return Guard("kspcore_construction_snap", 0, [&]() -> int { Mouse(sim).Snap(); return 1; });
}

int kspcore_construction_coord_space(kspcore_sim* sim) {
    return Guard("kspcore_construction_coord_space", 0, [&]() -> int { Mouse(sim).CoordSpace(); return 1; });
}

int kspcore_construction_rotate(kspcore_sim* sim, int key) {
    return Guard("kspcore_construction_rotate", 0, [&]() -> int {
        if (key < KSPCORE_CONSTRUCTION_YAW_LEFT || key > KSPCORE_CONSTRUCTION_ROTATE_RESET) throw std::invalid_argument("no such rotation key");
        Mouse(sim).Rotate(key);
        return 1;
    });
}

int kspcore_construction_get_view(kspcore_sim* sim, kspcore_construction_view* out) {
    return Guard("kspcore_construction_get_view", 0, [&]() -> int {
        if (out == nullptr || out->struct_size < sizeof(uint32_t)) throw std::invalid_argument("out is NULL or its struct_size is not set");
        return Mouse(sim).View(*out) ? 1 : 0;
    });
}

}  // extern "C"
