// WP-40c: Part.GetPartColliders() of the editor (Part.cs:1557) with Collider.bounds, from the parts' .mu models. EditorGeometryUtil's
// bounds test (the offset gizmo clamp, EditorLogic.cs:2531) reads these.
//
// Sources, first that knows the part wins:
//   * AddLibrary: a directory of reduced models with a MANIFEST.json (physics::WheelModelLibrary's format). The repository holds two:
//     core/data/aero_models (WP-21b) and core/data/wheel_models (WP-29d), origins and sha256 in their MANIFEST.json;
//   * AddLiveModels: the part's model as its modules have set it (host::PartModelHost, WP-FIX-19): an inactive GameObject's colliders are not
//     among them (the variants that are not chosen, a jettisoned shroud), an open bay's are where the doors are;
//   * AddMuColliders: the part's own model files (physics::MuPartColliders over PartPrefab::models) for a host with a real GameData.
// A part no source knows stays unknown (the clamp is not applied to it).
//
// Collider.bounds (UnityPlayer / PhysX, not managed code; UNVERIFIED against the game): the world AABB of the shape at the part's pose:
// box, sphere and capsule exactly; a convex mesh as its local AABB placed by the transform (PhysX's non-tight default), no inflation.
// Also UNVERIFIED: that the bounds follow the transform at once (Physics.autoSyncTransforms). Not modelled: SetMirror's negative model
// scale, the bounds of a WheelCollider (boundsKnown = false).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/editor/editor_types.hpp"

namespace ksp::physics {
class WheelModelLibrary;
class MuPartColliders;
}

namespace ksp {

namespace mu {
class PartModelRig;
}

class EditorModelColliders {
public:
    EditorModelColliders();
    ~EditorModelColliders();
    void AddLibrary(const std::string& directory);
    void AddRepositoryLibraries(const std::string& dataDirectory);   // dataDirectory/aero_models and /wheel_models
    void AddLiveModels(std::function<std::shared_ptr<mu::PartModelRig>(Part&)> rig) { live_ = std::move(rig); }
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
    std::function<std::shared_ptr<mu::PartModelRig>(Part&)> live_;
    physics::MuPartColliders* mu_ = nullptr;
    const Part* surfaceAttach_ = nullptr;
};

}  // namespace ksp
