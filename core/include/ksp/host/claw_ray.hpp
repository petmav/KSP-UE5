// WP-FIX-19: what the claw (ModuleGrappleNode) feels in front of it: Physics.Raycast along its node (ModuleGrappleNode.cs:512 FindContactParts), over the live
// colliders of the parts. Without it no claw grabbed anything in a hosted flight.
// The joint of a claw that grabbed, with its free pivot: ksp/physics/active_joint.hpp.
#pragma once

namespace ksp::physics {
class PhysicsBubble;
}

namespace ksp::host {
void InstallClawRay(physics::PhysicsBubble& bubble);  // GrappleEnvironment::raycast
void RemoveClawRay();
}  // namespace ksp::host
