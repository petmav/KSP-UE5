// WP-40c: see include/ksp/editor/editor_colliders.hpp.
#include "ksp/editor/editor_colliders.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_colliders.hpp"
#include "ksp/parts/part_model_rig.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/wheel_models.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp {

namespace {
// The world extents of a box with half-extents h whose axes are those of rotation q: |R| * h
Vector3f Extents(const Quaternionf& q, const Vector3f& h) {
    const Vector3f x = mu::RotateNative(q, Vector3f(1.0f, 0.0f, 0.0f));
    const Vector3f y = mu::RotateNative(q, Vector3f(0.0f, 1.0f, 0.0f));
    const Vector3f z = mu::RotateNative(q, Vector3f(0.0f, 0.0f, 1.0f));
    return Vector3f(std::fabs(x.x) * h.x + std::fabs(y.x) * h.y + std::fabs(z.x) * h.z,
                    std::fabs(x.y) * h.x + std::fabs(y.y) * h.y + std::fabs(z.y) * h.z,
                    std::fabs(x.z) * h.x + std::fabs(y.z) * h.y + std::fabs(z.z) * h.z);
}

Vector3f Placed(const Part& p, const Vector3f& local) {
    const Vector3f r = mu::RotateNative(p.partTransform.rotation, local);
    return Vector3f(p.partTransform.position.x + r.x, p.partTransform.position.y + r.y, p.partTransform.position.z + r.z);
}

EditorPartCollider FromCenterExtents(const Vector3f& center, const Vector3f& extents) {
    EditorPartCollider c;
    c.bounds.set_center(center);
    c.bounds.set_extents(extents);
    return c;
}

bool HasWheelCollider(const mu::Node& node) {
    for (const mu::ColliderChunk& c : node.colliders)
        if (c.kind == mu::ColliderKind::Wheel) return true;
    for (const auto& child : node.children)
        if (HasWheelCollider(child)) return true;
    return false;
}
}  // namespace

EditorModelColliders::EditorModelColliders() = default;
EditorModelColliders::~EditorModelColliders() = default;

void EditorModelColliders::AddLibrary(const std::string& directory) {
    libraries_.push_back(std::make_unique<physics::WheelModelLibrary>(directory));
}

void EditorModelColliders::AddRepositoryLibraries(const std::string& dataDirectory) {
    AddLibrary(dataDirectory + "/aero_models");
    AddLibrary(dataDirectory + "/wheel_models");
}

void EditorModelColliders::AddMuColliders(physics::MuPartColliders& colliders) { mu_ = &colliders; }

bool EditorModelColliders::Knows(Part& part) const {
    std::vector<EditorPartCollider> tmp;
    return Colliders(part, tmp);
}

// Part.cs:1557 GetPartColliders
bool EditorModelColliders::Colliders(Part& part, std::vector<EditorPartCollider>& out) const {
    out.clear();
    const std::string name = physics::WheelModelLibrary::NameOf(part);
    const float rescale = static_cast<float>(part.fields.rescaleFactor);
    std::vector<mu::PartColliderShape> shapes;
    bool known = false, wheel = false;
    for (const auto& lib : libraries_) {
        if (!lib->Has(name)) continue;
        const std::vector<mu::ModelInstance> instances = lib->Instances(name);
        shapes = mu::BuildPartColliders(rescale, instances);
        for (const mu::ModelInstance& i : instances) wheel = wheel || (i.model != nullptr && HasWheelCollider(i.model->root));
        known = true;
        break;
    }
    if (!known && live_)
        if (const std::shared_ptr<mu::PartModelRig> rig = live_(part); rig && rig->Valid()) {
            shapes = rig->Colliders(true);
            known = !shapes.empty() || !rig->Colliders().empty();
        }
    if (!known && mu_ != nullptr) {
        shapes = mu_->Shapes(part);
        known = !shapes.empty();
    }
    if (!known) return false;

    const Quaternionf partRot = part.partTransform.rotation;
    for (const mu::PartColliderShape& s : shapes) {
        if (s.layer == 21) continue;   // Part.cs:1771: deactivated at prefab creation, GetComponentsInChildren skips inactive objects
        const Quaternionf q = UnityNative::Multiply(partRot, s.nodeRotation);
        EditorPartCollider c;
        switch (s.kind) {
            case mu::ColliderKind::Box:
                c = FromCenterExtents(Placed(part, s.center), Extents(q, s.halfExtents));
                break;
            case mu::ColliderKind::Sphere:
                c = FromCenterExtents(Placed(part, s.center), Vector3f(s.radius, s.radius, s.radius));
                break;
            case mu::ColliderKind::Capsule: {
                const Vector3f axis = mu::RotateNative(q, Vector3f(s.axis == 0 ? 1.0f : 0.0f, s.axis == 0 || s.axis == 2 ? 0.0f : 1.0f,
                                                                   s.axis == 2 ? 1.0f : 0.0f));
                c = FromCenterExtents(Placed(part, s.center), Vector3f(std::fabs(axis.x) * s.halfCylinder + s.radius,
                                                                       std::fabs(axis.y) * s.halfCylinder + s.radius,
                                                                       std::fabs(axis.z) * s.halfCylinder + s.radius));
                break;
            }
            case mu::ColliderKind::Mesh: {
                if (s.vertices.empty()) continue;
                const Vector3f r = mu::RotateNative(s.nodeRotation, s.localCenter);
                const Vector3f center(s.nodePosition.x + r.x, s.nodePosition.y + r.y, s.nodePosition.z + r.z);
                c = FromCenterExtents(Placed(part, center), Extents(q, s.localHalfExtents));
                break;
            }
            default:
                continue;
        }
        // EditorGeometryUtil.cs:36 isValidPartCollider
        c.valid = s.tag != "Airlock" && s.tag != "Ladder" && s.layer == 0;
        out.push_back(c);
    }
    if (wheel) {   // a WheelCollider is a Collider of the part, never valid as collider1; its bounds are not modelled
        EditorPartCollider c;
        c.valid = false;
        c.boundsKnown = false;
        out.push_back(c);
    }
    // Part.cs:1760-1767: the "Surface Attach Collider", a 0.05 sphere at srfAttachNode under "model" (localScale = rescaleFactor)
    if (surfaceAttach_ == &part && part.srfAttachNode != nullptr && part.fields.attachRules && part.fields.attachRules->allowSrfAttach) {
        const float radius = 0.05f * std::fabs(rescale);
        out.push_back(FromCenterExtents(Placed(part, part.srfAttachNode->position), Vector3f(radius, radius, radius)));
    }
    return true;
}

void EditorModelColliders::Install(EditorEnvironment& env) {
    env.partColliders = [this](Part& p, std::vector<EditorPartCollider>& out) { return Colliders(p, out); };
    env.setSurfaceAttachActive = [this](Part& p, bool active) { SetSurfaceAttachActive(p, active); };
}

}  // namespace ksp
