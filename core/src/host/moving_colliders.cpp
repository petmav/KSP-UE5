// WP-FIX-17: see ksp/host/moving_colliders.hpp.
#include "ksp/host/moving_colliders.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/host/model_rules.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

using physics::ColliderProxy;
using physics::ShapeKind;
using physics::VesselPhysics;

namespace {

float Reach(const ColliderProxy& p) {
    switch (p.kind) {
        case ShapeKind::Sphere: return p.radius;
        case ShapeKind::Capsule: return p.halfHeight + p.radius;
        case ShapeKind::ConvexHull: {
            float r = 0.0f;
            if (p.hull)
                for (const Vector3f& v : *p.hull) r = std::max(r, v.magnitude());
            return r;
        }
        default: return p.halfExtents.magnitude();
    }
}

// The solid colliders of one node as proxies in the frame of `pose`, in the order of ProxiesFromShapes; `index` gets the place of each in the node's list
std::vector<ColliderProxy> NodeProxies(const mu::Node& node, const mu::RigPose& pose, std::vector<size_t>* index) {
    std::vector<ColliderProxy> out;
    std::vector<mu::PartColliderShape> shapes;
    mu::AppendNodeColliderShapes(node, node.name, pose.position, pose.rotation, pose.scale, shapes);
    for (size_t i = 0; i < shapes.size(); ++i) {
        std::vector<ColliderProxy> one = physics::ProxiesFromShapes({shapes[i]});
        if (one.empty()) continue;  // a trigger, a mesh without a volume
        if (index != nullptr) index->push_back(i);
        out.push_back(std::move(one.front()));
    }
    return out;
}

// the largest way a point of the collider went between two poses: |dp| + 2 sin(angle / 2) reach
float Way(const ColliderProxy& a, const ColliderProxy& b, float reach) {
    const Vector3f d = a.center - b.center;
    // |q1 - q2| = 2 sin(angle / 4) of two unit quaternions on the same side; twice that is at least 2 sin(angle / 2)
    const float s = a.rotation.x * b.rotation.x + a.rotation.y * b.rotation.y + a.rotation.z * b.rotation.z + a.rotation.w * b.rotation.w < 0.0f ? -1.0f : 1.0f;
    const float x = a.rotation.x - s * b.rotation.x, y = a.rotation.y - s * b.rotation.y, z = a.rotation.z - s * b.rotation.z, w = a.rotation.w - s * b.rotation.w;
    return d.magnitude() + 2.0f * Mathf::Sqrt(x * x + y * y + z * z + w * w) * reach;
}

bool SameScale(const Vector3f& a, const Vector3f& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

}  // namespace

MovingColliders::MovingColliders(PartModelHost& models, physics::MuPartColliders& shapes, physics::PhysicsBubble& bubble)
    : models_(models), shapes_(shapes), bubble_(bubble) {}

MovingColliders::~MovingColliders() { Uninstall(); }

void MovingColliders::Install() {
    if (installed_) return;
    installed_ = true;
    next_ = bubble_.physicsStep;
    bubble_.physicsStep = [this](float dt) {
        Follow();
        if (next_) next_(dt);
        else bubble_.Host().Step(dt);
    };
}

void MovingColliders::Uninstall() {
    if (!installed_) return;
    installed_ = false;
    bubble_.physicsStep = std::move(next_);
}

// Once per part type: the clips and the module values are the type's
const MovingColliders::Plan* MovingColliders::PlanOf(Part& part) {
    PartModel& model = models_.ModelOf(part);
    if (!model.Valid() || model.Prototype() == nullptr) return nullptr;
    const auto known = plans_.find(model.Prototype().get());
    if (known != plans_.end()) return known->second.any ? &known->second : nullptr;
    Plan& plan = plans_[model.Prototype().get()];
    for (const char* own : {"ModuleWheelBase", "ModuleProceduralFairing"})  // hosts of their own
        if (part.FindModuleOfClass(own) != nullptr) return nullptr;
    if (part.isKerbalEVA() || part.isLaunchClamp()) return nullptr;
    const mu::PartModelRig& rig = model.Prototype()->rig;
    std::vector<int> moved, scaled;
    for (const mu::RigAnimation& a : rig.Animations())
        for (const auto& clip : a.clipTargets)
            for (const mu::RigAnimation::Target& t : clip) {
                if (t.node < 0 || t.component < 0) continue;
                moved.push_back(t.node);
                if (t.component >= 7) scaled.push_back(t.node);
            }
    for (size_t i = 0; i < part.Modules().Count(); ++i) {
        const PartModule* m = part.Modules().GetModule(i);
        if (const auto* d = dynamic_cast<const ModuleDeployablePart*>(m))
            for (const char* field : {"pivotName", "breakName"})
                if (const int n = rig.Find(d->Str(field)); n >= 0) moved.push_back(n);
        if (m->IsA("ModuleLight")) {
            const LampPose lamp = LampPoseOf(*m, rig);
            for (const int n : {lamp.both, lamp.rotate, lamp.pitch})
                if (n >= 0) moved.push_back(n);
        }
    }
    std::vector<int> switched;
    for (const std::string& name : SwitchedTransforms(part))
        if (const int n = rig.Find(name); n >= 0) switched.push_back(n);
    if (moved.empty() && switched.empty()) return nullptr;
    const auto below = [&](int node, const std::vector<int>& roots) { return std::any_of(roots.begin(), roots.end(), [&](int r) { return rig.IsChildOf(node, r); }); };
    std::vector<Item> items;
    bool any = false, movesAny = false;
    std::vector<int> order{0};  // pre-order, as PartModelRig::Colliders
    while (!order.empty()) {
        const int i = order.back();
        order.pop_back();
        const mu::RigNode& n = rig.At(i);
        for (size_t c = n.children.size(); c-- > 0;) order.push_back(n.children[c]);
        if (n.src == nullptr || n.iconOnly || n.src->colliders.empty()) continue;
        const bool moves = below(i, moved);
        mu::RigPose pose = rig.PartSpace(i);
        if (moves) {
            pose.position = Vector3f();
            pose.rotation = Quaternionf::identity();
        }
        std::vector<size_t> index;
        std::vector<ColliderProxy> proxies = NodeProxies(*n.src, pose, &index);
        for (size_t k = 0; k < proxies.size(); ++k) {
            ColliderProxy& p = proxies[k];
            Item item;
            item.node = i;
            item.collider = index[k];
            item.moves = moves;
            item.resizes = moves && below(i, scaled);
            item.scale = pose.scale;
            p.resizes = item.resizes;
            item.reach = Reach(p);
            item.proxy = std::move(p);
            movesAny = movesAny || moves;
            any = any || moves || below(i, switched);
            items.push_back(std::move(item));
        }
    }
    // the shapes come from the same files as those of the other parts, or this part has the fixture like them
    if (std::vector<ColliderProxy> real; !any || !shapes_.Proxies(part, real)) return nullptr;
    plan.items = std::move(items);
    plan.any = true;
    plan.moves = movesAny;
    return &plan;
}

MovingColliders::Watch* MovingColliders::WatchOf(Part& part) {
    const Plan* plan = PlanOf(part);
    if (plan == nullptr) return nullptr;
    PartModel& model = models_.ModelOf(part);
    Watch*& w = watchOf_[&model];
    if (w != nullptr && !w->model.expired()) return w;
    if (w == nullptr) {
        watches_.push_back(std::make_unique<Watch>());
        w = watches_.back().get();
    }
    *w = Watch{};
    w->model = part.model;
    w->plan = plan;
    return w;
}

bool MovingColliders::Moves(const Part& part) {
    const Plan* plan = PlanOf(const_cast<Part&>(part));
    return plan != nullptr && plan->moves;
}

bool MovingColliders::Follows(const Part& part) { return PlanOf(const_cast<Part&>(part)) != nullptr; }

std::vector<ColliderProxy> MovingColliders::Now(Watch& w, PartModel& model, std::vector<float>* reach) const {
    const mu::PartModelRig& rig = model.Rig();
    const std::vector<Item>& items = w.plan->items;
    std::vector<ColliderProxy> out;
    out.reserve(items.size());
    int node = -1;
    bool there = false;
    mu::RigPose pose;
    for (size_t i = 0; i < items.size(); ++i) {
        const Item* item = &items[i];
        if (item->node != node) {
            node = item->node;
            there = rig.At(node).colliders && rig.ActiveInHierarchy(node);
            for (int k = node; there && k >= 0; k = rig.At(k).parent) there = !model.Detached(k) && model.ParentPart(k) == nullptr;
            if (there && item->moves) pose = rig.PartSpace(node);
        }
        if (!there) continue;
        if (!item->moves) {
            if (reach != nullptr) reach->push_back(item->reach);
            out.push_back(item->proxy);
            continue;
        }
        if (item->resizes && !SameScale(item->scale, pose.scale)) {
            if (w.resized.empty()) w.resized = items;
            Item& own = w.resized[i];
            if (!SameScale(own.scale, pose.scale)) {
                mu::RigPose local;
                local.scale = pose.scale;
                std::vector<size_t> index;
                std::vector<ColliderProxy> now = NodeProxies(*rig.At(node).src, local, &index);
                const size_t at = static_cast<size_t>(std::find(index.begin(), index.end(), own.collider) - index.begin());
                own.scale = pose.scale;
                own.proxy = now[at];
                own.proxy.resizes = true;
                own.reach = Reach(own.proxy);
            }
            item = &own;
        }
        // the collider in the node's frame, the node in part space: the arithmetic of AppendNodeColliderShapes for a box, a sphere and a capsule
        ColliderProxy p = item->proxy;
        const Vector3f r = mu::RotateNative(pose.rotation, item->proxy.center);
        p.center = Vector3f(pose.position.x + r.x, pose.position.y + r.y, pose.position.z + r.z);
        p.rotation = UnityNative::Multiply(pose.rotation, item->proxy.rotation);
        if (reach != nullptr) reach->push_back(item->reach);
        out.push_back(std::move(p));
    }
    return out;
}

bool MovingColliders::Colliders(const Part& part, std::vector<ColliderProxy>& out) {
    Part& p = const_cast<Part&>(part);
    Watch* w = WatchOf(p);
    if (w == nullptr) return false;
    out = Now(*w, *p.model);
    return true;
}

void MovingColliders::Follow() {
    std::vector<VesselPhysics*> again;
    bool gone = false;
    for (const std::unique_ptr<Watch>& up : watches_) {
        Watch& w = *up;
        const std::shared_ptr<PartModel> model = w.model.lock();
        if (model == nullptr) {
            gone = true;
            continue;
        }
        const uint64_t rig = model->Rig().Version(), links = model->LinkVersion();
        if (rig == w.rig && links == w.links) continue;
        Part& part = model->Owner();
        if (part.vessel == nullptr || part.vessel->packed) continue;  // no body: the next one is made at the pose of its time
        VesselPhysics* vp = bubble_.Host().Find(*part.vessel);
        if (vp == nullptr) continue;
        w.rig = rig;
        w.links = links;
        ++stats_.looked;
        std::vector<float> reach;
        std::vector<ColliderProxy> now = Now(w, *model, &reach);
        if (now.size() == w.applied.size()) {
            bool still = true;
            for (size_t i = 0; i < now.size(); ++i) {
                const bool same = now[i].hull == w.applied[i].hull && Way(now[i], w.applied[i], reach[i]) <= kSlack;
                if (same) now[i] = w.applied[i];
                still = still && same;
            }
            if (still) continue;
        }
        switch (vp->SetPartColliderPoses(part, now)) {
            case VesselPhysics::ColliderUpdate::Moved: ++stats_.moved; break;
            case VesselPhysics::ColliderUpdate::Mismatch:
                if (std::find(again.begin(), again.end(), vp) == again.end()) again.push_back(vp);
                break;
            case VesselPhysics::ColliderUpdate::Unchanged: break;
        }
        w.applied = std::move(now);
    }
    for (VesselPhysics* vp : again) {
        ++stats_.rebuilds;
        vp->Rebuild();
    }
    if (gone) {
        for (auto it = watchOf_.begin(); it != watchOf_.end();) it = it->second->model.expired() ? watchOf_.erase(it) : std::next(it);
        watches_.erase(std::remove_if(watches_.begin(), watches_.end(), [](const std::unique_ptr<Watch>& w) { return w->model.expired(); }), watches_.end());
    }
}

}  // namespace ksp::host
