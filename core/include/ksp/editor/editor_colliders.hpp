// WP-40c: Part.GetPartColliders() of the editor (Part.cs:1557) with Collider.bounds, from the parts' .mu models. EditorGeometryUtil's
// bounds test (the offset gizmo clamp, EditorLogic.cs:2531) reads these.
//
// Sources, first that knows the part wins:
//   * AddLibrary: a directory of reduced models with a MANIFEST.json (physics::WheelModelLibrary's format). The repository holds two:
//     core/data/aero_models (WP-21b) and core/data/wheel_models (WP-29d), origins and sha256 in their MANIFEST.json;
//   * AddMuColliders: the part's own model files (physics::MuPartColliders over PartPrefab::models) for a host with a real GameData.
// A part no source knows stays unknown (the clamp is not applied to it).
//
// Collider.bounds (UnityPlayer / PhysX, not managed code; UNVERIFIED against the game): the world AABB of the shape at the part's pose:
// box, sphere and capsule exactly; a convex mesh as its local AABB placed by the transform (PhysX's non-tight default), no inflation.
// Also UNVERIFIED: that the bounds follow the transform at once (Physics.autoSyncTransforms). Not modelled: GameObjects switched off at
// run time (part variants, jettisons), SetMirror's negative model scale, the bounds of a WheelCollider (boundsKnown = false).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ksp/editor/editor_types.hpp"

namespace ksp::physics {
class WheelModelLibrary;
class MuPartColliders;
}

namespace ksp {

class EditorModelColliders {
public:
    EditorModelColliders();
    ~EditorModelColliders();
    void AddLibrary(const std::string& directory);
    void AddRepositoryLibraries(const std::string& dataDirectory);   // dataDirectory/aero_models and /wheel_models
    void AddMuColliders(physics::MuPartColliders& colliders);        // must outlive this object

    bool Knows(Part& part) const;
    // GetPartColliders() in GetComponentsInChildren order, the surface attach collider (Part.cs:1760) last while it is active
    bool Colliders(Part& part, std::vector<EditorPartCollider>& out) const;
    // Part.surfaceAttachGO.SetActive
    void SetSurfaceAttachActive(Part& part, bool active) { surfaceAttach_ = active ? &part : nullptr; }
    // sets env.partColliders and env.setSurfaceAttachActive (this object must outlive the environment's use)
    void Install(EditorEnvironment& env);

private:
    std::vector<std::unique_ptr<physics::WheelModelLibrary>> libraries_;
    physics::MuPartColliders* mu_ = nullptr;
    const Part* surfaceAttach_ = nullptr;
};

}  // namespace ksp
