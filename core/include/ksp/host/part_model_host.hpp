// WP-UE-10 (second half, core side): the models of the loaded parts. Every part of a flight gets its own ksp::PartModel (one copy of its type's rig) when a
// module first asks for a transform, and the transform seams the module ports left to "the host" are answered from it:
//
//   ModulePartVariants      PartVariant.UpdateModel: the variant's GAMEOBJECTS switched on and off (PartVariant.cs:471)
//   ModuleJettison          the shroud shown / hidden, handed to the part below, thrown away (ModuleJettison.cs:344, :202)
//   ModuleAnchoredDecoupler the anchor handed to the part it lets go (ModuleAnchoredDecoupler.cs:28, :51)
//   ModuleGimbal            the gimbal transforms' local rotation (ModuleGimbal.cs FixedUpdate)
//   ModuleControlSurface    the control surface's local rotation (ModuleControlSurface.cs:742, :800)
//   ModuleParachute         canopy and cap, the deploy animations, the canopy orientation (ModuleParachute.cs:241-386, :594, :667-716)
//   ModuleDeployablePart    the deploy animation, the tracking pivot, the broken panels (ModuleDeployablePart.cs:867-1200)
//   ModuleAnimateGeneric, ModuleAnimationSetter, ModuleAnimationGroup, FXModuleAnimateThrottle / RCS, RetractableLadder: their Animation components
//   FXModuleLookAtConstraint / FXModuleConstrainPosition: the pistons (FXModuleLookAtConstraint.cs:111, FXModuleConstrainPosition.cs:80)
//   LaunchClamp             tower, anchor and decouple animation (LaunchClamp.cs:157-256, :347)
//   FlagDecalBackground     the one mesh of a flag part that is active (WP-FIX-19: ksp/host/model_rules.hpp)
//   ModuleLight             the two lamps that can be aimed (WP-FIX-19)
//   ModuleStructuralNode(Toggle) and every other user of StructuralModel()
//   ModuleWheel*            through physics::WheelPhysicsHost, which works on the same rig (LiveRig / LiveAnimation)
//
// The module's own Unity messages (FixedUpdate, Update, LateUpdate) run here for the model modules nothing else ticks, only on parts whose model is readable:
// without one they would throw in KSP too (no Animation, no canopy). Frame order as in Unity: FixedUpdate in the part-module slot, Update, the animation
// update, LateUpdate; then `Collect` writes what the ports keep as numbers (gimbal, control surface, canopy flags ...) into the rig.
//
// What a transform's change means for the colliders is not done here: ksp/host/moving_colliders.hpp (WP-FIX-17), and the wheel host for its parts.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/parts/part_model.hpp"

namespace ksp {
class Vessel;
class PartModule;
namespace physics {
class PhysicsBubble;
}
}  // namespace ksp

namespace ksp::host {

class DebrisPieces;

class PartModelHost {
public:
    using PrototypeSource = std::function<std::shared_ptr<const PartModelPrototype>(const Part&)>;
    // `bubble` (may be null: no raycasts, no rigidbody velocities) must outlive the host
    explicit PartModelHost(PrototypeSource source, physics::PhysicsBubble* bubble = nullptr);
    ~PartModelHost();  // Uninstall
    PartModelHost(const PartModelHost&) = delete;
    PartModelHost& operator=(const PartModelHost&) = delete;

    // The seams (static hooks of the modules) and the FixedUpdate slot (FlightScene::hooks.beforeFlightIntegrator, chained). Install after the bubble, before
    // the first part is instantiated (the modules' OnAwake looks transforms up); Uninstall restores what was there.
    void Install();
    void Uninstall();
    bool Installed() const { return saved_ != nullptr; }

    // the part's model, made on first use; always an object (Valid() == false without a readable model)
    PartModel& ModelOf(Part& part);

    // ---- WheelPhysicsOptions' sources
    std::shared_ptr<mu::PartModelRig> LiveRig(Part& part);
    std::shared_ptr<Animation> LiveAnimation(Part& part, int rigAnimation);
    std::shared_ptr<mu::PartModelRig> FreshRig(const Part& part) const;

    // WP-UE-62: what left the parts and falls (null without a physics bubble, i.e. in the editor)
    class DebrisPieces* Debris() { return debris_.get(); }

    // ---- the messages, for every part of the loaded vessels (Install wires the first two)
    void BeforePartsStart(Vessel& v);
    void FixedUpdate();
    void Update();
    void UpdateAnimations(float deltaTime);  // Unity's animation update: after the coroutine pass of Update
    void LateUpdate();
    // the poses the module ports keep as numbers, into the rigs (idempotent): once per frame, before the snapshot
    void Collect();

    // the same for one part (tests)
    void BeforePartStart(Part& part);
    void FixedUpdate(Part& part);
    void Update(Part& part);
    void UpdateAnimations(Part& part, float deltaTime);
    void LateUpdate(Part& part);
    void Collect(Part& part);

private:
    struct Saved;
    class Hosted;
    Hosted& HostedOf(Part& part);
    template <class F>
    void ForEachPart(F&& f);
    bool ImpactRay(PartModule& m);
    PrototypeSource source_;
    physics::PhysicsBubble* bubble_;
    std::unique_ptr<Saved> saved_;
    std::shared_ptr<class DebrisPieces> debris_;
};

}  // namespace ksp::host
