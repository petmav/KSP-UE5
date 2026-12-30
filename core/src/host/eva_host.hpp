// WP-32b: the EVA kerbal (KerbalEVA, FlightEVA: WP-32) in the hosted flight. What KSP gets from Unity's scene (the kerbal prefab's Rigidbody,
// colliders, transforms and AnimationClips, OnCollision* / OnTrigger* messages, Physics.Raycast, the FlightEVA MonoBehaviour) wired to the
// physics bubble and the host.
//
// The values of the kerbal prefabs are Unity data and not in the repository: <extraction_root>/eva/kerbals.json, written from the user's game
// copy by core/tools/wp32b/extract_eva_kerbals.py. Without that file an EVA is refused with a message that says so; nothing is invented.
//
// Nothing here runs, and no process-wide hook is set, before the first kerbal of the scene (a flight without EVA is bit-identical to one
// without this file).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ksp/core/coroutine.hpp"
#include "ksp/eva/eva_engine.hpp"
#include "ksp/parts/part_colliders.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "kspcore/kspcore_eva.h"

namespace ksp {
class FlightCamera;
class FlightEVA;
class KerbalEVA;
class Part;
class ProtoCrewMember;
class Vessel;
namespace physics {
class PhysicsBubble;
}
}  // namespace ksp

namespace ksp::host {

// ---- the prefab data ---------------------------------------------------------------------------------------------------------------------

inline constexpr const char* kEvaKerbalDataFile = "eva/kerbals.json";

// KerbalAnimationState as the prefab serializes it (KerbalAnimationState.cs:6-46), without the mixing transforms (rig data, the shell's)
struct EvaAnimationData {
    std::string field, animationName;
    bool hasJpVariant = false, scaleWithGravity = false;
    float speedAt1Gee = 0.0f, start = 0.0f, end = 1.0f, weight = 0.0f, cutAnimationTime = 0.0f, startExpressionTime = 0.0f;
    int layer = 0;
};
struct EvaClipData {
    float length = 0.0f;
    int wrapMode = 0;  // UnityEngine.WrapMode of the state: Default 0 (plays once), Once 1, Loop 2, PingPong 4, ClampForever 8
};
struct EvaColliderData {
    std::string name;
    std::vector<std::string> roles;  // the KerbalEVA fields that hold it: character, body, ladder, helmet, otherRagdoll, otherPhysic, ladderTop, ladderBottom
    int ragdollNode = -1;            // ragdollNodes[i].collider
    int underNode = -1;              // the ragdoll node whose object it is on or below: KerbalEVA.SetRagdoll switches that on and off
    int layer = 0;
    bool trigger = false, enabled = true;
    mu::Node node;                   // the collider component on its transform (name, tag, layer), pose and scale below
    Vector3f position;               // of that transform in the part's frame
    Quaternionf rotation = Quaternionf::identity();
    Vector3f scale{1.0f, 1.0f, 1.0f};
    bool Has(const char* role) const;
};
struct EvaRagdollNodeData {
    std::string name;
    Vector3f position;
    bool root = false;  // ragdollNodes[i].rb == part.rb
};
struct EvaKerbalData {
    std::vector<EvaColliderData> colliders;
    std::vector<EvaRagdollNodeData> nodes;
    Vector3f footPivot, ladderPivot;
    float halfHeight = 0.0f;
    int layer = 0;                        // of its character colliders (what a ray's mask is asked for)
    int crewCapacity = 0;                 // Part.CrewCapacity (Part.cs:223)
    std::vector<std::string> transforms;  // the names of the prefab's transforms (Part.FindModelTransform: the parachute's canopy and cap)
    float helmetOnRadius = 0.0f, helmetOffRadius = 0.0f;
    Vector3f helmetOnCenter, helmetOffCenter;
    std::vector<EvaAnimationData> animations;
    std::vector<int> syncLayers;
    std::map<std::string, EvaClipData> clips;
};
struct EvaPrefabData {
    bool synthetic = false;
    std::array<uint32_t, 32> layers{};           // the project's layer collision matrix: bit j of layers[i] = layers i and j collide
    bool Meet(int a, int b) const { return (layers[static_cast<size_t>(a)] >> b & 1u) != 0; }
    std::map<std::string, EvaKerbalData> parts;  // by part name (kerbalEVA, kerbalEVAfemale, ...)
};
// Throws std::runtime_error on a file that lacks something KerbalEVA reads.
std::shared_ptr<const EvaPrefabData> LoadEvaPrefabData(const std::string& path);

// ---- the host ----------------------------------------------------------------------------------------------------------------------------

struct EvaHostScene {
    physics::PhysicsBubble* bubble = nullptr;
    std::function<std::vector<mu::PartColliderShape>(Part&)> partShapes;  // every collider of a part with its triggers, at the present pose
    std::function<void(const std::string&, float)> screenMessage;
    std::function<FlightCamera*()> camera;
    std::function<bool()> mapShown;
    std::function<void(Vessel&)> beginEffects;                            // Part.Start's effect half of a new vessel's parts
    std::string extractionRoot;
};

class EvaHost {
public:
    explicit EvaHost(EvaHostScene scene);
    ~EvaHost();
    EvaHost(const EvaHost&) = delete;
    EvaHost& operator=(const EvaHost&) = delete;

    bool Active() const { return active_; }  // a kerbal is or was outside in this scene

    // KerbalPortrait.ClickEVA (KerbalPortrait.cs:177) for hatch 0, CrewHatchController.OnEVABtn (CrewHatchController.cs:155) for the
    // hatch-th "Airlock" collider of the part else. 0: refused, `reason` = KSP's screen message (or why the host cannot).
    uint32_t StartEva(uint32_t partFlightId, int crewIndex, int hatch, std::string& reason);
    // CrewHatchController.LateUpdate's ray (:91): the part and the number of the Airlock collider it hits
    bool PickHatch(const Vector3d& worldOrigin, const Vector3d& direction, uint32_t& partFlightId, int& hatch);
    // the crew of the airlock the kerbal touches: the "Board" key's event (KerbalEVA.cs On_boardPart -> BoardPart)
    bool Board(uint32_t vesselId, std::string& reason);
    // KerbalEVA.cs:6690, the question's Cancel button: nothing happens but that the dialog is gone. False: no question was open.
    bool DeclineBoard(uint32_t vesselId);
    size_t Crew(uint32_t partFlightId, kspcore_eva_crew_member* out, size_t capacity);
    bool State(uint32_t vesselId, kspcore_eva_state& out);
    size_t AnimationStates(uint32_t vesselId, kspcore_eva_animation* out, size_t capacity);
    bool Look(uint32_t vesselId, kspcore_eva_look& out);
    size_t JetGroups(uint32_t vesselId, kspcore_eva_jets* out, size_t capacity);

    // the colliders of a kerbal part (VesselPhysicsOptions::colliders asks first); false: not a kerbal of this host
    bool Colliders(const Part& part, std::vector<physics::ColliderProxy>& out) const;
    bool HasMovingColliders(const Part& part) const;

    // ---- Unity's messages, in the frame's order
    void AfterFixedUpdate();              // the physics step's OnCollision* and OnTrigger*, then the WaitForFixedUpdate coroutines
    void Update(float unscaledDelta);     // MonoBehaviour.Update
    void ResumeAfterUpdate();             // the coroutines between Update and LateUpdate, then the animation clock
    void LateUpdate();

private:
    class Engine;
    struct Kerbal;
    struct Hooks;
    struct Trigger;
    friend class Engine;

    void Activate();
    const EvaPrefabData* Data(std::string& error);
    Kerbal* Of(const Part* part) const;
    Kerbal* OfVessel(uint32_t vesselId) const;
    void Attach(Part& part);                       // before Part.Start of a kerbal: the engine, the prefab's data
    void FixedUpdateKerbals();
    void Messages(Kerbal& k);
    void Triggers(Kerbal& k);
    void Reap();                                   // kerbals whose vessel is gone
    template <class F>
    void Call(Kerbal& k, F&& f);                   // runs a script function; a Transform it wrote goes to the Rigidbody
    void CallAll(const std::function<void()>& f);  // the same over every kerbal (coroutine passes)
    void Snapshot(Kerbal& k);
    void Push(Kerbal& k);
    std::vector<Trigger*> PartTriggers(Part& part, const char* tag);
    bool Ray(const Kerbal* self, const Vector3f& origin, const Vector3f& direction, float distance, int mask, bool ignoreSelf, EvaRaycastHit& hit,
             Part** hitPart = nullptr);
    bool HeightRay(const Kerbal& k, EvaRaycastHit& hit, Part** below);  // Vessel.GetHitFromSurface
    void GroundRay(Kerbal& k);                     // Vessel.GetHeightFromSurface

    EvaHostScene scene_;
    bool active_ = false, dataTried_ = false;
    std::shared_ptr<const EvaPrefabData> data_;
    std::string dataError_;
    std::unique_ptr<Hooks> hooks_;
    std::unique_ptr<FlightEVA> flightEva_;
    CoroutineScheduler scheduler_;
    std::vector<std::unique_ptr<Kerbal>> kerbals_;
    std::vector<std::unique_ptr<Kerbal>> gone_;    // kept to the scene's end: other objects may still hold their colliders
    std::unique_ptr<Part> spawning_;               // instantiated, not yet in a vessel
    std::map<std::pair<uint32_t, int>, std::unique_ptr<Trigger>> triggers_;   // (part flightID, collider index)
    std::map<uint64_t, std::unique_ptr<EvaCollider>> statics_;
    std::map<uint32_t, std::unique_ptr<EvaCollider>> solids_;                 // a part's solid colliders as one, by flightID
    std::map<std::string, bool> hasTriggers_;      // by part name
    float realtime_ = 0.0f;
    std::string stateText_[4], lookText_[4];
    std::vector<std::array<std::string, 3>> crewText_;
    std::string prompts_;  // the key prompts of this frame (ScreenMessageStyle.KERBAL_EVA)
};

}  // namespace ksp::host
