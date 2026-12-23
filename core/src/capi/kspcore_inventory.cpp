// WP-33b: include/kspcore/kspcore_inventory.h over src/host/inventory_host.cpp.
#include "kspcore/kspcore_inventory.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../host/inventory_host.hpp"
#include "capi_internal.hpp"

using kspcore_capi::Guard;

namespace {

ksp::host::InventoryHost& Inv(kspcore_sim* sim) {
    if (sim == nullptr || !sim->host) throw std::invalid_argument("no game");
    return sim->host->Inventory();
}
std::string Name(const char* s) { return s != nullptr ? s : ""; }

// a struct with struct_size in front: as much of `v` as the caller's struct holds
template <class T>
bool Out(T* out, T& v) {
    if (out == nullptr || out->struct_size < sizeof(uint32_t)) throw std::invalid_argument("out is NULL or its struct_size is not set");
    v.struct_size = out->struct_size;
    std::memcpy(out, &v, std::min<size_t>(out->struct_size, sizeof v));
    return true;
}

}  // namespace

extern "C" {

size_t kspcore_inventory_containers(kspcore_sim* sim, kspcore_inventory_container* out, size_t capacity) {
    return Guard("kspcore_inventory_containers", size_t{0}, [&]() -> size_t { return Inv(sim).Containers(out, out != nullptr ? capacity : 0); });
}

size_t kspcore_inventory_slots(kspcore_sim* sim, uint32_t part_id, const char* kerbal, kspcore_inventory_slot* out, size_t capacity) {
    return Guard("kspcore_inventory_slots", size_t{0},
                 [&]() -> size_t { return Inv(sim).Slots(part_id, Name(kerbal), out, out != nullptr ? capacity : 0); });
}

int kspcore_inventory_reason(kspcore_sim* sim) {
    return Guard("kspcore_inventory_reason", KSPCORE_INVENTORY_ERROR, [&] { return Inv(sim).Reason(); });
}

const char* kspcore_inventory_refusal(kspcore_sim* sim) {
    return Guard("kspcore_inventory_refusal", "", [&] { return Inv(sim).Refusal(); });
}

int kspcore_inventory_pick(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags) {
    return Guard("kspcore_inventory_pick", 0, [&]() -> int { return Inv(sim).Pick(part_id, Name(kerbal), slot, flags) ? 1 : 0; });
}

int kspcore_inventory_put(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags) {
    return Guard("kspcore_inventory_put", -1, [&]() -> int { return Inv(sim).Put(part_id, Name(kerbal), slot, flags); });
}

int kspcore_inventory_get_preview(kspcore_sim* sim, uint32_t part_id, const char* kerbal, int slot, uint32_t flags, kspcore_inventory_preview* out) {
    return Guard("kspcore_inventory_get_preview", 0, [&]() -> int {
        kspcore_inventory_preview v{};
        if (!Inv(sim).Preview(part_id, Name(kerbal), slot, flags, v)) return 0;
        return Out(out, v) ? 1 : 0;
    });
}

int kspcore_inventory_get_held(kspcore_sim* sim, kspcore_inventory_held* out) {
    return Guard("kspcore_inventory_get_held", 0, [&]() -> int {
        kspcore_inventory_held v{};
        v.part_name = v.title = "";
        if (!Inv(sim).Held(v)) return 0;
        return Out(out, v) ? 1 : 0;
    });
}

int kspcore_inventory_return(kspcore_sim* sim) {
    return Guard("kspcore_inventory_return", 0, [&]() -> int { return Inv(sim).Return() ? 1 : 0; });
}

int kspcore_inventory_hold_new(kspcore_sim* sim, const char* part_name) {
    return Guard("kspcore_inventory_hold_new", 0, [&]() -> int { return Inv(sim).HoldNew(Name(part_name)) ? 1 : 0; });
}

int kspcore_inventory_discard(kspcore_sim* sim) {
    return Guard("kspcore_inventory_discard", 0, [&]() -> int { return Inv(sim).Discard() ? 1 : 0; });
}

int kspcore_inventory_place(kspcore_sim* sim, uint32_t part_id, int slot) {
    return Guard("kspcore_inventory_place", 0, [&]() -> int { return Inv(sim).Place(part_id, slot) ? 1 : 0; });
}

int kspcore_inventory_get_placement(kspcore_sim* sim, kspcore_inventory_placement* out) {
    return Guard("kspcore_inventory_get_placement", 0, [&]() -> int {
        kspcore_inventory_placement v{};
        v.part_name = "";
        if (!Inv(sim).Placement(v)) return 0;
        return Out(out, v) ? 1 : 0;
    });
}

int kspcore_inventory_place_confirm(kspcore_sim* sim) {
    return Guard("kspcore_inventory_place_confirm", 0, [&]() -> int { return Inv(sim).PlaceButton(true) ? 1 : 0; });
}

int kspcore_inventory_place_cancel(kspcore_sim* sim) {
    return Guard("kspcore_inventory_place_cancel", 0, [&]() -> int { return Inv(sim).PlaceButton(false) ? 1 : 0; });
}

int kspcore_construction_open(kspcore_sim* sim, int open) {
    return Guard("kspcore_construction_open", 0, [&]() -> int { return Inv(sim).ConstructionOpen(open != 0) ? 1 : 0; });
}

int kspcore_construction_get_state(kspcore_sim* sim, kspcore_construction_state* out) {
    return Guard("kspcore_construction_get_state", 0, [&]() -> int {
        kspcore_construction_state v{};
        if (!Inv(sim).ConstructionState(v)) return 0;
        return Out(out, v) ? 1 : 0;
    });
}

}  // extern "C"
