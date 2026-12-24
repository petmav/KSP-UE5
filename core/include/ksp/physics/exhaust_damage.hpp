// WP-28c: ModuleEngines.cs:1302 EngineExhaustDamage: the exhaust of a running engine heats and pushes the first part it meets within
// exhaustDamageMaxRange (10 m), and heats the engine's own part by what splashes back. Called by PartModuleForces for every thrusting engine,
// between its thrust and its heat (ModuleEngines.cs:1558).
#pragma once

#include <functional>

#include "ksp/math/vector3d.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {
class ModuleEngines;
class Part;
}  // namespace ksp

namespace ksp::physics {

struct ExhaustDamage {
    struct Hit {
        Part* part = nullptr;    // FlightGlobals.GetPartUpwardsCached(hit.collider.gameObject); null: the ray met something else first
        Vector3d point;          // hit.point
        double distance = 0.0;   // hit.distance
    };
    // Physics.Raycast(position, forward, out hit, range, LayerUtil.DefaultEquivalent | "Parts"): the parts and kerbals, no terrain, no buildings.
    // Set by the host (part_model_host.cpp), which knows the colliders. Unset: the exhaust meets nothing.
    static inline std::function<bool(const Vector3f& position, const Vector3f& forward, float range, Hit& hit)> raycast;

    static void Apply(Part& part, ModuleEngines& engine);
};

}  // namespace ksp::physics
