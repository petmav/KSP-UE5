// WP-UE-10: the model of one LOADED part: its transform hierarchy (mu::PartModelRig, one copy per part), its Animation components and what became of the
// transforms that left it. In KSP this is the GameObject tree below part.transform; the modules show, hide, move and re-parent its transforms.
//
// A part type's files are read once (PartModelPrototype); every part of that type copies the prototype's rig. The class is plain data and engine agnostic; the
// wiring of the modules is ksp/host/part_model_host.hpp.
//
// Transforms that leave the model:
//   * re-parented: `transform.parent = otherPart.transform` keeps the world pose, the transform then rides on the other part and is no longer below this
//     part's "model" (Part.FindModelTransform does not find it any more): the shroud of an engine with a part below (ModuleJettison.cs:382), the anchor of
//     a radial decoupler (ModuleAnchoredDecoupler.cs:51);
//   * detached: physicalObject.ConvertToPhysicalObject makes the GameObject debris of its own (ModuleJettison.cs:202, ModuleDeployablePart.cs:983).
//
// `Changes()` is the state the snapshot sends: the nodes that differ from the part type's prefab (kspcore_node_pose, kspcore_frame.h).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ksp/parts/part_model_rig.hpp"
#include "ksp/parts/part_visuals.hpp"
#include "ksp/unity/animation.hpp"

namespace ksp {

class Part;

// A part type's model, once per process
struct PartModelPrototype {
    std::vector<std::shared_ptr<const mu::Model>> models;  // the rig's nodes point into them
    mu::PartModelRig rig;                                  // at the prefab pose
    bool Valid() const { return rig.Valid(); }
    // drops the render data of a model a rig does not need (vertices, materials, textures); the transforms, colliders, animations and the presence of a
    // renderer on a node stay
    static void StripRenderData(mu::Model& model);
};

class PartModel {
public:
    // `prototype` may be null: a part whose model cannot be read has no transforms (every lookup fails)
    PartModel(Part& part, std::shared_ptr<const PartModelPrototype> prototype);
    virtual ~PartModel() = default;

    Part& Owner() const { return *part_; }
    bool Valid() const { return rig_->Valid(); }
    mu::PartModelRig& Rig() { return *rig_; }
    const mu::PartModelRig& Rig() const { return *rig_; }
    const std::shared_ptr<mu::PartModelRig>& RigPtr() const { return rig_; }
    const std::shared_ptr<const PartModelPrototype>& Prototype() const { return prototype_; }

    // Part.FindModelTransform(s) (Part.cs:5079 / :5147): the transforms below "model", so not the ones that left it. -1 / empty when absent.
    int Find(const std::string& name) const;
    std::vector<int> FindAll(const std::string& name) const;
    // the transform a module found earlier and holds a reference to, wherever it hangs now
    int FindHeld(const std::string& name) const;

    // `transform.parent = other.transform` (Transform.parent keeps the world pose): from the two parts' transforms
    void Reparent(int node, Part& other);
    // the part whose root transform the node was re-parented to; null: it is (still) in the model, detached, or that part is gone
    Part* ParentPart(int node) const;
    // physicalObject.ConvertToPhysicalObject(part, transform.gameObject): the object left the part
    void Detach(int node);
    bool Detached(int node) const;
    // WP-UE-62: where the node is: in the part space of `part` (this model's part, or the one the node was re-parented to)
    mu::RigPose PoseOf(int node, Part*& part) const;
    // the node and everything below it back in the model, active, at the prefab's local transforms (ModuleDeployablePart.cs:448 DoRepair: the broken subtree is
    // replaced by the prefab's)
    void Restore(int node);

    // Part.FindModelComponents<Animation>(): one per Animation component, in the order of Rig().Animations(); made with their clips stopped, or with the default
    // clip playing when the .mu says so (Animation.playAutomatically, PartReader.cs:869)
    const std::vector<std::shared_ptr<Animation>>& Animations() const { return animations_; }
    // The animation update of one frame (after every Update, before LateUpdate): the states advance (Animation::Tick) and every enabled state with weight > 0
    // writes its clip onto the transforms, the layers in ascending order. A Once state that reaches its end in this update writes its last pose and stops.
    // UNVERIFIED (native Unity, no capture): that last pose, and states of one layer that share a curve (Unity blends them by weight; here the later one wins).
    void UpdateAnimations(float deltaTime);
    // Animation.Sample of one state at `time` (seconds, clamped to the clip)
    void SampleState(size_t animation, const std::string& clip, float time);
    // WP-UE-62: the material colours the clips' curves have at the times they were last sampled (Unity's Animation writes them to the renderers'
    // materials: the glow of ModuleAnimateHeat and FXModuleAnimateThrottle). Appends; nothing for a model no clip of which has such curves.
    void AnimatedColors(std::vector<MaterialColor>& out) const;

    // ---- WP-48a: the model's components as the light and colour modules look them up -----------------------------------------------------------------
    // the nodes below "model" in Transform pre-order; activeOnly: only active in the hierarchy (GetComponentsInChildren)
    std::vector<int> ModelNodes(bool activeOnly = false) const;
    bool HasRenderer(int node) const;      // MeshRenderer or SkinnedMeshRenderer
    bool HasMeshRenderer(int node) const;  // MeshRenderer
    // Part.FindModelComponent<MeshRenderer>(name) (Part.cs:5220): the first MeshRenderer on a transform of that name; -1
    int FindMeshRenderer(const std::string& name) const;
    int FindLayer(int layer) const;  // Part.FindModelTransformByLayer (Part.cs:5113); -1
    std::vector<std::string> MaterialNames(int node) const;  // of the node's renderer
    // the Light component of the node (null: it has none). The pointer lasts as long as the model.
    LampState* Lamp(int node);
    PartVisuals& Visuals() { return visuals_; }
    const PartVisuals& Visuals() const { return visuals_; }

    // ---- the snapshot's view ------------------------------------------------------------------------------------------------------------------------
    struct NodeState {
        int node = -1;
        bool hidden = false;          // the node's own geometry is not drawn: a GameObject at or above it is inactive, or the object left the part
        Vector3f position;            // local transform, relative to the node's parent (or to `parent`'s part transform)
        Quaternionf rotation = Quaternionf::identity();
        Vector3f scale{1.0f, 1.0f, 1.0f};
        const Part* parent = nullptr;  // re-parented: the part it rides on
    };
    // The nodes whose state differs from the prefab, ascending. Recomputed only when a transform, activeSelf or a parent changed since the last call.
    const std::vector<NodeState>& Changes();
    size_t ChangeComputations() const { return computations_; }  // diagnostics
    // moves when a transform leaves the model or comes back: what Find / FindAll answered may be stale then
    uint64_t LinkVersion() const { return linkVersion_; }

private:
    struct Link {
        int node = -1;
        bool detached = false;
        std::weak_ptr<PartModel> other;  // the other part's model: expires with the part
        Vector3f position;               // of the node in the other part's space
        Quaternionf rotation = Quaternionf::identity();
        Vector3f scale{1.0f, 1.0f, 1.0f};
    };
    const Link* LinkOf(int node) const;
    bool Left(int node) const;  // the node or one above it left the model
    void Sample(size_t animation, const AnimationState& state, float time);

    Part* part_;
    std::shared_ptr<const PartModelPrototype> prototype_;
    std::shared_ptr<mu::PartModelRig> rig_;
    std::vector<std::shared_ptr<Animation>> animations_;
    // WP-UE-62: (animation, clip) -> the time it was last sampled at, for the clips with material curves
    std::map<std::pair<size_t, int>, float> colorTimes_;
    std::vector<Link> links_;
    PartVisuals visuals_;
    uint64_t linkVersion_ = 0;

    std::vector<NodeState> changes_;
    uint64_t seenRig_ = ~0ull, seenLinks_ = ~0ull, seenParents_ = 0;
    size_t computations_ = 0;
};

}  // namespace ksp
