// WP-19b: physicalObject; see ksp/physics/physical_object.hpp. C# paths relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/physics/physical_object.hpp"

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {

// physicalObject.cs:17 Awake
physicalObject::physicalObject(physics::PhysicsWorld& w, physics::BodyId body) : world(&w), rb(body) { FlightGlobals::addPhysicalObject(this); }

// physicalObject.cs:42 OnDestroy (and the Rigidbody of the destroyed GameObject)
physicalObject::~physicalObject() {
    FlightGlobals::removePhysicalObject(this);
    if (world != nullptr && world->IsValid(rb)) world->RemoveBody(rb);
}

// The first part of the coroutine Start (physicalObject.cs:22)
void physicalObject::DelayColliders() {
    waiting_ = true;
    waited_ = 0.0f;
    world->SetBodyCollisions(rb, false);
}

void physicalObject::AfterPhysics(float fixedDeltaTime) {
    if (!waiting_) return;
    waited_ += fixedDeltaTime;
    if (waited_ < colliderDelay) return;
    waiting_ = false;
    world->SetBodyCollisions(rb, true);
}

void physicalObject::AddForceAtPosition(const Vector3d& force, const Vector3d& position) {
    force_ += force;
    torque_ += Vector3d::Cross(position - world->GetCenterOfMassPosition(rb), force);
}

void physicalObject::ApplyForces() {
    if (!HasRigidbody()) return;
    if (!force_.IsZero()) world->AddForce(rb, force_);
    if (!torque_.IsZero()) world->AddTorque(rb, torque_);
}

// physicalObject.cs:48
bool physicalObject::UpdateWantsDestroy(const Vector3f& position, bool hasActiveVessel, const Vector3f& activeVesselPosition) const {
    if (TimeWarp::CurrentRate() > 1.0f && TimeWarp::WarpMode() == TimeWarp::Modes::HIGH) return true;
    return hasActiveVessel && Vector3f::Distance(position, activeVesselPosition) > maxDistance;
}

}  // namespace ksp
