// WP-UE-10 (second half, core side): see ksp/host/part_model_host.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
//
// Numbers. A rig is in PART space, so a transform that stands still on its part has the same local pose every frame whatever the vessel does (Unity recomputes
// world poses in float32 and its look-at / constraint results jitter by the last bits). Exact against the C#'s local poses: visibility, gimbals, control
// surfaces, clip sampling (ksp/parts/part_model_rig.hpp), re-parenting. Approximate (float rounding of the frame the maths is done in): look-at and
// constrain, the tracking pivot, the canopy. UNVERIFIED native functions they use (no capture): Quaternion.LookRotation, Euler, Lerp, RotateTowards,
// Mathf.PerlinNoise.
#include "ksp/host/part_model_host.hpp"

#include "ksp/modules/lighting_modules.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <map>
#include <optional>
#include <typeinfo>

#include "ksp/aero/lifting_surface.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/eva/retractable_ladder.hpp"
#include "ksp/fx/fx_modules.hpp"
#include "ksp/host/model_rules.hpp"
#include "ksp/modules/animation_modules.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_part_variants.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/exhaust_damage.hpp"
#include "ksp/physics/krakensbane.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/space_center/destructible_building.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/flight_scene.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace {

Part* PartOf(const PartModule& m) { return dynamic_cast<Part*>(m.part); }
std::string Str(const PartModule& m, const char* field) { return m.IsNull(field) ? std::string() : m.Get<std::string>(field); }
bool Same(const Quaternionf& a, const Quaternionf& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }  // operator== is Unity's approximate one

// Quaternion.RotateTowards (managed: Angle, then SlerpUnclamped by min(1, max / angle)) with the native Slerp (Runtime/Math/Quaternion.h: the short way, Lerp above
// a dot of 0.95). UNVERIFIED: Unity's documented formulation, not captured.
Quaternionf RotateTowardsNative(const Quaternionf& from, const Quaternionf& to, float maxDegrees) {
    float dot = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    const float c = std::min(std::fabs(dot), 1.0f);
    const float angle = c > 1.0f - 1e-6f ? 0.0f : static_cast<float>(dotnet::Math::Acos(static_cast<double>(c))) * 2.0f * 57.29578f;
    if (angle == 0.0f) return to;
    const float t = std::min(1.0f, maxDegrees / angle);
    Quaternionf q2 = to;
    if (dot < 0.0f) {
        dot = -dot;
        q2 = {-to.x, -to.y, -to.z, -to.w};
    }
    if (dot >= 0.95f) return QuaternionLerpNative(from, q2, t);
    const double half = dotnet::Math::Acos(static_cast<double>(dot));
    const float inv = 1.0f / static_cast<float>(dotnet::Math::Sin(half));
    const float a = static_cast<float>(dotnet::Math::Sin(half * static_cast<double>(1.0f - t))) * inv, b = static_cast<float>(dotnet::Math::Sin(half * static_cast<double>(t))) * inv;
    return {from.x * a + q2.x * b, from.y * a + q2.y * b, from.z * a + q2.z * b, from.w * a + q2.w * b};
}

// Mathf.PerlinNoise (native): Ken Perlin's improved noise at (x, y, 0), scaled by (n + 0.69) / (0.793 + 0.69). UNVERIFIED: the documented formulation.
float PerlinNoise(float x, float y) {
    static const std::array<int, 256> p = {
        151, 160, 137, 91,  90,  15,  131, 13,  201, 95,  96,  53,  194, 233, 7,   225, 140, 36,  103, 30,  69,  142, 8,   99,  37,  240, 21,  10,  23,  190, 6,   148,
        247, 120, 234, 75,  0,   26,  197, 62,  94,  252, 219, 203, 117, 35,  11,  32,  57,  177, 33,  88,  237, 149, 56,  87,  174, 20,  125, 136, 171, 168, 68,  175,
        74,  165, 71,  134, 139, 48,  27,  166, 77,  146, 158, 231, 83,  111, 229, 122, 60,  211, 133, 230, 220, 105, 92,  41,  55,  46,  245, 40,  244, 102, 143, 54,
        65,  25,  63,  161, 1,   216, 80,  73,  209, 76,  132, 187, 208, 89,  18,  169, 200, 196, 135, 130, 116, 188, 159, 86,  164, 100, 109, 198, 173, 186, 3,   64,
        52,  217, 226, 250, 124, 123, 5,   202, 38,  147, 118, 126, 255, 82,  85,  212, 207, 206, 59,  227, 47,  16,  58,  17,  182, 189, 28,  42,  223, 183, 170, 213,
        119, 248, 152, 2,   44,  154, 163, 70,  221, 153, 101, 155, 167, 43,  172, 9,   129, 22,  39,  253, 19,  98,  108, 110, 79,  113, 224, 232, 178, 185, 112, 104,
        218, 246, 97,  228, 251, 34,  242, 193, 238, 210, 144, 12,  191, 179, 162, 241, 81,  51,  145, 235, 249, 14,  239, 107, 49,  192, 214, 31,  181, 199, 106, 157,
        184, 84,  204, 176, 115, 121, 50,  45,  127, 4,   150, 254, 138, 236, 205, 93,  222, 114, 67,  29,  24,  72,  243, 141, 128, 195, 78,  66,  215, 61,  156, 180};
    const auto at = [](int i) { return p[static_cast<size_t>(i & 255)]; };
    const auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
    const auto lerp = [](float t, float a, float b) { return a + t * (b - a); };
    const auto grad = [](int hash, float gx, float gy) {
        const int h = hash & 15;
        const float u = h < 8 ? gx : gy, v = h < 4 ? gy : (h == 12 || h == 14 ? gx : 0.0f);
        return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
    };
    x = std::fabs(x);
    y = std::fabs(y);
    const float fx0 = std::floor(x), fy0 = std::floor(y);
    const int X = static_cast<int>(static_cast<int64_t>(fx0) & 255), Y = static_cast<int>(static_cast<int64_t>(fy0) & 255);
    x -= fx0;
    y -= fy0;
    const float u = fade(x), v = fade(y);
    const int A = at(X) + Y, B = at(X + 1) + Y;
    const int AA = at(at(A)), AB = at(at(A + 1)), BA = at(at(B)), BB = at(at(B + 1));
    const float n = lerp(v, lerp(u, grad(AA, x, y), grad(BA, x - 1.0f, y)), lerp(u, grad(AB, x, y - 1.0f), grad(BB, x - 1.0f, y - 1.0f)));
    return (n + 0.69f) / (0.793f + 0.69f);
}

// Transform.LookAt(target, worldUp) of a node, in part space (the C# passes the part's own up): localRotation follows from the parent. A target at the node's own
// position leaves the rotation as it is.
void LookAt(mu::PartModelRig& rig, int mover, int target, const Vector3f& up) {
    const Vector3f t = rig.PartSpace(target).position, m = rig.PartSpace(mover).position;
    const Vector3f d(t.x - m.x, t.y - m.y, t.z - m.z);
    if (d.sqrMagnitude() < 1e-10f) return;
    rig.SetPartSpaceRotation(mover, UnityNative::LookRotation(d, up));
}

}  // namespace

// ===================================================================================== one part

// The part's model with the modules this host runs
class PartModelHost::Hosted : public PartModel {
public:
    using PartModel::PartModel;
    enum class Kind { Gimbal, ControlSurface, Parachute, Deployable, AnimateGeneric, AnimationSetter, AnimationGroup, AnimateThrottle, AnimateRCS, Ladder, LookAt, Constrain, Flag, Lamp };
    struct Entry {
        PartModule* module;
        Kind kind;
        bool started = false;  // Unity's Start message (ModuleAnimationGroup)
        bool failed = false;   // it threw once: logged
        // the transforms the module looked up in OnStart and keeps (gimbal, control surface), valid while LinkVersion() == nodesAt
        std::vector<int> nodes{};
        uint64_t nodesAt = ~0ull;
        uint64_t settledAt = ~0ull;  // look-at / constrain: the rig version this module's pass left unchanged
        std::vector<FlagMesh> flags{};       // Flag: the MESH nodes (nodes: their transforms)
        float seen[3] = {-1.0f, -1.0f, -1.0f};  // Flag, Lamp: the field values the model stands for
        bool Saw(float a, float b, float c) {   // true: nothing new
            if (seen[0] == a && seen[1] == b && seen[2] == c) return true;
            seen[0] = a, seen[1] = b, seen[2] = c;
            return false;
        }
    };
    std::vector<Entry> entries;
    bool scanned = false;
    std::map<const PartModule*, Quaternionf> canopyRotation;  // ModuleParachute.lastRot (world)
    std::map<const PartModule*, float> ladderTime;            // the normalizedTime RetractableLadder's clip got from the live state last

    // the modules in module order; the list is taken when the part's modules exist (the first message)
    void Scan() {
        if (scanned) return;
        scanned = true;
        if (!Valid()) return;
        PartModuleList& mods = Owner().Modules();
        for (size_t i = 0; i < mods.Count(); ++i) {
            PartModule* m = mods.GetModule(i);
            if (dynamic_cast<ModuleGimbal*>(m) != nullptr) entries.push_back({m, Kind::Gimbal});
            else if (dynamic_cast<ModuleControlSurface*>(m) != nullptr) entries.push_back({m, Kind::ControlSurface});
            else if (dynamic_cast<ModuleParachute*>(m) != nullptr) entries.push_back({m, Kind::Parachute});
            else if (dynamic_cast<ModuleDeployablePart*>(m) != nullptr) entries.push_back({m, Kind::Deployable});
            else if (dynamic_cast<ModuleAnimateGeneric*>(m) != nullptr) entries.push_back({m, Kind::AnimateGeneric});
            else if (dynamic_cast<ModuleAnimationSetter*>(m) != nullptr) entries.push_back({m, Kind::AnimationSetter});
            else if (dynamic_cast<ModuleAnimationGroup*>(m) != nullptr) entries.push_back({m, Kind::AnimationGroup});
            else if (dynamic_cast<FXModuleAnimateThrottle*>(m) != nullptr) entries.push_back({m, Kind::AnimateThrottle});
            else if (dynamic_cast<FXModuleAnimateRCS*>(m) != nullptr) entries.push_back({m, Kind::AnimateRCS});
            else if (dynamic_cast<RetractableLadder*>(m) != nullptr) entries.push_back({m, Kind::Ladder});
            else if (dynamic_cast<FXModuleLookAtConstraint*>(m) != nullptr) entries.push_back({m, Kind::LookAt});
            else if (dynamic_cast<FXModuleConstrainPosition*>(m) != nullptr) entries.push_back({m, Kind::Constrain});
            else if (m->IsA("FlagDecalBackground")) entries.push_back({m, Kind::Flag});
            else if (m->IsA("ModuleLight")) entries.push_back({m, Kind::Lamp});
        }
    }

    // A Unity message of one module: an exception ends the message, not the frame (Unity logs it and goes on)
    template <class F>
    void Message(Entry& e, F&& f) {
        try {
            f();
        } catch (const std::exception& ex) {
            if (!e.failed) log::Error("[PartModelHost]: " + e.module->moduleName + " on " + Owner().gameObjectName + ": " + ex.what());
            e.failed = true;
        }
    }

    // the Animation component on the transform with that name (transform.GetComponent<Animation>()); -1 without one
    int AnimationOn(const std::string& transform) const {
        const int node = Find(transform);
        const std::vector<mu::RigAnimation>& all = Rig().Animations();
        for (size_t i = 0; i < all.size(); ++i)
            if (node >= 0 && all[i].owner == node) return static_cast<int>(i);
        return -1;
    }
    AnimationState* State(int animation, const std::string& clip) const {
        return animation < 0 || static_cast<size_t>(animation) >= Animations().size() ? nullptr : (*Animations()[static_cast<size_t>(animation)])[clip];
    }

    // ---- world poses (Transform.position / rotation) of a node
    Vector3f WorldPosition(int node) const {
        const PartTransform& t = Owner().partTransform;
        const Vector3f r = mu::RotateNative(t.rotation, Rig().PartSpace(node).position);
        return Vector3f(t.position.x + r.x, t.position.y + r.y, t.position.z + r.z);
    }
    Quaternionf WorldRotation(int node) const { return UnityNative::Multiply(Owner().partTransform.rotation, Rig().PartSpace(node).rotation); }
    Vector3f WorldForward(int node) const { return mu::RotateNative(WorldRotation(node), Vector3f(0.0f, 0.0f, 1.0f)); }
    void SetWorldRotation(int node, const Quaternionf& q) { Rig().SetPartSpaceRotation(node, UnityNative::Multiply(UnityNative::Inverse(Owner().partTransform.rotation), q)); }

    // ---- what the ports keep as numbers
    void ApplyGimbal(Entry& e);
    void ApplyControlSurface(Entry& e);
    void ApplyFlag(Entry& e);
    void ApplyLamp(Entry& e);
    // The modules whose fields say how the model stands (WP-FIX-19): on a change, whoever made it
    void ApplyFieldModules() {
        for (Entry& e : entries) {
            if (e.kind == Kind::Flag) ApplyFlag(e);
            else if (e.kind == Kind::Lamp) ApplyLamp(e);
        }
    }
    void ApplyForceModules() {
        for (Entry& e : entries) {
            if (e.kind == Kind::Gimbal) ApplyGimbal(e);
            else if (e.kind == Kind::ControlSurface) ApplyControlSurface(e);
        }
    }
    // The poses depend on the rig alone (part space), so a pass that changed nothing changes nothing again until the rig does
    void ApplyConstraints(Entry& e, const std::vector<ConstraintDescription>& list) {
        const uint64_t before = Rig().Version();
        if (list.empty() || e.settledAt == before) return;
        ApplyConstraintList(list);
        if (Rig().Version() == before) e.settledAt = before;
    }
    void ApplyConstraintList(const std::vector<ConstraintDescription>& list) {
        for (const ConstraintDescription& d : list) {
            const std::vector<int> movers = FindAll(d.moverName);
            const int target = Find(d.targetName);
            if (target < 0 || d.moverIndex < 0 || static_cast<size_t>(d.moverIndex) >= movers.size()) continue;
            const int mover = movers[static_cast<size_t>(d.moverIndex)];
            if (d.kind == "lookAt") {
                LookAt(Rig(), mover, target, Vector3f(0.0f, 1.0f, 0.0f));
                continue;
            }
            const mu::RigPose t = Rig().PartSpace(target);
            if (d.matchPosition) Rig().SetPartSpacePosition(mover, t.position);
            if (d.matchRotation) Rig().SetPartSpaceRotation(mover, t.rotation);
        }
    }
    // Animation states the FX modules keep as AnimationStateData
    void PushState(int animation, const std::string& clip, const AnimationStateData& d, bool affectTime) {
        AnimationState* s = State(animation, clip);
        if (s == nullptr || !d.playing) return;
        s->wrapMode = d.wrapMode;
        s->layer = d.layer;
        if (!s->enabled) Animations()[static_cast<size_t>(animation)]->Play(clip);
        s->weight = d.weight;
        s->speed = d.speed;
        if (affectTime) s->set_normalizedTime(d.normalizedTime);
    }
    void PushLadder(RetractableLadder& l) {
        AnimationState* s = State(AnimationOn(l.ladderAnimationRootName()), l.ladderRetractAnimationName());
        if (s == nullptr) return;
        s->wrapMode = WrapMode::ClampForever;
        s->enabled = l.rig.clip.enabled;
        s->weight = l.rig.clip.weight;
        s->speed = l.rig.clip.speed;
        const auto last = ladderTime.find(&l);
        if (last == ladderTime.end() || last->second != l.rig.clip.normalizedTime) s->set_normalizedTime(l.rig.clip.normalizedTime);  // the module wrote it
    }
    void PullLadder(RetractableLadder& l) {
        if (const AnimationState* s = State(AnimationOn(l.ladderAnimationRootName()), l.ladderRetractAnimationName())) ladderTime[&l] = l.rig.clip.normalizedTime = s->normalizedTime();
    }
    void ApplyParachute(ModuleParachute& m) {
        const int canopy = m.hasCanopy ? FindHeld(Str(m, "canopyName")) : -1, cap = m.hasCap ? FindHeld(Str(m, "capName")) : -1;
        if (canopy >= 0) Rig().SetActive(canopy, m.canopyActive);
        if (cap >= 0) Rig().SetActive(cap, m.capActive);
    }
    // ModuleDeployablePart's transforms: pivotName; breakName, which is pivotName when the cfg has none (ModuleDeployablePart.cs:656-661)
    int Pivot(const ModuleDeployablePart& m) const { return FindHeld(m.Str("pivotName")); }
    int BreakRoot(const ModuleDeployablePart& m) const { return FindHeld(m.Str("breakName").empty() ? m.Str("pivotName") : m.Str("breakName")); }
};

// ModuleGimbal.FixedUpdate: t.localRotation of gimbalTransforms[i] = FindModelTransforms(gimbalTransformName)[i]. The force host may know fewer transforms than
// the model has (the ones above a thrust transform, core/data/engine_thrust_transforms.json): then the list is the model's transforms with a thrust transform at or
// below them.
void PartModelHost::Hosted::ApplyGimbal(Entry& e) {
    ModuleGimbal& g = static_cast<ModuleGimbal&>(*e.module);
    if (g.newLocalRotations.empty()) return;
    std::vector<int>& nodes = e.nodes;
    if (e.nodesAt != LinkVersion() || nodes.size() != g.newLocalRotations.size()) {
        nodes = FindAll(Str(g, "gimbalTransformName"));
        e.nodesAt = LinkVersion();
    }
    if (nodes.size() != g.newLocalRotations.size()) {
        std::vector<int> thrust;
        PartModuleList& mods = Owner().Modules();
        for (size_t i = 0; i < mods.Count(); ++i)
            if (mods.GetModule(i)->IsA("ModuleEngines"))
                for (int n : FindAll(Str(*mods.GetModule(i), "thrustVectorTransformName"))) thrust.push_back(n);
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                                   [&](int n) { return std::none_of(thrust.begin(), thrust.end(), [&](int t) { return Rig().IsChildOf(t, n); }); }),
                    nodes.end());
        if (nodes.size() != g.newLocalRotations.size()) return;
    }
    for (size_t i = 0; i < nodes.size(); ++i)
        if (!Same(Rig().At(nodes[i]).lr, g.newLocalRotations[i])) Rig().SetLocalRotation(nodes[i], g.newLocalRotations[i]);
}

void PartModelHost::Hosted::ApplyControlSurface(Entry& e) {
    // ctrlSurface.localRotation = Quaternion.AngleAxis(deflection, Vector3.right) * neutral (ModuleControlSurface.cs:742, :800), where neutral is the
    // transform's prefab rotation. The module's own `neutral` stays the identity (its forces do not read it), so what it holds is the AngleAxis alone;
    // q * identity is q.
    ModuleControlSurface& cs = static_cast<ModuleControlSurface&>(*e.module);
    if (e.nodesAt != LinkVersion() || e.nodes.empty()) {
        e.nodes = {Find(Str(cs, "transformName"))};
        e.nodesAt = LinkVersion();
    }
    const int node = e.nodes.front();
    if (node < 0) return;
    const Quaternionf q = cs.ctrlSurfaceLocalRotation * Rig().PrefabAt(node).lr;
    if (!Same(Rig().At(node).lr, q)) Rig().SetLocalRotation(node, q);
}

// FlagDecalBackground.EnableCurrentFlagMesh (FlagDecalBackground.cs:417)
void PartModelHost::Hosted::ApplyFlag(Entry& e) {
    if (e.nodesAt != LinkVersion() || e.flags.empty()) {
        e.flags = FlagMeshesOf(Owner(), *e.module);
        e.nodes.clear();
        for (const FlagMesh& f : e.flags) e.nodes.push_back(Find(f.meshName));
        e.nodesAt = LinkVersion();
    }
    if (e.flags.empty() || Owner().variants == nullptr || Owner().variants->variantList.empty()) return;
    const bool portrait = e.module->Get<bool>("displayingPortrait") && std::any_of(e.flags.begin(), e.flags.end(), [](const FlagMesh& f) { return f.portrait; });
    const int size = e.module->Get<int32_t>("flagSize");
    const std::string& variant = Owner().variants->SelectedVariant()->name;
    if (e.Saw(static_cast<float>(size), portrait ? 1.0f : 0.0f, static_cast<float>(Owner().variants->Get<int32_t>("variantIndex")))) return;
    for (size_t i = 0; i < e.flags.size(); ++i)
        if (e.nodes[i] >= 0) Rig().SetActive(e.nodes[i], FlagMeshShown(e.flags[i], size, portrait, variant));
}

// ModuleLight.ModifyLightVector (ModuleLight.cs:419)
void PartModelHost::Hosted::ApplyLamp(Entry& e) {
    if (e.nodesAt != LinkVersion()) {
        const LampPose p = LampPoseOf(*e.module, Rig());
        e.nodesAt = LinkVersion();
        e.nodes.clear();
        if (p.both >= 0 || p.rotate >= 0 || p.pitch >= 0) e.nodes = {p.both, p.rotate, p.pitch};
    }
    if (e.nodes.empty() || e.Saw(e.module->Get<float>("rotationAngle"), e.module->Get<float>("pitchAngle"), 0.0f)) return;  // most lamps cannot be aimed
    const LampPose p = LampPoseOf(*e.module, Rig());
    const auto turn = [this](int node, const Quaternionf& q) {
        if (node >= 0 && !Same(Rig().At(node).lr, q)) Rig().SetLocalRotation(node, q);
    };
    turn(p.both, p.bothRotation);
    turn(p.rotate, p.rotateRotation);
    turn(p.pitch, p.pitchRotation);
}

// ===================================================================================== the seams

struct PartModelHost::Saved {
    std::function<PartModel*(Part&)> lighting;  // WP-48a
    StructuralModelHooks structural;
    ModulePartVariants::ApplyVariantHooks variants;
    ModuleJettison::Hooks jettison;
    LaunchClamp::Hooks clamp;
    std::function<std::vector<std::shared_ptr<Animation>>(PartModule&)> modelAnimations;
    std::function<bool(PartModule&, const std::string&)> hasModelTransform;
    std::function<std::optional<DeployablesEnvironment::TrackingFrame>(ModuleDeployablePart&)> trackingFrame;
    std::function<void(ModuleDeployablePart&, float, float)> alignPanel;
    std::function<bool(ModuleDeployablePart&, const Vector3f&, std::string&)> trackingRaycast;
    std::function<void(ModuleDeployablePart&, DeployablesEnvironment::PanelRotationOp, float)> panelRotation;
    std::function<std::optional<Quaternionf>(ModuleDeployablePart&)> panelLocalRotation;
    std::function<double(ModuleDeployablePart&)> secondaryTransformAltitude;
    std::function<void(ModuleDeployablePart&)> convertBreakObjects;
    std::function<Vector3d(Part&)> velocity;
    std::function<double(Part&)> staticPressure, altitudeAtPos;
    std::function<bool(Part&, float)> raycastDown;
    std::function<std::optional<Quaternionf>(ModuleParachute&, const ParachuteEnvironment::CanopyInput&)> orientCanopy;
    std::function<std::vector<bool>(Part&, const std::string&)> findAnimations;
    std::function<int(Part&, const std::string&)> findModelTransformCount;
    std::function<const ProcessingVessel*(const Part&)> vesselOf;
    std::function<bool(Part&, const std::string&)> drillTransform;
    std::function<bool(PartModule&)> impactRaycast;
    decltype(physics::ExhaustDamage::raycast) exhaustRaycast;
    std::function<std::optional<Vector3f>(PartModule&)> intakeForward;
    std::function<void()> beforeFlightIntegrator;
    std::function<void(Vessel&)> beforePartsStart;
    // Part.vessel as a record, one per vessel and moment (a record copies the vessel's part list)
    struct VesselRecord {
        ProcessingVessel record;
        float fixedTime = -1.0f;
        int frame = -1;
        uint64_t serial = 0;
    };
    std::map<const Vessel*, VesselRecord> records;
};

PartModelHost::PartModelHost(PrototypeSource source, physics::PhysicsBubble* bubble) : source_(std::move(source)), bubble_(bubble) {}
PartModelHost::~PartModelHost() { Uninstall(); }

PartModelHost::Hosted& PartModelHost::HostedOf(Part& part) {
    if (!part.model) part.model = std::make_shared<Hosted>(part, source_ ? source_(part) : nullptr);
    return static_cast<Hosted&>(*part.model);
}
PartModel& PartModelHost::ModelOf(Part& part) { return HostedOf(part); }

std::shared_ptr<mu::PartModelRig> PartModelHost::LiveRig(Part& part) { return HostedOf(part).RigPtr(); }
std::shared_ptr<Animation> PartModelHost::LiveAnimation(Part& part, int rigAnimation) {
    const auto& all = HostedOf(part).Animations();
    return rigAnimation >= 0 && static_cast<size_t>(rigAnimation) < all.size() ? all[static_cast<size_t>(rigAnimation)] : nullptr;
}
std::shared_ptr<mu::PartModelRig> PartModelHost::FreshRig(const Part& part) const {
    const std::shared_ptr<const PartModelPrototype> proto = source_ ? source_(part) : nullptr;
    return proto && proto->Valid() ? std::make_shared<mu::PartModelRig>(proto->rig) : nullptr;
}

void PartModelHost::Install() {
    if (saved_) return;
    saved_ = std::make_unique<Saved>();
    Saved& s = *saved_;
    using DE = DeployablesEnvironment;
    using PE = ParachuteEnvironment;

    // ---- WP-48a: the Light components and materials of ModuleLight / ModuleColorChanger / ModuleStatusLight
    s.lighting = LightingEnvironment::modelOf;
    LightingEnvironment::modelOf = [this](Part& p) { return &ModelOf(p); };

    // ---- transforms by name (Part.FindModelTransform) and their GameObjects
    s.structural = StructuralModel();
    StructuralModelHooks& sm = StructuralModel();
    sm.hasModelTransform = [this](Part& p, const std::string& name) { return HostedOf(p).Find(name) >= 0; };
    // a module keeps the reference it found, so an object that left the model still answers (ModuleJettison.jettisonTransform)
    sm.modelTransformActive = [this](Part& p, const std::string& name) {
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(name);
        return n >= 0 && h.Rig().At(n).active;
    };
    sm.setModelTransformActive = [this](Part& p, const std::string& name, bool active) {
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(name);
        if (n >= 0) h.Rig().SetActive(n, active);
    };
    sm.removeModelTransformColliders = [this](Part& p, const std::string& name) {
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(name);
        if (n >= 0) h.Rig().RemoveColliders(n);
    };
    sm.setModelTransformParent = [this](Part& p, const std::string& name, Part& newParent) {
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(name);
        if (n < 0) return;
        HostedOf(newParent);
        h.Reparent(n, newParent);
    };
    sm.modelTransformParentPart = [this](Part& p, const std::string& name) -> Part* {
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(name);
        return n < 0 ? nullptr : h.ParentPart(n);
    };

    // ---- ModulePartVariants: PartVariant.UpdateModel (PartVariant.cs:471): the first transform with the name, inactive ones included, in list order
    s.variants = ModulePartVariants::hooks;
    ModulePartVariants::hooks.applyModel = [this, prev = s.variants.applyModel](Part& p, const PartVariant& variant, int index) {
        Hosted& h = HostedOf(p);
        for (const PartGameObjectInfo& g : variant.infoGameObjects) {
            const int n = h.Find(g.Name());
            if (n >= 0) h.Rig().SetActive(n, g.Status());
        }
        if (prev) prev(p, variant, index);
        if (h.scanned) h.ApplyFieldModules();  // FlagDecalBackground.OnVariantApplied (FlagDecalBackground.cs:455)
    };
    // ModulePartVariants.cs:119-128: the generic animations the variant disables
    ModulePartVariants::hooks.applyAnimations = [prev = s.variants.applyAnimations](Part& p, const PartVariant& variant) {
        for (size_t i = 0; i < p.Modules().Count(); ++i)
            if (auto* a = dynamic_cast<ModuleAnimateGeneric*>(p.Modules().GetModule(i))) {
                const bool listed = std::find(variant.disabledAnimations.begin(), variant.disabledAnimations.end(), Str(*a, "animationName")) != variant.disabledAnimations.end();
                if (a->AnimationIsDisabledByVariant() != listed) a->VariantToggleAnimationDisabled(listed);
            }
        if (prev) prev(p, variant);
    };

    // ---- ModuleJettison.cs:202: the shroud becomes a physical object of its own (its debris is not simulated: it leaves the snapshot)
    s.jettison = ModuleJettison::hooks;
    ModuleJettison::hooks.jettisonTransformToPhysical = [this, prev = s.jettison.jettisonTransformToPhysical](Part& p, ModuleJettison& m) {
        if (prev) prev(p, m);
        Hosted& h = HostedOf(p);
        const int n = h.FindHeld(m.JettisonTransformName());
        if (n >= 0) h.Detach(n);
    };

    // ---- LaunchClamp.cs:157-256, :347
    s.clamp = LaunchClamp::hooks;
    LaunchClamp::hooks.initialHeightFromModel = [this](Part& p) -> std::optional<float> {
        Hosted& h = HostedOf(p);
        LaunchClamp* c = nullptr;
        for (size_t i = 0; i < p.Modules().Count() && c == nullptr; ++i) c = dynamic_cast<LaunchClamp*>(p.Modules().GetModule(i));
        if (c == nullptr) return std::nullopt;
        const int anchor = h.Find(Str(*c, "trf_anchor_name")), pivot = h.Find(Str(*c, "trf_towerPivot_name")), stretch = h.Find(Str(*c, "trf_towerStretch_name"));
        if (anchor < 0 || pivot < 0 || stretch < 0) return std::nullopt;
        const Vector3f a = h.Rig().PartSpace(anchor).position, t = h.Rig().PartSpace(stretch).position;
        return (a - t).magnitude();  // Vector3.Distance
    };
    LaunchClamp::hooks.poseTower = [this](Part& p, LaunchClamp& c) {
        Hosted& h = HostedOf(p);
        mu::PartModelRig& rig = h.Rig();
        const int anchor = h.Find(Str(c, "trf_anchor_name")), pivot = h.Find(Str(c, "trf_towerPivot_name")), stretch = h.Find(Str(c, "trf_towerStretch_name"));
        if (anchor < 0 || pivot < 0 || stretch < 0) return;
        rig.SetLocalScale(stretch, Vector3f(1.0f, c.Get<float>("scaleFactor"), 1.0f));
        rig.SetLocalRotation(pivot, c.towerRotation);
        rig.SetLocalRotation(anchor, c.towerRotation);
        // anchor.position = towerStretch.position + -towerStretch.up * height
        const mu::RigPose s2 = rig.PartSpace(stretch);
        const Vector3f up = mu::RotateNative(s2.rotation, Vector3f(0.0f, 1.0f, 0.0f));
        const float height = c.Get<float>("height");
        rig.SetPartSpacePosition(anchor, Vector3f(s2.position.x + -up.x * height, s2.position.y + -up.y * height, s2.position.z + -up.z * height));
    };
    LaunchClamp::hooks.decoupleAnimation = [this](Part& p, LaunchClamp& c, LaunchClamp::Hooks::DecoupleAnimation op) {
        using Op = LaunchClamp::Hooks::DecoupleAnimation;
        Hosted& h = HostedOf(p);
        const std::string clip = Str(c, "anim_decouple_name");
        const int a = h.AnimationOn(Str(c, "trf_animationRoot_name"));
        AnimationState* st = h.State(a, clip);
        if (st == nullptr) return;
        switch (op) {
            case Op::Setup:
                st->wrapMode = WrapMode::ClampForever;
                st->weight = 1.0f;
                st->enabled = true;
                st->speed = 0.0f;
                break;
            case Op::Start: st->set_normalizedTime(0.0f); break;
            case Op::End: st->set_normalizedTime(1.0f); break;
            case Op::Play:
                st->speed = 1.0f;
                h.Animations()[static_cast<size_t>(a)]->Play(clip);
                break;
        }
    };

    // ---- the animation modules, the deployables, the parachute
    s.modelAnimations = DE::modelAnimations;
    DE::modelAnimations = [this](PartModule& m) {
        Part* p = PartOf(m);
        return p != nullptr ? HostedOf(*p).Animations() : std::vector<std::shared_ptr<Animation>>();
    };
    s.hasModelTransform = DE::hasModelTransform;
    DE::hasModelTransform = [this](PartModule& m, const std::string& name) {
        Part* p = PartOf(m);
        return p != nullptr && HostedOf(*p).Find(name) >= 0;
    };
    s.trackingFrame = DE::trackingFrame;
    // ModuleDeployablePart.cs:1155-1196
    DE::trackingFrame = [this](ModuleDeployablePart& m) -> std::optional<DE::TrackingFrame> {
        Part* p = PartOf(m);
        if (p == nullptr) return std::nullopt;
        Hosted& h = HostedOf(*p);
        const int pivot = h.Pivot(m), brk = h.BreakRoot(m), secondary = h.Find(m.Str("secondaryTransformName"));
        if (pivot < 0 && brk < 0) return std::nullopt;
        const int at = pivot >= 0 ? pivot : brk;
        DE::TrackingFrame f;
        f.partRight = p->partTransform.right();
        f.partUp = p->partTransform.up();
        f.partForward = p->partTransform.forward();
        f.pivotForward = h.WorldForward(at);
        f.panelEulerY = UnityNative::EulerAngles(h.WorldRotation(at)).y;
        const int dot = m.Get<bool>("useRaycastForTrackingDot") ? secondary : pivot;
        if (dot >= 0) f.trackingDotForward = h.WorldForward(dot);
        std::optional<Vector3f> target;  // trackingTransformLocal.position
        if (m.trackingBody) {
            for (const CelestialBody* b : FlightGlobals::Bodies())
                if (b != nullptr && b->flightGlobalsIndex == m.trackingBody->flightGlobalsIndex) target = b->position.ToVector3f();
        } else if (m.trackingVesselSet) {
            for (Vessel* v : FlightGlobals::Vessels)
                if (v != nullptr && v->id.ToString() == m.vesselID) target = v->vesselTransform.position;
        }
        if (target) {
            const Vector3f d = *target - h.WorldPosition(at);
            f.trackingDirection = d.normalized();
            f.trackingDistance = d.magnitude();
        }
        return f;
    };
    s.alignPanel = DE::alignPanel;
    // ModuleDeployablePart.cs:1173-1176
    DE::alignPanel = [this](ModuleDeployablePart& m, float offset, float t) {
        Part* p = PartOf(m);
        if (p == nullptr) return;
        Hosted& h = HostedOf(*p);
        const int pivot = h.Pivot(m);
        if (pivot < 0 || !m.trackingBody) return;
        Vector3f target;
        for (const CelestialBody* b : FlightGlobals::Bodies())
            if (b != nullptr && b->flightGlobalsIndex == m.trackingBody->flightGlobalsIndex) target = b->position.ToVector3f();
        const Quaternionf rotation = h.WorldRotation(pivot);
        const Vector3f scale = h.Rig().PartSpace(pivot).scale;
        Vector3f v = mu::RotateNative(UnityNative::Inverse(rotation), target - h.WorldPosition(pivot));  // InverseTransformPoint
        v = Vector3f(v.x / scale.x, v.y / scale.y, v.z / scale.z);
        const float y = f32store(fx(offset) + fx(Mathf::Atan2(v.x, v.z)) * fx(57.29578f));
        const Quaternionf b = rotation * UnityNative::Euler(Vector3f(0.0f, y, 0.0f));
        h.SetWorldRotation(pivot, QuaternionLerpNative(rotation, b, t));
    };
    s.trackingRaycast = DE::trackingRaycast;
    // ModuleDeployableSolarPanel.cs:222-262. Approximate: the scaled-space planets are spheres of their radius, the local ray sees the bubble's colliders
    // (the parts' proxies, the terrain and the facilities) up to 100 km.
    DE::trackingRaycast = [this](ModuleDeployablePart& m, const Vector3f& direction, std::string& blocker) {
        Part* p = PartOf(m);
        if (p == nullptr || !m.trackingBody) return true;
        Hosted& h = HostedOf(*p);
        const int secondary = h.Find(m.Str("secondaryTransformName"));
        if (secondary < 0) return true;
        const Vector3d origin(h.WorldPosition(secondary));
        const Vector3d dir = Vector3d(direction);
        double nearest = std::numeric_limits<double>::infinity();
        const CelestialBody* first = nullptr;
        for (const CelestialBody* b : FlightGlobals::Bodies()) {
            if (b == nullptr) continue;
            const Vector3d oc = b->position - origin;
            const double along = Vector3d::Dot(oc, dir), d2 = oc.sqrMagnitude() - along * along, r2 = b->Radius * b->Radius;
            if (oc.sqrMagnitude() <= r2 || along < 0.0 || d2 > r2) continue;  // a ray from inside a sphere does not hit it (back faces)
            const double hit = along - dotnet::Math::Sqrt(r2 - d2);
            if (hit < nearest) {
                nearest = hit;
                first = b;
            }
        }
        if (first != nullptr && first->flightGlobalsIndex != m.trackingBody->flightGlobalsIndex) {
            blocker = first->bodyName;
            return false;
        }
        const physics::VesselPhysics* vp = bubble_ != nullptr && p->vessel != nullptr ? bubble_->Host().Find(*p->vessel) : nullptr;
        if (vp == nullptr) return true;
        const Vector3d start = origin + dir * static_cast<double>(m.Get<float>("raycastOffset"));
        if (bubble_->World().RayCast(vp->PhysicsFromTransform(start), dir, 1.0e5).hit) {
            blocker.clear();  // the name is only read with the part's window open (:239)
            return false;
        }
        return true;
    };
    s.panelRotation = DE::panelRotation;
    DE::panelRotation = [this](ModuleDeployablePart& m, DE::PanelRotationOp op, float t) {
        Part* p = PartOf(m);
        if (p == nullptr) return;
        Hosted& h = HostedOf(*p);
        const int pivot = h.Pivot(m);
        if (pivot < 0) return;
        const Quaternionf original = m.Get<Quaternionf>("originalRotation");
        if (op == DE::PanelRotationOp::SetOriginal) h.Rig().SetLocalRotation(pivot, original);
        else if (op == DE::PanelRotationOp::SetCurrent) h.Rig().SetLocalRotation(pivot, m.Get<Quaternionf>("currentRotation"));
        else h.Rig().SetLocalRotation(pivot, QuaternionLerpNative(h.Rig().At(pivot).lr, original, t));
    };
    s.panelLocalRotation = DE::panelLocalRotation;
    DE::panelLocalRotation = [this](ModuleDeployablePart& m) -> std::optional<Quaternionf> {
        Part* p = PartOf(m);
        if (p == nullptr) return std::nullopt;
        Hosted& h = HostedOf(*p);
        const int pivot = h.Pivot(m);
        return pivot < 0 ? std::nullopt : std::optional<Quaternionf>(h.Rig().At(pivot).lr);
    };
    s.secondaryTransformAltitude = DE::secondaryTransformAltitude;
    DE::secondaryTransformAltitude = [this](ModuleDeployablePart& m) {
        Part* p = PartOf(m);
        if (p == nullptr || p->vessel == nullptr) return 0.0;
        Hosted& h = HostedOf(*p);
        const int n = h.Find(m.Str("secondaryTransformName"));
        return n < 0 ? 0.0 : FlightGlobals::getAltitudeAtPos(Vector3d(h.WorldPosition(n)), p->vessel->mainBody());
    };
    s.convertBreakObjects = DE::convertBreakObjects;
    // ModuleDeployablePart.cs:943-989 recurse + ConvertToPhysicalObject: every renderer below the root goes (the debris is not simulated)
    DE::convertBreakObjects = [this](ModuleDeployablePart& m) {
        Part* p = PartOf(m);
        if (p == nullptr) return;
        Hosted& h = HostedOf(*p);
        const int root = h.BreakRoot(m);
        if (root < 0) return;
        for (int c : h.Rig().At(root).children) h.Detach(c);
    };

    s.velocity = PE::velocity;
    PE::velocity = [this](Part& p) {
        const physics::VesselPhysics* vp = bubble_ != nullptr && p.vessel != nullptr ? bubble_->Host().Find(*p.vessel) : nullptr;
        const Vector3f v = vp != nullptr ? vp->RigidbodyState(p).velocity : Vector3f();
        return Vector3d(v) + Krakensbane::GetFrameVelocity();
    };
    s.staticPressure = PE::staticPressure;
    PE::staticPressure = [](Part& p) {
        const CelestialBody* b = p.vessel != nullptr ? p.vessel->mainBody() : nullptr;
        return b != nullptr ? FlightGlobals::getStaticPressure(Vector3d(p.partTransform.position), *b) : 0.0;
    };
    s.altitudeAtPos = PE::altitudeAtPos;
    PE::altitudeAtPos = [](Part& p) { return p.vessel != nullptr ? FlightGlobals::getAltitudeAtPos(Vector3d(p.partTransform.position), p.vessel->mainBody()) : 0.0; };
    s.raycastDown = PE::raycastDown;
    PE::raycastDown = [this](Part& p, float distance) {  // ModuleParachute.cs:742, layer 15 "Local Scenery"
        if (bubble_ == nullptr || p.vessel == nullptr) return false;
        return bubble_->World()
            .RayCast(bubble_->StaticPhysicsFromWorld(Vector3d(p.partTransform.position)), -p.vessel->upAxis, static_cast<double>(distance), physics::PhysicsWorld::kLayerStatic)
            .hit;
    };
    s.orientCanopy = PE::orientCanopy;
    // ModuleParachute.cs:675-705
    PE::orientCanopy = [this](ModuleParachute& m, const PE::CanopyInput& in) -> std::optional<Quaternionf> {
        Part* p = PartOf(m);
        if (p == nullptr) return std::nullopt;
        Hosted& h = HostedOf(*p);
        const int canopy = h.FindHeld(Str(m, "canopyName"));
        if (canopy < 0) return std::nullopt;
        const PartTransform& pt = p->partTransform;
        const float sign = m.Get<bool>("invertCanopy") ? -1.0f : 1.0f;
        const Vector3f drag = p->fields.dragVectorDir;
        const Vector3f along(sign * drag.x, sign * drag.y, sign * drag.z);
        Quaternionf q = h.WorldRotation(canopy);
        if (in.rotateParachute) {
            Vector3f upwards = pt.forward();
            if (p->vessel != nullptr && m.symmetryCount > 0) upwards = (p->vessel->CurrentCoM() - pt.position).normalized();  // sic: transform.localPosition of a parentless part
            q = UnityNative::LookRotation(along, upwards);
            if (in.spreadDegrees != 0.0f) q = UnityNative::Multiply(q, UnityNative::Euler(Vector3f(in.spreadDegrees, 0.0f, 0.0f)));  // Transform.Rotate(.., Space.Self)
        }
        const float x = f32store(fx(Time::time) + fx(static_cast<float>(p->fields.craftID % 32)));
        const auto wobble = [x](float y) { return f32store(10.0 * (fx(PerlinNoise(x, y)) - 0.5)); };
        q = UnityNative::Multiply(q, UnityNative::Euler(Vector3f(wobble(0.0f), wobble(8.0f), wobble(16.0f))));
        const Vector3f forward = mu::RotateNative(q, Vector3f(0.0f, 0.0f, 1.0f));
        const Quaternionf dragVectorRotation = UnityNative::LookRotation(pt.InverseTransformDirection(forward), Vector3f(0.0f, 1.0f, 0.0f));
        const auto last = h.canopyRotation.find(&m);
        const Quaternionf shown = RotateTowardsNative(last != h.canopyRotation.end() ? last->second : q, q, in.rotationStepDegrees);
        h.SetWorldRotation(canopy, shown);
        h.canopyRotation[&m] = shown;
        return dragVectorRotation;
    };

    s.findAnimations = FXModuleEnvironment::findAnimations;
    FXModuleEnvironment::findAnimations = [this](Part& p, const std::string& clip) {
        std::vector<bool> out;
        for (const auto& a : HostedOf(p).Animations()) out.push_back(a->GetClip(clip));
        return out;
    };
    s.findModelTransformCount = FXModuleEnvironment::findModelTransformCount;
    FXModuleEnvironment::findModelTransformCount = [this](Part& p, const std::string& name) { return static_cast<int>(HostedOf(p).FindAll(name).size()); };

    // ---- Part.vessel as the value record the deployables and the parachute read, one per vessel and message pass
    s.vesselOf = ResourceProcessingEnvironment::vesselOf;
    if (!ResourceProcessingEnvironment::vesselOf)
        ResourceProcessingEnvironment::vesselOf = [this](const Part& p) -> const ProcessingVessel* {
            Saved::VesselRecord& r = saved_->records[p.vessel];
            if (r.serial != ResourceProcessingEnvironment::messagePass || r.record.parts.size() != p.vessel->parts.size()) {
                r.record = ResourceProcessingEnvironment::FromVessel(*p.vessel);
                r.serial = ResourceProcessingEnvironment::messagePass;
            }
            return &r.record;
        };

    // ---- WP-28c: the drills' impact transform and its ray, the harvesters' intake transform
    s.drillTransform = ResourceProcessingEnvironment::hasModelTransform;
    ResourceProcessingEnvironment::hasModelTransform = [this](Part& p, const std::string& name) { return HostedOf(p).Find(name) >= 0; };
    s.impactRaycast = ResourceProcessingEnvironment::impactRaycast;
    ResourceProcessingEnvironment::impactRaycast = [this](PartModule& m) { return ImpactRay(m); };
    s.intakeForward = ResourceProcessingEnvironment::intakeForward;
    ResourceProcessingEnvironment::intakeForward = [this](PartModule& m) -> std::optional<Vector3f> {  // ModuleResourceHarvester.cs:262
        Part* p = PartOf(m);
        auto* h = dynamic_cast<ModuleResourceHarvester*>(&m);
        if (p == nullptr || h == nullptr) return std::nullopt;
        const int n = HostedOf(*p).Find(h->intakeTransformName);
        return n < 0 ? std::nullopt : std::optional<Vector3f>(HostedOf(*p).WorldForward(n));
    };

    // ModuleEngines.cs:1314: the first part (a kerbal is one too) on the exhaust's ray; the layer mask leaves out the ground and the buildings
    s.exhaustRaycast = physics::ExhaustDamage::raycast;
    physics::ExhaustDamage::raycast = [this, hits = std::vector<physics::PhysicsWorld::RayHitShape>()](const Vector3f& position, const Vector3f& forward,
                                                                                                    float range, physics::ExhaustDamage::Hit& out) mutable {
        if (bubble_ == nullptr) return false;
        bubble_->World().RayCastAll(bubble_->PhysicsFromWorld(Vector3d(position)), Vector3d(forward), static_cast<double>(range),
                                    physics::PhysicsWorld::kLayerMoving, false, hits);
        for (const auto& hit : hits) {
            if (!(hit.distance > 0.0)) continue;
            out.distance = hit.distance;
            out.point = bubble_->WorldFromPhysics(hit.point);
            out.part = nullptr;
            for (const std::unique_ptr<physics::VesselPhysics>& b : bubble_->Host().Bindings())
                if (b->ClusterOfBody(hit.body) >= 0) {
                    out.part = b->PartAt(hit.subShapeUserData);
                    break;
                }
            return true;
        }
        return false;
    };

    // ---- the messages
    s.beforePartsStart = FlightScene::hooks.beforePartsStart;
    FlightScene::hooks.beforePartsStart = [this, prev = s.beforePartsStart](Vessel& v) {
        BeforePartsStart(v);
        if (prev) prev(v);
    };
    s.beforeFlightIntegrator = FlightScene::hooks.beforeFlightIntegrator;
    FlightScene::hooks.beforeFlightIntegrator = [this, prev = s.beforeFlightIntegrator] {
        if (prev) prev();
        FixedUpdate();
    };
}

// WP-28c: Physics.Raycast(impactTransform.position, impactTransform.forward, ImpactRange, ..): a harvester's hits layer 15 "Local Scenery"
// (ModuleResourceHarvester.cs:353, mask 32768), an asteroid or comet drill's the first collider, whose part must have the ModuleAsteroid /
// ModuleComet (ModuleAsteroidDrill.cs:161, ModuleCometDrill.cs:161). A collider the ray starts in is not reported, as in PhysX.
bool PartModelHost::ImpactRay(PartModule& m) {
    Part* p = PartOf(m);
    if (p == nullptr || bubble_ == nullptr) return false;
    Hosted& h = HostedOf(*p);
    const int n = h.Find(Str(m, "ImpactTransform"));
    if (n < 0) return false;
    const Vector3d from(h.WorldPosition(n)), along(h.WorldForward(n));
    const double range = static_cast<double>(m.Get<float>("ImpactRange"));
    std::vector<physics::PhysicsWorld::RayHitShape> hits;
    if (dynamic_cast<ModuleResourceHarvester*>(&m) != nullptr) {
        bubble_->World().RayCastAll(bubble_->StaticPhysicsFromWorld(from), along, range, physics::PhysicsWorld::kLayerStatic, false, hits);
        for (const auto& hit : hits)
            if (hit.distance > 0.0 && bubble_->Contacts().StaticInfo(hit.userData).layer == 15) return true;
        return false;
    }
    const char* object = m.IsA("ModuleCometDrill") ? "ModuleComet" : "ModuleAsteroid";
    bubble_->World().RayCastAll(bubble_->PhysicsFromWorld(from), along, range, physics::PhysicsWorld::kLayerAll, false, hits);
    for (const auto& hit : hits) {
        if (!(hit.distance > 0.0)) continue;
        for (const std::unique_ptr<physics::VesselPhysics>& b : bubble_->Host().Bindings())
            if (b->ClusterOfBody(hit.body) >= 0) {
                Part* other = b->PartAt(hit.subShapeUserData);
                return other != nullptr && other->FindModuleOfClass(object) != nullptr;
            }
        return false;
    }
    return false;
}

void PartModelHost::Uninstall() {
    if (!saved_) return;
    Saved& s = *saved_;
    using DE = DeployablesEnvironment;
    using PE = ParachuteEnvironment;
    LightingEnvironment::modelOf = s.lighting;
    StructuralModel() = s.structural;
    ModulePartVariants::hooks = s.variants;
    ModuleJettison::hooks = s.jettison;
    LaunchClamp::hooks = s.clamp;
    DE::modelAnimations = s.modelAnimations;
    DE::hasModelTransform = s.hasModelTransform;
    DE::trackingFrame = s.trackingFrame;
    DE::alignPanel = s.alignPanel;
    DE::trackingRaycast = s.trackingRaycast;
    DE::panelRotation = s.panelRotation;
    DE::panelLocalRotation = s.panelLocalRotation;
    DE::secondaryTransformAltitude = s.secondaryTransformAltitude;
    DE::convertBreakObjects = s.convertBreakObjects;
    PE::velocity = s.velocity;
    PE::staticPressure = s.staticPressure;
    PE::altitudeAtPos = s.altitudeAtPos;
    PE::raycastDown = s.raycastDown;
    PE::orientCanopy = s.orientCanopy;
    FXModuleEnvironment::findAnimations = s.findAnimations;
    FXModuleEnvironment::findModelTransformCount = s.findModelTransformCount;
    ResourceProcessingEnvironment::vesselOf = s.vesselOf;
    ResourceProcessingEnvironment::hasModelTransform = s.drillTransform;
    ResourceProcessingEnvironment::impactRaycast = s.impactRaycast;
    ResourceProcessingEnvironment::intakeForward = s.intakeForward;
    physics::ExhaustDamage::raycast = s.exhaustRaycast;
    FlightScene::hooks.beforePartsStart = s.beforePartsStart;
    FlightScene::hooks.beforeFlightIntegrator = s.beforeFlightIntegrator;
    saved_.reset();
}

// ===================================================================================== the messages

template <class F>
void PartModelHost::ForEachPart(F&& f) {
    ++ResourceProcessingEnvironment::messagePass;
    for (size_t i = 0; i < FlightGlobals::Vessels.size(); ++i) {
        Vessel* v = FlightGlobals::Vessels[i];
        if (v == nullptr || !v->loaded || v->state == Vessel::State::DEAD) continue;
        for (Part* p : v->parts)
            if (p != nullptr && p->fields.started) f(*p);
    }
    if (saved_ && saved_->records.size() > FlightGlobals::Vessels.size()) saved_->records.clear();
}

// Before the modules' OnStart: what the ports take as given of their model
void PartModelHost::BeforePartsStart(Vessel& v) {
    ++ResourceProcessingEnvironment::messagePass;
    for (Part* p : v.parts)
        if (p != nullptr && !p->fields.started) BeforePartStart(*p);
}

void PartModelHost::BeforePartStart(Part& part) {
    Hosted& h = HostedOf(part);
    h.Scan();
    h.ApplyFieldModules();  // FlagDecalBackground.OnStart (FlagDecalBackground.cs:84), ModuleLight.OnStart (ModuleLight.cs:790)
    for (Hosted::Entry& e : h.entries) {
        if (e.kind == Hosted::Kind::Ladder) {  // RetractableLadder.cs:126-160
            auto& l = static_cast<RetractableLadder&>(*e.module);
            const int root = h.Find(l.ladderAnimationRootName()), a = h.AnimationOn(l.ladderAnimationRootName());
            const AnimationState* st = h.State(a, l.ladderRetractAnimationName());
            l.rig.rootTransformFound = root >= 0;
            l.rig.animationFound = a >= 0;
            l.rig.clipFound = st != nullptr;
            l.rig.clip.name = l.ladderRetractAnimationName();
            if (st != nullptr) l.rig.clip.length = st->length;
            const int collider = h.Find(l.ladderColliderName());
            l.rig.colliderTransformFound = collider >= 0;
            l.rig.colliderFound = collider >= 0 && h.Rig().At(collider).src != nullptr && !h.Rig().At(collider).src->colliders.empty();
        } else if (e.kind == Hosted::Kind::LookAt || e.kind == Hosted::Kind::Constrain) {
            // The object lists (public fields, copied by Instantiate in KSP) are filled by OnLoad from the prefab's transforms, which the part loader does not
            // have: loaded again here from the MODULE node of the part cfg
            for (const PartModuleData& d : part.ModuleData)
                if (d.module.get() == e.module && d.config) h.Message(e, [&] { e.module->OnLoad(*d.config); });
        } else if (e.kind == Hosted::Kind::Deployable) {
            auto& m = static_cast<ModuleDeployablePart&>(*e.module);
            if (!m.repairTransforms)
                m.repairTransforms = [this](ModuleDeployablePart& d) {  // ModuleDeployablePart.cs:448: the broken subtree is replaced by the prefab's
                    Part* owner = PartOf(d);
                    if (owner == nullptr) return false;
                    Hosted& o = HostedOf(*owner);
                    const int root = o.BreakRoot(d);
                    if (root < 0) return false;
                    o.Restore(root);
                    return true;
                };
        }
    }
}

void PartModelHost::FixedUpdate() {
    ForEachPart([this](Part& p) { FixedUpdate(p); });
}
void PartModelHost::Update() {
    ForEachPart([this](Part& p) { Update(p); });
}
void PartModelHost::UpdateAnimations(float deltaTime) {
    ForEachPart([this, deltaTime](Part& p) { UpdateAnimations(p, deltaTime); });
}
void PartModelHost::LateUpdate() {
    ForEachPart([this](Part& p) { LateUpdate(p); });
}
void PartModelHost::Collect() {
    ForEachPart([this](Part& p) { Collect(p); });
}

void PartModelHost::FixedUpdate(Part& part) {
    Hosted& h = HostedOf(part);
    h.Scan();
    if (h.entries.empty()) return;
    h.ApplyFieldModules();
    h.ApplyForceModules();  // the force modules ran before this slot (PartModuleForces)
    using K = Hosted::Kind;
    for (Hosted::Entry& e : h.entries)
        h.Message(e, [&] {
            switch (e.kind) {
                case K::Parachute: {
                    auto& m = static_cast<ModuleParachute&>(*e.module);
                    m.FixedUpdate();
                    h.ApplyParachute(m);
                    // lastRot outside the deployed phases (ModuleParachute.cs:661-672, :709-716)
                    if (m.deploymentState != ModuleParachute::deploymentStates::SEMIDEPLOYED && m.deploymentState != ModuleParachute::deploymentStates::DEPLOYED) {
                        const Vector3f d = part.fields.dragVectorDir;
                        const float sign = m.Get<bool>("invertCanopy") ? -1.0f : 1.0f;
                        const int canopy = h.FindHeld(Str(m, "canopyName"));
                        if (d != Vector3f(0.0f, 0.0f, 0.0f))
                            h.canopyRotation[&m] = UnityNative::LookRotation(Vector3f(sign * d.x, sign * d.y, sign * d.z), part.partTransform.forward());
                        else if (canopy >= 0)
                            h.canopyRotation[&m] = h.WorldRotation(canopy);
                    }
                    break;
                }
                case K::Deployable: static_cast<ModuleDeployablePart&>(*e.module).FixedUpdate(); break;
                case K::AnimateGeneric:
                    if (static_cast<ModuleAnimateGeneric&>(*e.module).behaviourEnabled) static_cast<ModuleAnimateGeneric&>(*e.module).FixedUpdate();
                    break;
                case K::AnimateThrottle: {
                    auto& m = static_cast<FXModuleAnimateThrottle&>(*e.module);
                    m.FixedUpdate();
                    if (m.behaviourEnabled) h.PushState(m.animationComponent, Str(m, "animationName"), m.animation, m.Get<bool>("affectTime"));
                    break;
                }
                case K::AnimateRCS: {
                    auto& m = static_cast<FXModuleAnimateRCS&>(*e.module);
                    m.FixedUpdate();
                    if (m.behaviourEnabled)
                        for (size_t i = 0; i < m.anims.size(); ++i)
                            if (m.anims[i]) h.PushState(static_cast<int>(i), Str(m, "animationName"), *m.anims[i], m.Get<bool>("affectTime"));
                    break;
                }
                case K::Ladder: static_cast<RetractableLadder&>(*e.module).FixedUpdate(); break;
                case K::LookAt: {
                    auto& m = static_cast<FXModuleLookAtConstraint&>(*e.module);
                    m.OnFixedUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                case K::Constrain: {
                    auto& m = static_cast<FXModuleConstrainPosition&>(*e.module);
                    m.OnFixedUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                default: break;
            }
        });
}

void PartModelHost::Update(Part& part) {
    Hosted& h = HostedOf(part);
    h.Scan();
    using K = Hosted::Kind;
    for (Hosted::Entry& e : h.entries)
        h.Message(e, [&] {
            switch (e.kind) {
                case K::AnimationSetter: static_cast<ModuleAnimationSetter&>(*e.module).Update(); break;
                case K::AnimationGroup: {
                    auto& m = static_cast<ModuleAnimationGroup&>(*e.module);
                    if (!e.started) {
                        e.started = true;
                        m.Start();  // Unity: before the behaviour's first Update
                    }
                    m.Update();
                    break;
                }
                case K::Ladder: static_cast<RetractableLadder&>(*e.module).Update(); break;
                case K::LookAt: {
                    auto& m = static_cast<FXModuleLookAtConstraint&>(*e.module);
                    m.OnUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                case K::Constrain: {
                    auto& m = static_cast<FXModuleConstrainPosition&>(*e.module);
                    m.OnUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                default: break;
            }
        });
}

void PartModelHost::UpdateAnimations(Part& part, float deltaTime) {
    Hosted& h = HostedOf(part);
    if (h.Animations().empty()) return;
    for (Hosted::Entry& e : h.entries)
        if (e.kind == Hosted::Kind::Ladder) h.PushLadder(static_cast<RetractableLadder&>(*e.module));
    h.PartModel::UpdateAnimations(deltaTime);
    for (Hosted::Entry& e : h.entries)
        if (e.kind == Hosted::Kind::Ladder) h.PullLadder(static_cast<RetractableLadder&>(*e.module));
}

void PartModelHost::LateUpdate(Part& part) {
    Hosted& h = HostedOf(part);
    h.Scan();
    using K = Hosted::Kind;
    for (Hosted::Entry& e : h.entries)
        h.Message(e, [&] {
            switch (e.kind) {
                case K::Deployable: static_cast<ModuleDeployablePart&>(*e.module).LateUpdate(); break;
                case K::AnimationGroup: static_cast<ModuleAnimationGroup&>(*e.module).LateUpdate(); break;
                case K::LookAt: {
                    auto& m = static_cast<FXModuleLookAtConstraint&>(*e.module);
                    m.LateUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                case K::Constrain: {
                    auto& m = static_cast<FXModuleConstrainPosition&>(*e.module);
                    m.LateUpdate();
                    h.ApplyConstraints(e, m.TakeTracked());
                    break;
                }
                default: break;
            }
        });
}

void PartModelHost::Collect(Part& part) {
    Hosted& h = HostedOf(part);
    h.Scan();
    if (h.entries.empty()) return;
    h.ApplyFieldModules();
    h.ApplyForceModules();
    for (Hosted::Entry& e : h.entries) {
        if (e.kind == Hosted::Kind::Parachute) {
            h.ApplyParachute(static_cast<ModuleParachute&>(*e.module));
        } else if (e.kind == Hosted::Kind::Deployable) {
            // ModuleDeployablePart.cs:938-942 / :1076: a broken panel's transforms are inactive
            auto& m = static_cast<ModuleDeployablePart&>(*e.module);
            if (m.deployState() == ModuleDeployablePart::DeployState::BROKEN) {
                const int root = h.BreakRoot(m);
                if (root >= 0) h.Rig().SetActive(root, false);
            }
        }
    }
}

}  // namespace ksp::host
