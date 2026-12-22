// WP-UE-04: the map view's orbit line samples and node values. Spec: OrbitRendererBase.cs, ScaledSpace.cs.
#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/ui/flight_hud.hpp"

#include <cmath>
#include <optional>
#include <vector>

namespace ksp {

using KSP::Localization::Localizer;

// OrbitRendererBase.cs:217 Start: orbitPoints = new Vector3d[360 / (int)sampleResolution], the line's point list
OrbitRendererBase::OrbitRendererBase()
    : orbitPoints(static_cast<size_t>(360 / dotnet::ConvToInt32(sampleResolution))),
      sampleE(orbitPoints.size()),
      points3(static_cast<size_t>(GetSegmentCount(sampleResolution))) {}

// OrbitRendererBase.cs:443 GetSegmentCount
int OrbitRendererBase::GetSegmentCount(double sampleResolution_) { return 360 / dotnet::ConvToInt32(sampleResolution_) + 1; }

// ScaledSpace.cs:28 InverseScaleFactor => 1f / Instance.scaleFactor
float OrbitRendererBase::InverseScaleFactor() const { return f32store(1.0 / fx(scaleFactor)); }

// ScaledSpace.cs:120 LocalToScaledSpace(Vector3d)
Vector3d OrbitRendererBase::LocalToScaledSpace(const Vector3d& p) const {
    return p * static_cast<double>(InverseScaleFactor()) - totalOffset;
}

namespace {

// WP-PERF-1: Math.Cos and Math.Sin of an ellipse's sample angles, the same for every orbit and frame
struct EllipseSamples {
    double resolution;
    std::vector<double> E, cosE, sinE;
    explicit EllipseSamples(double r) : resolution(r) {
        const int num = dotnet::ConvToInt32(dotnet::Math::Floor(360.0 / resolution));
        const double num2 = resolution * (3.141592653589793 / 180.0);
        for (int i = 0; i < num; i++) {
            E.push_back(static_cast<double>(i) * num2);
            cosE.push_back(dotnet::Math::Cos(E.back()));
            sinE.push_back(dotnet::Math::Sin(E.back()));
        }
    }
};

}  // namespace

// OrbitRendererBase.cs:276 UpdateSpline
void OrbitRendererBase::UpdateSpline(const Orbit& orbit) {
    const double semiMinorAxis = orbit.semiMinorAxis();
    if (orbit.eccentricity < 1.0) {
        static const EllipseSamples kDefault(sampleResolution);
        std::optional<EllipseSamples> other;
        const EllipseSamples& samples = kDefault.resolution == sampleResolution ? kDefault : other.emplace(sampleResolution);
        for (size_t i = 0; i < samples.E.size(); i++) {
            sampleE[i] = samples.E[i];
            orbitPoints[i] = orbit.getPositionOnEllipse(samples.cosE[i], samples.sinE[i], semiMinorAxis);
        }
    } else {
        st = 0.0 - dotnet::Math::Acos(0.0 - 1.0 / orbit.eccentricity);
        end = dotnet::Math::Acos(0.0 - 1.0 / orbit.eccentricity);
        rng = end - st;
        itv = rng / static_cast<double>(static_cast<int>(orbitPoints.size()) - 1);
        const int num3 = static_cast<int>(orbitPoints.size());
        for (int i = 0; i < num3; i++) {
            sampleE[static_cast<size_t>(i)] = st + itv * static_cast<double>(i);
            orbitPoints[static_cast<size_t>(i)] = orbit.getPositionFromEccAnomalyWithSemiMinorAxis(st + itv * static_cast<double>(i), semiMinorAxis);
        }
    }
    // (ScaledSpace.cs:139) LocalToScaledSpace(Vector3d[], List<Vector3>): double num2 = InverseScaleFactor; point * num2 - totalOffset
    const double num2 = static_cast<double>(InverseScaleFactor());
    for (size_t i = 0; i < orbitPoints.size(); i++) points3[i] = (orbitPoints[i] * num2 - totalOffset).ToVector3f();
    if (orbit.eccentricity < 1.0) {
        points3[points3.size() - 1] = points3[0];
        drawEnd = static_cast<int>(points3.size()) - 1;
    } else {
        drawEnd = static_cast<int>(points3.size()) - 2;
    }
}

// The four node positions before ScaledSpace: the world position each on-update callback (:848-:896) hands to LocalToScaledSpace
Vector3d OrbitRendererBase::ascNodeWorldPosition(const Orbit& orbit) const {
    return orbit.getPositionFromTrueAnomaly((360.0 - orbit.argumentOfPeriapsis) * 0.01745329238474369);
}
Vector3d OrbitRendererBase::descNodeWorldPosition(const Orbit& orbit) const {
    return orbit.getPositionFromTrueAnomaly((360.0 - orbit.argumentOfPeriapsis + 180.0) * 0.01745329238474369);
}
Vector3d OrbitRendererBase::apNodeWorldPosition(const Orbit& orbit) const { return orbit.getPositionAtT(orbit.period * 0.5); }
Vector3d OrbitRendererBase::peNodeWorldPosition(const Orbit& orbit, const CelestialBody& driverReferenceBody) const {
    if (orbit.eccentricity < 1.0) return orbit.getPositionAtT(0.0);
    // driver.referenceBody.position + (Vector3)(orbit.eccVec.xzy.normalized * (0.0 - semiMajorAxis) * (eccentricity - 1.0))
    const Vector3f off = (orbit.eccVec.xzy().normalized() * (0.0 - orbit.semiMajorAxis) * (orbit.eccentricity - 1.0)).ToVector3f();
    return driverReferenceBody.position + off;
}

// OrbitRendererBase.cs:848 ascNode_OnUpdatePosition
Vector3d OrbitRendererBase::ascNodePosition(const Orbit& orbit) const { return LocalToScaledSpace(ascNodeWorldPosition(orbit)); }

// OrbitRendererBase.cs:853 descNode_OnUpdatePosition
Vector3d OrbitRendererBase::descNodePosition(const Orbit& orbit) const { return LocalToScaledSpace(descNodeWorldPosition(orbit)); }

// OrbitRendererBase.cs:874 apNode_OnUpdatePosition
Vector3d OrbitRendererBase::apNodePosition(const Orbit& orbit) const { return LocalToScaledSpace(apNodeWorldPosition(orbit)); }

// OrbitRendererBase.cs:890 peNode_OnUpdatePosition
Vector3d OrbitRendererBase::peNodePosition(const Orbit& orbit, const CelestialBody& driverReferenceBody) const {
    return LocalToScaledSpace(peNodeWorldPosition(orbit, driverReferenceBody));
}

// OrbitRendererBase.cs:858 ascNode_OnUpdateCaption
std::string OrbitRendererBase::ascNodeCaption(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_6002405", {career::FormatNumber(orbit.LAN, "0")});
}

// OrbitRendererBase.cs:863 descNode_OnUpdateCaption
std::string OrbitRendererBase::descNodeCaption(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_6002406", {career::FormatNumber(std::fmod(orbit.LAN + 180.0, 360.0), "0")});  // std-math-ok: C# %
}

// OrbitRendererBase.cs:879 apNode_OnUpdateCaption (cacheAutoLOC_7001411 = Localizer.Format("#autoLOC_7001411"), :986)
std::string OrbitRendererBase::apNodeCaption(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_6002409", {career::FormatNumber(orbit.ApA(), "N0"), Localizer::Format("#autoLOC_7001411")});
}

// OrbitRendererBase.cs:905 peNode_OnUpdateCaption
std::string OrbitRendererBase::peNodeCaption(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_6002408", {career::FormatNumber(orbit.PeA(), "N0"), Localizer::Format("#autoLOC_7001411")});
}

// OrbitRendererBase.cs:683 objectNode_OnUpdateCaption, an orbiting vessel (:713): Localizer.Format("#autoLOC_196899", orbit.vel.magnitude.ToString("0.0"))
std::string OrbitRendererBase::vesselCaptionLine1(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_196899", {career::FormatNumber(orbit.vel.magnitude(), "0.0")});
}

// OrbitRendererBase.cs:683 objectNode_OnUpdateCaption, an orbiting vessel (:714): Localizer.Format("#autoLOC_196900", orbit.altitude.ToString("N0"))
std::string OrbitRendererBase::vesselCaptionLine2(const Orbit& orbit) {
    return Localizer::Format("#autoLOC_196900", {career::FormatNumber(orbit.altitude, "N0")});
}

// OrbitRendererBase.cs:884 ApNode_OnUpdateIcon (visible); DrawIcons.OBJ_PE_AP = 2
bool OrbitRendererBase::apIconVisible(const Orbit& orbit, bool canDrawAnyIcons, bool stateVectors, int drawIcons) {
    return canDrawAnyIcons && stateVectors && drawIcons >= 2 && orbit.eccentricity < 1.0;
}

// OrbitRendererBase.cs:899 PeNode_OnUpdateIcon (visible)
bool OrbitRendererBase::peIconVisible(const Orbit& orbit, const CelestialBody& driverReferenceBody, bool canDrawAnyIcons, bool stateVectors,
                                      int drawIcons) {
    return canDrawAnyIcons && stateVectors && drawIcons >= 2 && orbit.PeR() > driverReferenceBody.Radius;
}

}  // namespace ksp
