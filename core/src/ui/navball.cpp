// WP-UE-04: NavBall and NavBallBurnVector (marker part) view-models. Spec: KSP/UI/Screens/Flight/NavBall.cs,
// KSP/UI/Screens/Flight/NavBallBurnVector.cs. Managed float maths follows the Mono rule (fx / f32store); Quaternion.Euler,
// Inverse, LookRotation, AngleAxis and eulerAngles are Unity natives (ksp/unity/quaternion_native.hpp).
#include "ksp/career/format.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp::KSP::UI::Screens::Flight {

using KSP::Localization::Localizer;

namespace {

// Vector3 * float (Vector3.cs:430): each component one float rounding
Vector3f Scaled(const Vector3f& v, float d) { return v * d; }

}  // namespace

// NavBall.cs:178 SetVectorAlphaTint (returns the "_Opacity" value it sets)
float NavBall::VectorAlphaTint(const Vector3f& localPosition) {
    const float num = Mathf::Clamp01(Vector3f::Dot(localPosition.normalized(), Vector3f::forward()));
    const float num2 = Vector3f::Dot(localPosition.normalized(), Vector3f::up());
    float num3 = num;
    if (num2 >= 0.65f) {
        num3 = f32store(fx(num3) * fx(Mathf::Clamp01(Mathf::InverseLerp(0.9f, 0.65f, num2))));
    } else if (num2 <= -0.75f) {
        num3 = f32store(fx(num3) * fx(Mathf::Clamp01(Mathf::InverseLerp(-0.95f, -0.75f, num2))));
    }
    return num3;
}

// NavBall.cs:93 Update
void NavBall::Update(const NavBallInput& in) {
    if (!in.ready) return;
    // (NavBall.cs:101) offsetGymbal = Quaternion.Euler(isEVA ? Vector3(0, 0, 0) : rotationOffset)
    offsetGymbal = UnityNative::Euler(in.isEVA ? Vector3f(0.0f, 0.0f, 0.0f) : rotationOffset);
    if (in.isEVA && !in.mapIsEnabled && in.hasFlightCamera) {
        // (NavBall.cs:104)
        const Quaternionf hdg = UnityNative::AngleAxis(f32store(fx(in.camHdg) * fx(57.29578f)), Vector3f::up());
        const Quaternionf pitch = UnityNative::AngleAxis(f32store(fx(in.camPitch) * fx(57.29578f)), Vector3f::right());
        attitudeGymbal = UnityNative::Inverse(in.cameraReferenceFrame * hdg * pitch);
    } else {
        // (NavBall.cs:108)
        attitudeGymbal = offsetGymbal * UnityNative::Inverse(in.targetRotation);
    }
    // (NavBall.cs:110) relativeGymbal = attitudeGymbal * Quaternion.LookRotation(Vector3.ProjectOnPlane(body.position + (Vector3d)body.transform.up *
    // body.Radius - target.position, (target.position - body.position).normalized).normalized, (target.position - body.position).normalized)
    const Vector3d toNorth = in.bodyPosition + Vector3d(in.bodyUp) * in.bodyRadius - in.targetPosition;
    const Vector3f up = (in.targetPosition - in.bodyPosition).normalized().ToVector3f();
    const Vector3f forward = Vector3f::ProjectOnPlane(toNorth.ToVector3f(), up).normalized();
    relativeGymbal = attitudeGymbal * UnityNative::LookRotation(forward, up);
    navBallRotation = relativeGymbal;  // :111
    // (NavBall.cs:112) displayVelocity (a Vector3 field) from the mode's Vector3d
    switch (in.speedMode) {
    case FlightGlobals_SpeedDisplayModes::Orbit:
        displayVelocity = in.obtVelocity.ToVector3f();
        break;
    case FlightGlobals_SpeedDisplayModes::Surface:
        displayVelocity = in.srfVelocity.ToVector3f();
        break;
    case FlightGlobals_SpeedDisplayModes::Target:
        displayVelocity = in.tgtVelocity.ToVector3f();
        break;
    }
    if (in.isEVA && (in.landedOrSplashed || (in.heightFromTerrain >= 0.0f && in.heightFromTerrain <= 1.0f))) {
        // (NavBall.cs:126)
        progradeVector.active = false;
        retrogradeVector.active = false;
        normalVector.active = false;
        antiNormalVector.active = false;
        radialInVector.active = false;
        radialOutVector.active = false;
        progradeWaypoint.active = false;
        retrogradeWaypoint.active = false;
    } else {
        DrawOrbitalCues(in, in.speedMode == FlightGlobals_SpeedDisplayModes::Orbit);  // :137
        displaySpeed = displayVelocity.magnitude();
        if (displaySpeed == 0.0f) displaySpeed = 1E-06f;
        displayVelDir = displayVelocity / displaySpeed;
        // (NavBall.cs:144) the activity tests read the PREVIOUS frame's localPosition (it is assigned after the test)
        progradeVector.active = displaySpeed > vectorVelocityThreshold && progradeVector.localPosition.z >= vectorUnitCutoff;
        progradeVector.localPosition = attitudeGymbal * Scaled(displayVelDir, vectorUnitScale);
        retrogradeVector.active = displaySpeed > vectorVelocityThreshold && retrogradeVector.localPosition.z > vectorUnitCutoff;
        retrogradeVector.localPosition = attitudeGymbal * Scaled(-displayVelDir, vectorUnitScale);
        progradeWaypoint.active = in.hasVesselTargetTransform && progradeWaypoint.localPosition.z >= vectorUnitCutoff;
        // (NavBall.cs:149) Vector3.operator!= is Unity's approximate test
        if (in.vesselTargetDirection != Vector3f::zero()) {
            progradeWaypoint.localPosition = Scaled(attitudeGymbal * in.vesselTargetDirection, vectorUnitScale);
        }
        retrogradeWaypoint.active = in.hasVesselTargetTransform && retrogradeWaypoint.localPosition.z > vectorUnitCutoff;
        if (in.vesselTargetDirection != Vector3f::zero()) {
            retrogradeWaypoint.localPosition = Scaled(attitudeGymbal * -in.vesselTargetDirection, vectorUnitScale);
        }
        progradeVector.opacity = VectorAlphaTint(progradeVector.localPosition);
        retrogradeVector.opacity = VectorAlphaTint(retrogradeVector.localPosition);
        progradeWaypoint.opacity = VectorAlphaTint(progradeWaypoint.localPosition);
        retrogradeWaypoint.opacity = VectorAlphaTint(retrogradeWaypoint.localPosition);
    }
    // (NavBall.cs:163) the heading readout: Quaternion.Inverse(relativeGymbal).eulerAngles.y as float.ToString("000") + "°"
    auto heading = [&] {
        return career::LocalizeNumber(UnityNative::EulerAngles(UnityNative::Inverse(relativeGymbal)).y, "000") + "\xC2\xB0";
    };
    if (in.prelaunch) {
        if (in.ctrlPitch != 0.0f || in.ctrlYaw != 0.0f || in.ctrlRoll != 0.0f || !initialHeadingSet) {
            headingText = heading();
            initialHeadingSet = true;
        }
    } else {
        headingText = heading();
        initialHeadingSet = true;
    }
}

// NavBall.cs:194 DrawOrbitalCues
void NavBall::DrawOrbitalCues(const NavBallInput& in, bool drawCondition) {
    if (in.hasOrbit && drawCondition) {
        wCoM = in.CoM;
        obtVel = in.orbitVel.ToVector3f();
        cbPos = in.mainBodyPosition.ToVector3f();
        radial = Vector3f::ProjectOnPlane((wCoM - cbPos).normalized(), obtVel).normalized();
        normal = Vector3f::Cross(radial, obtVel.normalized());
        radial = Scaled(attitudeGymbal * radial, vectorUnitScale);
        normal = Scaled(attitudeGymbal * normal, vectorUnitScale);
        antiNormalVector.active = normal.z > vectorUnitCutoff;
        normalVector.active = fx(normal.z) < 0.0 - fx(vectorUnitCutoff);
        antiNormalVector.localPosition = normal;
        normalVector.localPosition = -normal;
        antiNormalVector.opacity = VectorAlphaTint(antiNormalVector.localPosition);
        normalVector.opacity = VectorAlphaTint(normalVector.localPosition);
        radialInVector.active = fx(radial.z) < 0.0 - fx(vectorUnitCutoff);
        radialOutVector.active = radial.z > vectorUnitCutoff;
        radialInVector.localPosition = -radial;
        radialOutVector.localPosition = radial;
        radialInVector.opacity = VectorAlphaTint(radialInVector.localPosition);
        radialOutVector.opacity = VectorAlphaTint(radialOutVector.localPosition);
    } else {
        radialInVector.active = false;
        radialOutVector.active = false;
        normalVector.active = false;
        antiNormalVector.active = false;
    }
}

// NavBallBurnVector.cs:173 LateUpdate (the maneuver marker and the dV readout; burn time, stage markers and buttons not ported)
void NavBallBurnVector::LateUpdate(const NavBallBurnVectorInput& in, const NavBall& navBall) {
    if (!in.ready) return;
    if (in.hasManeuverNode && in.navBallExpanded) {
        if (!gaugeActive) {  // :181 (!deltaVGauge.gameObject.activeInHierarchy)
            vectorProgr.active = true;
            gaugeActive = true;
        }
        direction = in.burnVector.ToVector3f();                   // :196
        dVremaining = static_cast<double>(direction.magnitude());  // :197
        UpdateNavballBurnVectors(navBall);                        // :228
        // (NavBallBurnVector.cs:329) UpdateBurnUIText: readoutText.text = Localizer.Format("#autoLOC_460807", dVremaining.ToString("0.0"))
        readoutText = Localizer::Format("#autoLOC_460807", {career::FormatNumber(dVremaining, "0.0")});
    } else if (gaugeActive) {  // :262
        vectorProgr.active = false;
        indicationArrowActive = false;
        gaugeActive = false;
    }
}

// NavBallBurnVector.cs:282 UpdateNavballBurnVectors
void NavBallBurnVector::UpdateNavballBurnVectors(const NavBall& navBall) {
    vectorProgr.localPosition = navBall.attitudeGymbal * Scaled(direction.normalized(), navBall.vectorUnitScale);
    if (direction.magnitude() > navBall.vectorVelocityThreshold && vectorProgr.localPosition.z >= navBall.vectorUnitCutoff) {
        if (!vectorProgr.active) vectorProgr.active = true;
        if (indicationArrowActive) indicationArrowActive = false;
        return;
    }
    if (vectorProgr.active) vectorProgr.active = false;
    if (!vectorProgr.active) {
        if (!indicationArrowActive) indicationArrowActive = true;
        const Vector3f localPosition = vectorProgr.localPosition;
        // (NavBallBurnVector.cs:308) localPosition - Vector3.Dot(localPosition, Vector3.forward) * Vector3.forward
        Vector3f localPosition2 = localPosition - Vector3f::Dot(localPosition, Vector3f::forward()) * Vector3f::forward();
        localPosition2 = Vector3f::Normalize(localPosition2);  // Vector3.Normalize() (in place; same branches as the static)
        localPosition2 = localPosition2 * f32store(fx(navBall.vectorUnitScale) * fx(0.6f));
        indicationArrowLocalPosition = localPosition2;
        // (NavBallBurnVector.cs:312) 57.29578f * Mathf.Acos(x / Mathf.Sqrt(x * x + y * y))
        const float sq = Mathf::Sqrt(f32store(fx(localPosition2.x) * fx(localPosition2.x) + fx(localPosition2.y) * fx(localPosition2.y)));
        float num = f32store(fx(57.29578f) * fx(Mathf::Acos(f32store(fx(localPosition2.x) / fx(sq)))));
        if (localPosition2.y < 0.0f) num = f32store(fx(num) + 2.0 * (180.0 - fx(num)));
        if (num != num) num = 0.0f;
        indicationArrowLocalRotation = UnityNative::Euler(Vector3f(f32store(fx(num) + 90.0), 270.0f, 90.0f));
    }
}

// SpeedDisplay.cs:26 Awake (the units string)
void SpeedDisplay::Awake() { units = Localizer::Format("#autoLOC_180095"); }

// SpeedDisplay.cs:64 OnSetSpeedMode: mode.displayDescription() (EnumExtensions.cs:54; the Description ids FlightGlobals.cs:14-19)
void SpeedDisplay::OnSetSpeedMode(FlightGlobals_SpeedDisplayModes mode) {
    switch (mode) {
    case FlightGlobals_SpeedDisplayModes::Orbit:
        textTitle = Localizer::Format("#autoLOC_7001217");
        titleAlignment = TextAlignment::MidlineRight;
        break;
    case FlightGlobals_SpeedDisplayModes::Surface:
        textTitle = Localizer::Format("#autoLOC_7001218");
        titleAlignment = TextAlignment::MidlineLeft;
        break;
    case FlightGlobals_SpeedDisplayModes::Target:
        textTitle = Localizer::Format("#autoLOC_7001219");
        titleAlignment = TextAlignment::Midline;
        break;
    }
}

// SpeedDisplay.cs:48 LateUpdate
void SpeedDisplay::LateUpdate(bool ready, double displaySpeed) {
    if (!ready) return;
    const double value = dotnet::Math::Round(displaySpeed * speedMultiplier, 1, dotnet::MidpointRounding::ToEven);
    textSpeed = career::LocalizeNumber(value, format) + units;
}

}  // namespace ksp::KSP::UI::Screens::Flight
