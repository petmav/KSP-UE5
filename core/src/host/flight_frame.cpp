// WP-FIX-10: see flight_frame.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "flight_frame.hpp"

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_autopilot.hpp"

namespace ksp::host {

// PSystemSetup.cs:917 OnSceneChange (the reference frame half)
void ClearReferenceFrame(const std::vector<CelestialBody*>& bodies) {
    for (CelestialBody* body : bodies) {
        body->inverseRotation = false;
        if (body->orbitDriver) body->orbitDriver->reverse = false;
    }
}

void StartResumedFrame(Planetarium& planetarium, const std::vector<CelestialBody*>& bodies) {
    ClearReferenceFrame(bodies);
    planetarium.inverseRotAngle = 0.0;
    Planetarium::Zup = Planetarium::AwakeZup(0.0);
    planetarium.rotation = Planetarium::AwakeRotation(0.0);
    if (planetarium.Sun != nullptr) planetarium.Sun->position = Vector3d();
}

// PSystemSetup.cs:978-993 SetSpaceCentre (the reference frame part)
void SetHomeReferenceFrame(const std::vector<CelestialBody*>& bodies, CelestialBody& home, bool rotating) {
    ClearReferenceFrame(bodies);
    home.inverseRotation = rotating;
    if (home.orbitDriver) home.orbitDriver->reverse = true;
}

void CentrePhysicsOrigin(physics::PhysicsBubble& bubble, const CelestialBody& dominant) {
    const Vector3d centre = bubble.PhysicsFromWorld(dominant.position);
    if (!centre.IsZero()) bubble.RebasePhysicsOrigin(centre);
}

void PlaceResumedVessels() {
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr || v->state == Vessel::State::DEAD || !v->packed) continue;
        if (v->LandedOrSplashed()) v->precalc.SetLandedPosRot();
        else v->orbitDriver->updateFromParameters(true);
        v->precalc.CalculatePhysicsStats();
    }
}

// FlightGlobals.cs:242 speedDisplayMode, :1991 GetDisplayVelocity
void ConnectAutopilotSpeedMode() {
    AutopilotEnvironment::speedDisplayMode = [] {
        switch (FlightGlobals::speedDisplayMode()) {
            default: return AutopilotSpeedMode::Orbit;
            case FlightGlobals_SpeedDisplayModes::Surface: return AutopilotSpeedMode::Surface;
            case FlightGlobals_SpeedDisplayModes::Target: return AutopilotSpeedMode::Target;
        }
    };
    AutopilotEnvironment::displayVelocitySqrMagnitude = [](Vessel&) { return FlightGlobals::GetDisplayVelocity().sqrMagnitude(); };
}

void DisconnectAutopilotSpeedMode() {
    AutopilotEnvironment::speedDisplayMode = nullptr;
    AutopilotEnvironment::displayVelocitySqrMagnitude = nullptr;
}

}  // namespace ksp::host
