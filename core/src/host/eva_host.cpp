// WP-32b: see eva_host.hpp.
//
// How a kerbal sits in the reduced physics model: a vessel of one part, so one Jolt body with the prefab's character colliders as its compound.
//   Transform writes   KerbalEVA writes base.transform in many places (grounded rotation, ladder position, airlock pose). Unity hands a written
//                      Transform to the Rigidbody before the next step; here every script call runs in Call(), which compares the part transform
//                      before and after and moves the body when the script changed it (Push).
//   Rigidbody          velocities and forces go to the vessel's binding (VesselPhysics); before the body exists (FlightEVA sets the velocity of
//                      the instantiated prefab, FlightEVA.cs:221) they are kept and given to it when it is made.
//   ragdoll            APPROXIMATE: Unity runs one Rigidbody per ragdoll node with CharacterJoints; here the kerbal stays one body and only its
//                      colliders change to the nodes'. Tumbling, sliding and the recover test (the root's velocity) work, limbs do not fold.
//   animation clock    APPROXIMATE: legacy Animation's CrossFade / Blend / Play as linear weights and clip times (what the FSM reads:
//                      normalizedTime, length); layer synchronisation is not modelled.
#include "eva_host.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>

#include "host_internal.hpp"
#include "nlohmann/json.hpp"

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/eva/flight_eva.hpp"
#include "ksp/eva/kerbal_eva.hpp"
#include "ksp/eva/retractable_ladder.hpp"
#include "ksp/fsm/kerbal_fsm.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/module_procedural_fairing.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/modules/science_modules.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/physics/collision_enhancer.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/physics/part_forces.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

using namespace ksp::physics;
using KSP::Localization::Localizer;

namespace {

constexpr int kPartTriggersLayer = 21;  // CrewHatchController.cs:91: the hatch ray's mask is 1 << 21

// ---- <extraction_root>/eva/kerbals.json ------------------------------------------------------------------------------------------------------

using Json = nlohmann::json;
float Num(const Json& v) { return static_cast<float>(v.get<double>()); }
Vector3f Vec(const Json& v) { return Vector3f(Num(v.at(0)), Num(v.at(1)), Num(v.at(2))); }
Quaternionf Quat(const Json& v) { return Quaternionf(Num(v.at(0)), Num(v.at(1)), Num(v.at(2)), Num(v.at(3))); }

EvaColliderData ParseCollider(const Json& j) {
    EvaColliderData c;
    c.name = j.at("name").get<std::string>();
    for (const Json& r : j.at("roles")) c.roles.push_back(r.get<std::string>());
    c.ragdollNode = j.at("ragdollNode").get<int>();
    c.underNode = j.at("underNode").get<int>();
    c.layer = j.at("layer").get<int>();
    c.trigger = j.at("isTrigger").get<bool>();
    c.enabled = j.at("enabled").get<bool>();
    c.position = Vec(j.at("position"));
    c.rotation = Quat(j.at("rotation"));
    c.scale = Vec(j.at("scale"));
    c.node.name = c.name;
    c.node.hasTagAndLayer = true;
    c.node.tag = j.at("tag").get<std::string>();
    c.node.layer = c.layer;
    mu::ColliderChunk k;
    const std::string kind = j.at("kind").get<std::string>();
    if (kind == "Capsule") {
        k.kind = mu::ColliderKind::Capsule;
        k.entry = mu::EntryType::CapsuleCollider;
        k.center = Vec(j.at("center"));
        k.radius = Num(j.at("radius"));
        k.height = Num(j.at("height"));
        k.direction = j.at("direction").get<int>();
    } else if (kind == "Sphere") {
        k.kind = mu::ColliderKind::Sphere;
        k.entry = mu::EntryType::SphereCollider;
        k.center = Vec(j.at("center"));
        k.radius = Num(j.at("radius"));
    } else if (kind == "Box") {
        k.kind = mu::ColliderKind::Box;
        k.entry = mu::EntryType::BoxCollider;
        k.center = Vec(j.at("center"));
        k.size = Vec(j.at("size"));
    } else {
        throw std::runtime_error("collider " + c.name + ": kind " + kind);
    }
    c.node.colliders.push_back(k);
    return c;
}

EvaKerbalData ParseKerbal(const Json& j) {
    EvaKerbalData d;
    for (const Json& c : j.at("colliders")) d.colliders.push_back(ParseCollider(c));
    const auto has = [&](const char* role) { return std::any_of(d.colliders.begin(), d.colliders.end(), [&](const EvaColliderData& c) { return c.Has(role); }); };
    if (!has("character") || !has("body")) throw std::runtime_error("no characterColliders / bodyColliders");
    d.layer = std::find_if(d.colliders.begin(), d.colliders.end(), [](const EvaColliderData& c) { return c.Has("character"); })->layer;
    for (const Json& n : j.at("ragdollNodes")) d.nodes.push_back({n.at("name").get<std::string>(), Vec(n.at("position")), n.at("root").get<bool>()});
    d.footPivot = Vec(j.at("footPivot"));
    d.ladderPivot = Vec(j.at("ladderPivot"));
    d.halfHeight = Num(j.at("halfHeight"));
    d.crewCapacity = j.at("crewCapacity").get<int>();
    for (const Json& t : j.at("transforms")) d.transforms.push_back(t.get<std::string>());
    const Json& h = j.at("helmetColliderSetup");
    d.helmetOnRadius = Num(h.at("helmetOnRadius"));
    d.helmetOnCenter = Vec(h.at("helmetOnCenter"));
    d.helmetOffRadius = Num(h.at("helmetOffRadius"));
    d.helmetOffCenter = Vec(h.at("helmetOffCenter"));
    for (const Json& s : j.at("syncLayers")) d.syncLayers.push_back(s.get<int>());
    for (const auto& [name, c] : j.at("clips").items()) d.clips[name] = {Num(c.at("length")), c.at("wrapMode").get<int>()};
    for (const auto& [field, a] : j.at("animations").items()) {
        EvaAnimationData x;
        x.field = field;
        x.animationName = a.at("animationName").get<std::string>();
        x.hasJpVariant = a.at("hasJpVariant").get<bool>();
        x.scaleWithGravity = a.at("scaleWithGravity").get<bool>();
        x.speedAt1Gee = Num(a.at("speedAt1Gee"));
        x.start = Num(a.at("start"));
        x.end = Num(a.at("end"));
        x.weight = Num(a.at("weight"));
        x.layer = a.at("layer").get<int>();
        x.cutAnimationTime = Num(a.at("CutAnimationTime"));
        x.startExpressionTime = Num(a.at("startExpressionTime"));
        d.animations.push_back(std::move(x));
    }
#define KSP_KERBAL_ANIM(n) \
    if (std::none_of(d.animations.begin(), d.animations.end(), [](const EvaAnimationData& a) { return a.field == #n; })) throw std::runtime_error("no animation " #n);
#include "ksp/eva/kerbal_animations.inc"
#undef KSP_KERBAL_ANIM
    return d;
}

// ---- shapes --------------------------------------------------------------------------------------------------------------------------------

ShapeDesc DescOf(const ColliderProxy& c) {
    ShapeDesc d;
    switch (c.kind) {
        case ShapeKind::Sphere: d = ShapeDesc::Sphere(c.radius); break;
        case ShapeKind::Capsule: d = ShapeDesc::Capsule(c.halfHeight, c.radius); break;
        case ShapeKind::ConvexHull: d = ShapeDesc::ConvexHull(c.hull); break;
        default: d = ShapeDesc::Box(c.halfExtents); break;
    }
    return d;
}
PlacedShape Place(const ColliderProxy& c, const PartTransform& t) {
    PlacedShape s;
    s.shape = DescOf(c);
    s.position = Vector3d(t.position + t.rotation * c.center);
    s.rotation = QuaternionD(t.rotation * c.rotation);
    return s;
}
// one collider component as the proxies vessel_physics makes of it (a trigger too: ProxiesFromShapes leaves those out)
std::optional<ColliderProxy> ProxyOf(mu::PartColliderShape shape) {
    shape.trigger = false;
    std::vector<ColliderProxy> p = ProxiesFromShapes({shape});
    if (p.empty()) return std::nullopt;
    return p.front();
}
double RadiusOf(const ShapeDesc& s) {
    switch (s.kind) {
        case ShapeKind::Sphere: return s.radius;
        case ShapeKind::Capsule: return static_cast<double>(s.halfHeight) + s.radius;
        case ShapeKind::ConvexHull: {
            double r = 0.0;
            for (const Vector3f& p : *s.hullPoints) r = std::max(r, static_cast<double>(p.magnitude()));
            return r;
        }
        default: return s.halfExtents.magnitude();
    }
}
// Collider.bounds.ClosestPoint (Collider.ClosestPointOnBounds)
Vector3f ClosestOnBounds(const PlacedShape& s, const Vector3f& p) {
    Vector3d lo(s.position), hi(s.position);
    const auto grow = [&](const Vector3d& w, double r) {
        lo = Vector3d(std::min(lo.x, w.x - r), std::min(lo.y, w.y - r), std::min(lo.z, w.z - r));
        hi = Vector3d(std::max(hi.x, w.x + r), std::max(hi.y, w.y + r), std::max(hi.z, w.z + r));
    };
    const auto at = [&](const Vector3f& l) { return s.position + s.rotation * Vector3d(l); };
    switch (s.shape.kind) {
        case ShapeKind::Sphere: grow(s.position, s.shape.radius); break;
        case ShapeKind::Capsule:
            for (float e : {-1.0f, 1.0f}) grow(at(Vector3f(0.0f, e * s.shape.halfHeight, 0.0f)), s.shape.radius);
            break;
        case ShapeKind::ConvexHull:
            for (const Vector3f& h : *s.shape.hullPoints) grow(at(h), 0.0);
            break;
        default:
            for (int k = 0; k < 8; ++k) {
                const Vector3f& e = s.shape.halfExtents;
                grow(at(Vector3f((k & 1) ? e.x : -e.x, (k & 2) ? e.y : -e.y, (k & 4) ? e.z : -e.z)), 0.0);
            }
    }
    const Vector3d q(p);
    return Vector3d(std::clamp(q.x, lo.x, hi.x), std::clamp(q.y, lo.y, hi.y), std::clamp(q.z, lo.z, hi.z)).ToVector3f();
}

bool SameBits(const PartTransform& a, const PartTransform& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z && a.rotation.x == b.rotation.x &&
           a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w;
}

// Guid.NewGuid() (version 4) from the save environment's randomness, as Part.Undock's (src/parts/part_decouple.cpp)
Guid NewVesselGuid() {
    Guid g;
    for (int i = 0; i < 4; i++) {
        const uint32_t r = static_cast<uint32_t>(SaveEnvironment::Current().NewGuidHashCode());
        for (int k = 0; k < 4; k++) g.bytes[i * 4 + k] = static_cast<uint8_t>(r >> (8 * k));
    }
    g.bytes[7] = static_cast<uint8_t>((g.bytes[7] & 0x0F) | 0x40);
    g.bytes[8] = static_cast<uint8_t>((g.bytes[8] & 0x3F) | 0x80);
    return g;
}

float AstronautComplexLevel() { return ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::AstronautComplex); }

bool IsAlive(const KerbalEVA* eva) {
    const std::vector<KerbalEVA*>& live = KerbalEVA::Live();
    return std::find(live.begin(), live.end(), eva) != live.end();
}

Part* LoadedPart(uint32_t flightId) {
    for (Vessel* v : FlightGlobals::VesselsLoaded)
        if (v != nullptr && v->state != Vessel::State::DEAD)
            for (Part* p : v->parts)
                if (p != nullptr && p->fields.flightID == flightId) return p;
    return nullptr;
}

}  // namespace

bool EvaColliderData::Has(const char* role) const { return std::find(roles.begin(), roles.end(), role) != roles.end(); }

std::shared_ptr<const EvaPrefabData> LoadEvaPrefabData(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + path);
    try {
        const Json doc = Json::parse(f);
        if (doc.at("schema").get<std::string>() != "ksp-ue5-eva/2") throw std::runtime_error("schema is not ksp-ue5-eva/2: extract it again");
        auto out = std::make_shared<EvaPrefabData>();
        out->synthetic = doc.at("synthetic").get<bool>();
        const Json& layers = doc.at("layerCollisionMatrix");
        if (layers.size() != out->layers.size()) throw std::runtime_error("layerCollisionMatrix has not 32 rows");
        for (size_t i = 0; i < out->layers.size(); ++i) out->layers[i] = layers[i].get<uint32_t>();
        for (const auto& [name, k] : doc.at("parts").items()) {
            try {
                out->parts[name] = ParseKerbal(k);
            } catch (const std::exception& e) {
                throw std::runtime_error(name + ": " + e.what());
            }
        }
        return out;
    } catch (const std::exception& e) {
        throw std::runtime_error(path + ": " + e.what());
    }
}

// =================================================================================================================================
// A trigger collider of a part (Ladder, Airlock)
// =================================================================================================================================

struct EvaHost::Trigger {
    EvaCollider collider;  // what KerbalEVA holds pointers to
    int index = 0;
    PlacedShape placed;    // world frame
    double radius = 0.0;
};

// =================================================================================================================================
// The engine side of one kerbal
// =================================================================================================================================

class EvaHost::Engine final : public HeadlessEvaEngine {
public:
    Engine(EvaHost& host, Kerbal& k) : host_(host), k_(k) {}
    ~Engine() override { Unanchor(); }

    VesselPhysics* Binding() const;

    Vector3f RbVelocity() override;
    void SetRbVelocity(const Vector3f& v) override;
    Vector3f RbAngularVelocity() override;
    void SetRbAngularVelocity(const Vector3f& v) override;
    Vector3f RbWorldCenterOfMass() override;
    float RbDrag() override;
    float RbAngularDrag() override;
    void SetRbDrag(float d) override;
    void SetRbMass(float) override {}  // rb.mass follows part.mass (FlightIntegrator.UpdateMassStats, FlightIntegrator.cs:483)
    void AddImpulse(const Vector3f& i) override;
    void AddForce(const Vector3f& f) override;
    void AddTorque(const Vector3f& t) override;
    void RbAddForce(const Vector3f& f, ksp::ForceMode m) override;
    void SetFixedJointAnchor(bool a) override;
    // the ragdoll nodes have no body of their own here: the vessel's forces already act on the one body
    void NodeAddForce(int, const Vector3f&, ksp::ForceMode) override {}
    void NodeSetVelocity(int, const Vector3f&) override {}
    Vector3f NodeVelocity(int) override { return RbVelocity(); }
    void NodeSetActive(int i, bool a) override { HeadlessEvaEngine::NodeSetActive(i, a); shapesChanged_ = true; }
    void SetCharacterCollidersEnabled(bool e) override { shapesChanged_ = shapesChanged_ || e != characterCollidersEnabled; characterCollidersEnabled = e; }
    void SetOtherRagdollCollidersEnabled(bool e) override { shapesChanged_ = shapesChanged_ || e != otherRagdollCollidersEnabled; otherRagdollCollidersEnabled = e; }
    void SetCharacterCollidersTrigger(bool t) override { characterCollidersTrigger = t; ApplyCollisions(); }
    void SetBodyColliderCenterY(float y) override { posesChanged_ = true; bodyCentreSet_ = true; bodyColliderCenterY = y; }

    EvaAnimState* AnimState(const std::string& name) override {
        const auto it = anims.find(name);
        return it != anims.end() ? &it->second : nullptr;
    }
    void AnimCrossFade(const std::string& n, float fade, PlayMode mode) override;
    EvaAnimState* AnimCrossFadeQueued(const std::string& n, float fade, QueueMode queue, PlayMode mode) override;
    void AnimBlend(const std::string& n, float weight, float fade) override;
    void AnimPlay(const std::string& n, PlayMode mode) override;
    void AnimStop(const std::string& n) override;
    void AnimSyncLayer(int) override {}

    Vector3f FootPivotPosition() override;
    Vector3f LadderPivotPosition() override;
    Vector3f ColliderClosestPoint(EvaCollider& c, const Vector3f& p) override;
    bool Raycast(const Vector3f& o, const Vector3f& d, float dist, int mask, EvaRaycastHit& hit) override;
    bool ColliderRaycast(EvaCollider& c, const Vector3f& o, const Vector3f& d, float dist, EvaRaycastHit& hit) override;
    std::vector<EvaRaycastHit> RaycastAllIgnoreSelf(const Vector3f& o, const Vector3f& d, float dist, int mask) override;
    void SetTransformRotationSlerp(const Quaternionf& q, float t) override;
    void TransformLookAt(const Vector3f& p) override;
    void Effect(const std::string& n) override;
    void Named(const std::string&) override {}  // cosmetic: the shell reads the state (kspcore_eva_state) instead

    // ---- the host's half
    bool Enabled(size_t collider) const;
    bool Solid(size_t collider) const;           // it pushes against parts and the ground
    ColliderProxy Shape(size_t collider) const;  // part space, with what the controller changed at run time
    std::vector<ColliderProxy> Solids() const;
    void BodyMade();       // the vessel's body exists now
    void Refresh();        // collider changes of the last script call -> the body
    void StepAnimations(float dt);

private:
    struct Fade {
        float target = 0.0f, rate = 0.0f;  // weight per second; rate 0: at once
    };
    struct Seen {
        float time = 0.0f, normalizedTime = 0.0f, speed = 1.0f, normalizedSpeed = 0.0f;
    };
    struct Queued {
        std::string name;
        float fade = 0.0f;
        PlayMode mode = PlayMode::StopSameLayer;
    };
    void Unanchor();
    void ApplyCollisions();
    void FadeTo(EvaAnimState& s, float weight, float seconds);
    void FadeOthers(const EvaAnimState& s, float seconds, PlayMode mode);

    EvaHost& host_;
    Kerbal& k_;
    std::optional<Vector3f> pendingVelocity_, pendingAngular_;
    bool shapesChanged_ = false, posesChanged_ = false, bodyCentreSet_ = false;
    ConstraintId anchor_ = kInvalidConstraint;
    BodyId anchorBody_ = kInvalidBody;
    std::map<std::string, Fade> fades_;
    std::map<std::string, Seen> seen_;
    std::vector<Queued> queued_;
};

struct EvaHost::Kerbal {
    Part* part = nullptr;
    KerbalEVA* eva = nullptr;
    const EvaKerbalData* data = nullptr;
    PartTransform before;  // the part transform when the running script call began
    std::vector<std::unique_ptr<EvaCollider>> colliders;  // per data collider
    std::unique_ptr<Engine> engine;
    std::vector<std::pair<int, Trigger*>> touching;       // (collider, trigger): OnTriggerExit's memory, in the order they were found
    PartTransform hatch;                                  // the airlock it left through, kept on the ship (StartNonCollidePeriod)
    uint32_t hatchPart = 0;
    int hatchIndex = -1;
    const UnityEngine::Collision* collision = nullptr;    // the message being handled
    std::function<void()> proceed;                        // checkExperiments' question: board and leave the data
};

VesselPhysics* EvaHost::Engine::Binding() const {
    return k_.part->vessel != nullptr ? host_.scene_.bubble->Host().Find(*k_.part->vessel) : nullptr;
}

Vector3f EvaHost::Engine::RbVelocity() {
    if (VesselPhysics* vp = Binding()) return vp->RigidbodyState(*k_.part).velocity;
    return pendingVelocity_.value_or(Vector3f());
}

void EvaHost::Engine::SetRbVelocity(const Vector3f& v) {
    if (VesselPhysics* vp = Binding()) {
        host_.Push(k_);  // the setter re-derives the part transform from the body
        vp->SetPartVelocity(*k_.part, Vector3d(v));
        host_.Snapshot(k_);
    } else {
        pendingVelocity_ = v;
    }
}

Vector3f EvaHost::Engine::RbAngularVelocity() {
    if (VesselPhysics* vp = Binding()) return vp->RigidbodyState(*k_.part).angularVelocity;
    return pendingAngular_.value_or(Vector3f());
}

void EvaHost::Engine::SetRbAngularVelocity(const Vector3f& v) {
    if (VesselPhysics* vp = Binding()) {
        host_.Push(k_);
        vp->SetPartAngularVelocity(*k_.part, Vector3d(v));
        host_.Snapshot(k_);
    } else {
        pendingAngular_ = v;
    }
}

Vector3f EvaHost::Engine::RbWorldCenterOfMass() {
    // from the Transform, which a script may have written since the last step
    return k_.part->partTransform.TransformPoint(k_.part->fields.CoMOffset);
}

float EvaHost::Engine::RbDrag() {
    VesselPhysics* vp = Binding();
    return vp != nullptr ? vp->Drag(*k_.part) : 0.0f;
}
float EvaHost::Engine::RbAngularDrag() {
    VesselPhysics* vp = Binding();
    return vp != nullptr ? vp->AngularDrag(*k_.part) : 0.0f;
}
void EvaHost::Engine::SetRbDrag(float d) {
    if (VesselPhysics* vp = Binding()) vp->SetDrag(*k_.part, d);
}

void EvaHost::Engine::AddImpulse(const Vector3f& i) { PartAddImpulse(*k_.part, Vector3d(i)); }
void EvaHost::Engine::AddForce(const Vector3f& f) { PartAddForce(*k_.part, Vector3d(f)); }
void EvaHost::Engine::AddTorque(const Vector3f& t) { PartAddTorque(*k_.part, Vector3d(t)); }
void EvaHost::Engine::RbAddForce(const Vector3f& f, ksp::ForceMode m) {
    VesselPhysics* vp = Binding();
    if (vp == nullptr) return;
    physics::ForceMode mode = physics::ForceMode::Force;
    if (m == ksp::ForceMode::Acceleration) mode = physics::ForceMode::Acceleration;
    if (m == ksp::ForceMode::Impulse) mode = physics::ForceMode::Impulse;
    if (m == ksp::ForceMode::VelocityChange) mode = physics::ForceMode::VelocityChange;
    vp->AddRigidbodyForce(*k_.part, Vector3d(f), mode);
}

void EvaHost::Engine::Unanchor() {
    if (anchor_ != kInvalidConstraint) host_.scene_.bubble->World().RemoveConstraint(anchor_);
    anchor_ = kInvalidConstraint;
    anchorBody_ = kInvalidBody;
}

// KerbalEVA.cs:5317 AddRBAnchor: a FixedJoint with no connected body
void EvaHost::Engine::SetFixedJointAnchor(bool a) {
    HeadlessEvaEngine::SetFixedJointAnchor(a);
    Unanchor();
    VesselPhysics* vp = Binding();
    if (!a || vp == nullptr) return;
    host_.Push(k_);
    const int c = vp->ClusterOf(*k_.part);
    if (c < 0) return;
    anchorBody_ = vp->ClusterBody(static_cast<size_t>(c));
    anchor_ = host_.scene_.bubble->World().CreateFixedToWorldConstraint(anchorBody_, vp->ClusterCenterOfMass(static_cast<size_t>(c)));
}

bool EvaHost::Engine::Enabled(size_t i) const {
    const EvaColliderData& c = k_.data->colliders[i];
    if (c.Has("helmet") && !k_.eva->helmetColliderPresent) return false;
    if (c.underNode >= 0 && static_cast<size_t>(c.underNode) < nodes.size() && !nodes[static_cast<size_t>(c.underNode)].active) return false;
    bool named = false, on = false;
    const auto by = [&](bool belongs, bool enabled) {
        named = named || belongs;
        on = on || (belongs && enabled);
    };
    by(c.Has("character"), characterCollidersEnabled);
    by(c.Has("otherRagdoll"), otherRagdollCollidersEnabled);
    by(c.Has("ladder"), ladderColliderEnabled);
    return named ? on : c.enabled;
}

// Parts are on layer 0, the ground on 15. The ladder collider is solid but on the part triggers' layer, which neither may meet. A collider that
// meets only one of the two counts as solid for both: the kerbal is one body here.
bool EvaHost::Engine::Solid(size_t i) const {
    const EvaColliderData& c = k_.data->colliders[i];
    return !c.trigger && (host_.data_->Meet(c.layer, 0) || host_.data_->Meet(c.layer, 15));
}

ColliderProxy EvaHost::Engine::Shape(size_t i) const {
    const EvaColliderData& c = k_.data->colliders[i];
    mu::Node node = c.node;
    mu::ColliderChunk& chunk = node.colliders.front();
    if (bodyCentreSet_ && c.Has("body")) chunk.center = Vector3f::up() * bodyColliderCenterY;  // KerbalEVA.cs:7345
    if (c.Has("helmet")) {                                                                       // KerbalEVA.cs:7090
        chunk.radius = k_.eva->helmetColliderRadius;
        chunk.center = k_.eva->helmetColliderCenter;
    }
    std::vector<mu::PartColliderShape> s;
    mu::AppendNodeColliderShapes(node, c.name, c.position, c.rotation, c.scale, s);
    return *ProxyOf(s.front());
}

std::vector<ColliderProxy> EvaHost::Engine::Solids() const {
    // KerbalEVA.cs:3270-3290: the part's own PhysicMaterial, or the global one (PhysicsGlobals.UpdateKerbalEVAPhysicsMaterial)
    PhysicMaterialDesc m;
    if (k_.eva->physicMaterial && !k_.eva->useGlobalPhysicMaterial()) {
        const KerbalEVA::PhysicMaterialData& d = *k_.eva->physicMaterial;
        m = PhysicMaterialDesc{d.dynamicFriction, d.staticFriction, d.bounciness, d.frictionCombine, d.bounceCombine};
    } else {
        m = PhysicMaterialDesc{PhysicsGlobals::KerbalEVADynamicFriction(), PhysicsGlobals::KerbalEVAStaticFriction(), PhysicsGlobals::KerbalEVABounciness(),
                               static_cast<int>(PhysicsGlobals::KerbalEVAFrictionCombine()), static_cast<int>(PhysicsGlobals::KerbalEVABounceCombine())};
    }
    const auto material = std::make_shared<const PhysicMaterialDesc>(m);
    std::vector<ColliderProxy> out;
    const auto collect = [&](auto&& wanted) {
        for (size_t i = 0; i < k_.data->colliders.size(); ++i)
            if (Solid(i) && wanted(i)) {
                out.push_back(Shape(i));
                out.back().material = material;
            }
    };
    collect([&](size_t i) { return Enabled(i); });
    if (out.empty()) collect([&](size_t i) { return k_.data->colliders[i].Has("character"); });  // a body needs a shape; ApplyCollisions turns it off
    return out;
}

void EvaHost::Engine::ApplyCollisions() {
    VesselPhysics* vp = Binding();
    const int c = vp != nullptr ? vp->ClusterOf(*k_.part) : -1;
    if (c < 0) return;
    bool any = false;
    for (size_t i = 0; i < k_.data->colliders.size(); ++i) any = any || (Solid(i) && Enabled(i));
    // isTrigger on every character collider: no contacts (the ragdoll colliders are off then)
    host_.scene_.bubble->World().SetBodyCollisions(vp->ClusterBody(static_cast<size_t>(c)), any && !characterCollidersTrigger);
}

void EvaHost::Engine::BodyMade() {
    if (pendingVelocity_) SetRbVelocity(*std::exchange(pendingVelocity_, std::nullopt));
    if (pendingAngular_) SetRbAngularVelocity(*std::exchange(pendingAngular_, std::nullopt));
    ApplyCollisions();
}

void EvaHost::Engine::Refresh() {
    VesselPhysics* vp = Binding();
    if (vp == nullptr) return;
    if (posesChanged_ && !shapesChanged_) shapesChanged_ = vp->SetPartColliderPoses(*k_.part, Solids()) == VesselPhysics::ColliderUpdate::Mismatch;
    if (shapesChanged_) {
        Unanchor();
        vp->Rebuild();
        ApplyCollisions();
        host_.Snapshot(k_);
    }
    shapesChanged_ = posesChanged_ = false;
    // the body was rebuilt under a standing anchor (this, a rebind): make it again
    const int c = vp->ClusterOf(*k_.part);
    if (anchored && c >= 0 && vp->ClusterBody(static_cast<size_t>(c)) != anchorBody_) SetFixedJointAnchor(true);
}

// ---- Animation (UnityEngine.Animation, legacy) ---------------------------------------------------------------------------------------------

void EvaHost::Engine::FadeTo(EvaAnimState& s, float weight, float seconds) {
    if (!(seconds > 0.0f)) {
        s.weight = weight;
        fades_.erase(s.name);
        if (weight == 0.0f) s.enabled = false;
        return;
    }
    fades_[s.name] = {weight, std::fabs(weight - s.weight) / seconds};
}

void EvaHost::Engine::FadeOthers(const EvaAnimState& s, float seconds, PlayMode mode) {
    for (auto& [name, o] : anims)
        if (o.enabled && &o != &s && (mode == PlayMode::StopAll || o.layer == s.layer)) FadeTo(o, 0.0f, seconds);
}

void EvaHost::Engine::AnimCrossFade(const std::string& n, float fade, PlayMode mode) {
    EvaAnimState* s = AnimState(n);
    if (s == nullptr) return;
    FadeOthers(*s, fade, mode);
    if (!s->enabled) {
        s->time = s->normalizedTime = 0.0f;
        s->weight = 0.0f;
        s->enabled = true;
    }
    FadeTo(*s, 1.0f, fade);
}

EvaAnimState* EvaHost::Engine::AnimCrossFadeQueued(const std::string& n, float fade, QueueMode queue, PlayMode mode) {
    if (queue == QueueMode::PlayNow) AnimCrossFade(n, fade, mode);
    else queued_.push_back({n, fade, mode});
    return AnimState(n);
}

void EvaHost::Engine::AnimBlend(const std::string& n, float weight, float fade) {
    EvaAnimState* s = AnimState(n);
    if (s == nullptr) return;
    if (!s->enabled) {
        s->time = s->normalizedTime = 0.0f;
        s->weight = 0.0f;
        s->enabled = true;
    }
    FadeTo(*s, weight, fade);
}

void EvaHost::Engine::AnimPlay(const std::string& n, PlayMode mode) { AnimCrossFade(n, 0.0f, mode); }

void EvaHost::Engine::AnimStop(const std::string& n) {
    if (EvaAnimState* s = AnimState(n)) {
        s->enabled = false;
        s->time = s->normalizedTime = s->weight = 0.0f;
        fades_.erase(n);
    }
}

void EvaHost::Engine::StepAnimations(float dt) {
    const auto ends = [this](const std::string& name) {  // WrapMode.Once, and Default: a legacy clip that nothing tells to loop plays once
        const auto c = k_.data->clips.find(name);
        return c != k_.data->clips.end() && (c->second.wrapMode == 1 || c->second.wrapMode == 0);
    };
    for (auto& [name, s] : anims) {
        Seen& was = seen_[name];
        // time / normalizedTime and speed / normalizedSpeed are two views of one value: the one a script wrote since the last pass counts
        if (s.normalizedTime != was.normalizedTime) s.time = f32store(fx(s.normalizedTime) * fx(s.length));
        if (s.normalizedSpeed != was.normalizedSpeed) s.speed = f32store(fx(s.normalizedSpeed) * fx(s.length));
        if (s.enabled && animEnabled) {
            s.time = f32store(fx(s.time) + fx(dt) * fx(s.speed));
            if (const auto f = fades_.find(name); f != fades_.end()) {
                s.weight = Mathf::MoveTowards(s.weight, f->second.target, f32store(fx(f->second.rate) * fx(dt)));
                if (s.weight == f->second.target) {
                    if (s.weight == 0.0f) s.enabled = false;
                    fades_.erase(f);
                }
            }
            if (ends(name) && s.time >= s.length) {
                s.enabled = false;
                s.time = s.weight = 0.0f;
                fades_.erase(name);
            }
        }
        s.normalizedTime = s.length > 0.0f ? f32store(fx(s.time) / fx(s.length)) : 0.0f;
        s.normalizedSpeed = s.length > 0.0f ? f32store(fx(s.speed) / fx(s.length)) : 0.0f;
        was = {s.time, s.normalizedTime, s.speed, s.normalizedSpeed};
    }
    // QueueMode.CompleteOthers: once nothing else of the layer has more than the fade left
    for (size_t i = 0; i < queued_.size();) {
        const EvaAnimState* q = AnimState(queued_[i].name);
        bool waits = false;
        for (const auto& [name, o] : anims) {
            waits = waits || (q != nullptr && o.enabled && &o != q && o.layer == q->layer && !(ends(name) && fx(o.length) - fx(o.time) <= fx(queued_[i].fade)));
        }
        if (waits) {
            ++i;
            continue;
        }
        const Queued next = queued_[i];
        queued_.erase(queued_.begin() + static_cast<std::ptrdiff_t>(i));
        AnimCrossFade(next.name, next.fade, next.mode);
    }
}

// ---- transforms and queries ------------------------------------------------------------------------------------------------------------------

Vector3f EvaHost::Engine::FootPivotPosition() { return k_.part->partTransform.TransformPoint(k_.data->footPivot); }
Vector3f EvaHost::Engine::LadderPivotPosition() { return k_.part->partTransform.TransformPoint(k_.data->ladderPivot); }

Vector3f EvaHost::Engine::ColliderClosestPoint(EvaCollider& c, const Vector3f& p) {
    for (const auto& [key, t] : host_.triggers_)
        if (&t->collider == &c) return ClosestOnBounds(t->placed, p);
    return c.pose.position;
}

bool EvaHost::Engine::Raycast(const Vector3f& o, const Vector3f& d, float dist, int mask, EvaRaycastHit& hit) {
    return host_.Ray(&k_, o, d, dist, mask, false, hit);
}

bool EvaHost::Engine::ColliderRaycast(EvaCollider& c, const Vector3f& o, const Vector3f& d, float dist, EvaRaycastHit& hit) {
    for (const auto& [key, t] : host_.triggers_) {
        if (&t->collider != &c) continue;
        double at = 0.0;
        Vector3d normal;
        if (!ShapeRayCast(t->placed, Vector3d(o), Vector3d(d), dist, at, normal)) return false;
        hit.collider = &c;
        hit.distance = static_cast<float>(at);
        hit.point = o + d.normalized() * hit.distance;
        hit.normal = normal.ToVector3f();
        return true;
    }
    return host_.Ray(&k_, o, d, dist, ~0, true, hit) && hit.collider == &c;
}

std::vector<EvaRaycastHit> EvaHost::Engine::RaycastAllIgnoreSelf(const Vector3f& o, const Vector3f& d, float dist, int mask) {
    EvaRaycastHit hit;  // its callers read the nearest one (KerbalEVA.cs:6849)
    if (!host_.Ray(&k_, o, d, dist, mask, true, hit)) return {};
    return {hit};
}

// native Quaternion.Slerp; the arc of one frame is small, where it and the normalized Lerp agree to second order (welding only)
void EvaHost::Engine::SetTransformRotationSlerp(const Quaternionf& q, float t) {
    k_.part->partTransform.rotation = cameras::NativeLerp(k_.part->partTransform.rotation, q, t);
}

void EvaHost::Engine::TransformLookAt(const Vector3f& p) {
    k_.part->partTransform.rotation = UnityNative::LookRotation(p - k_.part->partTransform.position, Vector3f::up());
}

void EvaHost::Engine::Effect(const std::string& n) { k_.part->Effect(n); }

// =================================================================================================================================
// The process-wide seams, set from the first kerbal on
// =================================================================================================================================

struct EvaHost::Hooks {
    CoroutineScheduler* scheduler = ScienceEnvironment::scheduler;
    std::function<uint32_t()> uniquePersistentId = InventoryEnvironment::uniquePersistentId;
    std::unique_ptr<GameVariables> gameVariables;  // the persistent scene's object (GameVariables.cs:80), when the process has none
    std::function<bool(PartModule&, const std::string&)> hasModelTransform = DeployablesEnvironment::hasModelTransform;
    bool recordDispatch = false;
    bool scienceDefinitions = false;
};

EvaHost::EvaHost(EvaHostScene scene) : scene_(std::move(scene)) {
    // Part.Start of a kerbal's part (a save has a kerbal outside): its engine before the first OnStart. The flight's end clears FlightScene::hooks.
    FlightScene::hooks.beforePartsStart = [this, prev = FlightScene::hooks.beforePartsStart](Vessel& v) {
        if (prev) prev(v);
        for (Part* p : v.parts)
            if (p != nullptr && p->isKerbalEVA() && !p->fields.started) Attach(*p);
    };
}

EvaHost::~EvaHost() {
    for (const std::unique_ptr<Kerbal>& k : kerbals_)
        if (IsAlive(k->eva)) k->eva->engine = nullptr;
    kerbals_.clear();
    gone_.clear();
    if (!active_) return;
    KerbalEVA::UninstallHostHooks();
    // The career host has reset the environment by now (EndScene); its scheduler goes with the sim and must not come back. The kerbals'
    // prefabs are destroyed after the sim and stop their coroutines there.
    if (ScienceEnvironment::scheduler == &scheduler_) ScienceEnvironment::scheduler = hooks_->scheduler;
    InventoryEnvironment::uniquePersistentId = hooks_->uniquePersistentId;
    DeployablesEnvironment::hasModelTransform = hooks_->hasModelTransform;
    scene_.bubble->Contacts().recordDispatch = hooks_->recordDispatch;
    if (hooks_->scienceDefinitions) {
        ScienceEnvironment::getConfigNodes = nullptr;
        ResearchAndDevelopment::ResetStatics();
    }
    EvaEnvironment::Reset();
    FlightEvaEnvironment::Reset();
    FlightEVA::Spawn = nullptr;
}

const EvaPrefabData* EvaHost::Data(std::string& error) {
    if (!dataTried_) {
        dataTried_ = true;
        const std::string path = scene_.extractionRoot.empty() ? std::string() : scene_.extractionRoot + "/" + kEvaKerbalDataFile;
        try {
            if (path.empty()) throw std::runtime_error("no extraction_root is configured");
            data_ = LoadEvaPrefabData(path);
        } catch (const std::exception& e) {
            dataError_ = std::string("no kerbal prefab data (write it with core/tools/wp32b/extract_eva_kerbals.py): ") + e.what();
            log::Warning("[EvaHost]: " + dataError_);
        }
    }
    error = dataError_;
    return data_.get();
}

void EvaHost::Activate() {
    if (active_) return;
    active_ = true;
    hooks_ = std::make_unique<Hooks>();
    hooks_->recordDispatch = scene_.bubble->Contacts().recordDispatch;
    ScienceEnvironment::scheduler = &scheduler_;
    scene_.bubble->Contacts().recordDispatch = true;
    if (GameVariables::Instance == nullptr) hooks_->gameVariables = std::make_unique<GameVariables>();
    if (!ScienceEnvironment::getConfigNodes) {  // the kerbal's experiments: the definitions the ship's modules did not find are read again
        hooks_->scienceDefinitions = true;
        ScienceEnvironment::getConfigNodes = [](std::string_view type) { return ProcessGameData().database.GetConfigNodes(type); };
        ResearchAndDevelopment::ResetStatics();
    }
    KerbalEVA::InstallHostHooks();
    PhysicsBubble& bubble = *scene_.bubble;

    if (!InventoryEnvironment::uniquePersistentId)
        InventoryEnvironment::uniquePersistentId = [] { return SaveEnvironment::Current().persistentIds.GetUniquepersistentId(); };

    // Part.FindModelTransform on a kerbal: the prefab's own hierarchy (its part has no model file)
    DeployablesEnvironment::hasModelTransform = [this, prev = hooks_->hasModelTransform](PartModule& m, const std::string& name) {
        const Kerbal* k = Of(dynamic_cast<const Part*>(m.part));
        if (k == nullptr) return prev && prev(m, name);
        return std::find(k->data->transforms.begin(), k->data->transforms.end(), name) != k->data->transforms.end();
    };

    EvaEnvironment::Reset();
    EvaEnvironment::postScreenMessage = [this](const std::string& text, float duration, int style) {
        constexpr int kKerbalEva = 9;  // ScreenMessageStyle.KERBAL_EVA: the key prompts, posted again every frame for 0.1 s
        if (style != kKerbalEva) scene_.screenMessage(text, duration);
        else if (prompts_.find(text) == std::string::npos) prompts_ += prompts_.empty() ? text : "\n" + text;
    };
    EvaEnvironment::cameraReferenceUp = [this] {
        FlightCamera* c = scene_.camera();
        return c != nullptr ? c->getReferenceFrame() * Vector3f::up() : Vector3f::up();
    };
    EvaEnvironment::cameraForward = [this] {
        FlightCamera* c = scene_.camera();
        return c != nullptr ? c->GetCameraTransform().rotation() * Vector3f::forward() : Vector3f::forward();
    };
    EvaEnvironment::canBoard = [] {
        Game* game = HighLogic::CurrentGame();
        return game == nullptr || game->Parameters->Flight.CanBoard;
    };
    EvaEnvironment::isExpansionInstalled = [](const std::string& name) { return SaveEnvironment::Current().IsExpansionInstalled(name); };
    // the statements of KerbalEVA that call into Part / FlightInputHandler (named in the port)
    EvaEnvironment::named = [this](const std::string& what) {
        if (what == "FlightInputHandler.ResumeVesselCtrlState") {
            if (FlightGlobals::ActiveVessel != nullptr) FlightInputHandler::ResumeVesselCtrlState(FlightGlobals::ActiveVessel);
        } else if (what == "FlightInputHandler.SetNeutralControls") {
            FlightInputHandler::SetNeutralControls();
        } else if (what.rfind("part.", 0) == 0) {
            for (const std::unique_ptr<Kerbal>& k : kerbals_) {
                if (k->collision == nullptr) continue;
                if (what == "part.HandleCollision") k->part->HandleCollision(*k->collision);
                else if (what == "part.LandedCollisionChecks") k->part->LandedCollisionChecks(*k->collision);
                else if (what == "part.OnCollisionExit") k->part->OnCollisionExit(*k->collision);
            }
        }
    };

    FlightEvaEnvironment::Reset();
    FlightEvaEnvironment::raycast = [this](const Vector3f& o, const Vector3f& d, float dist, int mask) {
        EvaRaycastHit hit;
        HatchHit out;
        out.hit = Ray(nullptr, o, d, dist, mask, false, hit, &out.part);
        return out;
    };
    FlightEvaEnvironment::overlapSphere = [this, &bubble](const Vector3f& c, float r, int) {
        std::vector<PhysicsWorld::ShapeOverlap> found;
        bubble.World().OverlapSphereShapes(bubble.PhysicsFromWorld(Vector3d(c)), r, PhysicsWorld::kLayerMoving, found);
        std::vector<HatchOverlap> out;
        for (const PhysicsWorld::ShapeOverlap& o : found)
            for (const std::unique_ptr<VesselPhysics>& b : bubble.Host().Bindings())
                if (b->ClusterOfBody(o.body) >= 0) out.push_back({b->PartAt(o.subShapeUserData), false});
        return out;
    };
    FlightEvaEnvironment::airlockTransforms = [this](Part& p) {
        std::vector<const PartTransform*> out;
        for (Trigger* t : PartTriggers(p, "Airlock")) out.push_back(&t->collider.pose);
        return out;
    };
    FlightEvaEnvironment::partAirlock = [this](Part& p) -> const PartTransform* {  // Part.cs:1654: the first collider tagged Airlock
        const std::vector<Trigger*> t = PartTriggers(p, "Airlock");
        return t.empty() ? nullptr : &t.front()->collider.pose;
    };
    FlightEvaEnvironment::fairingCappedNoInterstage = [](Part& p) {
        auto* m = dynamic_cast<ModuleProceduralFairing*>(p.FindModuleOfClass("ModuleProceduralFairing"));
        return m != nullptr && m->Get<uint32_t>("interstageCraftID") == 0 && m->Get<bool>("isCapped");
    };
    FlightEvaEnvironment::instantiateKerbalEVA = [this](ProtoCrewMember& pcm) -> KerbalEVA* {
        const AvailablePart* ap = SaveEnvironment::Current().getPartInfoByName(pcm.GetKerbalEVAPartName());
        if (ap == nullptr || !ap->partPrefab) return nullptr;
        CollisionEnhancer::bypass = true;  // FlightEVA.cs:204: until the next origin shift
        spawning_ = Part::Instantiate(*ap->partPrefab);
        spawning_->partInfo = ap;  // PartLoader.cs:959 sets it on the prefab
        // Part.orgRot (Part.cs:263): FlightEVA leaves the prefab's serialized value (not in the data; a Quaternion field's default is all
        // zero, which a Transform takes as no rotation). The root part of a vessel is at the vessel's own pose: identity.
        spawning_->fields.orgRot = Quaternionf::identity();
        auto* eva = dynamic_cast<KerbalEVA*>(spawning_->FindModuleOfClass("KerbalEVA"));
        if (eva != nullptr) Attach(*spawning_);
        return eva;
    };
    FlightEvaEnvironment::addVessel = [this](KerbalEVA& eva) {
        Vessel* v = Vessel::SpawnVessel();
        Part* root = eva.PartPtr();
        v->rootPart = root;
        root->vessel = v;
        v->Initialize();
        std::vector<std::unique_ptr<Part>> owned;
        owned.push_back(std::move(spawning_));
        v->AcceptOwnedParts(std::move(owned));
        return v;
    };
    FlightEvaEnvironment::newGuid = NewVesselGuid;
    FlightEvaEnvironment::pointVelocity = [&bubble](Part& p, const Vector3f& point) {
        Part* rb = RigidBodyPart(&p);
        VesselPhysics* vp = rb != nullptr && rb->vessel != nullptr ? bubble.Host().Find(*rb->vessel) : nullptr;
        if (vp == nullptr) return Vector3f();
        const PartRigidbodyState s = vp->RigidbodyState(*rb);
        return s.velocity + Vector3f::Cross(s.angularVelocity, point - s.worldCenterOfMass);
    };
    FlightEvaEnvironment::partAngularVelocity = [&bubble](Part& p) {
        Part* rb = RigidBodyPart(&p);
        VesselPhysics* vp = rb != nullptr && rb->vessel != nullptr ? bubble.Host().Find(*rb->vessel) : nullptr;
        return vp != nullptr ? vp->RigidbodyState(*rb).angularVelocity : Vector3f();
    };
    FlightEvaEnvironment::uniqueFlightID = [] {
        Game* game = HighLogic::CurrentGame();
        return ShipConstruction::GetUniqueFlightID(game != nullptr ? game->flightState.get() : nullptr);
    };
    FlightEvaEnvironment::mainBodyAt = [](const Vector3f& p) { return FlightGlobals::getMainBody(Vector3d(p)); };
    FlightEvaEnvironment::setNeutralControls = [] { FlightInputHandler::SetNeutralControls(); };
    flightEva_ = std::make_unique<FlightEVA>();

    // MonoBehaviour.FixedUpdate of the kerbals: with the part modules', before FlightIntegrator.FixedUpdate takes the part forces
    FlightScene::hooks.beforeFlightIntegrator = [this, prev = FlightScene::hooks.beforeFlightIntegrator] {
        if (prev) prev();
        FixedUpdateKerbals();
    };
}

// The prefab's serialized values and the engine side for a kerbal's part, before its OnStart
void EvaHost::Attach(Part& part) {
    auto* eva = dynamic_cast<KerbalEVA*>(part.FindModuleOfClass("KerbalEVA"));
    std::string error;
    const EvaPrefabData* data = eva != nullptr && Of(&part) == nullptr ? Data(error) : nullptr;
    if (data == nullptr || part.partInfo == nullptr) return;
    const auto it = data->parts.find(part.partInfo->name);
    if (it == data->parts.end()) return;
    Activate();
    part.fields.CrewCapacity = it->second.crewCapacity;  // serialized in the prefab, not in the part config; Part.AddCrewmember (Part.cs:2283) needs the seat
    auto k = std::make_unique<Kerbal>();
    k->part = &part;
    k->eva = eva;
    k->data = &it->second;
    k->before = part.partTransform;
    k->engine = std::make_unique<Engine>(*this, *k);
    Kerbal* kp = k.get();
    const EvaKerbalData& d = *k->data;
    eva->engine = k->engine.get();
    for (const EvaColliderData& c : d.colliders) {
        k->colliders.push_back(std::make_unique<EvaCollider>());
        EvaCollider& e = *k->colliders.back();
        e.tag = c.node.tag;
        e.layer = c.layer;
        e.isTrigger = c.trigger;
        e.part = &part;
        e.hasRigidbody = true;
        if (c.Has("character")) eva->characterColliders.push_back(&e);
        if (c.Has("otherRagdoll")) eva->otherRagdollColliders.push_back(&e);
    }
    eva->ragdollNodes.resize(d.nodes.size());
    eva->ragdollNodeColliders.assign(d.nodes.size(), nullptr);
    k->engine->nodes.resize(d.nodes.size());
    for (size_t i = 0; i < d.nodes.size(); ++i) eva->ragdollNodeRootFlags.push_back(d.nodes[i].root);
    for (size_t i = 0; i < d.colliders.size(); ++i)
        if (const int n = d.colliders[i].ragdollNode; n >= 0 && static_cast<size_t>(n) < d.nodes.size()) eva->ragdollNodeColliders[static_cast<size_t>(n)] = k->colliders[i].get();
    eva->halfHeight = d.halfHeight;
    eva->HasColliderLadder = std::any_of(d.colliders.begin(), d.colliders.end(), [](const EvaColliderData& c) { return c.Has("ladder"); });
    eva->helmetColliderPresent = std::any_of(d.colliders.begin(), d.colliders.end(), [](const EvaColliderData& c) { return c.Has("helmet"); });
    eva->helmetColliderSetup.helmetOnRadius = eva->helmetColliderRadius = d.helmetOnRadius;
    eva->helmetColliderSetup.helmetOnCenter = eva->helmetColliderCenter = d.helmetOnCenter;
    eva->helmetColliderSetup.helmetOffRadius = d.helmetOffRadius;
    eva->helmetColliderSetup.helmetOffCenter = d.helmetOffCenter;
    for (const auto& [name, c] : d.clips) {
        EvaAnimState s;
        s.name = name;
        s.length = c.length;
        k->engine->anims[name] = s;
    }
    KerbalAnimationManager& m = eva->Animations();
    m.syncLayers = d.syncLayers;
    for (const EvaAnimationData& a : d.animations) {
        KerbalAnimationState* s = nullptr;
#define KSP_KERBAL_ANIM(n) \
    if (a.field == #n) s = &m.n;
#include "ksp/eva/kerbal_animations.inc"
#undef KSP_KERBAL_ANIM
        if (s == nullptr) continue;
        // a state without its clip: KSP logs it (KerbalAnimationManager.cs:184) and its next use is a NullReferenceException; here an empty state
        for (const std::string& n : {a.animationName, "jp_" + a.animationName})
            if (n == a.animationName || a.hasJpVariant) k->engine->anims[n].name = n;
        s->animationName = a.animationName;
        s->hasJpVariant = a.hasJpVariant;
        s->scaleWithGravity = a.scaleWithGravity;
        s->speedAt1Gee = a.speedAt1Gee;
        s->start = a.start;
        s->end = a.end;
        s->weight = a.weight;
        s->layer = a.layer;
        s->CutAnimationTime = a.cutAnimationTime;
        s->startExpressionTime = a.startExpressionTime;
    }
    PhysicsBubble& bubble = *scene_.bubble;
    eva->realtimeSinceStartup = [this] { return realtime_; };
    eva->astronautComplexLevel = AstronautComplexLevel;
    eva->partExplode = [](Part& p) { p.explode(); };
    eva->partBuoyancyDisplacement = [&bubble, &part] {
        const PartBuoyancy* b = bubble.Contacts().Buoyancy(part);
        return b != nullptr ? b->displacement : 0.0;
    };
    eva->fromPartVelocity = [](Part& p) { return FlightEvaEnvironment::pointVelocity(p, p.partTransform.TransformPoint(p.fields.CoMOffset)); };
    eva->vesselGetHeightFromSurface = [this, kp] {
        GroundRay(*kp);
        return kp->part->vessel->heightFromSurface;
    };
    eva->vesselGetGroundLevelAngle = [this, kp](Vessel&) { GroundRay(*kp); };
    // no flag vessel yet (FlagSite.CreateFlag, FlagSite.cs): the button would only use up the kerbal's flag, so it is not offered
    if (BaseEvent* plant = eva->Events()["PlantFlag"]) plant->guiActive = EvaEnvironment::flagCreate != nullptr;
    // KerbalEVA.cs:6646 checkExperiments
    const auto containers = [](Part& p) {
        std::vector<IScienceDataContainer*> out;
        for (size_t i = p.Modules().Count(); i-- > 0;)
            if (auto* c = dynamic_cast<IScienceDataContainer*>(p.Modules().GetModule(i))) out.push_back(c);
        return out;
    };
    eva->scienceDataCount = [containers](Part& p) {
        int n = 0;
        for (IScienceDataContainer* c : containers(p)) n += c->GetScienceCount();
        return n;
    };
    eva->storeScienceInContainer = [containers](Part& target, Part& from) {
        ModuleScienceContainer* store = nullptr;
        for (size_t i = 0; i < target.Modules().Count(); ++i)
            if (auto* c = dynamic_cast<ModuleScienceContainer*>(target.Modules().GetModule(i))) store = c;
        std::vector<IScienceDataContainer*> list = containers(from);
        return store != nullptr && store->StoreData(list, false);
    };
    eva->popupStoreExperimentsIssue = [this, kp](const std::string& title, std::function<void()> proceed) {
        kp->proceed = std::move(proceed);
        scene_.screenMessage(Localizer::Format("#autoLOC_116006", {title}), 5.0f);
    };
    kerbals_.push_back(std::move(k));
}

// =================================================================================================================================
// Queries
// =================================================================================================================================

EvaHost::Kerbal* EvaHost::Of(const Part* part) const {
    for (const std::unique_ptr<Kerbal>& k : kerbals_)
        if (k->part == part) return k.get();
    return nullptr;
}

EvaHost::Kerbal* EvaHost::OfVessel(uint32_t vesselId) const {
    for (const std::unique_ptr<Kerbal>& k : kerbals_) {
        if (!IsAlive(k->eva) || k->part->vessel == nullptr || k->part->vessel->state == Vessel::State::DEAD) continue;
        if (vesselId != 0 ? k->part->vessel->persistentId == vesselId : k->part->vessel == FlightGlobals::ActiveVessel) return k.get();
    }
    return nullptr;
}

bool EvaHost::Colliders(const Part& part, std::vector<ColliderProxy>& out) const {
    const Kerbal* k = Of(&part);
    if (k == nullptr) return false;
    out = k->engine->Solids();
    return true;
}
bool EvaHost::HasMovingColliders(const Part& part) const { return Of(&part) != nullptr; }

// WP-FIX-17: Collider.enabled of a trigger of the part: a telescopic ladder's own collider is on only while the ladder is out (RetractableLadder.cs:162-196)
bool TriggerEnabled(Part& part, const std::string& path) {
    for (size_t i = 0; i < part.Modules().Count(); ++i) {
        const auto* l = dynamic_cast<const RetractableLadder*>(part.Modules().GetModule(i));
        if (l == nullptr || !(l->rig.rootTransformFound && l->rig.animationFound && l->rig.clipFound && l->rig.colliderFound)) continue;  // OnStart gave up: as in the prefab
        if (path.substr(path.rfind('/') + 1) == l->ladderColliderName()) return l->rig.colliderEnabled;
    }
    return true;
}

// The trigger colliders of a part with their present pose. `tag` null: all of them.
std::vector<EvaHost::Trigger*> EvaHost::PartTriggers(Part& part, const char* tag) {
    std::vector<Trigger*> out;
    if (part.partInfo == nullptr || part.isKerbalEVA()) return out;
    const auto known = hasTriggers_.find(part.partInfo->name);
    if (known != hasTriggers_.end() && !known->second) return out;
    const std::vector<mu::PartColliderShape> shapes = scene_.partShapes(part);
    bool any = false;
    Part* rb = RigidBodyPart(&part);
    VesselPhysics* vp = rb != nullptr && rb->vessel != nullptr ? scene_.bubble->Host().Find(*rb->vessel) : nullptr;
    for (size_t i = 0; i < shapes.size(); ++i) {
        const mu::PartColliderShape& s = shapes[i];
        if (!s.trigger) continue;
        any = true;
        if (tag != nullptr && s.tag != tag) continue;
        const std::optional<ColliderProxy> proxy = ProxyOf(s);
        if (!proxy) continue;
        std::unique_ptr<Trigger>& t = triggers_[{part.fields.flightID, static_cast<int>(i)}];
        if (!t) t = std::make_unique<Trigger>();
        t->index = static_cast<int>(i);
        t->placed = Place(*proxy, part.partTransform);
        t->radius = RadiusOf(t->placed.shape);
        EvaCollider& c = t->collider;
        c.tag = s.tag;
        c.layer = s.layer;
        c.isTrigger = true;
        c.enabled = TriggerEnabled(part, s.path);
        c.activeInHierarchy = true;
        c.part = &part;
        c.partIsAttached = part.isAttached();
        c.pose.position = part.partTransform.position + part.partTransform.rotation * s.nodePosition;
        c.pose.rotation = part.partTransform.rotation * s.nodeRotation;
        c.pose.localScale = s.nodeScale;
        c.hasRigidbody = vp != nullptr;
        if (vp != nullptr) {
            const PartRigidbodyState r = vp->RigidbodyState(*rb);
            c.rbVelocity = r.velocity;
            c.rbAngularVelocity = r.angularVelocity;
            c.rbWorldCenterOfMass = r.worldCenterOfMass;
        }
        out.push_back(t.get());
    }
    hasTriggers_[part.partInfo->name] = any;
    return out;
}

// Physics.Raycast over the bodies of the world, filtered by Unity's layers (terrain and KSC: their GameObject's; a part 0; a kerbal its
// colliders'). Triggers are no bodies: the masks KerbalEVA and FlightEVA use do not contain their layer.
bool EvaHost::Ray(const Kerbal* self, const Vector3f& origin, const Vector3f& direction, float distance, int mask, bool ignoreSelf, EvaRaycastHit& hit,
                  Part** hitPart) {
    PhysicsBubble& bubble = *scene_.bubble;
    std::vector<PhysicsWorld::RayHitShape> hits;
    bubble.World().RayCastAll(bubble.PhysicsFromWorld(Vector3d(origin)), Vector3d(direction), distance, PhysicsWorld::kLayerAll, false, hits);
    for (const PhysicsWorld::RayHitShape& h : hits) {
        if (!(h.distance > 0.0)) continue;  // PhysX does not report a collider the ray starts in
        Part* part = nullptr;
        VesselPhysics* vp = nullptr;
        for (const std::unique_ptr<VesselPhysics>& b : bubble.Host().Bindings())
            if (b->ClusterOfBody(h.body) >= 0) {
                vp = b.get();
                part = b->PartAt(h.subShapeUserData);
            }
        const Kerbal* kerbal = part != nullptr ? Of(part) : nullptr;
        if (ignoreSelf && kerbal != nullptr && kerbal == self) continue;
        const int layer = part == nullptr ? bubble.Contacts().StaticInfo(h.userData).layer : kerbal != nullptr ? kerbal->data->layer : 0;
        if ((static_cast<uint32_t>(mask) & (1u << layer)) == 0) continue;
        std::unique_ptr<EvaCollider>& c = part != nullptr ? solids_[part->fields.flightID] : statics_[h.userData];
        if (!c) c = std::make_unique<EvaCollider>();
        c->layer = layer;
        c->part = part;
        c->tag = part == nullptr ? bubble.Contacts().StaticInfo(h.userData).tag : "Untagged";
        c->hasRigidbody = part != nullptr;
        if (part != nullptr) {
            Part* rb = RigidBodyPart(part);
            const PartRigidbodyState r = vp->RigidbodyState(rb != nullptr ? *rb : *part);
            c->partIsAttached = part->isAttached();
            c->pose = part->partTransform;
            c->rbVelocity = r.velocity;
            c->rbAngularVelocity = r.angularVelocity;
            c->rbWorldCenterOfMass = r.worldCenterOfMass;
        }
        hit.collider = c.get();
        hit.distance = static_cast<float>(h.distance);
        hit.point = origin + direction.normalized() * hit.distance;
        hit.normal = h.normal.ToVector3f();
        if (hitPart != nullptr) *hitPart = part;
        return true;
    }
    return false;
}

// Vessel.cs:2694
bool EvaHost::HeightRay(const Kerbal& k, EvaRaycastHit& hit, Part** below) {
    const Vessel& v = *k.part->vessel;
    if (!v.loaded || v.packed) return false;
    const float length = static_cast<float>(std::max(v.altitude, 0.0) + 1000.0);
    return Ray(&k, v.vesselTransform.position, -v.upAxis.ToVector3f(), length, KerbalEVA::kDefaultEquivalent | 0x8000 | 0x80000, false, hit, below);
}

// Vessel.cs:2675 GetHeightFromSurface, into the vessel's and the controller's fields
void EvaHost::GroundRay(Kerbal& k) {
    Vessel& v = *k.part->vessel;
    v.heightFromSurface = -1.0f;
    k.eva->heightFromSurfaceHitDistance = 0.0f;
    k.eva->heightFromSurfaceHitNormal = Vector3f::zero();
    k.eva->vesselSurfaceAnchored = true;
    EvaRaycastHit hit;
    Part* below = nullptr;
    if (!HeightRay(k, hit, &below)) return;
    v.heightFromSurface = hit.distance;
    k.eva->heightFromSurfaceHitDistance = hit.distance;
    k.eva->heightFromSurfaceHitNormal = hit.normal;
    if (below != nullptr && below->vessel != nullptr) k.eva->vesselSurfaceAnchored = below->vessel->HasRBAnchor();
}

// =================================================================================================================================
// Script calls and Unity's messages
// =================================================================================================================================

void EvaHost::Snapshot(Kerbal& k) { k.before = k.part->partTransform; }

void EvaHost::Push(Kerbal& k) {
    const PartTransform& t = k.part->partTransform;
    if (SameBits(t, k.before)) return;
    if (VesselPhysics* vp = k.engine->Binding()) {
        PhysicsBubble& bubble = *scene_.bubble;
        vp->SetPartPose(*k.part, bubble.PhysicsFromWorld(Vector3d(t.position)), QuaternionD(t.rotation));
        k.part->vessel->vesselTransform.position = t.position;  // the vessel's Transform is the part's
        k.part->vessel->vesselTransform.rotation = t.rotation;
    }
    Snapshot(k);
}

template <class F>
void EvaHost::Call(Kerbal& k, F&& f) {
    if (!IsAlive(k.eva) || k.part->vessel == nullptr || k.part->vessel->state == Vessel::State::DEAD) return;
    Snapshot(k);
    f();
    if (!IsAlive(k.eva) || k.part->vessel == nullptr || k.part->vessel->state == Vessel::State::DEAD) return;
    Push(k);
    k.engine->Refresh();
}

void EvaHost::CallAll(const std::function<void()>& f) {
    for (const std::unique_ptr<Kerbal>& k : kerbals_)
        if (IsAlive(k->eva)) Snapshot(*k);
    f();
    for (const std::unique_ptr<Kerbal>& k : kerbals_)
        if (IsAlive(k->eva) && k->part->vessel != nullptr && k->part->vessel->state != Vessel::State::DEAD) {
            Push(*k);
            k->engine->Refresh();
        }
}

// Object.Destroy of a kerbal's GameObject (it boarded, died, was unloaded): OnDestroy, its coroutines end
void EvaHost::Reap() {
    for (size_t i = 0; i < kerbals_.size();) {
        Kerbal& k = *kerbals_[i];
        const bool alive = IsAlive(k.eva);
        if (alive && k.part->vessel != nullptr && k.part->vessel->state != Vessel::State::DEAD && k.part->State() != PartStates::DEAD) {
            ++i;
            continue;
        }
        if (alive) {
            scheduler_.StopAllCoroutines(k.eva->CoroutineOwner());
            k.eva->OnDestroy();
            k.eva->engine = nullptr;
            if (Vessel* v = k.part->vessel; v != nullptr && v->state == Vessel::State::DEAD) v->SendDestroyed();  // Vessel.OnDestroy (Vessel.cs:3356)
        }
        k.engine.reset();
        gone_.push_back(std::move(kerbals_[i]));
        kerbals_.erase(kerbals_.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void EvaHost::FixedUpdateKerbals() {
    Reap();
    for (size_t i = 0; i < kerbals_.size(); ++i) {
        Kerbal& k = *kerbals_[i];
        // ragdollNodes[i].go.transform: rigid with the part here
        for (size_t n = 0; n < k.data->nodes.size() && IsAlive(k.eva); ++n) k.eva->ragdollNodes[n].goPosition = k.part->partTransform.TransformPoint(k.data->nodes[n].position);
        if (k.hatchPart != 0)
            if (Part* ship = LoadedPart(k.hatchPart))
                for (Trigger* t : PartTriggers(*ship, "Airlock"))
                    if (t->index == k.hatchIndex) k.hatch = t->collider.pose;
        Call(k, [&] {
            if (k.eva->fsm) k.eva->FixedUpdate();
        });
    }
}

// KerbalEVA.OnCollisionEnter / Stay / Exit (KerbalEVA.cs:5148-5200) for the step's collisions of the kerbal's part; Part's own handlers ran in
// ContactHost
void EvaHost::Messages(Kerbal& k) {
    using Kind = PhysicsWorld::ContactEvent::Kind;
    const std::vector<ContactHost::DispatchRecord> records = scene_.bubble->Contacts().LastDispatch();
    k.eva->currentCollisionLayers.clear();
    for (const ContactHost::DispatchRecord& r : records)
        if (r.receiver == k.part && r.kind != Kind::Exit) k.eva->currentCollisionLayers.push_back(r.collision.layer);
    for (const ContactHost::DispatchRecord& r : records) {
        if (r.receiver != k.part) continue;
        const UnityEngine::Collision& u = r.collision;
        EvaCollider other;
        other.tag = u.tag;
        other.layer = u.layer;
        other.part = u.otherPart;
        other.hasRigidbody = u.otherHasRigidbody;
        KerbalEVA::EvaCollision c;
        c.layer = u.layer;
        c.isRoc = u.tag == "ROC";
        c.relativeVelocitySqrMagnitude = u.relativeVelocity.sqrMagnitude();
        c.collider = &other;
        for (const UnityEngine::ContactPoint& p : u.contacts) c.contacts.push_back({p.point, p.normal});
        k.collision = &u;
        Call(k, [&] {
            if (r.kind == Kind::Enter && !c.contacts.empty()) k.eva->OnCollisionEnter(c);
            else if (r.kind == Kind::Stay) k.eva->OnCollisionStay(c);
            else if (r.kind == Kind::Exit) k.eva->OnCollisionExit(c);
        });
        k.collision = nullptr;
    }
}

// OnTriggerExit, then OnTriggerStay, per pair of a kerbal's collider and a part's trigger; LadderEndCheck.cs for its two end checks
void EvaHost::Triggers(Kerbal& k) {
    if (!IsAlive(k.eva) || k.part->vessel == nullptr || k.part->vessel->packed || k.engine->Binding() == nullptr) return;
    std::vector<std::pair<int, PlacedShape>> own;
    double reach = 0.0;
    const Vector3d at(k.part->partTransform.position);
    for (size_t i = 0; i < k.data->colliders.size(); ++i) {
        if (!k.engine->Enabled(i)) continue;
        // two triggers make no pair unless one has a Rigidbody: the kerbal's all have
        own.emplace_back(static_cast<int>(i), Place(k.engine->Shape(i), k.part->partTransform));
        reach = std::max(reach, (own.back().second.position - at).magnitude() + RadiusOf(own.back().second.shape));
    }
    using Pairs = std::vector<std::pair<int, Trigger*>>;
    const auto in = [](const Pairs& list, const std::pair<int, Trigger*>& p) { return std::find(list.begin(), list.end(), p) != list.end(); };
    Pairs now;
    for (Vessel* v : FlightGlobals::VesselsLoaded) {
        if (v == nullptr || v == k.part->vessel || v->state == Vessel::State::DEAD) continue;
        for (Part* p : v->parts)
            for (Trigger* t : PartTriggers(*p, nullptr)) {
                if (!t->collider.enabled) continue;  // Unity sends no OnTriggerExit for a collider that was switched off: KerbalEVA.CheckLadderTriggers / On_LadderEnd look
                if ((t->placed.position - at).magnitude() > reach + t->radius) continue;
                for (const auto& [i, shape] : own)
                    if (data_->Meet(k.data->colliders[static_cast<size_t>(i)].layer, t->collider.layer) && ShapesOverlap(shape, t->placed)) now.emplace_back(i, t);
            }
    }
    const auto ladderEnd = [&](int i, Trigger* t, bool reached) {
        if (t->collider.tag != "Ladder") return;
        if (k.data->colliders[static_cast<size_t>(i)].Has("ladderTop")) k.eva->topLadderEndReached = reached;
        if (k.data->colliders[static_cast<size_t>(i)].Has("ladderBottom")) k.eva->bottomLadderEndReached = reached;
    };
    const Pairs was = std::exchange(k.touching, now);
    Call(k, [&] {
        for (const auto& pair : was)
            if (!in(now, pair)) {
                // a destroyed or unloaded part sends no message; its collider is gone for CheckLadderTriggers
                if (!pair.second->collider.enabled || pair.second->collider.part == nullptr || LoadedPart(pair.second->collider.part->fields.flightID) == nullptr) continue;
                ladderEnd(pair.first, pair.second, true);
                k.eva->OnTriggerExit(&pair.second->collider);
            }
        for (const auto& [i, t] : now) {
            if (!in(was, {i, t}) || k.eva->OnALadder()) ladderEnd(i, t, false);
            k.eva->OnTriggerStay(&t->collider);
        }
    });
}

void EvaHost::AfterFixedUpdate() {
    if (!active_) return;
    // the colliders of parts that are gone
    for (auto& [key, t] : triggers_)
        if (t->collider.part != nullptr && LoadedPart(key.first) == nullptr) {
            t->collider.enabled = t->collider.activeInHierarchy = false;
            t->collider.part = nullptr;
        }
    Reap();
    for (size_t i = 0; i < kerbals_.size(); ++i) {
        Messages(*kerbals_[i]);
        Triggers(*kerbals_[i]);
    }
    Reap();
    CallAll([&] { scheduler_.RunDelayedFixedFrameRate(); });
}

void EvaHost::Update(float unscaledDelta) {
    realtime_ += unscaledDelta;
    if (!active_) return;
    scheduler_.AdvanceFrame(Time::deltaTime);
    EvaEnvironment::mapIsEnabled = scene_.mapShown();
    prompts_.clear();
    EvaEnvironment::namedLog.clear();
    EvaEnvironment::postedMessages.clear();
    EvaEnvironment::controlLockLog.clear();
    Reap();
    for (size_t i = 0; i < kerbals_.size(); ++i) {
        Kerbal& k = *kerbals_[i];
        Call(k, [&] {
            if (k.eva->Ready) k.eva->Update();
        });
    }
}

void EvaHost::ResumeAfterUpdate() {
    if (!active_) return;
    Reap();
    CallAll([&] { scheduler_.RunDelayedDynamicFrameRate(); });
    Reap();
    for (const std::unique_ptr<Kerbal>& k : kerbals_) k->engine->StepAnimations(Time::deltaTime);
}

void EvaHost::LateUpdate() {
    if (!active_) return;
    Reap();
    for (size_t i = 0; i < kerbals_.size(); ++i) {
        Kerbal& k = *kerbals_[i];
        Call(k, [&] {
            if (k.eva->Ready) k.eva->LateUpdate();
        });
    }
    Reap();
}

// =================================================================================================================================
// The shell's calls
// =================================================================================================================================

uint32_t EvaHost::StartEva(uint32_t partFlightId, int crewIndex, int hatch, std::string& reason) {
    Part* part = LoadedPart(partFlightId);
    if (part == nullptr) throw std::invalid_argument("no loaded part " + std::to_string(partFlightId));
    if (crewIndex < 0 || static_cast<size_t>(crewIndex) >= part->protoModuleCrew.size()) throw std::invalid_argument("no crew member " + std::to_string(crewIndex));
    const std::shared_ptr<ProtoCrewMember> crew = part->protoModuleCrew[static_cast<size_t>(crewIndex)];
    const EvaPrefabData* data = Data(reason);
    if (data == nullptr) return 0;
    if (data->parts.find(crew->GetKerbalEVAPartName()) == data->parts.end()) {
        reason = "the kerbal prefab data has no part " + crew->GetKerbalEVAPartName();
        return 0;
    }
    // CrewHatchController.cs:150 OnEVABtn (the portrait's EVA button is only shown under the same conditions)
    Activate();
    GameVariables* gv = GameVariables::Instance;
    if (!gv->EVAIsPossible(gv->UnlockedEVA(AstronautComplexLevel()), FlightGlobals::ActiveVessel) || crew->type() == ProtoCrewMember::KerbalType::Tourist ||
        crew->inactive() || part->vessel->packed) {
        reason = gv->GetEVALockedReason(FlightGlobals::ActiveVessel, crew.get());
        scene_.screenMessage(reason, 5.0f);
        return 0;
    }
    const std::vector<Trigger*> airlocks = PartTriggers(*part, "Airlock");
    const PartTransform* from = nullptr;
    for (Trigger* t : airlocks)
        if (from == nullptr && (hatch < 0 || t->index == hatch)) from = &t->collider.pose;
    reason.clear();
    FlightEvaEnvironment::postScreenMessage = [&](const std::string& text) {
        reason = text;
        scene_.screenMessage(text, 5.0f);
    };
    KerbalEVA* eva = flightEva_->spawnEVA(crew, part, from, hatch < 0);  // KerbalPortrait.cs:182 -> FlightEVA.SpawnEVA: every hatch
    FlightEvaEnvironment::postScreenMessage = nullptr;
    if (eva == nullptr) return 0;
    Kerbal& k = *Of(eva->PartPtr());
    // the hatch it went through (spawnEVA may have taken another one)
    for (Trigger* t : airlocks)
        if (SameBits(t->collider.pose, k.hatch) || t->collider.pose.rotation == k.part->partTransform.rotation) {
            k.hatchPart = partFlightId;
            k.hatchIndex = t->index;
            break;
        }
    Vessel& v = *k.part->vessel;
    // Part.Start of the new object, then its Rigidbody in the world
    StartVesselInFlight(v);
    if (scene_.beginEffects) scene_.beginEffects(v);
    PhysicsBubble& bubble = *scene_.bubble;
    VesselPose pose;
    pose.position = bubble.PhysicsFromWorld(Vector3d(k.part->partTransform.position));
    pose.rotation = QuaternionD(k.part->partTransform.rotation);
    bubble.Host().Create(v, pose);
    k.engine->BodyMade();
    k.engine->Refresh();
    Snapshot(k);
    return v.persistentId;
}

bool EvaHost::PickHatch(const Vector3d& origin, const Vector3d& direction, uint32_t& partFlightId, int& hatch) {
    const Trigger* best = nullptr;
    double nearest = 300.0;  // CrewHatchController.cs:91
    for (Vessel* v : FlightGlobals::VesselsLoaded) {
        if (v == nullptr || v->state == Vessel::State::DEAD) continue;
        for (Part* p : v->parts)
            for (const Trigger* t : PartTriggers(*p, nullptr)) {
                if (t->collider.layer != kPartTriggersLayer || !t->collider.enabled) continue;
                double at = 0.0;
                Vector3d normal;
                if (ShapeRayCast(t->placed, origin, direction, 300.0, at, normal) && at < nearest) {
                    nearest = at;
                    best = t;
                }
            }
    }
    if (best == nullptr || best->collider.tag != "Airlock") return false;
    partFlightId = best->collider.part->fields.flightID;
    hatch = best->index;
    return true;
}

bool EvaHost::Board(uint32_t vesselId, std::string& reason) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) throw std::invalid_argument("vessel " + std::to_string(vesselId) + " is no kerbal outside");
    Vessel* v = k->part->vessel;
    reason.clear();
    if (k->proceed) {  // the second call answers checkExperiments' question
        Call(*k, std::exchange(k->proceed, nullptr));
    } else if (!k->eva->Ready || k->eva->currentAirlockPart == nullptr) {
        reason = "no airlock in reach";
        return false;
    } else {
        const auto post = std::exchange(EvaEnvironment::postScreenMessage, [&](const std::string& text, float duration, int) {
            reason = text;
            scene_.screenMessage(text, duration);
        });
        Call(*k, [&] { k->eva->BoardPart(k->eva->currentAirlockPart); });
        EvaEnvironment::postScreenMessage = post;
        if (k->proceed) reason = Localizer::Format("#autoLOC_116007");
    }
    const bool inside = v->state == Vessel::State::DEAD;
    Reap();
    return inside;
}

bool EvaHost::DeclineBoard(uint32_t vesselId) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) throw std::invalid_argument("vessel " + std::to_string(vesselId) + " is no kerbal outside");
    return static_cast<bool>(std::exchange(k->proceed, nullptr));
}

bool EvaHost::State(uint32_t vesselId, kspcore_eva_state& out) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) return false;
    KerbalEVA& e = *k->eva;
    const auto flag = [&](bool on, uint32_t bit) { out.flags |= on ? bit : 0u; };
    flag(e.Ready, KSPCORE_EVA_READY);
    flag(e.OnALadder(), KSPCORE_EVA_ON_LADDER);
    flag(!e.currentLadderTriggers.empty(), KSPCORE_EVA_LADDER_IN_REACH);
    flag(e.currentAirlockPart != nullptr, KSPCORE_EVA_AIRLOCK_IN_REACH);
    flag(e.HasJetpack, KSPCORE_EVA_HAS_JETPACK);
    flag(e.JetpackDeployed(), KSPCORE_EVA_JETPACK_DEPLOYED);
    flag(e.JetpackIsThrusting, KSPCORE_EVA_JETPACK_THRUSTING);
    flag(e.isHelmetEnabled(), KSPCORE_EVA_HELMET);
    flag(e.isNeckRingEnabled(), KSPCORE_EVA_NECK_RING);
    flag(e.lampOn(), KSPCORE_EVA_LAMP);
    flag(e.isRagdoll, KSPCORE_EVA_RAGDOLL);
    flag(e.HasParachute, KSPCORE_EVA_HAS_PARACHUTE);
    flag(e.IsVisorEnabled(), KSPCORE_EVA_VISOR_DOWN);
    flag(data_ && data_->synthetic, KSPCORE_EVA_SYNTHETIC_DATA);
    flag(static_cast<bool>(k->proceed), KSPCORE_EVA_BOARD_QUESTION);
    out.vessel_id = k->part->vessel->persistentId;
    out.part_id = k->part->fields.flightID;
    out.airlock_part_id = e.currentAirlockPart != nullptr ? e.currentAirlockPart->fields.flightID : 0;
    out.ladder_part_id = e.currentLadderPart() != nullptr ? e.currentLadderPart()->fields.flightID : 0;
    stateText_[0] = k->part->protoModuleCrew.empty() ? std::string() : k->part->protoModuleCrew[0]->name().value_or("");
    stateText_[1] = k->part->partInfo != nullptr ? k->part->partInfo->name : std::string();
    stateText_[2] = e.Ready && e.fsm->CurrentState() != nullptr ? e.fsm->CurrentState()->name : std::string();
    const EvaAnimState* top = nullptr;
    for (const auto& [name, s] : k->engine->anims)
        if (s.enabled && s.weight > 0.0f && (top == nullptr || s.weight > top->weight)) top = &s;
    stateText_[3] = top != nullptr ? top->name : std::string();
    out.crew_name = stateText_[0].c_str();
    out.part_name = stateText_[1].c_str();
    out.fsm_state = stateText_[2].c_str();
    out.animation = stateText_[3].c_str();
    out.prompts = prompts_.c_str();
    out.animation_time = top != nullptr ? top->normalizedTime : 0.0f;
    out.state_time = e.Ready ? e.fsm->TimeAtCurrentState() : 0.0;
    if (e.propellantResource != nullptr) {
        out.propellant = e.Fuel();
        out.propellant_max = e.FuelCapacity();
    }
    out.speed = e.currentSpd;
    EvaRaycastHit below;  // asked here and not written into the vessel: a state query must not change the flight
    out.height_from_ground = HeightRay(*k, below, nullptr) ? below.distance : -1.0f;
    out.visor_offset = e.visorTextureOffsetY;
    const Vector3f linear = k->part->partTransform.InverseTransformDirection(e.packLinear), angular = e.cmdRot;
    for (int i = 0; i < 3; ++i) {
        out.jetpack_linear[i] = (&linear.x)[i];
        out.jetpack_angular[i] = (&angular.x)[i];
    }
    return true;
}

// What of it is Unity's in KSP: the active objects of KerbalEVA.UpdatePackModels, the materials of SetNewTextures / SetDefaultTextures
// (KerbalEVA.cs:1672, :1702), the parachute's Animation (ModuleParachute.cs:767)
bool EvaHost::Look(uint32_t vesselId, kspcore_eva_look& out) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) return false;
    const KerbalEVA& e = *k->eva;
    static constexpr std::pair<const char*, uint32_t> kPacks[] = {
        {"Jetpack", KSPCORE_EVA_PACK_JETPACK},         {"Backpack", KSPCORE_EVA_PACK_BACKPACK},          {"BackpackSt", KSPCORE_EVA_PACK_BACKPACK_ALONE},
        {"Storage", KSPCORE_EVA_PACK_STORAGE},         {"StorageSlim", KSPCORE_EVA_PACK_STORAGE_SLIM},   {"ChuteJetpack", KSPCORE_EVA_PACK_CHUTE_JETPACK},
        {"ChuteSt", KSPCORE_EVA_PACK_CHUTE_ALONE},     {"ChuteContainer", KSPCORE_EVA_PACK_CHUTE_CONTAINER}};
    for (const auto& [name, bit] : kPacks) {
        const auto it = e.packModelActive.find(name);
        if (it != e.packModelActive.end() && it->second) out.packs |= bit;
    }
    for (std::string& s : lookText_) s.clear();
    if (!k->part->protoModuleCrew.empty()) {
        const ProtoCrewMember& crew = *k->part->protoModuleCrew[0];
        lookText_[0] = crew.ComboId.value_or("");
        lookText_[1] = crew.SuitTexturePath.value_or("");
        lookText_[2] = crew.NormalTexturePath.value_or("");
    }
    lookText_[3] = k->part->fields.flagURL.value_or(std::string());
    out.suit_combo = lookText_[0].c_str();
    out.suit_texture = lookText_[1].c_str();
    out.normal_texture = lookText_[2].c_str();
    out.flag_url = lookText_[3].c_str();
    out.chute_state = -1;
    if (ModuleEvaChute* chute = e.evaChute) {
        out.chute_state = static_cast<int32_t>(chute->deploymentState);
        out.chute_semi_speed = chute->Get<float>("semiDeploymentSpeed");
        out.chute_full_speed = chute->Get<float>("deploymentSpeed");
        out.chute_semi_pitch = chute->Get<float>("semiDeployedChuteForwardPitch");
    }
    return true;
}

size_t EvaHost::JetGroups(uint32_t vesselId, kspcore_eva_jets* out, size_t capacity) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) return 0;
    size_t n = 0;
    for (const auto& [name, group] : k->engine->fxGroups) {
        if (n < capacity) out[n] = {name.c_str(), group.first ? 1 : 0, group.second};  // the names live as long as the kerbal
        ++n;
    }
    return n;
}

size_t EvaHost::Crew(uint32_t partFlightId, kspcore_eva_crew_member* out, size_t capacity) {
    Part* part = LoadedPart(partFlightId);
    if (part == nullptr) return 0;
    crewText_.clear();
    for (const std::shared_ptr<ProtoCrewMember>& c : part->protoModuleCrew) crewText_.push_back({c->name().value_or(""), c->GetKerbalEVAPartName(), c->trait.value_or("")});
    for (size_t i = 0; i < crewText_.size() && i < capacity; ++i)
        out[i] = {crewText_[i][0].c_str(), crewText_[i][1].c_str(), crewText_[i][2].c_str(), part->protoModuleCrew[i]->experienceLevel, part->protoModuleCrew[i]->seatIdx};
    return crewText_.size();
}

size_t EvaHost::AnimationStates(uint32_t vesselId, kspcore_eva_animation* out, size_t capacity) {
    Kerbal* k = OfVessel(vesselId);
    if (k == nullptr) return 0;
    std::vector<const EvaAnimState*> playing;
    for (const auto& [name, s] : k->engine->anims)
        if (s.enabled && s.weight > 0.0f) playing.push_back(&s);
    std::stable_sort(playing.begin(), playing.end(), [](const EvaAnimState* a, const EvaAnimState* b) { return a->layer < b->layer; });
    for (size_t i = 0; i < playing.size() && i < capacity; ++i) {
        const EvaAnimState& s = *playing[i];
        out[i] = {s.name.c_str(), s.weight, s.time, s.length, s.speed, s.layer};  // the names live as long as the kerbal
    }
    return playing.size();
}

}  // namespace ksp::host
