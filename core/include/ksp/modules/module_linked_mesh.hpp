// WP-40c: CompoundParts/CModuleLinkedMesh.cs -- the mesh module of struts and fuel lines, and the editor's ICMTweakTarget (the far end of
// the line that the offset / rotate gizmos move).
//
// The model transforms it drives (obj_line, obj_mainAnchor, obj_targetAnchor, obj_anchorCap, obj_targetCap, obj_targetCollider) live in the
// part's .mu, which the repository does not hold for the compound parts (the mirror's strutConnector / fuelLine models are 0 bytes), so they
// are a seam: LinkedMeshEnvironment::rig describes them. Without a rig the module is inert (tweak target choice, anchor tracking and the line
// are skipped): that is the state of a missing model, not of the game, where the models ship.
// Not ported: the flight branches (anchor reparenting onto the target or a robotic servo, CollisionManager), PartPointer, GameObject layers.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "ksp/modules/part_structural_modules.hpp"
#include "ksp/parts/compound_part.hpp"

namespace ksp {

struct LinkedMeshRig {
    struct Object {
        bool present = false;
        bool active = true;                  // GameObject.activeSelf
        PartTransform pose;                  // line / mainAnchor / targetAnchor / startCap / targetCollider: part space; endCap: in targetAnchor
    };
    Object line, mainAnchor, targetAnchor, startCap, endCap, targetCollider;
    PartTransform anchorParent;              // the parent of obj_targetAnchor, in part space (localScale = its lossy scale)
};

struct LinkedMeshEnvironment {
    // FindModelTransform of the six names on this part; unset or nullopt: no model
    static inline std::function<std::optional<LinkedMeshRig>(Part&)> rig;
    // EditorLogic.fetch.selPartGrabOffset = Vector3.zero (OnTargetLost, editor, a part with a target collider)
    static inline std::function<void()> clearSelPartGrabOffset;
};

// CompoundParts/CModuleLinkedMesh.cs:6
class CModuleLinkedMesh : public CompoundPartModule, public ICMTweakTarget {
public:
    using CompoundPartModule::CompoundPartModule;
    static constexpr float lineMinimumLength = 0.01f;            // :52

    bool TweakingTarget() const override { return tweakingTarget_; }        // :54
    void set_TweakingTarget(bool value) override { tweakingTarget_ = value; }
    PartTransform& GetReferenceTransform() override;             // :66
    bool SetSymmetryValues(const Vector3f& newPosition, const Quaternionf& newRotation) override;   // :75
    std::optional<Vector3f> ReferenceLocalPosition() const override;
    void SelectTweakTarget(const Vector3f& mousePosition) override;         // :93
    void OnStart(StartState state) override;                     // :102
    void OnTargetSet(Part* target) override;                     // :137
    void OnTargetLost() override;                                // :187
    void OnPreviewAttachment(const Vector3f& rDir, const Vector3f& rPos, const Quaternionf& rRot) override;   // :214
    void OnPreviewEnd() override;                                // :233
    void OnTargetUpdate() override;                              // :238

    bool activeInPreview() const { return activeInPreview_; }
    bool rigged() const { return rigged_; }
    // the rig with the target anchor in world space (line / endCap rotation and line scale as TrackAnchor leaves them)
    const LinkedMeshRig& Rig() const { return rig_; }
    PartTransform& TargetAnchorWorld() { return anchorWorld_; }
    Quaternionf LineRotation() const { return lineRotation_; }
    float LineScaleZ() const { return lineScaleZ_; }

private:
    bool activeInPreview_ = false;
    bool tweakingTarget_ = false;                                // :44
    bool rigged_ = false;
    LinkedMeshRig rig_;
    PartTransform anchorWorld_;                                  // obj_targetAnchor (Transform.position / rotation)
    Quaternionf lineRotation_ = Quaternionf::identity();
    void SetLineRotation(const Quaternionf& world);
    float lineScaleZ_ = 1.0f;
    CompoundPart* Compound() const;
    void TrackAnchor(bool setTgtAnchor, const Vector3f& rDir, const Vector3f& rPos, const Quaternionf& rRot);   // :243
};

namespace detail {
void RegisterLinkedMeshModules();
}

}  // namespace ksp
