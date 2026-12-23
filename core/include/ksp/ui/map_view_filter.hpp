// WP-UE-04c: what decides whether the map view draws an orbit and its icons: MapViewFiltering's vessel type filter and
// OrbitRendererBase / OrbitRenderer's line opacity and CanDrawAnyIcons. The filter state is the game's
// (SaveEnvironment::mapViewFilteringVesselTypeFilter, saved as GAME's mapViewFiltering).
#pragma once

#include <cstdint>

namespace ksp {
class CelestialBody;
class Orbit;
class Vessel;
enum class MapViewFiltering_VesselTypeFilter : int {  // MapViewFiltering.cs:37
    None = 0, Debris = 1, Unknown = 2, SpaceObjects = 4, Probes = 8, Rovers = 0x10, Landers = 0x20, Ships = 0x40, Stations = 0x80,
    Bases = 0x100, EVAs = 0x200, Flags = 0x400, Plane = 0x800, Relay = 0x1000, Site = 0x2000, DeployedScienceController = 0x4000,
    All = -1
};
}  // namespace ksp

namespace ksp::ui {

using VesselTypeFilter = MapViewFiltering_VesselTypeFilter;

// MapViewFiltering.cs:158 Init's default: a game without a saved filter shows everything but debris and flags
int FilterStateAtStart(int saved);
// :366 setFilter and :27 FilterButton.SetSolo (without the Serenity expansion its bit cannot be set)
int SetFilter(int filter, bool serenity);
int SoloFilter(int current, int button, bool serenity);
// :388 checkAgainstFilter. `vesselType` is VesselType; `knowsAppearance` = DiscoveryInfo.HaveKnowledgeAbout(Appearance)
bool CheckAgainstFilter(int filter, int vesselType, bool knowsAppearance, bool isActiveVessel, bool isTargetVessel);
// :194-263 UpdateFilterButtons' count of one button over FlightGlobals.Vessels (the Site button counts MapView's site nodes: none here)
int CountForFilter(int filterBit, bool serenity);
// the live vessel against the game's filter
bool CheckVesselAgainstFilter(const Vessel& v);

// OrbitRendererBase.cs:910 CanDrawAnyIcons and OrbitRenderer.cs:103 (map only)
bool CanDrawAnyIcons(bool mapEnabled, bool drawNodes, int drawIcons, bool passesFilter, int discoveryLevel, float lineOpacity);

// OrbitRendererBase.cs:380 IsRenderableOrbit with OrbitUtil.FindCommonAncestor
bool IsRenderableOrbit(const Orbit& o, CelestialBody& focus, const CelestialBody& sun);
// :400 getCamVsSmaRatio, as the float the class stores
float CamVsSmaRatio(float cameraDistance, double sma);

struct OpacityInput {
    bool isActiveVessel = false, isFocused = false, renderable = false, landed = false;
    float cameraDistance = 0.0f;       // MapView.MapCamera.Distance
    double bodyRadius = 0.0, semiMajorAxis = 0.0;
    float lower = 0.03f, upper = 25.0f;  // :89 / :91 (a body's come from its prefab's OrbitRendererData)
    float deltaTime = 0.0f;            // Time.deltaTime
};
// :351 SplineOpacityUpdate
float SplineOpacityUpdate(float lineOpacity, const OpacityInput& in);

}  // namespace ksp::ui
