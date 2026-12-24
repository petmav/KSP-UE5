// WP-32b: include/kspcore/kspcore_eva.h over src/host/eva_host.cpp.
#include "kspcore/kspcore_eva.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../host/eva_host.hpp"
#include "capi_internal.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"

using kspcore_capi::Guard;

namespace {

ksp::host::EvaHost& Eva(kspcore_sim* sim) {
    if (sim == nullptr || !sim->host) throw std::invalid_argument("no game");
    return sim->host->Eva();
}
std::string& Refusal() {
    static thread_local std::string r;
    return r;
}

}  // namespace

extern "C" {

uint32_t kspcore_eva_start(kspcore_sim* sim, uint32_t part_id, int crew_index, int hatch) {
    Refusal().clear();
    return Guard("kspcore_eva_start", 0u, [&]() -> uint32_t {
        const uint32_t id = Eva(sim).StartEva(part_id, crew_index, hatch, Refusal());
        if (id == 0) throw std::runtime_error(Refusal());
        return id;
    });
}

const char* kspcore_eva_refusal(kspcore_sim*) { return Refusal().c_str(); }

int kspcore_eva_pick_hatch(kspcore_sim* sim, const double origin[3], const double direction[3], uint32_t* part_id, int* hatch) {
    return Guard("kspcore_eva_pick_hatch", -1, [&]() -> int {
        if (origin == nullptr || direction == nullptr || part_id == nullptr || hatch == nullptr) throw std::invalid_argument("NULL argument");
        ksp::host::EvaHost& eva = Eva(sim);
        const ksp::Vector3d centre = ksp::FlightGlobals::currentMainBody->position;
        return eva.PickHatch(centre + ksp::Vector3d(origin[0], origin[1], origin[2]), ksp::Vector3d(direction[0], direction[1], direction[2]), *part_id, *hatch) ? 1 : 0;
    });
}

int kspcore_eva_board(kspcore_sim* sim, uint32_t vessel_id) {
    Refusal().clear();
    return Guard("kspcore_eva_board", -1, [&]() -> int { return Eva(sim).Board(vessel_id, Refusal()) ? 1 : 0; });
}

int kspcore_eva_board_decline(kspcore_sim* sim, uint32_t vessel_id) {
    return Guard("kspcore_eva_board_decline", -1, [&]() -> int { return Eva(sim).DeclineBoard(vessel_id) ? 1 : 0; });
}

int kspcore_eva_get_state(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_state* out) {
    return Guard("kspcore_eva_get_state", -1, [&]() -> int {
        if (out == nullptr || out->struct_size < sizeof(uint32_t) * 2) throw std::invalid_argument("out is NULL or its struct_size is not set");
        kspcore_eva_state v{};
        v.crew_name = v.part_name = v.fsm_state = v.animation = v.prompts = "";
        if (!Eva(sim).State(vessel_id, v)) return 0;
        const uint32_t size = std::min<uint32_t>(out->struct_size, sizeof v);
        v.struct_size = out->struct_size;
        std::memcpy(out, &v, size);
        return 1;
    });
}

int kspcore_eva_get_look(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_look* out) {
    return Guard("kspcore_eva_get_look", -1, [&]() -> int {
        if (out == nullptr || out->struct_size < sizeof(uint32_t) * 2) throw std::invalid_argument("out is NULL or its struct_size is not set");
        kspcore_eva_look v{};
        if (!Eva(sim).Look(vessel_id, v)) return 0;
        const uint32_t size = std::min<uint32_t>(out->struct_size, sizeof v);
        v.struct_size = out->struct_size;
        std::memcpy(out, &v, size);
        return 1;
    });
}

size_t kspcore_eva_jet_groups(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_jets* out, size_t capacity) {
    return Guard("kspcore_eva_jet_groups", static_cast<size_t>(0), [&]() -> size_t { return Eva(sim).JetGroups(vessel_id, out, out != nullptr ? capacity : 0); });
}

size_t kspcore_eva_crew(kspcore_sim* sim, uint32_t part_id, kspcore_eva_crew_member* out, size_t capacity) {
    return Guard("kspcore_eva_crew", static_cast<size_t>(0), [&]() -> size_t { return Eva(sim).Crew(part_id, out, out != nullptr ? capacity : 0); });
}

size_t kspcore_eva_animations(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_animation* out, size_t capacity) {
    return Guard("kspcore_eva_animations", static_cast<size_t>(0),
                 [&]() -> size_t { return Eva(sim).AnimationStates(vessel_id, out, out != nullptr ? capacity : 0); });
}

}  // extern "C"
