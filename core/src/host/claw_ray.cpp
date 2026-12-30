// WP-FIX-19: see ksp/host/claw_ray.hpp.
#include "ksp/host/claw_ray.hpp"

#include <vector>

#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_bubble.hpp"

namespace ksp::host {

void InstallClawRay(physics::PhysicsBubble& bubble) {
    GrappleEnvironment::raycast = [&bubble](ModuleGrappleNode& claw, const Vector3f& origin, const Vector3f& direction, float distance) -> std::optional<GrappleEnvironment::Hit> {
        // What lies on the claw is up to the solver's slop inside it, where PhysX leaves it on the surface; and the node of the stock claw is itself 12 mm below the
        // surface of its cap. The ray would start in the load and miss it, so it starts that much earlier (twice the slop: a load that was just pushed is a little
        // deeper), and what is hit behind the node counts as at the node.
        const Part* const own = dynamic_cast<const Part*>(claw.part);
        const double back = 2.0 * bubble.World().PenetrationSlop();
        const Vector3d along = Vector3d(direction).normalized();
        std::vector<physics::PhysicsWorld::RayHitShape> hits;
        bubble.World().RayCastAll(bubble.PhysicsFromWorld(Vector3d(origin)) - along * back, along, distance + back, physics::PhysicsWorld::kLayerMoving, false, hits);
        for (const auto& h : hits) {
            if (!(h.distance > 0.0)) continue;  // PhysX does not report a collider the ray starts in
            GrappleEnvironment::Hit out;
            for (const auto& vp : bubble.Host().Bindings())
                if (vp->ClusterOfBody(h.body) >= 0) out.part = vp->PartAt(h.subShapeUserData);
            if (out.part == nullptr) continue;  // debris: its layer is not in LayerUtil.DefaultEquivalent
            const double ahead = h.distance - back;
            if (ahead <= 0.0 && own != nullptr && out.part->vessel == own->vessel) continue;  // its own collider, which the ray of the C# starts in
            out.point = origin + direction.normalized() * static_cast<float>(ahead > 0.0 ? ahead : 0.0);
            out.normal = h.normal.ToVector3f();
            return out;
        }
        return std::nullopt;
    };
}

void RemoveClawRay() { GrappleEnvironment::raycast = nullptr; }

}  // namespace ksp::host
