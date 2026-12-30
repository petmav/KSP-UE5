// WP-FIX-17: the colliders of a part follow the model's transforms while its modules move them (a cargo bay's doors, a ramp, a service bay, a shielded docking
// port, a claw's arm, solar panels, radiators, antennas, a drill, an inflating heat shield).
//
// KSP: nothing does this in code. A part's Collider components are children of the part's Rigidbody without a Rigidbody of their own; the Animation component (or a
// module) writes the Transform, and Unity hands the new local pose to PhysX before the next simulation step (Physics.autoSyncTransforms / SyncTransforms: PxShape::
// setLocalPose on the part's actor). What that means:
//   * the shape is teleported. The actor keeps its velocity, and a contact's relative velocity is made of the ACTORS' velocities: a door that swings has none. What it
//     meets is pushed out by the solver's position correction, which leaves no momentum behind: a rover on a rising ramp is lifted, not thrown.
//   * the part's mass, centre of mass and inertia tensor stay: Part.Start reads rb.inertiaTensor once (Part.cs:1890) and writes it back ever after (:4263-4267), the
//     centre of mass is CoMOffset (:2942).
//
// Here: every part is a set of shapes in the compound body of its rigid cluster. Before each physics tick the shapes of the parts whose model changed get their new
// place in the compound (VesselPhysics::SetPartColliderPoses, Jolt's MutableCompoundShape): no body is made, mass and tensor are not touched, the velocity does not
// change. Jolt pushes overlapping bodies apart in its position solver, without velocity, like PhysX.
//   exact        which colliders exist and where they are at the start of a tick: the transforms of that tick
//   approximate  a pose is handed over when a point of the collider moved more than kSlack since the last time (a solar panel that tracks the sun)
//   approximate  the speed of the push: Jolt corrects 20 % of the overlap beyond 2 cm per position step (2 a tick)
// A part whose model did not change costs one comparison a tick.
//
// Which colliders: those at or below a transform a clip of the model animates, below the pivot / break transform of a ModuleDeployablePart, or on a lamp that can be
// aimed; an inactive object's colliders are gone, as is what left the model (a broken panel). A collider that appears or goes changes the shape list: the cluster's
// body is built again once, with its momentum. WP-FIX-19: the same for a part whose model only has objects that are switched (the variants of an engine or an RCS
// block, the sizes of a flag: SwitchedTransforms, ksp/host/model_rules.hpp): its colliders do not move, those of the inactive objects are left out.
// Not followed: gimbals and control surfaces (core/STATUS.md, WP-FIX-17), wheels and legs (physics::WheelPhysicsHost), kerbals (EvaHost).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "ksp/host/part_model_host.hpp"
#include "ksp/physics/mu_part_colliders.hpp"

namespace ksp::physics {
class PhysicsBubble;
}

namespace ksp::host {

class MovingColliders {
public:
    static constexpr float kSlack = 0.0005f;  // m

    // All three must outlive this object
    MovingColliders(PartModelHost& models, physics::MuPartColliders& shapes, physics::PhysicsBubble& bubble);
    ~MovingColliders();  // Uninstall
    MovingColliders(const MovingColliders&) = delete;
    MovingColliders& operator=(const MovingColliders&) = delete;

    // Follow() before every physics tick (PhysicsBubble::physicsStep, chained). After the wheel host's Install, Uninstall before its.
    void Install();
    void Uninstall();

    // Has the part colliders that its model moves? (VesselPhysicsOptions::mutableColliders)
    bool Moves(const Part& part);
    // ... or that come and go? Its tensor stays the first one (VesselPhysicsOptions::keepInertia)
    bool Follows(const Part& part);
    // The part's colliders at the model's present transforms (VesselPhysicsOptions::colliders); false: not such a part, the caller's answer stands
    bool Colliders(const Part& part, std::vector<physics::ColliderProxy>& out);
    // the shapes of every such part whose model changed since the last call, moved to where the model is now
    void Follow();

    struct Stats {
        uint64_t looked = 0;    // parts whose model had changed
        uint64_t moved = 0;     // parts whose shapes were moved
        uint64_t rebuilds = 0;  // bodies made again: a collider appeared or went
    };
    const Stats& stats() const { return stats_; }

private:
    struct Item {
        int node = -1;
        size_t collider = 0;    // index in the node's collider list
        bool moves = false;     // at or below a moved transform
        bool resizes = false;   // at or below a transform whose scale is animated
        float reach = 0.0f;     // the farthest point of the shape from `proxy.center`, at `scale`
        Vector3f scale;         // the accumulated scale `proxy` was made for
        physics::ColliderProxy proxy;  // moves: in the node's own frame (scaled); else in part space at the prefab pose
    };
    struct Plan {
        std::vector<Item> items;  // solid colliders in the order of ProxiesFromShapes(rig.Colliders())
        bool any = false;         // some of them move, or are on an object that is switched
        bool moves = false;       // some of them move
    };
    struct Watch {
        std::weak_ptr<PartModel> model;
        const Plan* plan = nullptr;
        std::vector<Item> resized;                    // this part's own copies of the items whose size changes (same index), empty when none does
        uint64_t rig = ~0ull, links = ~0ull;          // what Follow last looked at
        std::vector<physics::ColliderProxy> applied;  // what Follow last handed over
    };
    const Plan* PlanOf(Part& part);
    Watch* WatchOf(Part& part);
    // `reach` gets Item::reach of each
    std::vector<physics::ColliderProxy> Now(Watch& w, PartModel& model, std::vector<float>* reach = nullptr) const;

    PartModelHost& models_;
    physics::MuPartColliders& shapes_;
    physics::PhysicsBubble& bubble_;
    std::map<const PartModelPrototype*, Plan> plans_;
    std::vector<std::unique_ptr<Watch>> watches_;                // in the order the parts were first asked for
    std::unordered_map<const PartModel*, Watch*> watchOf_;
    std::function<void(float)> next_;
    bool installed_ = false;
    Stats stats_;
};

}  // namespace ksp::host
