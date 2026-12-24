// WP-FIX-19: what the claw (ModuleGrappleNode) feels in front of it: Physics.Raycast along its node (ModuleGrappleNode.cs:512 FindContactParts), over the live
// colliders of the parts. Without it no claw grabbed anything in a hosted flight.
// Not made here: the pivot of a claw that grabbed (ActiveJointPivot): it holds as a rigid joint, "Free Pivot" has no effect.
#pragma once

namespace ksp::physics {
class PhysicsBubble;
}

namespace ksp::host {
void InstallClawRay(physics::PhysicsBubble& bubble);  // GrappleEnvironment::raycast
void RemoveClawRay();
}  // namespace ksp::host
