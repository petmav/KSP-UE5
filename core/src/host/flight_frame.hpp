// WP-FIX-10: which body a scene holds still. KSP keeps the dominant body's place in the world (OrbitDriver.reverse on it and on the bodies it
// orbits) and, below its threshold altitude, its attitude too (CelestialBody.inverseRotation). In the flight scene OrbitPhysicsManager owns
// both; these are the states a scene starts from.
#pragma once

#include <vector>

namespace ksp {
class CelestialBody;
}  // namespace ksp
namespace ksp::physics {
class PhysicsBubble;
}  // namespace ksp::physics

namespace ksp::host {

// PSystemSetup.OnSceneChange (PSystemSetup.cs:917-928): no body holds the world. A resumed flight starts here; FlightDriver.Start's
// SetActiveVessel then makes the vessel's body the dominant one (FlightGlobals.cs:1040 -> OrbitPhysicsManager.cs:322-343).
void ClearReferenceFrame(const std::vector<CelestialBody*>& bodies);

// PSystemSetup.SetSpaceCentre (PSystemSetup.cs:978-993): the home body holds the world, its attitude too when `rotating`. A launch starts
// here (the ship is assembled on the pad before there is an active vessel), and so do the scenes without a flight.
void SetHomeReferenceFrame(const std::vector<CelestialBody*>& bodies, CelestialBody& home, bool rotating);

// The physics origin at the dominant body's centre (WP-20b's choice for Kerbin) for a flight that was resumed at another body: its ground
// would otherwise lie up to 7e10 m from Jolt's origin, where the single-precision broad phase cannot tell two quads apart.
void CentrePhysicsOrigin(physics::PhysicsBubble& bubble, const CelestialBody& dominant);

// VesselPrecalculate.CalculatePhysicsStats (VesselPrecalculate.cs:388) for the vessels of the loaded game, as FloatingOrigin.setOffset does for
// a packed vessel after a long shift (FloatingOrigin.cs:194-197). KSP shows nothing before the first FixedUpdate has done this; the host's
// first snapshot comes earlier, and the centre of mass was still where single-precision coordinates far from the origin had put it.
void RefreshPackedVessels();

}  // namespace ksp::host
