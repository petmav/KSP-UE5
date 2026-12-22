// WP-40c: CompoundParts/CModuleLinkedMesh.cs (scope: include/ksp/modules/module_linked_mesh.hpp).
#include "ksp/modules/module_linked_mesh.hpp"

#include <cmath>
#include <memory>

#include "ksp/core/log.hpp"
#include "ksp/core/exceptions.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp {

namespace {
bool Editor() { return SaveEnvironment::Current().loadedScene == GameScenes::EDITOR; }
bool Flight() { return SaveEnvironment::Current().loadedScene == GameScenes::FLIGHT; }
}  // namespace

CompoundPart* CModuleLinkedMesh::Compound() const { return dynamic_cast<CompoundPart*>(compoundPart); }

// CModuleLinkedMesh.cs:102
void CModuleLinkedMesh::OnStart(StartState) {
    CompoundPart* p = Compound();
    if (p == nullptr) return;
    std::optional<LinkedMeshRig> found = LinkedMeshEnvironment::rig ? LinkedMeshEnvironment::rig(*p) : std::nullopt;
    if (!found) return;
    rig_ = *found;
    if (!rig_.line.present) {
        log::Error("[CompoundPart]: Cannot find line object called " + Get<std::string>("lineObjName"));
        return;
    }
    if (!rig_.targetAnchor.present) {
        log::Error("[CompoundPart]: Cannot find targetAnchor object called " + Get<std::string>("targetAnchorName"));
        return;
    }
    rigged_ = true;
    anchorWorld_.position = p->partTransform.TransformPoint(rig_.targetAnchor.pose.position);
    anchorWorld_.rotation = p->partTransform.rotation * rig_.targetAnchor.pose.rotation;
    anchorWorld_.localScale = rig_.targetAnchor.pose.localScale;
    lineRotation_ = p->partTransform.rotation * rig_.line.pose.rotation;   // Transform.rotation of obj_line as the model has it
    rig_.line.active = false;
    rig_.targetAnchor.active = false;
    if (rig_.startCap.present) rig_.startCap.active = true;
    if (rig_.targetCollider.present) rig_.targetCollider.active = false;
    tweakingTarget_ = false;
}

// CModuleLinkedMesh.cs:66
PartTransform& CModuleLinkedMesh::GetReferenceTransform() {
    CompoundPart* p = Compound();
    const bool selected = CompoundPart::hooks.partTweakerSelected && CompoundPart::hooks.partTweakerSelected(*p);
    if ((tweakingTarget_ || selected) && rigged_ && rig_.targetCollider.present) return anchorWorld_;
    return p->partTransform;
}

std::optional<Vector3f> CModuleLinkedMesh::ReferenceLocalPosition() const {
    CompoundPart* p = Compound();
    const bool selected = CompoundPart::hooks.partTweakerSelected && CompoundPart::hooks.partTweakerSelected(*p);
    if (!((tweakingTarget_ || selected) && rigged_ && rig_.targetCollider.present)) return std::nullopt;
    // Transform.localPosition under obj_targetAnchor's parent
    return rig_.anchorParent.InverseTransformPoint(p->partTransform.InverseTransformPoint(anchorWorld_.position));
}

// CModuleLinkedMesh.cs:75
bool CModuleLinkedMesh::SetSymmetryValues(const Vector3f& newPosition, const Quaternionf& newRotation) {
    if (tweakingTarget_) {
        if (!rigged_) throw NullReferenceException();
        anchorWorld_.position = newPosition;
        anchorWorld_.rotation = newRotation;
    }
    return tweakingTarget_;
}

// CModuleLinkedMesh.cs:93
void CModuleLinkedMesh::SelectTweakTarget(const Vector3f& mousePosition) {
    CompoundPart* p = Compound();
    if (!rigged_ || !CompoundPart::hooks.worldToScreenPoint) return;
    const float num = Vector3f::Distance(mousePosition, CompoundPart::hooks.worldToScreenPoint(p->partTransform.position));
    const float num2 = Vector3f::Distance(mousePosition, CompoundPart::hooks.worldToScreenPoint(anchorWorld_.position));
    set_TweakingTarget(num2 < num);
}

// CModuleLinkedMesh.cs:137
void CModuleLinkedMesh::OnTargetSet(Part* target) {
    if (!rigged_) return;
    if (rig_.endCap.present) rig_.endCap.active = true;
    if (rig_.startCap.present) rig_.startCap.active = true;
    if (rig_.targetCollider.present && (Editor() || Flight())) rig_.targetCollider.active = true;
    (void)target;
    rig_.line.active = true;
    rig_.targetAnchor.active = true;
    CompoundPart* p = Compound();
    TrackAnchor(true, p->compoundFields.direction, p->compoundFields.targetPosition, p->compoundFields.targetRotation);
}

// CModuleLinkedMesh.cs:187
void CModuleLinkedMesh::OnTargetLost() {
    if (!rigged_) return;
    rig_.targetAnchor.active = false;
    rig_.line.active = false;
    if (rig_.startCap.present && Flight()) rig_.startCap.active = false;
    if (rig_.endCap.present) rig_.endCap.active = false;
    if (rig_.targetCollider.present) {
        rig_.targetCollider.active = false;
        if (Editor() && LinkedMeshEnvironment::clearSelPartGrabOffset) LinkedMeshEnvironment::clearSelPartGrabOffset();
    }
}

// CModuleLinkedMesh.cs:214
void CModuleLinkedMesh::OnPreviewAttachment(const Vector3f& rDir, const Vector3f& rPos, const Quaternionf& rRot) {
    if (!rigged_) return;
    CompoundPart* p = Compound();
    const float maxLength = p->compoundFields.maxLength;
    activeInPreview_ = rDir != Vector3f::zero() && rPos.sqrMagnitude() <= maxLength * maxLength;
    rig_.line.active = activeInPreview_;
    rig_.targetAnchor.active = activeInPreview_;
    if (rig_.endCap.present) rig_.endCap.active = activeInPreview_;
    if (Flight()) TrackAnchor(true, rDir, rPos, rRot);
    if (Editor()) TrackAnchor(true, rDir, rPos, rRot);
}

// CModuleLinkedMesh.cs:233
void CModuleLinkedMesh::OnPreviewEnd() { OnTargetLost(); }

// CModuleLinkedMesh.cs:238
void CModuleLinkedMesh::OnTargetUpdate() {
    if (!rigged_) return;
    CompoundPart* p = Compound();
    TrackAnchor(Editor(), p->compoundFields.direction, p->compoundFields.targetPosition, p->compoundFields.targetRotation);
}

// CModuleLinkedMesh.cs:243
void CModuleLinkedMesh::TrackAnchor(bool setTgtAnchor, const Vector3f&, const Vector3f& rPos, const Quaternionf& rRot) {
    CompoundPart* p = Compound();
    const bool selected = CompoundPart::hooks.partTweakerSelected && CompoundPart::hooks.partTweakerSelected(*p);
    if (!tweakingTarget_ && !selected) {
        if (setTgtAnchor) {
            anchorWorld_.position = p->partTransform.TransformPoint(rPos);
            anchorWorld_.rotation = p->partTransform.rotation * rRot;
        }
    } else {
        p->compoundFields.targetPosition = p->partTransform.InverseTransformPoint(anchorWorld_.position);
        const Quaternionf parentRotation = p->partTransform.rotation * rig_.anchorParent.rotation;
        p->compoundFields.targetRotation = QuaternionExtensions::Inverse(parentRotation) * anchorWorld_.rotation;  // localRotation
        if (p->target == nullptr) throw NullReferenceException();
        p->UpdateWorldValues();
    }
    const Vector3f linePosition = p->partTransform.TransformPoint(rig_.line.pose.position);
    if (rig_.endCap.present) {
        const Vector3f vector = linePosition - anchorWorld_.TransformPoint(rig_.endCap.pose.position);
        if (vector != Vector3f::zero()) {
            if (vector.magnitude() < lineMinimumLength) {
                rig_.line.active = false;
            } else {
                rig_.line.active = true;
                const float magnitude = vector.magnitude();
                SetLineRotation(UnityNative::LookRotation(vector / magnitude, p->partTransform.forward()));
                lineScaleZ_ = static_cast<float>(magnitude * p->fields.scaleFactor);
                rig_.endCap.pose.rotation = QuaternionExtensions::Inverse(anchorWorld_.rotation) * lineRotation_;  // endCap.rotation = line.rotation
            }
        }
    } else {
        const Vector3f vector2 = p->partTransform.position - anchorWorld_.position;
        if (vector2 != Vector3f::zero()) {
            if (vector2.magnitude() < lineMinimumLength) {
                rig_.line.active = false;
            } else {
                rig_.line.active = true;
                const float magnitude2 = vector2.magnitude();
                if (std::isnan(magnitude2) || std::isinf(magnitude2)) {
                    log::Error("[CModuleLinkedMesh]: Look vector magnitude invalid.");
                    return;
                }
                SetLineRotation(UnityNative::LookRotation(vector2 / magnitude2, p->partTransform.forward()));
                lineScaleZ_ = static_cast<float>(magnitude2 * p->fields.scaleFactor);
            }
        }
    }
    if (rig_.startCap.present)
        rig_.startCap.pose.rotation = QuaternionExtensions::Inverse(p->partTransform.rotation) * lineRotation_;  // startCap.rotation = line.rotation
}

// obj_line is a child of the part: Transform.rotation stores the local rotation, the getter composes it with the part again
void CModuleLinkedMesh::SetLineRotation(const Quaternionf& world) {
    CompoundPart* p = Compound();
    rig_.line.pose.rotation = QuaternionExtensions::Inverse(p->partTransform.rotation) * world;
    lineRotation_ = p->partTransform.rotation * rig_.line.pose.rotation;
}

namespace detail {
void RegisterLinkedMeshModules() {
    ModuleFactory::Register("CModuleLinkedMesh",
                            [](const ModuleClassInfo& c) { return std::static_pointer_cast<PartModule>(std::make_shared<CModuleLinkedMesh>(c)); });
}
}  // namespace detail

}  // namespace ksp
