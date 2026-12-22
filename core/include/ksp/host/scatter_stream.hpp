// WP-UE-11d: the terrain scatter of the dominant body as added / removed lists (kspcore_scatter, kspcore/kspcore_frame.h). Host glue: KSP
// has no counterpart, its scatter quads are GameObjects with their own MeshRenderer. What is shown is what the ported placement code left
// in PQSLandControl.LandClassScatter.cacheAssigned (ksp/terrain/pqs_mods.hpp): objects that are built, active and hold a ground quad.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "kspcore/kspcore_frame.h"

namespace ksp {
class PQS;
}

namespace ksp::host {

class ScatterStream {
public:
    // The lists of this frame. `sphere`: the dominant body's terrain, null when there is none (everything shown is reported removed).
    void Update(const PQS* sphere, int bodyId);
    // The sphere goes: what is shown is reported removed by the next Update. Call it before the sphere is deleted.
    void Drop();
    const kspcore_scatter_view& View() const { return view_; }
    size_t Shown() const;  // scatter quads added and not removed yet

private:
    // One mesh CreateScatterMesh made: by kind and LandClassScatterQuad::meshSerial, never by address (the objects are pooled, and one that
    // is given to another ground quad in the frame it was freed must be a removal and an addition)
    struct Placed {
        uint32_t id = 0;
        bool shown = false;
        uint64_t seen = 0;
        int kind = 0;
    };
    void SetKinds(const PQS* sphere, int bodyId);

    const PQS* sphere_ = nullptr;
    int bodyId_ = -1;
    uint32_t nextId_ = 1;
    uint64_t frame_ = 0;
    std::unordered_map<uint64_t, Placed> placed_;
    std::vector<std::string> names_;
    std::vector<kspcore_scatter_kind> kinds_;
    std::vector<kspcore_scatter_quad> added_;
    std::vector<size_t> firstInstance_;
    std::vector<kspcore_scatter_instance> instances_;
    std::vector<kspcore_scatter_removed> removed_, dropped_;
    kspcore_scatter_view view_{};
};

}  // namespace ksp::host
