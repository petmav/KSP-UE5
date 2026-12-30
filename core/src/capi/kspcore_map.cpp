// C ABI v2, "map" domain (include/kspcore/kspcore_map.h, WP-UE-71).
#include "../host/map_host.hpp"
#include "capi_internal.hpp"
#include "kspcore/kspcore_map.h"
#include "kspcore/kspcore_view.h"

using kspcore_capi::Guard;
using ksp::host::MapHost;

namespace {

MapHost* Host(kspcore_sim* sim, const char* where, const void* out) {
    if (sim == nullptr || out == nullptr) {
        kspcore_capi::SetError(where, "null argument");
        return nullptr;
    }
    MapHost* host = sim->host ? sim->host->Map() : nullptr;
    if (host == nullptr) kspcore_capi::SetError(where, "no flight scene");
    return host;
}

}  // namespace

extern "C" {

int kspcore_map_get_view(kspcore_sim* sim, kspcore_map_view* out) {
    return Guard("kspcore_map_get_view", 0, [&] {
        MapHost* host = Host(sim, "kspcore_map_get_view", out);
        return host != nullptr && host->View(*out) ? 1 : 0;
    });
}

int kspcore_map_nav_waypoint(kspcore_sim* sim, kspcore_nav_waypoint* out) {
    return Guard("kspcore_map_nav_waypoint", 0, [&] {
        MapHost* host = Host(sim, "kspcore_map_nav_waypoint", out);
        if (host == nullptr) return 0;
        const kspcore_navball_view* ball = kspcore_view_navball(sim);
        const float identity[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        return host->Nav(ball != nullptr && ball->valid ? ball->attitude : identity, *out) ? 1 : 0;
    });
}

int kspcore_map_get_menu(kspcore_sim* sim, int32_t kind, int32_t id, double ut, kspcore_map_menu* out) {
    return Guard("kspcore_map_get_menu", 0, [&] {
        MapHost* host = Host(sim, "kspcore_map_get_menu", out);
        return host != nullptr && host->Menu(kind, id, ut, *out) ? 1 : 0;
    });
}

int kspcore_map_get_overlay(kspcore_sim* sim, kspcore_overlay_view* out) {
    return Guard("kspcore_map_get_overlay", 0, [&] {
        MapHost* host = Host(sim, "kspcore_map_get_overlay", out);
        return host != nullptr && host->Overlay(*out) ? 1 : 0;
    });
}

}  // extern "C"
