// WP-UE-04c: see ksp/ui/map_view_filter.hpp.
#include "ksp/ui/map_view_filter.hpp"

#include <cmath>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_util.hpp"
#include "ksp/orbit/targetable.hpp"
#include "ksp/save/save_enums.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

namespace {

constexpr int Bit(VesselTypeFilter f) { return static_cast<int>(f); }

int Allowed(int filter, bool serenity) {
    if ((filter & Bit(VesselTypeFilter::DeployedScienceController)) != 0 && !serenity)
        filter ^= Bit(VesselTypeFilter::DeployedScienceController);
    return filter;
}

}  // namespace

// MapViewFiltering.cs:158
int FilterStateAtStart(int saved) {
    return saved == 0 ? ~(Bit(VesselTypeFilter::Debris) | Bit(VesselTypeFilter::Flags)) : saved;
}

// MapViewFiltering.cs:366
int SetFilter(int filter, bool serenity) { return Allowed(filter, serenity); }

// MapViewFiltering.cs:27
int SoloFilter(int current, int button, bool serenity) {
    button = Allowed(button, serenity);
    return current != button ? SetFilter(button, serenity) : SetFilter(Bit(VesselTypeFilter::All), serenity);
}

// MapViewFiltering.cs:388
bool CheckAgainstFilter(int filter, int vesselType, bool knowsAppearance, bool isActiveVessel, bool isTargetVessel) {
    const VesselType type = knowsAppearance ? static_cast<VesselType>(vesselType) : VesselType::Unknown;
    if (isActiveVessel || isTargetVessel) return true;
    auto has = [filter](VesselTypeFilter f) { return (filter & Bit(f)) != 0; };
    switch (type) {
        case VesselType::Debris: return has(VesselTypeFilter::Debris);
        case VesselType::SpaceObject: return has(VesselTypeFilter::SpaceObjects);
        default: return has(VesselTypeFilter::Unknown);
        case VesselType::Probe: return has(VesselTypeFilter::Probes);
        case VesselType::Relay: return has(VesselTypeFilter::Relay);
        case VesselType::Rover: return has(VesselTypeFilter::Rovers);
        case VesselType::Lander: return has(VesselTypeFilter::Landers);
        case VesselType::Ship: return has(VesselTypeFilter::Ships);
        case VesselType::Plane: return has(VesselTypeFilter::Plane);
        case VesselType::Station: return has(VesselTypeFilter::Stations);
        case VesselType::Base: return has(VesselTypeFilter::Bases);
        case VesselType::EVA: return has(VesselTypeFilter::EVAs);
        case VesselType::Flag: return has(VesselTypeFilter::Flags);
        case VesselType::DeployedScienceController: return has(VesselTypeFilter::DeployedScienceController);
        case VesselType::DeployedSciencePart: return false;
    }
}

// C# MapViewFiltering.cs:194
int CountForFilter(int filterBit, bool serenity) {
    int count = 0;
    for (Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr) continue;
        VesselTypeFilter f = VesselTypeFilter::Unknown;
        if (v->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::Appearance)) {
            switch (v->vesselType) {
                case VesselType::Debris: f = VesselTypeFilter::Debris; break;
                case VesselType::SpaceObject: f = VesselTypeFilter::SpaceObjects; break;
                case VesselType::Probe: f = VesselTypeFilter::Probes; break;
                case VesselType::Relay: f = VesselTypeFilter::Relay; break;
                case VesselType::Rover: f = VesselTypeFilter::Rovers; break;
                case VesselType::Lander: f = VesselTypeFilter::Landers; break;
                case VesselType::Ship: f = VesselTypeFilter::Ships; break;
                case VesselType::Plane: f = VesselTypeFilter::Plane; break;
                case VesselType::Station: f = VesselTypeFilter::Stations; break;
                case VesselType::Base: f = VesselTypeFilter::Bases; break;
                case VesselType::EVA: f = VesselTypeFilter::EVAs; break;
                case VesselType::Flag: f = VesselTypeFilter::Flags; break;
                case VesselType::DeployedScienceController:
                    if (!serenity) continue;
                    f = VesselTypeFilter::DeployedScienceController;
                    break;
                case VesselType::DeployedSciencePart: continue;
                default: break;
            }
        }
        if (Bit(f) == filterBit) ++count;
    }
    return count;
}

bool CheckVesselAgainstFilter(const Vessel& v) {
    const Vessel* active = FlightGlobals::ActiveVessel;
    ITargetable* target = FlightGlobals::VesselTarget();
    Vessel& mutableVessel = const_cast<Vessel&>(v);
    return CheckAgainstFilter(SaveEnvironment::Current().mapViewFilteringVesselTypeFilter, static_cast<int>(v.vesselType),
                              mutableVessel.GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::Appearance), active == &v,
                              active != nullptr && target != nullptr && target->GetVessel() == &v);
}

// OrbitRendererBase.cs:910, OrbitRenderer.cs:103
bool CanDrawAnyIcons(bool mapEnabled, bool drawNodes, int drawIcons, bool passesFilter, int discoveryLevel, float lineOpacity) {
    if (!mapEnabled) return false;
    if (drawNodes && drawIcons != 0) return passesFilter && discoveryLevel != static_cast<int>(DiscoveryLevels::None) && lineOpacity != 0.0f;
    return false;
}

// OrbitRendererBase.cs:390
bool IsRenderableOrbit(const Orbit& o, CelestialBody& focus, const CelestialBody& sun) {
    if (!(o.referenceBody == &sun) && &o != BodyOrbit(&focus)) return OrbitUtil::FindCommonAncestor(o, &focus) != &sun;
    return true;
}

// OrbitRendererBase.cs:400
float CamVsSmaRatio(float cameraDistance, double sma) {
    const float inverse = f32store(1.0 / 6000.0);  // ScaledSpace.InverseScaleFactor
    double num = fx(cameraDistance) / (std::abs(sma) * fx(inverse));
    if (std::isnan(num)) num = 0.0;
    return f32store(num);
}

// OrbitRendererBase.cs:351
float SplineOpacityUpdate(float lineOpacity, const OpacityInput& in) {
    if (in.isActiveVessel || in.isFocused) return 1.0f;
    float ratio = 0.0f;
    if (in.renderable) ratio = CamVsSmaRatio(in.cameraDistance, in.landed ? in.bodyRadius : in.semiMajorAxis);
    // `lineOpacity += 0.25f * Time.deltaTime` inside Mathf.Min / Max: the sum is stored to the field, then compared
    if (ratio > in.lower && ratio < in.upper && lineOpacity < 1.0f) {
        const float next = f32store(fx(lineOpacity) + fx(f32store(0.25 * fx(in.deltaTime))));
        return next < 1.0f ? next : 1.0f;
    }
    if (lineOpacity > 0.0f) {
        const float next = f32store(fx(lineOpacity) - fx(f32store(0.25 * fx(in.deltaTime))));
        return next > 0.0f ? next : 0.0f;
    }
    return lineOpacity;
}

}  // namespace ksp::ui
