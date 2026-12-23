// WP-FIX-10: which body a scene holds still. KSP keeps the dominant body's place in the world (OrbitDriver.reverse on it and on the bodies it
// orbits) and, below its threshold altitude, its attitude too (CelestialBody.inverseRotation). In the flight scene OrbitPhysicsManager owns
// both; these are the states a scene starts from.
#pragma once

#include <vector>

namespace ksp {
class CelestialBody;
class Planetarium;
}  // namespace ksp
namespace ksp::physics {
class PhysicsBubble;
}  // namespace ksp::physics

namespace ksp::host {

// PSystemSetup.OnSceneChange (PSystemSetup.cs:917-928): no body holds the world.
void ClearReferenceFrame(const std::vector<CelestialBody*>& bodies);

// A resumed flight starts with no body holding the world; FlightDriver.Start's SetActiveVessel then makes the vessel's body the dominant one
// (FlightGlobals.cs:1040 -> OrbitPhysicsManager.cs:322-343). KSP's Planetarium lives as long as the game, so there the world's axes and the
// Sun's place in it are whatever the last scene left. Here they are those of a fresh Planetarium (Planetarium.cs:182-191, angle 0) with the
// Sun at the origin: one save gives one flight, bit for bit, whatever was flown before.
void StartResumedFrame(Planetarium& planetarium, const std::vector<CelestialBody*>& bodies);

// PSystemSetup.SetSpaceCentre (PSystemSetup.cs:978-993): the home body holds the world, its attitude too when `rotating`. A launch starts
// here (the ship is assembled on the pad before there is an active vessel), and so do the scenes without a flight.
void SetHomeReferenceFrame(const std::vector<CelestialBody*>& bodies, CelestialBody& home, bool rotating);

// The physics origin at the dominant body's centre (WP-20b's choice for Kerbin) for a flight that was resumed at another body: its ground
// would otherwise lie up to 7e10 m from Jolt's origin, where the single-precision broad phase cannot tell two quads apart.
void CentrePhysicsOrigin(physics::PhysicsBubble& bubble, const CelestialBody& dominant);

// The vessels of the loaded game at their places again, once the world's origin is near them. FlightDriver.Start (FlightDriver.cs:209-220) puts
// them there while the origin is at the Sun, and Transform positions are single precision: up to 512 m off at Kerbin. KSP repairs that in the
// first FixedUpdate (OrbitDriver.UpdateOrbit, VesselPrecalculate.SetLandedPosRot, .CalculatePhysicsStats), before it shows anything; the host's
// first snapshot comes earlier.
void PlaceResumedVessels();

// VesselAutopilot asks FlightGlobals which speed the HUD shows (VesselAutopilot.cs:992, :1037, :1252): prograde and retrograde hold the
// surface velocity in the Surface mode, the orbital one in the Orbit mode.
void ConnectAutopilotSpeedMode();
void DisconnectAutopilotSpeedMode();

}  // namespace ksp::host
