// WP-09b: the physics shapes of an asteroid's or comet's generated body (space_object_prefabs.hpp): one convex hull per SpaceObjectCollider
// solid, in part space. They replace the colliders of the part model: ModuleAsteroid.OnStart destroys its "potatoroid" transform
// (ModuleAsteroid.cs:68).
#pragma once

#include <vector>

#include "ksp/physics/vessel_physics.hpp"

namespace ksp {
class Part;
struct SpaceObjectBody;
}  // namespace ksp

namespace ksp::host {

// the generated body of the part's ModuleAsteroid / ModuleComet; null without one
const SpaceObjectBody* SpaceObjectBodyOf(const Part& part);

// false (and `out` untouched) for a part without a generated body
bool SpaceObjectColliders(const Part& part, std::vector<physics::ColliderProxy>& out);

}  // namespace ksp::host
