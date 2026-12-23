// WP-FIX-19: see ksp/host/claw_ray.hpp.
#include "ksp/host/claw_ray.hpp"

#include <vector>

#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/physics/physics_bubble.hpp"

namespace ksp::host {

void InstallClawRay(physics::PhysicsBubble& bubble) {
    GrappleEnvironment::raycast = [&bubble](ModuleGrappleNode&, const Vector3f& origin, const Vector3f& direction, float distance) -> std::optional<GrappleEnvironment::Hit> {
        std::vector<physics::PhysicsWorld::RayHitShape> hits;
        bubble.World().RayCastAll(bubble.PhysicsFromWorld(Vector3d(origin)), Vector3d(direction), distance, physics::PhysicsWorld::kLayerMoving, false, hits);
        for (const auto& h : hits) {
            if (!(h.distance > 0.0)) continue;  // PhysX does not report a collider the ray starts in
            GrappleEnvironment::Hit out;
            for (const auto& vp : bubble.Host().Bindings())
                if (vp->ClusterOfBody(h.body) >= 0) out.part = vp->PartAt(h.subShapeUserData);
            if (out.part == nullptr) continue;  // debris: its layer is not in LayerUtil.DefaultEquivalent
            out.point = origin + direction.normalized() * static_cast<float>(h.distance);
            out.normal = h.normal.ToVector3f();
            return out;
        }
        return std::nullopt;
    };
}

void RemoveClawRay() { GrappleEnvironment::raycast = nullptr; }

}  // namespace ksp::host
