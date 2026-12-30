// WP-UE-62: ksp/host/debris_pieces.hpp
#include "ksp/host/debris_pieces.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_colliders.hpp"
#include "ksp/parts/part_model.hpp"
#include "ksp/physics/krakensbane.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

struct DebrisPieces::Start {
    Vector3d position;  // physics frame, the piece's origin
    QuaternionD rotation = QuaternionD::identity();
    std::vector<physics::ColliderProxy> colliders;  // piece frame
    double mass = 1.0;
    Vector3d velocity, angularVelocity;
};

namespace {

int32_t VariantOf(const Part& part) {
    Part& p = const_cast<Part&>(part);
    for (size_t i = 0; i < p.Modules().Count(); ++i)
        if (auto* v = dynamic_cast<ModulePartVariants*>(p.Modules().GetModule(i))) return v->variantListNull ? -1 : v->GetCurrentVariantIndex();
    return -1;
}

// the part's rigid body as ConvertToPhysicalObject's callers read it: physics frame
struct Rigid {
    Vector3d position, centerOfMass, velocity, angularVelocity;
    QuaternionD rotation = QuaternionD::identity();
};

Rigid RigidOf(physics::PhysicsBubble& bubble, Part& part) {
    Rigid r;
    const physics::VesselPhysics* vp = part.vessel != nullptr ? bubble.Host().Find(*part.vessel) : nullptr;
    if (vp != nullptr && vp->PartIndex(part) >= 0) {
        const physics::PartPhysicsState s = vp->PartState(part);
        r.position = s.position, r.rotation = s.rotation, r.centerOfMass = s.centerOfMass, r.velocity = s.velocity, r.angularVelocity = s.angularVelocity;
        return r;
    }
    // a vessel that has no bodies yet (the tick of a separation): the transform and the vessel's own velocity
    r.position = bubble.StaticPhysicsFromWorld(Vector3d(part.partTransform.position));
    r.rotation = QuaternionD(part.partTransform.rotation);
    r.centerOfMass = r.position;
    if (part.vessel != nullptr) r.velocity = part.vessel->velocityD - Krakensbane::GetFrameVelocity();
    return r;
}

// the pose of `node` below `root`, in part units, relative to the root's frame
DebrisPieces::Node Relative(const mu::PartModelRig& rig, const mu::RigPose& root, int node) {
    const mu::RigPose p = rig.PartSpace(node);
    const Quaternionf inverse = Quaternionf(-root.rotation.x, -root.rotation.y, -root.rotation.z, root.rotation.w);
    DebrisPieces::Node out;
    out.node = node;
    out.position = inverse * (p.position - root.position);
    out.rotation = inverse * p.rotation;
    out.scale = p.scale;
    return out;
}

// the node's own colliders in the piece's frame
bool AddColliders(const mu::PartModelRig& rig, const DebrisPieces::Node& at, std::vector<physics::ColliderProxy>& out) {
    const mu::RigNode& n = rig.At(at.node);
    if (n.src == nullptr) return false;  // (the throw enables colliders that were off on the part, ModuleJettison.cs:188)
    std::vector<mu::PartColliderShape> shapes;
    mu::AppendNodeColliderShapes(*n.src, n.name, at.position, at.rotation, at.scale, shapes);
    std::vector<physics::ColliderProxy> made = physics::ProxiesFromShapes(shapes);
    for (physics::ColliderProxy& c : made) out.push_back(std::move(c));
    return !made.empty();
}

}  // namespace

bool DebrisPieces::Body(Start& start, Piece& piece) {
    physics::CompoundBodyDesc d;
    double volume = 0.0;
    Vector3d com;
    for (const physics::ColliderProxy& c : start.colliders) {
        const double v = c.mass ? c.mass->volume : 8.0 * c.halfExtents.x * c.halfExtents.y * c.halfExtents.z;
        volume += v;
        com += (Vector3d(c.center) + (c.mass ? Vector3d(c.rotation * c.mass->centroid.ToVector3f()) : Vector3d())) * v;
    }
    d.ghost = start.colliders.empty() || !(volume > 0.0);
    d.staticOnly = !d.ghost;
    com = d.ghost ? Vector3d() : com * (1.0 / volume);
    if (d.ghost) {
        physics::CompoundChild child;
        child.shape.kind = physics::ShapeKind::Box;
        d.children.push_back(std::move(child));
    } else {
        for (size_t i = 0; i < start.colliders.size(); ++i) {
            const physics::ColliderProxy& c = start.colliders[i];
            physics::CompoundChild child;
            child.shape = physics::ShapeOf(c);
            child.position = (Vector3d(c.center) - com).ToVector3f();
            child.rotation = c.rotation;
            child.colliderIndex = static_cast<uint32_t>(i);
            d.children.push_back(std::move(child));
        }
    }
    // a sphere's tensor of the piece's mass and size (PhysX derives it from the colliders; nothing turns a piece but a touch of the ground)
    const double radius2 = d.ghost ? 1.0 : std::max(0.01, std::pow(volume, 2.0 / 3.0));  // std-math-ok: stands in for PhysX's inertia of the colliders, not ported code
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) d.inertia[a][b] = a == b ? 0.4 * start.mass * radius2 : 0.0;
    d.mass = start.mass;
    d.position = start.position + start.rotation * com;
    d.rotation = start.rotation;
    d.maxAngularVelocity = PhysicsGlobals::MaxAngularVelocity();
    d.angularDamping = 0.05f;  // the Rigidbody physicalObject.ConvertToPhysicalObject adds has Unity's defaults (drag 0, angular drag 0.05)
    d.linearVelocity = start.velocity;
    d.angularVelocity = start.angularVelocity;
    physicalObject* o = bubble_.CreatePhysicalObject(d);
    if (o == nullptr) return false;
    piece.serial = next_++;
    piece.body = o;
    piece.id = o->rb;
    piece.centerOfMass = com.ToVector3f();
    return true;
}

// ModuleJettison.cs:136 (the body and its velocities :202-221)
void DebrisPieces::Jettison(Part& part, PartModel& model, ModuleJettison& module, int root, uint32_t modelId) {
    if (part.vessel == nullptr || part.vessel->packed) return;
    const mu::PartModelRig& rig = model.Rig();
    Part* base = nullptr;
    const mu::RigPose pose = model.PoseOf(root, base);
    if (base == nullptr) return;
    Piece piece;
    piece.modelId = modelId;
    piece.variant = VariantOf(part);
    Start start;
    const mu::RigPose own = rig.PartSpace(root);
    for (int i = root; i < static_cast<int>(rig.NodeCount()) && rig.IsChildOf(i, root); ++i) {  // preorder: the subtree is one block
        bool shown = true;
        for (int k = i; shown && k >= 0 && rig.IsChildOf(k, root); k = rig.At(k).parent) shown = rig.At(k).active;
        if (!shown) continue;
        const Node at = Relative(rig, own, i);
        AddColliders(rig, at, start.colliders);
        if (model.HasRenderer(i)) piece.nodes.push_back(at);
    }
    if (piece.nodes.empty() && start.colliders.empty()) return;  // nothing to see and nothing to touch
    const Rigid on = RigidOf(bubble_, *base), rb = RigidOf(bubble_, part);
    start.position = on.position + on.rotation * Vector3d(pose.position);
    start.rotation = on.rotation * QuaternionD(pose.rotation);
    double volume = 0.0;
    for (const physics::ColliderProxy& c : start.colliders)
        volume += c.mass ? c.mass->volume : 8.0 * c.halfExtents.x * c.halfExtents.y * c.halfExtents.z;
    // useCalculatedMass: SetDensity(partDensity); without a collider the body keeps Unity's mass of 1
    start.mass = module.Get<bool>("useCalculatedMass") ? (volume > 0.0 ? module.PartDensity() * volume : 1.0) : module.Get<float>("jettisonedObjectMass");
    if (!(start.mass > 0.0)) start.mass = 1.0;
    const Vector3d arm = bubble_.WorldFromPhysics(rb.centerOfMass) - Vector3d(part.vessel->CurrentCoM());
    start.velocity = rb.velocity + Vector3d::Cross(arm, rb.angularVelocity);
    start.angularVelocity = rb.angularVelocity;
    if (!Body(start, piece)) return;
    // :219 AddForceAtPosition at the part's transform: it acts in the next physics step (KSP also pushes the part back, which the host does not)
    if (!module.Get<bool>("isFairing"))
        piece.body->AddForceAtPosition(Vector3d(module.Get<Vector3f>("jettisonDirection")) * (static_cast<double>(module.Get<float>("jettisonForce")) * 0.5), rb.position);
    pieces_.push_back(std::move(piece));
}

// The pieces of breakPanels (ModuleDeployablePart.cs:963)
void DebrisPieces::Break(Part& part, PartModel& model, ModuleDeployablePart& module, int root, uint32_t modelId) {
    if (part.vessel == nullptr || part.vessel->packed) return;
    const mu::PartModelRig& rig = model.Rig();
    std::vector<int> broken;  // recurse (:943): every renderer below the root, in preorder
    for (int i = root + 1; i < static_cast<int>(rig.NodeCount()) && rig.IsChildOf(i, root); ++i)
        if (model.HasRenderer(i) && !model.Detached(i)) broken.push_back(i);
    for (size_t k = broken.size(); k-- > 0;) {
        const int node = broken[k];
        const mu::RigNode& n = rig.At(node);
        const auto& destroy = module.destroyOnBreakObjects;
        if (std::find(destroy.begin(), destroy.end(), n.name) != destroy.end()) continue;
        Part* base = nullptr;
        const mu::RigPose pose = model.PoseOf(node, base);
        if (base == nullptr) continue;
        Piece piece;
        piece.modelId = modelId;
        piece.variant = VariantOf(part);
        Start start;
        const Node at = Relative(rig, rig.PartSpace(node), node);
        piece.nodes.push_back(at);
        if (!AddColliders(rig, at, start.colliders) && n.src != nullptr) {  // :955 AddComponent<BoxCollider>: the renderer's box
            const Vector3f size = Vector3f::Scale(n.src->renderSize, at.scale);
            if (size.x != 0.0f || size.y != 0.0f || size.z != 0.0f) {
                physics::ColliderProxy box;
                box.center = Vector3f::Scale(n.src->renderCenter, at.scale);
                box.halfExtents = Vector3f(std::max(0.01f, std::fabs(size.x) * 0.5f), std::max(0.01f, std::fabs(size.y) * 0.5f), std::max(0.01f, std::fabs(size.z) * 0.5f));
                start.colliders.push_back(std::move(box));
            }
        }
        UnityRandom& random = UnityRandom::Global();
        double v[3], w[3];
        for (double& x : v) x = random.Range(0, 2);    // :985
        for (double& x : w) x = random.Range(-3, 3);   // :986
        const Rigid on = RigidOf(bubble_, *base), rb = RigidOf(bubble_, part);
        start.position = on.position + on.rotation * Vector3d(pose.position);
        start.rotation = on.rotation * QuaternionD(pose.rotation);
        start.angularVelocity = rb.angularVelocity + Vector3d(w[0], w[1], w[2]);
        const Vector3d arm = Vector3d(part.vessel->CurrentCoM()) - bubble_.WorldFromPhysics(rb.centerOfMass);
        start.velocity = rb.velocity + Vector3d(v[0], v[1], v[2]) + Vector3d::Cross(arm, start.angularVelocity);
        start.mass = module.Get<float>("subPartMass");
        if (!(start.mass > 0.0)) start.mass = 0.01;
        if (Body(start, piece)) {
            piece.body->origDrag = module.Get<float>("panelDrag");  // :994
            pieces_.push_back(std::move(piece));
        }
    }
}

const std::vector<DebrisPieces::Piece>& DebrisPieces::Pieces() {
    // a physicalObject destroys itself (warp, distance): it is then gone from FlightGlobals.physicalObjects
    std::erase_if(pieces_, [](const Piece& p) {
        const auto& all = FlightGlobals::physicalObjects;
        return std::find(all.begin(), all.end(), p.body) == all.end() || p.body->rb != p.id;
    });
    return pieces_;
}

}  // namespace ksp::host
