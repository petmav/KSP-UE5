// WP-FIX-19: the colliders of a procedural fairing (ModuleProceduralFairing) in flight, and its panels after they are jettisoned.
//
// In KSP the fairing makes its own colliders from its cross sections (ModuleProceduralFairing.cs:1366 SpawnMeshes); the core had none: a fairing stood on its
// base only, held nothing and its panels vanished.
//
//   PanelPieces      the convex pieces of one panel's wall (FairingPanel.cs:711 GeneratePanelColliders, ColliderChunk.cs): `nCollidersPerArc` per panel, the
//                    hull of the panel for a nose cone; the game's points, in part space
//   ClosedSections   the solid frustums (12 sides, ColliderSection.cs) a closed fairing without an interstage has in KSP while it is closed
//   FairingColliders the host's side: the pieces join the part's colliders while the panels are on; a jettison makes a body of its own of every panel, or of
//                    every side of a clamshell fairing (:1765 JettisonPanels), with KSP's mass, velocity and ejection force. The object is thrown away at
//                    high warp or 1 km from the active vessel like every physicalObject (PhysicsBubble::Update), and does not collide for its first 0.05 s.
//
// CHANGED against KSP: a closed fairing collides with its panels (hollow), not with the solid frustums; the frustums only give the inertia tensor. The solid
// ones throw a payload that comes loose inside the closed fairing out through the wall. See core/STATUS.md, WP-FIX-19, for the rest of the list.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "ksp/physics/vessel_physics.hpp"

namespace ksp {
class ModuleProceduralFairing;
class Part;
namespace ProceduralFairings {
class FairingPanel;
}
namespace physics {
class PhysicsBubble;
}
}  // namespace ksp

namespace ksp::host {

// Part space; `scale`: the "model" transform's (the part's rescaleFactor). A piece without a volume is left out.
std::vector<physics::ColliderProxy> PanelPieces(const ModuleProceduralFairing& fairing, const ProceduralFairings::FairingPanel& panel, float scale);
std::vector<physics::ColliderProxy> ClosedSections(const ModuleProceduralFairing& fairing, float scale);

// ModuleProceduralFairing.cs:353-388 the module's textures, :591 ApplyVariantToPanel (not the cap's): [0] a wall panel's, [1] a cap panel's
struct FairingTextures {
    std::string texture[2], normalMap[2];
    // what the variant sets on a side panel's material beside the textures (kspcore_fairing.h)
    std::string shader, specularMap, parameters;
};
FairingTextures TexturesOf(Part& part, const ModuleProceduralFairing& fairing);

class FairingColliders {
public:
    // a jettisoned body and the panels it carries (to draw them: ksp/host/fairing_panels.hpp)
    struct Flying {
        physicalObject* body = nullptr;
        physics::BodyId id = physics::kInvalidBody;
        std::vector<std::shared_ptr<ProceduralFairings::FairingPanel>> panels;
        Vector3f centerOfMass;  // part space, scaled: the body's origin
        float scale = 1.0f;
        FairingTextures textures;
    };
    // the bodies that still exist
    const std::vector<Flying>& Bodies();

    explicit FairingColliders(physics::PhysicsBubble& bubble);  // must outlive this object
    ~FairingColliders();                                        // takes its hook back
    FairingColliders(const FairingColliders&) = delete;
    FairingColliders& operator=(const FairingColliders&) = delete;

    static ModuleProceduralFairing* Of(const Part& part);  // null: no fairing (VesselPhysicsOptions::keepInertia: the tensor stays the first one)
    // The panels' pieces behind the part's other colliders `out` (VesselPhysicsOptions::colliders). The first call for a part with panels gives it the
    // tensor of KSP's colliders at that time (Part.cs:1890 reads it once).
    void Append(const Part& part, std::vector<physics::ColliderProxy>& out);

    size_t Jettisoned() const { return jettisoned_; }  // bodies made

private:
    struct Known {
        std::weak_ptr<ProceduralFairings::FairingPanel> first;
        size_t panels = 0;
        std::vector<physics::ColliderProxy> pieces;
    };
    void Jettison(ModuleProceduralFairing& fairing, const std::vector<std::shared_ptr<ProceduralFairings::FairingPanel>>& panels, float ejectionForce);

    physics::PhysicsBubble& bubble_;
    std::vector<Flying> flying_;
    std::unordered_map<const ModuleProceduralFairing*, Known> known_;
    size_t jettisoned_ = 0;
};

}  // namespace ksp::host
