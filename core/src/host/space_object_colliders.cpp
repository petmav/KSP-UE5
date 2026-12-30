// WP-09b: see ksp/host/space_object_colliders.hpp.
#include "ksp/host/space_object_colliders.hpp"

#include <memory>

#include "ksp/modules/resource_processing.hpp"
#include "ksp/modules/space_object_prefabs.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/mu_part_colliders.hpp"

namespace ksp::host {

const SpaceObjectBody* SpaceObjectBodyOf(const Part& part) {
    Part& p = const_cast<Part&>(part);
    for (size_t i = 0; i < p.Modules().Count(); ++i)
        if (const auto* object = dynamic_cast<const ISpaceObjectMass*>(p.Modules().GetModule(i)))
            if (object->body != nullptr) return object->body.get();
    return nullptr;
}

bool SpaceObjectColliders(const Part& part, std::vector<physics::ColliderProxy>& out) {
    const SpaceObjectBody* body = SpaceObjectBodyOf(part);
    if (body == nullptr || body->solids.empty()) return false;
    using Proxies = std::vector<physics::ColliderProxy>;
    if (body->hostCache == nullptr) {
        auto proxies = std::make_shared<Proxies>();
        proxies->reserve(body->solids.size());
        for (const SpaceObjectSolid& solid : body->solids) {
            physics::ColliderProxy c;
            auto hull = std::make_shared<std::vector<Vector3f>>(solid.vertices);
            c.mass = physics::HullMass(*hull);
            if (c.mass == nullptr || !(c.mass->volume > 0.0)) continue;  // a flat solid has no hull
            c.kind = physics::ShapeKind::ConvexHull;
            c.hull = std::move(hull);
            proxies->push_back(std::move(c));
        }
        body->hostCache = std::shared_ptr<const Proxies>(std::move(proxies));
    }
    out = *static_cast<const Proxies*>(body->hostCache.get());
    return !out.empty();
}

}  // namespace ksp::host
