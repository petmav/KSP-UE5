// WP-UE-11e: see include/ksp/host/scene_light.hpp.
#include "ksp/host/scene_light.hpp"

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::host {


namespace {

// UnityEngine.Color.Lerp: a + (b - a) * Clamp01(t), per channel
LightColor ColorLerp(const LightColor& a, const LightColor& b, float t) {
    return {Mathf::Lerp(a[0], b[0], t), Mathf::Lerp(a[1], b[1], t), Mathf::Lerp(a[2], b[2], t)};
}

// DynamicAmbientLight.cs:88-108, DynamicAmbientLight.cs:138-145: towards white by a positive boost, towards black by a negative one
LightColor Boost(const LightColor& a, float boostFactor) {
    if (boostFactor >= 0.0f) return ColorLerp(a, {1.0f, 1.0f, 1.0f}, boostFactor);
    return ColorLerp(a, {0.0f, 0.0f, 0.0f}, -boostFactor);
}

}  // namespace

// DynamicAmbientLight.cs:66 Update
AmbientResult ComputeAmbient(const AmbientInputs& in) {
    AmbientResult r;
    r.boostFactor = in.boostFactor;
    if (in.mapEnabled) {
        r.boostFactor = in.boostFactorMapOnly;
    } else if (in.editorScene) {
        r.boostFactor = in.boostFactorEditorOnly;
    }
    r.ambient = in.sceneAmbient;
    if (in.disableDynamicAmbient) {
        r.ambient = Boost(in.sceneAmbient, r.boostFactor);
        return r;
    }
    if (!in.flightGlobalsReady) return r;  // DynamicAmbientLight.cs:112: nothing is written, the scene's value stays
    LightColor a;
    if (in.mapEnabled) {
        a = in.vacuumAmbient;
        r.source = AmbientSource::Map;
    } else {
        if (in.staticPressurekPa != 0.0) {
            r.pressureFraction = Mathf::Clamp01(static_cast<float>(in.staticPressurekPa / in.seaLevelPressurekPa));
        }
        a = ColorLerp(in.vacuumAmbient, in.atmosphericAmbient, r.pressureFraction);
        r.source = AmbientSource::Dynamic;
    }
    r.ambient = Boost(a, r.boostFactor);
    return r;
}

// Sun.cs:136 LateUpdate, the useLocalSpaceSunLight part (Sun.cs:151-176)
SunResult ComputeSunLight(const SunInputs& in) {
    SunResult r;
    r.intensity = in.intensity;
    if (!in.hasMainBody) return r;
    const double altitude = in.targetAltitude < 0.0 ? 0.0 : in.targetAltitude;
    const double horizonAngle = dotnet::Math::Acos(in.bodyRadius / (in.bodyRadius + altitude));
    const float horizonScalar = f32store(fx(0.0f) - fx(Mathf::Sin(static_cast<float>(horizonAngle))));
    const float abs = horizonScalar < 0.0f ? -horizonScalar : horizonScalar;
    const float dayNightRatio = f32store(fx(1.0f) - fx(abs));
    const float fadeStartAtAlt = f32store(fx(horizonScalar) + fx(in.fadeStart) * fx(dayNightRatio));
    const float fadeEndAtAlt = f32store(fx(horizonScalar) - fx(in.fadeEnd) * fx(dayNightRatio));
    // Vector3.Dot(-upAxis, forward)
    r.localTime = f32store(fx(-in.upAxis[0]) * fx(in.sunForward[0]) + fx(-in.upAxis[1]) * fx(in.sunForward[1]) +
                           fx(-in.upAxis[2]) * fx(in.sunForward[2]));
    r.fade = Mathf::InverseLerp(fadeEndAtAlt, fadeStartAtAlt, r.localTime);
    r.intensity = Mathf::Lerp(0.0f, in.intensity, r.fade);
    return r;
}

}  // namespace ksp::host
