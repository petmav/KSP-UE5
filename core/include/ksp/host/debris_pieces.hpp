// WP-UE-62: what comes off a part and falls: an engine's thrown-off shroud (ModuleJettison.cs:202) and the pieces of a broken solar panel,
// radiator or antenna (ModuleDeployablePart.cs:963 breakPanels). KSP makes each a physicalObject with a Rigidbody; here each is a body of the
// bubble's world that FlightIntegrator.IntegratePhysicalObjects pulls down and drags and that physicalObject destroys (warp, 1 km).
// Unlike KSP the pieces touch the static world only, not vessels or each other: a piece without a collider touches nothing, as in KSP.
#pragma once

#include <cstdint>
#include <vector>

#include "ksp/physics/physical_object.hpp"
#include "ksp/physics/physics_world.hpp"

namespace ksp {
class ModuleDeployablePart;
class ModuleJettison;
class Part;
class PartModel;
namespace physics {
class PhysicsBubble;
}
}  // namespace ksp

namespace ksp::host {

class DebrisPieces {
public:
    // a mesh node of the part's rig that the piece carries, relative to the piece's origin
    struct Node {
        int node = -1;
        Vector3f position;
        Quaternionf rotation = Quaternionf::identity();
        Vector3f scale{1.0f, 1.0f, 1.0f};
    };
    struct Piece {
        uint32_t serial = 0;
        uint32_t modelId = 0;
        int32_t variant = -1;  // ModulePartVariants' selected variant of the part it came off
        physicalObject* body = nullptr;
        physics::BodyId id = physics::kInvalidBody;
        Vector3f centerOfMass;  // in the piece's frame: the body's origin
        std::vector<Node> nodes;
    };

    explicit DebrisPieces(physics::PhysicsBubble& bubble) : bubble_(bubble) {}

    // Before the transform leaves the model: the shroud as one piece, or nothing to draw (no renderer under it)
    void Jettison(Part& part, PartModel& model, ModuleJettison& module, int root, uint32_t modelId);
    // Before the children of the break transform leave: one piece per renderer (ModuleDeployablePart.cs:943 recurse)
    void Break(Part& part, PartModel& model, ModuleDeployablePart& module, int root, uint32_t modelId);

    // the pieces that still exist
    const std::vector<Piece>& Pieces();

private:
    struct Start;
    bool Body(Start& start, Piece& piece);

    physics::PhysicsBubble& bubble_;
    std::vector<Piece> pieces_;
    uint32_t next_ = 1;
};

}  // namespace ksp::host
