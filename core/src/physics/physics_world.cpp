// WP-20a: PhysicsWorld over Jolt Physics v5.6.0 (third_party/jolt, JPH_DOUBLE_PRECISION). See ksp/physics/physics_world.hpp.
//
// This file is compiled with Jolt's usage requirements (include path, /arch:AVX2 or -mavx2, the JPH_* definitions) and is the
// only kspcore translation unit that sees a Jolt header. It is glue, not ported KSP code: no Mono float rule applies, and the
// std:: maths ban for ported code does not cover Jolt internals. Compiled WITHOUT RTTI like Jolt itself (-fno-rtti, /GR-): a
// polymorphic class derived from a Jolt class would otherwise reference a typeinfo Jolt does not provide (GCC / Clang link error), so
// nothing here may use typeid / dynamic_cast, and the PlayerLoop hook (Delegate uses typeid) lives in physics_world_loop.cpp. The layer set and the group filter are the spike's
// (core/spikes/jolt/src/jolt_world.cpp), generalised to the API of the header.
#include "ksp/physics/physics_world.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/MutableCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"

namespace ksp::physics {

namespace {

namespace Layers {
constexpr JPH::ObjectLayer STATIC = 0;
constexpr JPH::ObjectLayer MOVING = 1;
constexpr JPH::ObjectLayer DEBRIS = 2;  // WP-UE-62: against the static world only
constexpr JPH::ObjectLayer GHOST = 3;   // WP-UE-62: against nothing
}  // namespace Layers

namespace BPL {
constexpr JPH::BroadPhaseLayer STATIC(0);
constexpr JPH::BroadPhaseLayer MOVING(1);
constexpr unsigned NUM = 2;
}  // namespace BPL

class BPLayers final : public JPH::BroadPhaseLayerInterface {
public:
    unsigned GetNumBroadPhaseLayers() const override { return BPL::NUM; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer l) const override {
        return l == Layers::STATIC ? BPL::STATIC : BPL::MOVING;
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer l) const override { return l == BPL::STATIC ? "STATIC" : "MOVING"; }
#endif
};

// WP-19b: `staticOn` is the static-collision gate (PhysicsWorld::SetStaticCollisions); it is only changed between steps.
class ObjVsBP final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool staticOn = true;
    bool ShouldCollide(JPH::ObjectLayer l, JPH::BroadPhaseLayer b) const override {
        if (l == Layers::STATIC) return staticOn && b == BPL::MOVING;
        if (l == Layers::DEBRIS) return staticOn && b == BPL::STATIC;
        if (l == Layers::GHOST) return false;
        return b == BPL::MOVING || staticOn;
    }
};

class ObjPair final : public JPH::ObjectLayerPairFilter {
public:
    bool staticOn = true;
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        if (a == Layers::GHOST || b == Layers::GHOST) return false;
        if (a == Layers::DEBRIS || b == Layers::DEBRIS) return staticOn && (a == Layers::STATIC || b == Layers::STATIC);
        if (a == Layers::STATIC) return staticOn && b == Layers::MOVING;
        return b == Layers::MOVING || staticOn;
    }
};

// Bodies of the same vessel (same CollisionGroup group id) never collide, unless both carry sub-group flag 1
// (Part.sameVesselCollision on both; Assembly-CSharp/CollisionManager.cs:126-168).
class SameVesselGroupFilter final : public JPH::GroupFilter {
public:
    // WP-32b: PhysicsWorld::SetBodyCollisions(false) puts a body into sub-group kNoCollision (+ its same-vessel flag): no pair
    static constexpr JPH::CollisionGroup::SubGroupID kNoCollision = 2;
    bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override {
        if ((a.GetSubGroupID() | 1u) == kNoCollision + 1u || (b.GetSubGroupID() | 1u) == kNoCollision + 1u) return false;  // WP-32b
        if (a.GetGroupID() != b.GetGroupID()) return true;
        return a.GetSubGroupID() == 1 && b.GetSubGroupID() == 1;
    }
};

Vector3d FromVec3(JPH::Vec3 v);
Vector3d FromRVec3(JPH::RVec3 v);

// WP-20c: records which sub-shapes (parts) of dynamic bodies touch static geometry (the spike's SupportListener,
// core/spikes/jolt/src/reduced.cpp, made exact): Jolt merges the contact manifolds of different sub-shapes of a body pair (manifold reduction)
// and reports only the first sub-shape in OnContactAdded / Persisted, so the touching sub-shapes are taken from OnContactValidate, which
// sees every sub-shape hit before the merge (returning AcceptContact keeps it coming and accepts everything). A hit counts when the shapes
// touch within 1 mm (speculative contacts further apart do not support). Jolt reuses a body pair's manifolds without a new collision test
// while the pair barely moves (its body-pair cache): such a pair, active without validation this step, keeps its last set. Jolt calls in
// from its worker threads: a mutex guards the records; the result is sorted after the step.
//
// WP-20e: the same listener also records the contact EVENTS per collider pair (PhysicsWorld::ContactEvents) when event tracking is on: a
// sub-shape pair touches when a validated contact is closer than the contact offset, or (body-pair cache, no validation this step) when the
// body pair still has a manifold and the sub-shape pair touched in the last step. Enter / Stay / Exit are the set differences between steps.
// Both record sets are independent: StaticContacts() is exactly WP-20c's whatever the event tracking does.
class StaticContactListener final : public JPH::ContactListener {
public:
    static constexpr float kTouch = 1.0e-3f;  // m: penetration depth above -kTouch (touching or penetrating)
    std::mutex mutex;
    bool staticOn = false;  // WP-20c's StaticContacts
    std::unordered_map<uint64_t, std::vector<uint32_t>> validated;   // this step: (dynamic, static) pair -> touching sub-shape user data
    std::unordered_map<uint64_t, uint32_t> active;                   // this step: pairs with a contact manifold -> the manifold's sub-shape
    std::unordered_map<uint64_t, std::vector<uint32_t>> lastParts;   // per pair: the last validated set (for cached manifolds)
    // ---- WP-20e events
    bool eventsOn = false;
    float contactOffset = 0.01f;
    using SubKey = std::pair<uint32_t, uint64_t>;                     // (sub1, other)
    struct PairRec {
        BodyId body1 = kInvalidBody, body2 = kInvalidBody;
        bool otherStatic = false;
        std::map<SubKey, PhysicsWorld::ContactEvent> subs;            // touching sub-shape pairs with their data (kind unused)
    };
    std::unordered_map<uint64_t, PairRec> evValidated;               // this step: body pair -> validated touching sub-shape pairs
    std::unordered_map<uint64_t, std::pair<BodyId, BodyId>> evActive;  // this step: body pairs with a manifold
    std::unordered_map<uint64_t, PairRec> evLast;                    // the last step's touching sets

    JPH::ValidateResult OnContactValidate(const JPH::Body& b1, const JPH::Body& b2, JPH::RVec3Arg base, const JPH::CollideShapeResult& r) override {
        if (staticOn && b1.IsStatic() != b2.IsStatic() && r.mPenetrationDepth > -kTouch) {
            const JPH::Body& dyn = b1.IsStatic() ? b2 : b1;
            const JPH::Body& stat = b1.IsStatic() ? b1 : b2;
            const JPH::SubShapeID& id = b1.IsStatic() ? r.mSubShapeID2 : r.mSubShapeID1;
            const uint32_t ud = static_cast<uint32_t>(dyn.GetShape()->GetSubShapeUserData(id));
            std::lock_guard<std::mutex> lock(mutex);
            validated[Key(dyn, stat)].push_back(ud);
        }
        if (eventsOn && !(b1.IsStatic() && b2.IsStatic()) && r.mPenetrationDepth > -contactOffset) RecordEvent(b1, b2, base, r);
        return JPH::ValidateResult::AcceptContact;
    }
    void OnContactAdded(const JPH::Body& b1, const JPH::Body& b2, const JPH::ContactManifold& m, JPH::ContactSettings&) override { Handle(b1, b2, m); }
    void OnContactPersisted(const JPH::Body& b1, const JPH::Body& b2, const JPH::ContactManifold& m, JPH::ContactSettings&) override {
        Handle(b1, b2, m);
    }
    void BeginStep() {
        validated.clear();
        active.clear();
        evValidated.clear();
        evActive.clear();
    }
    // after the step: the union of the active pairs' touching parts, sorted (body id, user data), no duplicates
    void EndStep(std::vector<PhysicsWorld::StaticContact>& out) {
        out.clear();
        if (!staticOn) {
            lastParts.clear();
            return;
        }
        std::unordered_map<uint64_t, std::vector<uint32_t>> keep;
        for (const auto& [key, manifoldPart] : active) {
            std::vector<uint32_t> parts;
            const auto v = validated.find(key);
            if (v != validated.end()) parts = v->second;
            else if (const auto l = lastParts.find(key); l != lastParts.end()) parts = l->second;
            else parts.push_back(manifoldPart);
            for (uint32_t ud : parts) out.push_back(PhysicsWorld::StaticContact{static_cast<BodyId>(key >> 32), ud});
            keep[key] = std::move(parts);
        }
        lastParts.swap(keep);  // pairs no longer in contact are forgotten
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
    // WP-20e: this step's touching sets (validated, or the last set of a cached active pair) against the last step's -> events
    void EndStepEvents(std::vector<PhysicsWorld::ContactEvent>& out) {
        using Kind = PhysicsWorld::ContactEvent::Kind;
        out.clear();
        if (!eventsOn) {
            evLast.clear();
            return;
        }
        std::unordered_map<uint64_t, PairRec> now;
        for (const auto& [key, bodies] : evActive) {
            const auto v = evValidated.find(key);
            if (v != evValidated.end()) now[key] = v->second;
            else if (const auto l = evLast.find(key); l != evLast.end()) now[key] = l->second;
        }
        for (const auto& [key, rec] : now) {
            const auto l = evLast.find(key);
            for (const auto& [sk, ev] : rec.subs) {
                PhysicsWorld::ContactEvent e = ev;
                e.kind = (l != evLast.end() && l->second.subs.count(sk) != 0) ? Kind::Stay : Kind::Enter;
                out.push_back(e);
            }
        }
        for (const auto& [key, rec] : evLast) {
            const auto n = now.find(key);
            for (const auto& [sk, ev] : rec.subs)
                if (n == now.end() || n->second.subs.count(sk) == 0) {
                    PhysicsWorld::ContactEvent e = ev;
                    e.kind = Kind::Exit;
                    out.push_back(e);
                }
        }
        evLast.swap(now);
        std::sort(out.begin(), out.end(), [](const PhysicsWorld::ContactEvent& a, const PhysicsWorld::ContactEvent& b) {
            if (a.body1 != b.body1) return a.body1 < b.body1;
            if (a.sub1 != b.sub1) return a.sub1 < b.sub1;
            if (a.body2 != b.body2) return a.body2 < b.body2;
            if (a.other != b.other) return a.other < b.other;
            return a.kind < b.kind;
        });
    }
    // a removed body leaves no touching record (its pairs exit on the next step's comparison anyway; dropping them here would hide the
    // Exit, so nothing is done: Jolt reports no manifold for a removed body and the Exit follows)

private:
    static uint64_t Key(const JPH::Body& dyn, const JPH::Body& stat) {
        return (static_cast<uint64_t>(dyn.GetID().GetIndexAndSequenceNumber()) << 32) | stat.GetID().GetIndexAndSequenceNumber();
    }
    // (body1, body2) of an event: the non-static body first, of two non-static bodies the lower id
    static bool Flip(const JPH::Body& b1, const JPH::Body& b2) {
        return b1.IsStatic() || (!b2.IsStatic() && b2.GetID().GetIndexAndSequenceNumber() < b1.GetID().GetIndexAndSequenceNumber());
    }
    static uint64_t PairKey(const JPH::Body& a, const JPH::Body& b) {
        return (static_cast<uint64_t>(a.GetID().GetIndexAndSequenceNumber()) << 32) | b.GetID().GetIndexAndSequenceNumber();
    }
    // WP-29f: the bit of the compound child a sub-shape belongs to (CompoundChild::colliderIndex is the compound's sub-shape user data)
    static uint64_t ColliderBit(const JPH::Body& b, const JPH::SubShapeID& id) {
        const JPH::Shape* s = b.GetShape();
        if (s->GetSubType() == JPH::EShapeSubType::OffsetCenterOfMass) s = static_cast<const JPH::OffsetCenterOfMassShape*>(s)->GetInnerShape();
        uint32_t k = 0;
        if (s->GetType() == JPH::EShapeType::Compound) {
            const auto* c = static_cast<const JPH::CompoundShape*>(s);
            JPH::SubShapeID rest;
            k = c->GetCompoundUserData(c->GetSubShapeIndexFromID(id, rest));
        }
        return k < 64 ? uint64_t(1) << k : 0;
    }
    static void Kinematics(const JPH::Body& b, Vector3d& v, Vector3d& w, Vector3d& com) {
        if (b.IsStatic()) {
            v = w = com = Vector3d();
            return;
        }
        v = FromVec3(b.GetLinearVelocity());
        w = FromVec3(b.GetAngularVelocity());
        com = FromRVec3(b.GetCenterOfMassPosition());
    }
    void RecordEvent(const JPH::Body& b1, const JPH::Body& b2, JPH::RVec3Arg base, const JPH::CollideShapeResult& r) {
        const bool flip = Flip(b1, b2);
        const JPH::Body& A = flip ? b2 : b1;
        const JPH::Body& B = flip ? b1 : b2;
        PhysicsWorld::ContactEvent e;
        e.body1 = A.GetID().GetIndexAndSequenceNumber();
        e.body2 = B.GetID().GetIndexAndSequenceNumber();
        e.sub1 = static_cast<uint32_t>(A.GetShape()->GetSubShapeUserData(flip ? r.mSubShapeID2 : r.mSubShapeID1));
        e.otherStatic = B.IsStatic();
        e.other = e.otherStatic ? B.GetUserData() : B.GetShape()->GetSubShapeUserData(flip ? r.mSubShapeID1 : r.mSubShapeID2);
        e.point = FromRVec3(base + (flip ? r.mContactPointOn2 : r.mContactPointOn1));
        const JPH::Vec3 axis = r.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
        e.normal = FromVec3(flip ? axis : -axis);  // Jolt's axis moves shape 2 out: shape 1 goes along -axis
        e.depth = r.mPenetrationDepth;
        if (!A.IsStatic()) e.colliders1 = ColliderBit(A, flip ? r.mSubShapeID2 : r.mSubShapeID1);
        if (!e.otherStatic) e.colliders2 = ColliderBit(B, flip ? r.mSubShapeID1 : r.mSubShapeID2);
        Kinematics(A, e.v1, e.w1, e.com1);
        Kinematics(B, e.v2, e.w2, e.com2);
        const SubKey sk(e.sub1, e.other);
        std::lock_guard<std::mutex> lock(mutex);
        PairRec& rec = evValidated[PairKey(A, B)];
        rec.body1 = e.body1;
        rec.body2 = e.body2;
        rec.otherStatic = e.otherStatic;
        auto it = rec.subs.find(sk);
        // several validations of one sub-shape pair in a step (collision steps, manifolds): the deepest is kept, ties by the point
        // (an order-independent choice, so the result does not depend on the worker threads)
        if (it == rec.subs.end()) {
            rec.subs.emplace(sk, e);
            return;
        }
        // the touching colliders are the union over the pair's validations; the kinematics are the deepest one's
        e.colliders1 |= it->second.colliders1;
        e.colliders2 |= it->second.colliders2;
        it->second.colliders1 = e.colliders1;
        it->second.colliders2 = e.colliders2;
        if (e.depth > it->second.depth ||
                   (e.depth == it->second.depth && std::make_tuple(e.point.x, e.point.y, e.point.z) < std::make_tuple(it->second.point.x, it->second.point.y, it->second.point.z))) {
            it->second = e;
        }
    }
    void Handle(const JPH::Body& b1, const JPH::Body& b2, const JPH::ContactManifold& m) {
        if (eventsOn && !(b1.IsStatic() && b2.IsStatic())) {
            const bool flip = Flip(b1, b2);
            const JPH::Body& A = flip ? b2 : b1;
            const JPH::Body& B = flip ? b1 : b2;
            std::lock_guard<std::mutex> lock(mutex);
            evActive.emplace(PairKey(A, B), std::make_pair(A.GetID().GetIndexAndSequenceNumber(), B.GetID().GetIndexAndSequenceNumber()));
        }
        if (!staticOn || b1.IsStatic() == b2.IsStatic()) return;
        const JPH::Body& dyn = b1.IsStatic() ? b2 : b1;
        const JPH::Body& stat = b1.IsStatic() ? b1 : b2;
        const JPH::SubShapeID& id = b1.IsStatic() ? m.mSubShapeID2 : m.mSubShapeID1;
        const uint32_t ud = static_cast<uint32_t>(dyn.GetShape()->GetSubShapeUserData(id));
        std::lock_guard<std::mutex> lock(mutex);
        active.emplace(Key(dyn, stat), ud);
    }
};

void TraceImpl(const char* fmt, ...) {
    char buf[512];
    va_list list;
    va_start(list, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, list);
    va_end(list);
    log::Warning(std::string("Jolt: ") + buf);
}

// Process-wide Jolt registration (allocator, factory, types), reference counted over the live worlds.
std::mutex g_joltMutex;
int g_joltRefs = 0;

void JoltAcquire() {
    std::lock_guard<std::mutex> lock(g_joltMutex);
    if (g_joltRefs++ == 0) {
        JPH::RegisterDefaultAllocator();
        JPH::Trace = TraceImpl;
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
}

void JoltRelease() {
    std::lock_guard<std::mutex> lock(g_joltMutex);
    if (--g_joltRefs == 0) {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
}

JPH::Vec3 ToVec3(const Vector3d& v) { return JPH::Vec3(static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)); }
JPH::Quat ToQuat(const QuaternionD& q) {
    return JPH::Quat(static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z), static_cast<float>(q.w));
}
JPH::RVec3 ToRVec3(const Vector3d& v) {
    return JPH::RVec3(static_cast<JPH::Real>(v.x), static_cast<JPH::Real>(v.y), static_cast<JPH::Real>(v.z));
}
Vector3d FromVec3(JPH::Vec3 v) { return Vector3d(v.GetX(), v.GetY(), v.GetZ()); }
Vector3d FromRVec3(JPH::RVec3 v) { return Vector3d(static_cast<double>(v.GetX()), static_cast<double>(v.GetY()), static_cast<double>(v.GetZ())); }

// WP-12c: a UnityEngine.PhysicMaterial on a Jolt shape. Identified by its debug-name pointer (no RTTI needed).
const char* const kPxMaterialName = "kspcore.PhysicMaterial";
struct PxMaterial final : public JPH::PhysicsMaterial {
    explicit PxMaterial(const PhysicMaterialDesc& d_) : d(d_) {}
    const char* GetDebugName() const override { return kPxMaterialName; }
    PhysicMaterialDesc d;
};
const PxMaterial* AsPx(const JPH::PhysicsMaterial* m) { return m != nullptr && m->GetDebugName() == kPxMaterialName ? static_cast<const PxMaterial*>(m) : nullptr; }

// PxsMaterialCombiner (PhysX): the combine mode of higher priority wins. Unity enum: Average 0, Multiply 1, Minimum 2, Maximum 3;
// PhysX priority: Average < Minimum < Multiply < Maximum.
int CombineRank(int unityMode) {
    switch (unityMode) {
        case 2: return 1;  // Minimum
        case 1: return 2;  // Multiply
        case 3: return 3;  // Maximum
        default: return 0; // Average
    }
}
float CombineValue(int unityMode, float a, float b) {
    switch (unityMode) {
        case 2: return std::min(a, b);
        case 1: return a * b;
        case 3: return std::max(a, b);
        default: return 0.5f * (a + b);
    }
}
int CombineMode(int a, int b) { return CombineRank(a) >= CombineRank(b) ? a : b; }

float PxCombineFriction(const JPH::Body& b1, const JPH::SubShapeID& s1, const JPH::Body& b2, const JPH::SubShapeID& s2) {
    const PxMaterial* m1 = AsPx(b1.GetShape()->GetMaterial(s1));
    const PxMaterial* m2 = AsPx(b2.GetShape()->GetMaterial(s2));
    if (m1 == nullptr || m2 == nullptr) return JPH::Sqrt(b1.GetFriction() * b2.GetFriction());
    return CombineValue(CombineMode(m1->d.frictionCombine, m2->d.frictionCombine), m1->d.dynamicFriction, m2->d.dynamicFriction);
}
float PxCombineRestitution(const JPH::Body& b1, const JPH::SubShapeID& s1, const JPH::Body& b2, const JPH::SubShapeID& s2) {
    const PxMaterial* m1 = AsPx(b1.GetShape()->GetMaterial(s1));
    const PxMaterial* m2 = AsPx(b2.GetShape()->GetMaterial(s2));
    if (m1 == nullptr || m2 == nullptr) return std::max(b1.GetRestitution(), b2.GetRestitution());
    return CombineValue(CombineMode(m1->d.bounceCombine, m2->d.bounceCombine), m1->d.bounciness, m2->d.bounciness);
}

JPH::Ref<JPH::Shape> MakeShape(const ShapeDesc& s, const JPH::PhysicsMaterial* mat = nullptr) {
    switch (s.kind) {
        case ShapeDesc::Kind::Sphere:
            return new JPH::SphereShape(s.radius, mat);
        case ShapeDesc::Kind::Capsule:
            return new JPH::CapsuleShape(s.halfHeight, s.radius, mat);
        case ShapeDesc::Kind::ConvexHull: {
            // WP-mucol: Unity's convex MeshCollider = the hull of the mesh vertices (PartReader.cs:233 forces convex). A hull Jolt
            // cannot build (fewer than 4 non-coplanar points) falls back to the axis-aligned box of the points.
            JPH::Array<JPH::Vec3> pts;
            Vector3f lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
            if (s.hullPoints)
                for (const Vector3f& p : *s.hullPoints) {
                    pts.push_back(JPH::Vec3(p.x, p.y, p.z));
                    lo = Vector3f(std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z));
                    hi = Vector3f(std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z));
                }
            if (pts.size() >= 4) {
                JPH::ConvexHullShapeSettings hs(pts, JPH::cDefaultConvexRadius * 0.0f);
                hs.mMaterial = mat;
                JPH::ShapeSettings::ShapeResult r = hs.Create();
                if (r.IsValid()) return r.Get();
            }
            if (pts.empty()) return new JPH::BoxShape(JPH::Vec3(0.05f, 0.05f, 0.05f), 0.01f, mat);
            // box of the points around their centre: wrap in an offset (RotatedTranslatedShape)
            JPH::Vec3 h(std::max(0.5f * (hi.x - lo.x), 0.01f), std::max(0.5f * (hi.y - lo.y), 0.01f), std::max(0.5f * (hi.z - lo.z), 0.01f));
            JPH::Ref<JPH::Shape> box = new JPH::BoxShape(h, std::min(0.01f, std::min(h.GetX(), std::min(h.GetY(), h.GetZ()))), mat);
            return new JPH::RotatedTranslatedShape(JPH::Vec3(0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z)), JPH::Quat::sIdentity(), box);
        }
        case ShapeDesc::Kind::Box:
        default: {
            JPH::Vec3 h(s.halfExtents.x, s.halfExtents.y, s.halfExtents.z);
            float convexRadius = std::min(JPH::cDefaultConvexRadius, std::min(h.GetX(), std::min(h.GetY(), h.GetZ())));
            return new JPH::BoxShape(h, convexRadius, mat);
        }
    }
}

}  // namespace

HullMassProps HullMassProperties(const std::vector<Vector3f>& points) {
    HullMassProps out;
    if (points.size() < 4) return out;
    // Jolt's allocator / factory must be registered while any Jolt object lives (no PhysicsWorld need exist)
    struct Guard {
        Guard() { JoltAcquire(); }
        ~Guard() { JoltRelease(); }
    } guard;
    JPH::Array<JPH::Vec3> pts;
    for (const Vector3f& p : points) pts.push_back(JPH::Vec3(p.x, p.y, p.z));
    JPH::ConvexHullShapeSettings hs(pts, 0.0f);
    JPH::ShapeSettings::ShapeResult r = hs.Create();
    if (!r.IsValid()) return out;
    const JPH::ConvexHullShape* shape = static_cast<const JPH::ConvexHullShape*>(r.Get().GetPtr());
    const JPH::MassProperties mp = shape->GetMassProperties();
    if (!(mp.mMass > 0.0f)) return out;
    out.valid = true;
    out.volume = static_cast<double>(mp.mMass) / static_cast<double>(shape->GetDensity());
    const JPH::Vec3 c = shape->GetCenterOfMass();
    out.centroid = Vector3d(c.GetX(), c.GetY(), c.GetZ());
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) out.inertia[i][j] = static_cast<double>(mp.mInertia(i, j)) / static_cast<double>(mp.mMass);
    return out;
}

std::vector<HullPlane> ConvexHullPlanes(const std::vector<Vector3f>& points) {
    std::vector<HullPlane> out;
    if (points.size() < 4) return out;
    struct Guard {
        Guard() { JoltAcquire(); }
        ~Guard() { JoltRelease(); }
    } guard;
    JPH::Array<JPH::Vec3> pts;
    for (const Vector3f& p : points) pts.push_back(JPH::Vec3(p.x, p.y, p.z));
    JPH::ConvexHullShapeSettings hs(pts, 0.0f);
    JPH::ShapeSettings::ShapeResult r = hs.Create();
    if (!r.IsValid()) return out;
    const JPH::ConvexHullShape* shape = static_cast<const JPH::ConvexHullShape*>(r.Get().GetPtr());
    const JPH::Vec3 c = shape->GetCenterOfMass();  // the planes are about it
    for (const JPH::Plane& pl : shape->GetPlanes()) {
        const JPH::Vec3 n = pl.GetNormal();
        out.push_back(HullPlane{Vector3f(n.GetX(), n.GetY(), n.GetZ()), n.Dot(c) - pl.GetConstant()});
    }
    return out;
}

namespace {

// WP-20b: a child collider of a cluster compound. Boxes keep a small convex radius (at most half the thinnest half extent,
// as the spike's part proxies: core/spikes/jolt/src/shapes.hpp) so thin proxies stay box-like.
JPH::Ref<JPH::Shape> MakeChildShape(const ShapeDesc& s, uint32_t userData, const JPH::PhysicsMaterial* mat = nullptr) {
    JPH::Ref<JPH::Shape> shape;
    if (s.kind == ShapeDesc::Kind::Box) {
        JPH::Vec3 h(s.halfExtents.x, s.halfExtents.y, s.halfExtents.z);
        const float cr = std::min(0.05f, 0.5f * std::min(h.GetX(), std::min(h.GetY(), h.GetZ())));
        shape = new JPH::BoxShape(h, cr, mat);
    } else {
        shape = MakeShape(s, mat);
    }
    shape->SetUserData(userData);
    // the box that stands in for a flat hull sits in an offset shape, and Jolt asks the inner shape for the user data
    if (shape->GetType() == JPH::EShapeType::Decorated) const_cast<JPH::Shape*>(static_cast<const JPH::DecoratedShape*>(shape.GetPtr())->GetInnerShape())->SetUserData(userData);
    return shape;
}

JPH::Mat44 InertiaMat(const double I[3][3]) {
    JPH::Mat44 m = JPH::Mat44::sZero();
    for (int c = 0; c < 3; ++c)
        m.SetColumn3(c, JPH::Vec3(static_cast<float>(I[0][c]), static_cast<float>(I[1][c]), static_cast<float>(I[2][c])));
    m.SetColumn4(3, JPH::Vec4(0, 0, 0, 1));
    return m;
}

uint64_t Fnv(uint64_t h, const void* data, size_t n) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

}  // namespace

struct PhysicsWorld::Impl {
    PhysicsWorldConfig cfg;
    std::unique_ptr<JPH::TempAllocatorImpl> temp;
    std::unique_ptr<JPH::JobSystemThreadPool> jobs;
    BPLayers bpl;
    ObjVsBP ovb;
    ObjPair olp;
    JPH::PhysicsSystem system;
    JPH::Ref<SameVesselGroupFilter> filter;
    std::vector<BodyId> order;           // live bodies in creation order
    std::unordered_set<BodyId> live;
    uint64_t steps = 0;
    std::map<uint64_t, BodyId> statics;  // WP-12b: static colliders by caller key
    // WP-12c: PhysicMaterial shapes (cfg.physxMaterials): one per distinct value set, the default for shapes without one
    std::vector<JPH::Ref<PxMaterial>> materials;
    const JPH::PhysicsMaterial* MaterialFor(const std::shared_ptr<const PhysicMaterialDesc>& d) {
        if (!cfg.physxMaterials) return nullptr;
        const PhysicMaterialDesc& v = d ? *d : cfg.defaultMaterial;
        for (const JPH::Ref<PxMaterial>& m : materials)
            if (m->d.dynamicFriction == v.dynamicFriction && m->d.staticFriction == v.staticFriction && m->d.bounciness == v.bounciness &&
                m->d.frictionCombine == v.frictionCombine && m->d.bounceCombine == v.bounceCombine)
                return m.GetPtr();
        materials.push_back(new PxMaterial(v));
        return materials.back().GetPtr();
    }
    // WP-20b: compound bodies keep their inner compound (without the centre-of-mass offset) and its volume centre, so that
    // SetMassProperties can move the centre of mass by swapping only the OffsetCenterOfMassShape decorator.
    struct CompoundInfo {
        JPH::Ref<JPH::Shape> inner;
        JPH::Vec3 innerCom;
    };
    std::unordered_map<BodyId, CompoundInfo> compounds;
    struct ConstraintSlot {
        JPH::Ref<JPH::TwoBodyConstraint> c;
        BodyId a = kInvalidBody, b = kInvalidBody;
        // WP-52b: 0 fixed, 1 hinge, 2 slider (3 cone, WP-FIX-25); the bodies' rotations when the last step set the constraint up (the basis of its lambdas)
        uint8_t kind = 0;
        JPH::Quat q1Pre = JPH::Quat::sIdentity(), q2Pre = JPH::Quat::sIdentity();
    };
    std::vector<ConstraintSlot> constraints;  // index = ConstraintId; a removed slot has c == nullptr
    size_t liveConstraints = 0;
    // WP-20c: static contacts of the last step (tracking on: the listener is installed)
    std::unique_ptr<StaticContactListener> contactListener;
    std::vector<PhysicsWorld::StaticContact> staticContacts;
    std::vector<PhysicsWorld::ContactEvent> contactEvents;  // WP-20e
    std::deque<std::vector<PhysicsWorld::ContactEvent>> contactEventLog;  // WP-20e: the steps' events since TakeContactEventLog
    static constexpr size_t kContactEventLogSteps = 64;
    // the listener lives while static-contact tracking or event tracking is on
    void SyncListener(bool staticOn, bool eventsOn, float offset) {
        if (!staticOn && !eventsOn) {
            if (contactListener) {
                system.SetContactListener(nullptr);
                contactListener.reset();
            }
            staticContacts.clear();
            contactEvents.clear();
            contactEventLog.clear();
            return;
        }
        if (!contactListener) {
            contactListener = std::make_unique<StaticContactListener>();
            system.SetContactListener(contactListener.get());
        }
        if (contactListener->staticOn != staticOn) {
            contactListener->staticOn = staticOn;
            contactListener->lastParts.clear();
            staticContacts.clear();
        }
        if (contactListener->eventsOn != eventsOn) {
            contactListener->eventsOn = eventsOn;
            contactListener->evLast.clear();
            contactEvents.clear();
            contactEventLog.clear();
        }
        contactListener->contactOffset = offset;
    }

    JPH::BodyInterface& Bi() { return system.GetBodyInterfaceNoLock(); }
    const JPH::BodyInterface& Bi() const { return system.GetBodyInterfaceNoLock(); }

    void RemoveConstraintSlot(ConstraintSlot& s) {
        if (!s.c) return;
        system.RemoveConstraint(s.c);
        s.c = nullptr;
        s.a = s.b = kInvalidBody;
        --liveConstraints;
    }
};

double PhysicsWorld::PenetrationSlop() const { return static_cast<double>(impl_->system.GetPhysicsSettings().mPenetrationSlop); }

PhysicsWorld::PhysicsWorld(const PhysicsWorldConfig& cfg) {
    JoltAcquire();
    impl_ = std::make_unique<Impl>();
    Impl& m = *impl_;
    m.cfg = cfg;
    m.temp = std::make_unique<JPH::TempAllocatorImpl>(cfg.tempAllocatorBytes);
    m.jobs = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers,
                                                        cfg.threads > 1 ? cfg.threads - 1 : 0);
    m.system.Init(cfg.maxBodies, 0, cfg.maxBodyPairs, cfg.maxContacts, m.bpl, m.ovb, m.olp);
    // KSP: Physics.gravity = 0; gravity is a per-vessel force (VesselPrecalculate.cs:281-368).
    m.system.SetGravity(JPH::Vec3::sZero());
    JPH::PhysicsSettings s = m.system.GetPhysicsSettings();
    s.mNumVelocitySteps = static_cast<unsigned>(cfg.velocitySteps);
    s.mNumPositionSteps = static_cast<unsigned>(cfg.positionSteps);
    if (cfg.minVelocityForRestitution >= 0.0f) s.mMinVelocityForRestitution = cfg.minVelocityForRestitution;
    m.system.SetPhysicsSettings(s);
    if (cfg.physxMaterials) {
        m.system.SetCombineFriction(&PxCombineFriction);
        m.system.SetCombineRestitution(&PxCombineRestitution);
    }
    m.filter = new SameVesselGroupFilter();
}

PhysicsWorld::~PhysicsWorld() {
    if (impl_) {
        // Constraints first (they reference bodies), then the bodies, before the system dies (Jolt asserts on leaked bodies).
        for (Impl::ConstraintSlot& s : impl_->constraints) impl_->RemoveConstraintSlot(s);
        JPH::BodyInterface& bi = impl_->Bi();
        for (BodyId id : impl_->order) {
            JPH::BodyID b(id);
            bi.RemoveBody(b);
            bi.DestroyBody(b);
        }
        impl_.reset();
    }
    JoltRelease();
}

const PhysicsWorldConfig& PhysicsWorld::Config() const { return impl_->cfg; }

void PhysicsWorld::Step(float dt, int collisionSteps) {
    Impl& m = *impl_;
    // WP-52b: the articulated joints' lambdas are in bases Jolt derives from the bodies' rotations at the set-up of the step
    for (Impl::ConstraintSlot& s : m.constraints)
        if (s.c && s.kind != 0) {
            s.q1Pre = m.Bi().GetRotation(JPH::BodyID(s.a));
            s.q2Pre = m.Bi().GetRotation(JPH::BodyID(s.b));
        }
    if (m.contactListener) m.contactListener->BeginStep();
    m.system.Update(dt, collisionSteps, m.temp.get(), m.jobs.get());
    ++m.steps;
    if (m.contactListener) {
        m.contactListener->EndStep(m.staticContacts);
        m.contactListener->EndStepEvents(m.contactEvents);
        if (m.contactListener->eventsOn && !m.contactEvents.empty()) {
            m.contactEventLog.push_back(m.contactEvents);
            if (m.contactEventLog.size() > Impl::kContactEventLogSteps) m.contactEventLog.pop_front();
        }
    }
}

void PhysicsWorld::SetStaticContactTracking(bool on) {
    Impl& m = *impl_;
    const bool events = m.contactListener && m.contactListener->eventsOn;
    const float offset = m.contactListener ? m.contactListener->contactOffset : 0.01f;
    if (on == StaticContactTracking()) return;
    m.SyncListener(on, events, offset);
}

bool PhysicsWorld::StaticContactTracking() const { return impl_->contactListener && impl_->contactListener->staticOn; }

const std::vector<PhysicsWorld::StaticContact>& PhysicsWorld::StaticContacts() const { return impl_->staticContacts; }

// WP-20e
void PhysicsWorld::SetContactEventTracking(bool on, float contactOffset) {
    Impl& m = *impl_;
    m.SyncListener(StaticContactTracking(), on, contactOffset);
}

bool PhysicsWorld::ContactEventTracking() const { return impl_->contactListener && impl_->contactListener->eventsOn; }

const std::vector<PhysicsWorld::ContactEvent>& PhysicsWorld::ContactEvents() const { return impl_->contactEvents; }

std::vector<std::vector<PhysicsWorld::ContactEvent>> PhysicsWorld::TakeContactEventLog() {
    std::vector<std::vector<ContactEvent>> out(std::make_move_iterator(impl_->contactEventLog.begin()),
                                               std::make_move_iterator(impl_->contactEventLog.end()));
    impl_->contactEventLog.clear();
    return out;
}

void PhysicsWorld::FixedStep() { Step(Time::fixedDeltaTime); }

uint64_t PhysicsWorld::StepCount() const { return impl_->steps; }

BodyId PhysicsWorld::CreateBody(const BodyDesc& d) {
    Impl& m = *impl_;
    if (m.order.size() >= m.cfg.maxBodies) return kInvalidBody;
    const bool isStatic = d.motion == MotionType::Static;
    const JPH::EMotionType mt = isStatic ? JPH::EMotionType::Static
                                         : (d.motion == MotionType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic);
    JPH::BodyCreationSettings bcs(MakeShape(d.shape, m.MaterialFor(d.shape.material)), ToRVec3(d.position),
                                  JPH::Quat(static_cast<float>(d.rotation.x), static_cast<float>(d.rotation.y),
                                            static_cast<float>(d.rotation.z), static_cast<float>(d.rotation.w)),
                                  mt, isStatic ? Layers::STATIC : Layers::MOVING);
    if (mt == JPH::EMotionType::Dynamic) {
        bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        bcs.mMassPropertiesOverride.mMass = d.mass;
    }
    bcs.mLinearVelocity = ToVec3(d.linearVelocity);
    bcs.mAngularVelocity = ToVec3(d.angularVelocity);
    bcs.mFriction = d.friction;
    bcs.mRestitution = d.restitution;
    bcs.mLinearDamping = d.linearDamping;
    bcs.mAngularDamping = d.angularDamping;
    bcs.mMaxLinearVelocity = d.maxLinearVelocity;
    bcs.mMaxAngularVelocity = d.maxAngularVelocity;
    bcs.mAllowSleeping = d.allowSleeping;
    bcs.mUserData = d.userData;
    if (d.vesselGroup != 0) {
        bcs.mCollisionGroup.SetGroupFilter(m.filter);
        bcs.mCollisionGroup.SetGroupID(d.vesselGroup);
        bcs.mCollisionGroup.SetSubGroupID(d.sameVesselCollision ? 1u : 0u);
    }
    JPH::BodyID id = m.Bi().CreateAndAddBody(bcs, isStatic ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    if (id.IsInvalid()) return kInvalidBody;
    BodyId raw = id.GetIndexAndSequenceNumber();
    m.order.push_back(raw);
    m.live.insert(raw);
    return raw;
}

void PhysicsWorld::RemoveBody(BodyId id) {
    Impl& m = *impl_;
    if (m.live.erase(id) == 0) return;
    for (Impl::ConstraintSlot& s : m.constraints)
        if (s.c && (s.a == id || s.b == id)) m.RemoveConstraintSlot(s);
    m.compounds.erase(id);
    m.order.erase(std::find(m.order.begin(), m.order.end(), id));
    JPH::BodyID b(id);
    if (m.Bi().GetMotionType(b) == JPH::EMotionType::Static) {  // a static collider removed by body id leaves no stale key behind
        auto it = m.statics.find(m.Bi().GetUserData(b));
        if (it != m.statics.end() && it->second == id) m.statics.erase(it);
    }
    m.Bi().RemoveBody(b);
    m.Bi().DestroyBody(b);
}

size_t PhysicsWorld::BodyCount() const { return impl_->order.size(); }
const std::vector<BodyId>& PhysicsWorld::Bodies() const { return impl_->order; }
bool PhysicsWorld::IsValid(BodyId id) const { return impl_->live.count(id) != 0; }
uint64_t PhysicsWorld::UserData(BodyId id) const { return impl_->Bi().GetUserData(JPH::BodyID(id)); }

Vector3d PhysicsWorld::GetPosition(BodyId id) const { return FromRVec3(impl_->Bi().GetPosition(JPH::BodyID(id))); }
QuaternionD PhysicsWorld::GetRotation(BodyId id) const {
    JPH::Quat q = impl_->Bi().GetRotation(JPH::BodyID(id));
    return QuaternionD(q.GetX(), q.GetY(), q.GetZ(), q.GetW());
}
Vector3d PhysicsWorld::GetLinearVelocity(BodyId id) const { return FromVec3(impl_->Bi().GetLinearVelocity(JPH::BodyID(id))); }
Vector3d PhysicsWorld::GetAngularVelocity(BodyId id) const { return FromVec3(impl_->Bi().GetAngularVelocity(JPH::BodyID(id))); }
void PhysicsWorld::SetPosition(BodyId id, const Vector3d& p) {
    impl_->Bi().SetPosition(JPH::BodyID(id), ToRVec3(p), JPH::EActivation::DontActivate);
}
void PhysicsWorld::SetLinearVelocity(BodyId id, const Vector3d& v) { impl_->Bi().SetLinearVelocity(JPH::BodyID(id), ToVec3(v)); }
void PhysicsWorld::SetAngularVelocity(BodyId id, const Vector3d& w) { impl_->Bi().SetAngularVelocity(JPH::BodyID(id), ToVec3(w)); }

float PhysicsWorld::GetMass(BodyId id) const {
    JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return 0.0f;
    return 1.0f / lock.GetBody().GetMotionProperties()->GetInverseMass();
}

void PhysicsWorld::AddForce(BodyId id, const Vector3d& f) { impl_->Bi().AddForce(JPH::BodyID(id), ToVec3(f), JPH::EActivation::DontActivate); }
void PhysicsWorld::AddForceAtPosition(BodyId id, const Vector3d& f, const Vector3d& p) {
    impl_->Bi().AddForce(JPH::BodyID(id), ToVec3(f), ToRVec3(p), JPH::EActivation::DontActivate);
}
void PhysicsWorld::AddTorque(BodyId id, const Vector3d& t) { impl_->Bi().AddTorque(JPH::BodyID(id), ToVec3(t), JPH::EActivation::DontActivate); }
void PhysicsWorld::AddImpulse(BodyId id, const Vector3d& i) { impl_->Bi().AddImpulse(JPH::BodyID(id), ToVec3(i)); }

size_t PhysicsWorld::AddVelocityChangeToAllMoving(const Vector3d& dv) {
    Impl& m = *impl_;
    size_t n = 0;
    const JPH::Vec3 d = ToVec3(dv);
    for (BodyId id : m.order) {
        JPH::BodyID b(id);
        if (m.Bi().GetMotionType(b) == JPH::EMotionType::Static) continue;
        m.Bi().SetLinearVelocity(b, m.Bi().GetLinearVelocity(b) + d);
        ++n;
    }
    return n;
}

// ---- static geometry (WP-12b; WP-20b's pad terrain patch uses AddStaticMesh too) ------------------------------------------------

namespace {

// Query layer mask (PhysicsWorld::kLayer*) -> Jolt object layers
class MaskLayerFilter final : public JPH::ObjectLayerFilter {
public:
    explicit MaskLayerFilter(uint32_t mask) : mask_(mask) {}
    bool ShouldCollide(JPH::ObjectLayer l) const override {
        if (l == Layers::DEBRIS || l == Layers::GHOST) return false;  // WP-UE-62
        return ((l == Layers::STATIC ? PhysicsWorld::kLayerStatic : PhysicsWorld::kLayerMoving) & mask_) != 0;
    }

private:
    uint32_t mask_;
};

}  // namespace

BodyId PhysicsWorld::AddStaticMesh(uint64_t key, const Vector3d& centre, const std::vector<Vector3f>& vertices,
                                   const std::vector<int>& triangles, float friction, float restitution,
                                   std::shared_ptr<const PhysicMaterialDesc> material) {
    Impl& m = *impl_;
    RemoveStatic(key);
    if (triangles.size() < 3 || m.order.size() >= m.cfg.maxBodies) return kInvalidBody;
    JPH::VertexList vl;
    vl.reserve(vertices.size());
    for (const Vector3f& v : vertices) vl.push_back(JPH::Float3(v.x, v.y, v.z));
    JPH::IndexedTriangleList tl;
    tl.reserve(triangles.size() / 3);
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        const int a = triangles[i], b = triangles[i + 1], c = triangles[i + 2];
        if (a < 0 || b < 0 || c < 0 || static_cast<size_t>(a) >= vertices.size() || static_cast<size_t>(b) >= vertices.size() ||
            static_cast<size_t>(c) >= vertices.size())
            return kInvalidBody;
        tl.push_back(JPH::IndexedTriangle(static_cast<JPH::uint32>(a), static_cast<JPH::uint32>(b), static_cast<JPH::uint32>(c)));
    }
    JPH::MeshShapeSettings ms(std::move(vl), std::move(tl));
    if (const JPH::PhysicsMaterial* pm = m.MaterialFor(material)) ms.mMaterials.push_back(pm);
    JPH::ShapeSettings::ShapeResult res = ms.Create();
    if (res.HasError()) {
        log::Warning(std::string("PhysicsWorld::AddStaticMesh: ") + res.GetError().c_str());
        return kInvalidBody;
    }
    JPH::BodyCreationSettings bcs(res.Get(), ToRVec3(centre), JPH::Quat::sIdentity(), JPH::EMotionType::Static, Layers::STATIC);
    bcs.mFriction = friction;
    bcs.mRestitution = restitution;
    bcs.mUserData = key;
    JPH::BodyID id = m.Bi().CreateAndAddBody(bcs, JPH::EActivation::DontActivate);
    if (id.IsInvalid()) return kInvalidBody;
    const BodyId raw = id.GetIndexAndSequenceNumber();
    m.order.push_back(raw);
    m.live.insert(raw);
    m.statics[key] = raw;
    return raw;
}

BodyId PhysicsWorld::AddStaticShape(uint64_t key, const ShapeDesc& shape, const Vector3d& position, const QuaternionD& rotation,
                                    float friction, float restitution) {
    Impl& m = *impl_;
    RemoveStatic(key);
    if (m.order.size() >= m.cfg.maxBodies) return kInvalidBody;
    JPH::BodyCreationSettings bcs(MakeShape(shape, m.MaterialFor(shape.material)), ToRVec3(position),
                                  JPH::Quat(static_cast<float>(rotation.x), static_cast<float>(rotation.y), static_cast<float>(rotation.z),
                                            static_cast<float>(rotation.w)),
                                  JPH::EMotionType::Static, Layers::STATIC);
    bcs.mFriction = friction;
    bcs.mRestitution = restitution;
    bcs.mUserData = key;
    JPH::BodyID id = m.Bi().CreateAndAddBody(bcs, JPH::EActivation::DontActivate);
    if (id.IsInvalid()) return kInvalidBody;
    const BodyId raw = id.GetIndexAndSequenceNumber();
    m.order.push_back(raw);
    m.live.insert(raw);
    m.statics[key] = raw;
    return raw;
}

bool PhysicsWorld::RemoveStatic(uint64_t key) {
    Impl& m = *impl_;
    auto it = m.statics.find(key);
    if (it == m.statics.end()) return false;
    const BodyId id = it->second;
    m.statics.erase(it);
    RemoveBody(id);
    return true;
}

BodyId PhysicsWorld::StaticBody(uint64_t key) const {
    auto it = impl_->statics.find(key);
    return it == impl_->statics.end() ? kInvalidBody : it->second;
}

size_t PhysicsWorld::StaticCount() const { return impl_->statics.size(); }

std::vector<uint64_t> PhysicsWorld::StaticKeys() const {
    std::vector<uint64_t> k;
    k.reserve(impl_->statics.size());
    for (const auto& kv : impl_->statics) k.push_back(kv.first);
    return k;
}

void PhysicsWorld::OptimizeBroadPhase() { impl_->system.OptimizeBroadPhase(); }

PhysicsWorld::RayHit PhysicsWorld::RayCast(const Vector3d& origin, const Vector3d& direction, double maxDistance, uint32_t layers) const {
    RayHit out;
    const double len = direction.magnitude();
    if (!(len > 0.0) || !(maxDistance > 0.0)) return out;
    const Vector3d dir = direction * (1.0 / len);
    const JPH::RRayCast ray(ToRVec3(origin), JPH::Vec3(static_cast<float>(dir.x * maxDistance), static_cast<float>(dir.y * maxDistance),
                                                       static_cast<float>(dir.z * maxDistance)));
    JPH::RayCastSettings settings;
    settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    const MaskLayerFilter olf(layers);
    impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, collector, {}, olf);
    if (!collector.HadHit()) return out;
    const JPH::RayCastResult& h = collector.mHit;
    out.hit = true;
    out.body = h.mBodyID.GetIndexAndSequenceNumber();
    out.distance = static_cast<double>(h.mFraction) * maxDistance;
    out.point = origin + dir * out.distance;
    JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), h.mBodyID);
    if (lock.Succeeded()) {
        const JPH::Body& b = lock.GetBody();
        out.userData = b.GetUserData();
        JPH::Vec3 n = b.GetWorldSpaceSurfaceNormal(h.mSubShapeID2, ray.GetPointOnRay(h.mFraction));
        // face the ray origin (a back-face hit reports the triangle normal of its front side)
        if (n.Dot(JPH::Vec3(static_cast<float>(dir.x), static_cast<float>(dir.y), static_cast<float>(dir.z))) > 0.0f) n = -n;
        out.normal = Vector3d(n.GetX(), n.GetY(), n.GetZ());
    }
    return out;
}

size_t PhysicsWorld::OverlapSphere(const Vector3d& centre, double radius, std::vector<BodyId>& out, uint32_t layers) const {
    out.clear();
    JPH::Ref<JPH::SphereShape> sphere = new JPH::SphereShape(static_cast<float>(radius));
    JPH::CollideShapeSettings settings;
    settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const MaskLayerFilter olf(layers);
    // the transform is the shape's WORLD transform; the base offset (also `centre`, for precision) only moves the origin of the
    // returned contact data
    impl_->system.GetNarrowPhaseQueryNoLock().CollideShape(sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(ToRVec3(centre)),
                                                           settings, ToRVec3(centre), collector, {}, olf);
    for (const JPH::CollideShapeResult& r : collector.mHits) out.push_back(r.mBodyID2.GetIndexAndSequenceNumber());
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out.size();
}

// ---- WP-20b: compound cluster bodies and fixed constraints ------------------------------------------------------------------

BodyId PhysicsWorld::CreateCompoundBody(const CompoundBodyDesc& d) {
    Impl& m = *impl_;
    if (m.order.size() >= m.cfg.maxBodies || d.children.empty()) return kInvalidBody;
    // the inner shape: one child as a RotatedTranslatedShape (Jolt's compounds need two or more), else a StaticCompoundShape
    JPH::Ref<JPH::Shape> inner;
    if (d.mutableChildren) {  // WP-29e: children that can be moved later (the colliders under a wheel's suspension)
        JPH::MutableCompoundShapeSettings sc;
        for (const CompoundChild& c : d.children)
            sc.AddShape(JPH::Vec3(c.position.x, c.position.y, c.position.z),
                        JPH::Quat(c.rotation.x, c.rotation.y, c.rotation.z, c.rotation.w).Normalized(), MakeChildShape(c.shape, c.userData, m.MaterialFor(c.shape.material)),
                        c.colliderIndex);
        JPH::ShapeSettings::ShapeResult r = sc.Create();
        if (r.HasError()) {
            log::Warning(std::string("PhysicsWorld::CreateCompoundBody: ") + r.GetError().c_str());
            return kInvalidBody;
        }
        inner = r.Get();
    } else if (d.children.size() == 1) {
        const CompoundChild& c = d.children.front();
        JPH::RotatedTranslatedShapeSettings rts(JPH::Vec3(c.position.x, c.position.y, c.position.z),
                                                JPH::Quat(c.rotation.x, c.rotation.y, c.rotation.z, c.rotation.w).Normalized(),
                                                MakeChildShape(c.shape, c.userData, m.MaterialFor(c.shape.material)));
        JPH::ShapeSettings::ShapeResult r = rts.Create();
        if (r.HasError()) {
            log::Warning(std::string("PhysicsWorld::CreateCompoundBody: ") + r.GetError().c_str());
            return kInvalidBody;
        }
        inner = r.Get();
    } else {
        JPH::StaticCompoundShapeSettings sc;
        for (const CompoundChild& c : d.children)
            sc.AddShape(JPH::Vec3(c.position.x, c.position.y, c.position.z),
                        JPH::Quat(c.rotation.x, c.rotation.y, c.rotation.z, c.rotation.w).Normalized(), MakeChildShape(c.shape, c.userData, m.MaterialFor(c.shape.material)),
                        c.colliderIndex);
        JPH::ShapeSettings::ShapeResult r = sc.Create();
        if (r.HasError()) {
            log::Warning(std::string("PhysicsWorld::CreateCompoundBody: ") + r.GetError().c_str());
            return kInvalidBody;
        }
        inner = r.Get();
    }
    // the centre of mass is the caller's, not the volume centre of the colliders: c_vol + (com - c_vol); com == 0 gives exactly 0
    const JPH::Vec3 innerCom = inner->GetCenterOfMass();
    const JPH::Vec3 com(d.centerOfMass.x, d.centerOfMass.y, d.centerOfMass.z);
    JPH::Ref<JPH::Shape> shape = new JPH::OffsetCenterOfMassShape(inner, com - innerCom);
    const bool isStatic = d.motion == MotionType::Static;
    const JPH::EMotionType mt = isStatic ? JPH::EMotionType::Static
                                         : (d.motion == MotionType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic);
    JPH::BodyCreationSettings bcs(shape, ToRVec3(d.position),
                                  JPH::Quat(static_cast<float>(d.rotation.x), static_cast<float>(d.rotation.y),
                                            static_cast<float>(d.rotation.z), static_cast<float>(d.rotation.w)),
                                  mt, isStatic ? Layers::STATIC : d.ghost ? Layers::GHOST : d.staticOnly ? Layers::DEBRIS : Layers::MOVING);
    if (mt == JPH::EMotionType::Dynamic) {
        bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
        bcs.mMassPropertiesOverride.mMass = static_cast<float>(d.mass);
        bcs.mMassPropertiesOverride.mInertia = InertiaMat(d.inertia);
    }
    bcs.mLinearVelocity = ToVec3(d.linearVelocity);
    bcs.mAngularVelocity = ToVec3(d.angularVelocity);
    bcs.mFriction = d.friction;
    bcs.mRestitution = d.restitution;
    bcs.mLinearDamping = d.linearDamping;
    bcs.mAngularDamping = d.angularDamping;
    bcs.mMaxLinearVelocity = d.maxLinearVelocity;
    bcs.mMaxAngularVelocity = d.maxAngularVelocity;
    bcs.mAllowSleeping = d.allowSleeping;
    bcs.mGravityFactor = 0.0f;
    bcs.mUseManifoldReduction = d.useManifoldReduction;
    bcs.mUserData = d.userData;
    if (d.vesselGroup != 0) {
        bcs.mCollisionGroup.SetGroupFilter(m.filter);
        bcs.mCollisionGroup.SetGroupID(d.vesselGroup);
        bcs.mCollisionGroup.SetSubGroupID(d.sameVesselCollision ? 1u : 0u);
    }
    JPH::BodyID id = m.Bi().CreateAndAddBody(bcs, isStatic ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    if (id.IsInvalid()) return kInvalidBody;
    BodyId raw = id.GetIndexAndSequenceNumber();
    m.order.push_back(raw);
    m.live.insert(raw);
    m.compounds[raw] = Impl::CompoundInfo{inner, innerCom};
    return raw;
}

Vector3d PhysicsWorld::GetCenterOfMassPosition(BodyId id) const {
    return FromRVec3(impl_->Bi().GetCenterOfMassPosition(JPH::BodyID(id)));
}

// WP-29e. The sub-shape positions of a Jolt compound are stored relative to the compound's own centre of mass (mCenterOfMass of the inner
// shape, `innerCom` here); ModifyShape takes positions in the shape's origin frame, the frame CompoundChild::position is given in.
bool PhysicsWorld::SetCompoundChildPoses(BodyId id, const std::vector<CompoundChildPose>& poses) {
    Impl& m = *impl_;
    auto it = m.compounds.find(id);
    if (it == m.compounds.end() || it->second.inner->GetSubType() != JPH::EShapeSubType::MutableCompound) return false;
    if (poses.empty()) return true;
    auto* inner = static_cast<JPH::MutableCompoundShape*>(const_cast<JPH::Shape*>(it->second.inner.GetPtr()));
    JPH::BodyLockWrite lock(m.system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded()) return false;
    for (const CompoundChildPose& p : poses) {
        if (p.index >= inner->GetNumSubShapes()) return false;
        const JPH::Vec3 position(p.position.x, p.position.y, p.position.z);
        const JPH::Quat rotation = JPH::Quat(p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w).Normalized();
        if (p.shape) {
            const uint32_t userData = static_cast<uint32_t>(inner->GetSubShape(p.index).mShape->GetUserData());
            const JPH::Ref<JPH::Shape> shape = MakeChildShape(*p.shape, userData, m.MaterialFor(p.shape->material));
            inner->ModifyShape(p.index, position, rotation, shape);
        } else {
            inner->ModifyShape(p.index, position, rotation);
        }
    }
    // the outer shape's centre of mass is the caller's, unchanged: the previous and the new one are the same
    const JPH::Vec3 com = lock.GetBody().GetShape()->GetCenterOfMass();
    lock.ReleaseLock();
    m.Bi().NotifyShapeChanged(JPH::BodyID(id), com, false, JPH::EActivation::DontActivate);
    return true;
}

bool PhysicsWorld::GetCompoundChildPose(BodyId id, uint32_t index, Vector3f& position, Quaternionf& rotation) const {
    const Impl& m = *impl_;
    auto it = m.compounds.find(id);
    if (it == m.compounds.end() || it->second.inner->GetSubType() != JPH::EShapeSubType::MutableCompound) return false;
    const auto* inner = static_cast<const JPH::MutableCompoundShape*>(it->second.inner.GetPtr());
    if (index >= inner->GetNumSubShapes()) return false;
    const JPH::CompoundShape::SubShape& sub = inner->GetSubShape(index);
    const JPH::Quat rot = sub.GetRotation();
    // SubShape::SetTransform stored positionCOM = position - compoundCOM + rotation * childCOM: back to the origin frame
    const JPH::Vec3 pos = sub.GetPositionCOM() + inner->GetCenterOfMass() - rot * sub.mShape->GetCenterOfMass();
    position = Vector3f(pos.GetX(), pos.GetY(), pos.GetZ());
    rotation = Quaternionf(rot.GetX(), rot.GetY(), rot.GetZ(), rot.GetW());
    return true;
}

void PhysicsWorld::SetMassProperties(BodyId id, double mass, const double inertia[3][3], const Vector3f& centerOfMass) {
    Impl& m = *impl_;
    auto it = m.compounds.find(id);
    if (it == m.compounds.end()) return;
    const JPH::Vec3 com(centerOfMass.x, centerOfMass.y, centerOfMass.z);
    JPH::Ref<JPH::Shape> shape = new JPH::OffsetCenterOfMassShape(it->second.inner, com - it->second.innerCom);
    const JPH::Vec3 comBefore = m.Bi().GetShape(JPH::BodyID(id))->GetCenterOfMass();
    // keeps the body origin in place and moves the centre of mass (Body::UpdateCenterOfMassInternal)
    m.Bi().SetShape(JPH::BodyID(id), shape, false, JPH::EActivation::DontActivate);
    // Jolt constraints keep their points relative to the centre of mass: without this a body held to the world creeps with its burning fuel
    const JPH::Vec3 comMoved = shape->GetCenterOfMass() - comBefore;
    if (comMoved != JPH::Vec3::sZero())
        for (Impl::ConstraintSlot& s : m.constraints)
            if (s.c && (s.a == id || s.b == id)) s.c->NotifyShapeChanged(JPH::BodyID(id), comMoved);
    JPH::BodyLockWrite lock(m.system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return;
    JPH::MassProperties props;
    props.mMass = static_cast<float>(mass);
    props.mInertia = InertiaMat(inertia);
    lock.GetBody().GetMotionProperties()->SetMassProperties(JPH::EAllowedDOFs::All, props);
}

void PhysicsWorld::SetAngularDamping(BodyId id, float damping) {
    JPH::BodyLockWrite lock(impl_->system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return;
    lock.GetBody().GetMotionProperties()->SetAngularDamping(damping);
}

ConstraintId PhysicsWorld::CreateFixedConstraint(BodyId a, BodyId b, const Vector3d& point) {
    Impl& m = *impl_;
    if (!IsValid(a) || !IsValid(b) || a == b) return kInvalidConstraint;
    JPH::FixedConstraintSettings s;
    s.mSpace = JPH::EConstraintSpace::WorldSpace;
    s.mAutoDetectPoint = false;
    s.mPoint1 = s.mPoint2 = ToRVec3(point);
    JPH::TwoBodyConstraint* c = m.Bi().CreateConstraint(&s, JPH::BodyID(a), JPH::BodyID(b));
    if (c == nullptr) return kInvalidConstraint;
    m.system.AddConstraint(c);
    Impl::ConstraintSlot slot;
    slot.c = c;
    slot.a = a;
    slot.b = b;
    m.constraints.push_back(slot);
    ++m.liveConstraints;
    return static_cast<ConstraintId>(m.constraints.size() - 1);
}

// WP-20e: the RB anchor's FixedJoint to the world (Vessel.cs:1162). Body 1 is Jolt's static sFixedToWorld, so the constraint's lambda is
// the impulse on `body` (GetConstraintImpulse's convention: applied to body b).
ConstraintId PhysicsWorld::CreateFixedToWorldConstraint(BodyId body, const Vector3d& point) {
    Impl& m = *impl_;
    if (!IsValid(body) || IsStatic(body)) return kInvalidConstraint;
    JPH::FixedConstraintSettings s;
    s.mSpace = JPH::EConstraintSpace::WorldSpace;
    s.mAutoDetectPoint = false;
    s.mPoint1 = s.mPoint2 = ToRVec3(point);
    JPH::TwoBodyConstraint* c = m.Bi().CreateConstraint(&s, JPH::BodyID(), JPH::BodyID(body));
    if (c == nullptr) return kInvalidConstraint;
    m.system.AddConstraint(c);
    Impl::ConstraintSlot slot;
    slot.c = c;
    slot.a = kInvalidBody;
    slot.b = body;
    m.constraints.push_back(slot);
    ++m.liveConstraints;
    return static_cast<ConstraintId>(m.constraints.size() - 1);
}

void PhysicsWorld::RemoveConstraint(ConstraintId id) {
    Impl& m = *impl_;
    if (id >= m.constraints.size()) return;
    m.RemoveConstraintSlot(m.constraints[id]);
}

size_t PhysicsWorld::ConstraintCount() const { return impl_->liveConstraints; }

void PhysicsWorld::GetConstraintImpulse(ConstraintId id, Vector3d& linear, Vector3d& angular) const {
    linear = Vector3d();
    angular = Vector3d();
    const Impl& m = *impl_;
    if (id >= m.constraints.size() || !m.constraints[id].c) return;
    const Impl::ConstraintSlot& slot = m.constraints[id];
    if (slot.kind == 1) {  // WP-52b hinge
        const auto* hc = static_cast<const JPH::HingeConstraint*>(slot.c.GetPtr());
        // the basis of HingeRotationConstraintPart::CalculateConstraintProperties, recomputed from the set-up rotations with its operations
        const JPH::Mat44 r1 = JPH::Mat44::sRotation(slot.q1Pre), r2 = JPH::Mat44::sRotation(slot.q2Pre);
        const JPH::Vec3 a1 = r1.Multiply3x3(hc->GetConstraintToBody1Matrix().GetAxisX());
        JPH::Vec3 a2 = r2.Multiply3x3(hc->GetConstraintToBody2Matrix().GetAxisX());
        const float dot = a1.Dot(a2);
        if (dot <= 1.0e-3f) {
            JPH::Vec3 perp = a2 - dot * a1;
            if (perp.LengthSq() < 1.0e-6f) perp = a1.GetNormalizedPerpendicular();
            a2 = (0.99f * perp.Normalized() + 0.01f * a1).Normalized();
        }
        const JPH::Vec3 b2 = a2.GetNormalizedPerpendicular();
        const JPH::Vec3 c2 = a2.Cross(b2);
        const JPH::Vector<2> lr = hc->GetTotalLambdaRotation();
        const JPH::Vec3 rot = b2.Cross(a1) * lr[0] + c2.Cross(a1) * lr[1];
        // the AngleConstraintParts (limits, motor) act along body 1's hinge axis (CalculateA1AndTheta: rotation1 * local axis)
        const JPH::Vec3 a1q = slot.q1Pre * hc->GetConstraintToBody1Matrix().GetAxisX();
        const double along = static_cast<double>(hc->GetTotalLambdaRotationLimits()) + static_cast<double>(hc->GetTotalLambdaMotor());
        linear = FromVec3(hc->GetTotalLambdaPosition());
        angular = FromVec3(rot) + FromVec3(a1q) * along;
        return;
    }
    if (slot.kind == 2) {  // WP-52b slider: the slider axis and mN1 / mN2 = rotation1 * the local axes (SliderConstraint::CalculateR1R2U and after)
        const auto* sc = static_cast<const JPH::SliderConstraint*>(slot.c.GetPtr());
        const JPH::Mat44 r1 = JPH::Mat44::sRotation(slot.q1Pre);
        const JPH::Mat44 f1 = sc->GetConstraintToBody1Matrix();
        const JPH::Vec3 ax = r1.Multiply3x3(f1.GetAxisX()), n1 = r1.Multiply3x3(f1.GetAxisY()), n2 = r1.Multiply3x3(f1.GetAxisZ());
        const JPH::Vector<2> lp = sc->GetTotalLambdaPosition();
        const double along = static_cast<double>(sc->GetTotalLambdaPositionLimits()) + static_cast<double>(sc->GetTotalLambdaMotor());
        linear = FromVec3(n1 * lp[0] + n2 * lp[1]) + FromVec3(ax) * along;
        angular = FromVec3(sc->GetTotalLambdaRotation());
        return;
    }
    if (slot.kind == 3) {  // WP-FIX-25 cone: the axes of SwingTwistConstraintPart::CalculateConstraintProperties (the twist's is body 2's own axis, the
                           // limit's is perpendicular to both axes)
        const auto* st = static_cast<const JPH::SwingTwistConstraint*>(slot.c.GetPtr());
        const JPH::Vec3 x1 = (slot.q1Pre * st->GetConstraintToBody1()).RotateAxisX(), x2 = (slot.q2Pre * st->GetConstraintToBody2()).RotateAxisX();
        JPH::Vec3 rot = x2 * st->GetTotalLambdaTwist();
        const JPH::Vec3 swing = x1.Cross(x2);
        if (swing.LengthSq() > 0.0f) rot += swing.Normalized() * st->GetTotalLambdaSwingY();
        linear = FromVec3(st->GetTotalLambdaPosition());
        angular = FromVec3(rot);
        return;
    }
    const auto* fc = static_cast<const JPH::FixedConstraint*>(slot.c.GetPtr());
    linear = FromVec3(fc->GetTotalLambdaPosition());
    angular = FromVec3(fc->GetTotalLambdaRotation());
}

// ---- WP-52b: articulated joints ----------------------------------------------------------------------------------------------------
// The servo's ConfigurableJoint on the reduced model (the motions of ModuleRoboticServoHinge.cs:357-384, ModuleRoboticServoPiston.cs:284-289,
// the rotor's :296-311 and the rotation servo's :353-365): a Jolt hinge / slider whose zero is the caller's coordinate zero.
ConstraintId PhysicsWorld::CreateArticulatedConstraint(BodyId a, BodyId b, const ArticulatedJointDesc& d) {
    Impl& m = *impl_;
    if (!IsValid(a) || !IsValid(b) || a == b) return kInvalidConstraint;
    const Vector3d axis = d.axis.normalized();
    Vector3d normal = d.normal - axis * Vector3d::Dot(d.normal, axis);
    if (normal.sqrMagnitude() < 1e-12) {
        normal = Vector3d(axis.y, -axis.x, 0.0);
        if (normal.sqrMagnitude() < 1e-12) normal = Vector3d(0.0, axis.z, -axis.y);
    }
    normal = normal.normalized();
    JPH::TwoBodyConstraint* c = nullptr;
    uint8_t kind = 0;
    if (d.kind == ArticulatedJointDesc::Kind::Hinge) {
        JPH::HingeConstraintSettings s;
        s.mSpace = JPH::EConstraintSpace::WorldSpace;
        s.mPoint1 = s.mPoint2 = ToRVec3(d.point);
        s.mHingeAxis1 = s.mHingeAxis2 = ToVec3(axis);
        // body b is turned by coordinate0 from its zero: its normal is body a's zero normal turned by coordinate0 about the axis
        const double ca = std::cos(d.coordinate0), sa = std::sin(d.coordinate0);  // std-math-ok: the Jolt side: the hinge zero turned by coordinate0 in double, not a managed KSP statement
        const Vector3d n2 = normal * ca + Vector3d::Cross(axis, normal) * sa;
        s.mNormalAxis1 = ToVec3(normal);
        s.mNormalAxis2 = ToVec3(n2.normalized());
        s.mNumVelocityStepsOverride = static_cast<JPH::uint>(std::clamp(d.velocitySteps, 0, 255));
        s.mNumPositionStepsOverride = static_cast<JPH::uint>(std::clamp(d.positionSteps, 0, 255));
        c = m.Bi().CreateConstraint(&s, JPH::BodyID(a), JPH::BodyID(b));
        kind = 1;
    } else {
        JPH::SliderConstraintSettings s;
        s.mSpace = JPH::EConstraintSpace::WorldSpace;
        s.mAutoDetectPoint = false;
        s.mPoint1 = ToRVec3(d.point - axis * d.coordinate0);  // body a's coordinate origin
        s.mPoint2 = ToRVec3(d.point);
        s.mSliderAxis1 = s.mSliderAxis2 = ToVec3(axis);
        s.mNormalAxis1 = s.mNormalAxis2 = ToVec3(normal);
        s.mNumVelocityStepsOverride = static_cast<JPH::uint>(std::clamp(d.velocitySteps, 0, 255));
        s.mNumPositionStepsOverride = static_cast<JPH::uint>(std::clamp(d.positionSteps, 0, 255));
        c = m.Bi().CreateConstraint(&s, JPH::BodyID(a), JPH::BodyID(b));
        kind = 2;
    }
    if (c == nullptr) return kInvalidConstraint;
    m.system.AddConstraint(c);
    Impl::ConstraintSlot slot;
    slot.c = c;
    slot.a = a;
    slot.b = b;
    slot.kind = kind;
    slot.q1Pre = m.Bi().GetRotation(JPH::BodyID(a));
    slot.q2Pre = m.Bi().GetRotation(JPH::BodyID(b));
    m.constraints.push_back(slot);
    ++m.liveConstraints;
    return static_cast<ConstraintId>(m.constraints.size() - 1);
}

bool PhysicsWorld::IsArticulated(ConstraintId id) const {
    const Impl& m = *impl_;
    return id < m.constraints.size() && m.constraints[id].c && (m.constraints[id].kind == 1 || m.constraints[id].kind == 2);
}

// ---- WP-FIX-25: the free pivot of a claw ---------------------------------------------------------------------------------------------
ConstraintId PhysicsWorld::CreateConeConstraint(BodyId a, BodyId b, const ConeJointDesc& d) {
    Impl& m = *impl_;
    if (!IsValid(a) || !IsValid(b) || a == b) return kInvalidConstraint;
    const auto normalOf = [](const Vector3d& axis, const Vector3d& n) {
        Vector3d r = n - axis * Vector3d::Dot(n, axis);
        if (r.sqrMagnitude() < 1e-12) r = Vector3d::Cross(axis, std::fabs(axis.x) < 0.9 ? Vector3d(1, 0, 0) : Vector3d(0, 1, 0));
        return r.normalized();
    };
    const Vector3d axisA = d.axisA.normalized(), axisB = d.axisB.normalized();
    constexpr double kPi = 3.14159265358979323846;
    JPH::SwingTwistConstraintSettings s;
    s.mSpace = JPH::EConstraintSpace::WorldSpace;
    s.mPosition1 = s.mPosition2 = ToRVec3(d.point);
    s.mTwistAxis1 = ToVec3(axisA);
    s.mPlaneAxis1 = ToVec3(normalOf(axisA, d.normalA));
    s.mTwistAxis2 = ToVec3(axisB);
    s.mPlaneAxis2 = ToVec3(normalOf(axisB, d.normalB));
    s.mSwingType = JPH::ESwingType::Cone;
    s.mNormalHalfConeAngle = s.mPlaneHalfConeAngle = static_cast<float>(std::clamp(d.halfAngle, 0.0, kPi));
    s.mTwistMinAngle = s.mTwistMaxAngle = 0.0f;
    s.mNumVelocityStepsOverride = static_cast<JPH::uint>(std::clamp(d.velocitySteps, 0, 255));
    s.mNumPositionStepsOverride = static_cast<JPH::uint>(std::clamp(d.positionSteps, 0, 255));
    JPH::TwoBodyConstraint* c = m.Bi().CreateConstraint(&s, JPH::BodyID(a), JPH::BodyID(b));
    if (c == nullptr) return kInvalidConstraint;
    m.system.AddConstraint(c);
    Impl::ConstraintSlot slot;
    slot.c = c;
    slot.a = a;
    slot.b = b;
    slot.kind = 3;
    slot.q1Pre = m.Bi().GetRotation(JPH::BodyID(a));
    slot.q2Pre = m.Bi().GetRotation(JPH::BodyID(b));
    m.constraints.push_back(slot);
    ++m.liveConstraints;
    return static_cast<ConstraintId>(m.constraints.size() - 1);
}

namespace {
JPH::MotorSettings DriveMotor(const PhysicsWorld::ArticulatedDrive& d, bool angular) {
    JPH::MotorSettings ms;
    ms.mSpringSettings.mMode = JPH::ESpringMode::StiffnessAndDamping;
    ms.mSpringSettings.mStiffness = static_cast<float>(std::max(0.0, d.spring));
    ms.mSpringSettings.mDamping = static_cast<float>(std::max(0.0, d.damper));
    const float f = static_cast<float>(std::min(std::max(0.0, d.maxForce), 3.4028234663852886e38));
    if (angular) ms.SetTorqueLimit(f);
    else ms.SetForceLimit(f);
    return ms;
}
JPH::SpringSettings LimitSpring(const PhysicsWorld::ArticulatedDrive& d) {
    JPH::SpringSettings ss;  // the default (frequency 0) is a hard limit
    if (d.limitSpring > 0.0) {
        ss.mMode = JPH::ESpringMode::StiffnessAndDamping;
        ss.mStiffness = static_cast<float>(d.limitSpring);
        ss.mDamping = static_cast<float>(std::max(0.0, d.limitDamper));
    }
    return ss;
}
}  // namespace

void PhysicsWorld::SetArticulatedDrive(ConstraintId id, const ArticulatedDrive& d) {
    Impl& m = *impl_;
    if (!IsArticulated(id)) return;
    Impl::ConstraintSlot& slot = m.constraints[id];
    const bool driven = d.spring > 0.0 || d.damper > 0.0;
    if (slot.kind == 1) {
        auto* hc = static_cast<JPH::HingeConstraint*>(slot.c.GetPtr());
        constexpr double kPi = 3.14159265358979323846;
        if (d.limited) {
            hc->SetLimits(static_cast<float>(std::min(0.0, std::max(-kPi, d.limitLo))), static_cast<float>(std::max(0.0, std::min(kPi, d.limitHi))));
            hc->SetLimitsSpringSettings(LimitSpring(d));
        } else {
            hc->SetLimits(-JPH::JPH_PI, JPH::JPH_PI);  // HingeConstraint::SetLimits: [-pi, pi] is no limit
        }
        hc->GetMotorSettings() = DriveMotor(d, true);
        hc->SetMotorState(driven ? JPH::EMotorState::PositionAndVelocity : JPH::EMotorState::Off);
        double t = std::fmod(d.target, 2.0 * kPi);  // the motor's error is CenterAngleAroundZero(theta - target): any representative std-math-ok: the Jolt side: wraps the motor target into (-pi, pi]
        if (t > kPi) t -= 2.0 * kPi;
        if (t < -kPi) t += 2.0 * kPi;
        hc->SetTargetAngle(static_cast<float>(t));
        hc->SetTargetAngularVelocity(static_cast<float>(d.targetVelocity));
    } else {
        auto* sc = static_cast<JPH::SliderConstraint*>(slot.c.GetPtr());
        if (d.limited) {
            sc->SetLimits(static_cast<float>(std::min(0.0, d.limitLo)), static_cast<float>(std::max(0.0, d.limitHi)));
            sc->SetLimitsSpringSettings(LimitSpring(d));
        } else {
            sc->SetLimits(-FLT_MAX, FLT_MAX);  // SliderConstraint::SetLimits: +-FLT_MAX is no limit
        }
        sc->GetMotorSettings() = DriveMotor(d, false);
        sc->SetMotorState(driven ? JPH::EMotorState::PositionAndVelocity : JPH::EMotorState::Off);
        sc->SetTargetPosition(static_cast<float>(d.target));
        sc->SetTargetVelocity(static_cast<float>(d.targetVelocity));
    }
}

double PhysicsWorld::ArticulatedCoordinate(ConstraintId id) const {
    const Impl& m = *impl_;
    if (!IsArticulated(id)) return 0.0;
    const Impl::ConstraintSlot& slot = m.constraints[id];
    if (slot.kind == 1) return static_cast<double>(static_cast<const JPH::HingeConstraint*>(slot.c.GetPtr())->GetCurrentAngle());
    // SliderConstraint::GetCurrentPosition in double: (p2 - p1) . (rotation1 * axis1), the points on the bodies in double
    const JPH::RMat44 t1 = m.Bi().GetCenterOfMassTransform(JPH::BodyID(slot.a));
    const JPH::RMat44 t2 = m.Bi().GetCenterOfMassTransform(JPH::BodyID(slot.b));
    const JPH::Mat44 f1 = slot.c->GetConstraintToBody1Matrix(), f2 = slot.c->GetConstraintToBody2Matrix();
    const Vector3d p1 = FromRVec3(t1 * f1.GetTranslation()), p2 = FromRVec3(t2 * f2.GetTranslation());
    const Vector3d ax = FromVec3(t1.Multiply3x3(f1.GetAxisX()));
    return Vector3d::Dot(p2 - p1, ax);
}

double PhysicsWorld::ArticulatedRate(ConstraintId id) const {
    const Impl& m = *impl_;
    if (!IsArticulated(id)) return 0.0;
    const Impl::ConstraintSlot& slot = m.constraints[id];
    const JPH::BodyID b1(slot.a), b2(slot.b);
    const JPH::RMat44 t1 = m.Bi().GetCenterOfMassTransform(b1);
    const JPH::Mat44 f1 = slot.c->GetConstraintToBody1Matrix();
    const Vector3d ax = FromVec3(t1.Multiply3x3(f1.GetAxisX()));
    const Vector3d w1 = FromVec3(m.Bi().GetAngularVelocity(b1)), w2 = FromVec3(m.Bi().GetAngularVelocity(b2));
    if (slot.kind == 1) return Vector3d::Dot(w2 - w1, ax);
    // d/dt (p2 - p1) . axis1 = (v(p2) - v(p1)) . axis1 + (p2 - p1) . (w1 x axis1)
    const JPH::RMat44 t2 = m.Bi().GetCenterOfMassTransform(b2);
    const Vector3d c1 = FromRVec3(t1.GetTranslation()), c2 = FromRVec3(t2.GetTranslation());
    const Vector3d p1 = FromRVec3(t1 * f1.GetTranslation()), p2 = FromRVec3(t2 * slot.c->GetConstraintToBody2Matrix().GetTranslation());
    const Vector3d vp1 = FromVec3(m.Bi().GetLinearVelocity(b1)) + Vector3d::Cross(w1, p1 - c1);
    const Vector3d vp2 = FromVec3(m.Bi().GetLinearVelocity(b2)) + Vector3d::Cross(w2, p2 - c2);
    return Vector3d::Dot(vp2 - vp1, ax) + Vector3d::Dot(p2 - p1, Vector3d::Cross(w1, ax));
}

// ---- WP-19b: frames of the physics bubble ---------------------------------------------------------------------------------

bool PhysicsWorld::IsStatic(BodyId id) const {
    if (!IsValid(id)) return false;
    return impl_->Bi().GetMotionType(JPH::BodyID(id)) == JPH::EMotionType::Static;
}

size_t PhysicsWorld::TranslateBodies(const Vector3d& delta, bool moving, bool statics) {
    Impl& m = *impl_;
    size_t n = 0;
    for (BodyId id : m.order) {
        const JPH::BodyID b(id);
        const bool isStatic = m.Bi().GetMotionType(b) == JPH::EMotionType::Static;
        if (isStatic ? !statics : !moving) continue;
        // the body origin in double (Body::GetPosition), moved by the double delta: no float rounding of the position
        m.Bi().SetPosition(b, m.Bi().GetPosition(b) + ToRVec3(delta), JPH::EActivation::DontActivate);
        ++n;
    }
    return n;
}

void PhysicsWorld::SetStaticCollisions(bool enabled) {
    impl_->ovb.staticOn = enabled;
    impl_->olp.staticOn = enabled;
}

bool PhysicsWorld::StaticCollisions() const { return impl_->olp.staticOn; }

// ---- WP-29c: the wheel suspension ray (RayCast with an ignore list and the sub-shape user data of the hit) ------------------------------
PhysicsWorld::RayHitShape PhysicsWorld::RayCastIgnoring(const Vector3d& origin, const Vector3d& direction, double maxDistance, uint32_t layers,
                                                        const std::vector<BodyId>& ignore) const {
    RayHitShape out;
    const double len = direction.magnitude();
    if (!(len > 0.0) || !(maxDistance > 0.0)) return out;
    const Vector3d dir = direction * (1.0 / len);
    const JPH::RRayCast ray(ToRVec3(origin), JPH::Vec3(static_cast<float>(dir.x * maxDistance), static_cast<float>(dir.y * maxDistance),
                                                       static_cast<float>(dir.z * maxDistance)));
    JPH::RayCastSettings settings;
    settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    const MaskLayerFilter olf(layers);
    JPH::IgnoreMultipleBodiesFilter bf;
    bf.Reserve(static_cast<JPH::uint>(ignore.size()));
    for (BodyId id : ignore) bf.IgnoreBody(JPH::BodyID(id));
    impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, collector, {}, olf, bf);
    if (!collector.HadHit()) return out;
    const JPH::RayCastResult& h = collector.mHit;
    out.hit = true;
    out.body = h.mBodyID.GetIndexAndSequenceNumber();
    out.distance = static_cast<double>(h.mFraction) * maxDistance;
    out.point = origin + dir * out.distance;
    JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), h.mBodyID);
    if (lock.Succeeded()) {
        const JPH::Body& b = lock.GetBody();
        out.userData = b.GetUserData();
        out.subShapeUserData = static_cast<uint32_t>(b.GetShape()->GetSubShapeUserData(h.mSubShapeID2));
        JPH::Vec3 n = b.GetWorldSpaceSurfaceNormal(h.mSubShapeID2, ray.GetPointOnRay(h.mFraction));
        if (n.Dot(JPH::Vec3(static_cast<float>(dir.x), static_cast<float>(dir.y), static_cast<float>(dir.z))) > 0.0f) n = -n;
        out.normal = Vector3d(n.GetX(), n.GetY(), n.GetZ());
    }
    return out;
}

// ---- WP-32b ----------------------------------------------------------------------------------------------------------------------------

void PhysicsWorld::SetPositionAndRotation(BodyId id, const Vector3d& position, const QuaternionD& rotation) {
    impl_->Bi().SetPositionAndRotation(JPH::BodyID(id), ToRVec3(position), ToQuat(rotation).Normalized(), JPH::EActivation::DontActivate);
}

void PhysicsWorld::SetBodyCollisions(BodyId id, bool enabled) {
    JPH::BodyLockWrite lock(impl_->system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded()) return;
    JPH::CollisionGroup& g = lock.GetBody().GetCollisionGroup();
    if (g.GetGroupFilter() == nullptr) {  // WP-FIX-19: a body of no vessel has the filter only while it does not collide
        if (enabled) return;
        g = JPH::CollisionGroup(impl_->filter, JPH::CollisionGroup::cInvalidGroup, 0);
    } else if (enabled && g.GetGroupID() == JPH::CollisionGroup::cInvalidGroup) {
        g = JPH::CollisionGroup();
        return;
    }
    g.SetSubGroupID((enabled ? 0u : SameVesselGroupFilter::kNoCollision) | (g.GetSubGroupID() & 1u));
}

bool PhysicsWorld::BodyCollisions(BodyId id) const {
    JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), JPH::BodyID(id));
    if (!lock.Succeeded()) return false;
    const JPH::CollisionGroup& g = lock.GetBody().GetCollisionGroup();
    return g.GetGroupFilter() == nullptr || (g.GetSubGroupID() & ~1u) != SameVesselGroupFilter::kNoCollision;
}

void PhysicsWorld::RayCastAll(const Vector3d& origin, const Vector3d& direction, double maxDistance, uint32_t layers, bool backFaces,
                              std::vector<RayHitShape>& out) const {
    out.clear();
    const double len = direction.magnitude();
    if (!(len > 0.0) || !(maxDistance > 0.0)) return;
    const Vector3d dir = direction * (1.0 / len);
    const JPH::RRayCast ray(ToRVec3(origin), ToVec3(dir * maxDistance));
    JPH::RayCastSettings settings;
    settings.mBackFaceModeTriangles = backFaces ? JPH::EBackFaceMode::CollideWithBackFaces : JPH::EBackFaceMode::IgnoreBackFaces;
    settings.mBackFaceModeConvex = JPH::EBackFaceMode::IgnoreBackFaces;
    settings.mTreatConvexAsSolid = true;
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
    const MaskLayerFilter olf(layers);
    impl_->system.GetNarrowPhaseQueryNoLock().CastRay(ray, settings, collector, {}, olf);
    for (const JPH::RayCastResult& h : collector.mHits) {
        RayHitShape r;
        r.hit = true;
        r.body = h.mBodyID.GetIndexAndSequenceNumber();
        r.distance = static_cast<double>(h.mFraction) * maxDistance;
        r.point = origin + dir * r.distance;
        JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), h.mBodyID);
        if (!lock.Succeeded()) continue;
        const JPH::Body& b = lock.GetBody();
        r.userData = b.GetUserData();
        r.subShapeUserData = static_cast<uint32_t>(b.GetShape()->GetSubShapeUserData(h.mSubShapeID2));
        JPH::Vec3 n = b.GetWorldSpaceSurfaceNormal(h.mSubShapeID2, ray.GetPointOnRay(h.mFraction));
        if (n.Dot(ToVec3(dir)) > 0.0f) n = -n;
        r.normal = FromVec3(n);
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const RayHitShape& a, const RayHitShape& b) {
        return std::tie(a.distance, a.body, a.subShapeUserData, a.normal.x, a.normal.y, a.normal.z) <
               std::tie(b.distance, b.body, b.subShapeUserData, b.normal.x, b.normal.y, b.normal.z);
    });
}

void PhysicsWorld::OverlapSphereShapes(const Vector3d& centre, double radius, uint32_t layers, std::vector<ShapeOverlap>& out) const {
    out.clear();
    JPH::Ref<JPH::Shape> sphere = new JPH::SphereShape(static_cast<float>(radius));
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const MaskLayerFilter olf(layers);
    const JPH::RVec3 c = ToRVec3(centre);
    impl_->system.GetNarrowPhaseQueryNoLock().CollideShape(sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(c), settings, c, collector, {}, olf);
    for (const JPH::CollideShapeResult& h : collector.mHits) {
        JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), h.mBodyID2);
        if (!lock.Succeeded()) continue;
        const JPH::Body& b = lock.GetBody();
        ShapeOverlap o;
        o.body = h.mBodyID2.GetIndexAndSequenceNumber();
        o.userData = b.GetUserData();
        o.subShapeUserData = static_cast<uint32_t>(b.GetShape()->GetSubShapeUserData(h.mSubShapeID2));
        out.push_back(o);
    }
    auto key = [](const ShapeOverlap& o) { return std::tie(o.body, o.subShapeUserData); };
    std::sort(out.begin(), out.end(), [&](const ShapeOverlap& a, const ShapeOverlap& b) { return key(a) < key(b); });
    out.erase(std::unique(out.begin(), out.end(), [&](const ShapeOverlap& a, const ShapeOverlap& b) { return key(a) == key(b); }), out.end());
}

void PhysicsWorld::OverlapShapeShapes(const PlacedShape& shape, uint32_t layers, std::vector<ShapeOverlap>& out) const {
    out.clear();
    const JPH::Ref<JPH::Shape> s = MakeChildShape(shape.shape, 0);
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const MaskLayerFilter olf(layers);
    const JPH::RVec3 at = ToRVec3(shape.position);
    const JPH::RMat44 t = JPH::RMat44::sRotationTranslation(ToQuat(shape.rotation).Normalized(), at).PreTranslated(s->GetCenterOfMass());
    impl_->system.GetNarrowPhaseQueryNoLock().CollideShape(s, JPH::Vec3::sReplicate(1.0f), t, settings, at, collector, {}, olf);
    for (const JPH::CollideShapeResult& h : collector.mHits) {
        JPH::BodyLockRead lock(impl_->system.GetBodyLockInterfaceNoLock(), h.mBodyID2);
        if (!lock.Succeeded()) continue;
        const JPH::Body& b = lock.GetBody();
        ShapeOverlap o;
        o.body = h.mBodyID2.GetIndexAndSequenceNumber();
        o.userData = b.GetUserData();
        o.subShapeUserData = static_cast<uint32_t>(b.GetShape()->GetSubShapeUserData(h.mSubShapeID2));
        out.push_back(o);
    }
    auto key = [](const ShapeOverlap& o) { return std::tie(o.body, o.subShapeUserData); };
    std::sort(out.begin(), out.end(), [&](const ShapeOverlap& a, const ShapeOverlap& b) { return key(a) < key(b); });
    out.erase(std::unique(out.begin(), out.end(), [&](const ShapeOverlap& a, const ShapeOverlap& b) { return key(a) == key(b); }), out.end());
}

bool ShapesOverlap(const PlacedShape& a, const PlacedShape& b) {
    JoltAcquire();
    bool hit = false;
    {
        const JPH::Ref<JPH::Shape> sa = MakeChildShape(a.shape, 0), sb = MakeChildShape(b.shape, 0);
        // b's shape in a frame at a's position (the two are near each other: float is enough for the difference)
        const Vector3d d = b.position - a.position;
        const JPH::Mat44 ta = JPH::Mat44::sRotationTranslation(ToQuat(a.rotation).Normalized(), JPH::Vec3::sZero()).PreTranslated(sa->GetCenterOfMass());
        const JPH::Mat44 tb = JPH::Mat44::sRotationTranslation(ToQuat(b.rotation).Normalized(), ToVec3(d)).PreTranslated(sb->GetCenterOfMass());
        JPH::CollideShapeSettings settings;
        JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> collector;
        JPH::CollisionDispatch::sCollideShapeVsShape(sa, sb, JPH::Vec3::sReplicate(1.0f), JPH::Vec3::sReplicate(1.0f), ta, tb, JPH::SubShapeIDCreator(),
                                                     JPH::SubShapeIDCreator(), settings, collector);
        hit = collector.HadHit();
    }
    JoltRelease();
    return hit;
}

bool ShapeRayCast(const PlacedShape& s, const Vector3d& origin, const Vector3d& direction, double maxDistance, double& distance, Vector3d& normal) {
    const double len = direction.magnitude();
    if (!(len > 0.0) || !(maxDistance > 0.0)) return false;
    JoltAcquire();
    bool hit = false;
    {
        const JPH::Ref<JPH::Shape> shape = MakeChildShape(s.shape, 0);
        const JPH::Quat q = ToQuat(s.rotation).Normalized();
        const JPH::Vec3 o = q.Conjugated() * ToVec3(origin - s.position) - shape->GetCenterOfMass();  // the ray in the shape's centre-of-mass frame
        const JPH::Vec3 dir = q.Conjugated() * ToVec3(direction * (maxDistance / len));
        JPH::RayCastResult r;
        if (shape->CastRay(JPH::RayCast(o, dir), JPH::SubShapeIDCreator(), r) && r.mFraction > 0.0f) {
            hit = true;
            distance = static_cast<double>(r.mFraction) * maxDistance;
            normal = FromVec3(q * shape->GetSurfaceNormal(r.mSubShapeID2, o + r.mFraction * dir));
        }
    }
    JoltRelease();
    return hit;
}

uint64_t PhysicsWorld::StateHash() const {
    uint64_t h = 1469598103934665603ull;
    const JPH::BodyInterface& bi = impl_->Bi();
    for (BodyId id : impl_->order) {
        JPH::BodyID b(id);
        JPH::RVec3 p = bi.GetPosition(b);
        JPH::Quat q = bi.GetRotation(b);
        JPH::Vec3 v = bi.GetLinearVelocity(b);
        JPH::Vec3 w = bi.GetAngularVelocity(b);
        const double pd[3] = {static_cast<double>(p.GetX()), static_cast<double>(p.GetY()), static_cast<double>(p.GetZ())};
        const float qf[4] = {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
        const float vf[6] = {v.GetX(), v.GetY(), v.GetZ(), w.GetX(), w.GetY(), w.GetZ()};
        h = Fnv(h, pd, sizeof pd);
        h = Fnv(h, qf, sizeof qf);
        h = Fnv(h, vf, sizeof vf);
    }
    return h;
}

}  // namespace ksp::physics
