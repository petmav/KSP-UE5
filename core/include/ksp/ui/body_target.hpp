// WP-UE-04c: a CelestialBody as an ITargetable (CelestialBody.cs:1061-1122). kspcore's CelestialBody is engine free and no
// ITargetable, so the map view's host supplies it to the body's OrbitDriver (OrbitDriver::celestialBodyTargetable).
#pragma once

namespace ksp {
class CelestialBody;
class ITargetable;
}  // namespace ksp

namespace ksp::ui {

// the body's targetable (nullptr for a body without an orbit driver: the Sun)
ITargetable* BodyTargetable(CelestialBody& body);
// bodyTransform.position of every body targetable made so far, once a frame
void RefreshBodyTargets();

}  // namespace ksp::ui
