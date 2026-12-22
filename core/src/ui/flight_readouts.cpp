// WP-UE-04: the altimeter (AltitudeTumbler, Tumbler, uGUITumblerObject) and the vertical speed gauge view-models.
// Spec: KSP/UI/Screens/Flight/AltitudeTumbler.cs, KSP/UI/Screens/Tumbler.cs, KSP/UI/Screens/uGUITumblerObject.cs,
// KSP/UI/Screens/Flight/VerticalSpeedGauge.cs.
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"

#include <cmath>

namespace ksp::KSP::UI::Screens {

// KSP/UI/Screens/uGUITumblerObject.cs:21 TumbleTo
void uGUITumblerObject::TumbleTo(double n, int tumble) {
    n = dotnet::Math::Floor(std::fmod(n, 10.0));  // std-math-ok: C# % on doubles is the exact IEEE fmod
    tgtRot = 36.0 * n;
    switch (tumble) {
    case 1:
        if (n > N) currRot += 360.0;
        break;
    case 0:
        if (n < N) currRot -= 360.0;
        break;
    }
    N = n;
}

// KSP/UI/Screens/uGUITumblerObject.cs:43 UpdateDelta (the label strings are prefab data: published are the index and the offset it computes)
void uGUITumblerObject::UpdateDelta(float deltaTime, float sharpness) {
    const double k = static_cast<double>(f32store(fx(sharpness) * fx(deltaTime)));
    if (k > 1.0) {
        currRot = tgtRot;
    } else {
        currRot += (tgtRot - currRot) * k;
    }
    const int num = Mathf::FloorToInt(f32store(fx(static_cast<float>(currRot)) / 36.0));
    labelIndex = num;
    labelOffset = currRot - static_cast<double>(f32store(fx(static_cast<float>(num)) * 36.0));
}

// KSP/UI/Screens/Tumbler.cs:30 TumblerObject.TumbleTo
void Tumbler::TumblerObject::TumbleTo(double n, TumbleDirection tumble) {
    n = dotnet::Math::Floor(std::fmod(n, 10.0));  // std-math-ok: C# % on doubles is the exact IEEE fmod
    tgtRot = 36.0 * n;
    switch (tumble) {
    case TumbleDirection::Down:
        if (n > N) currRot += 360.0;
        break;
    case TumbleDirection::Up:
        if (n < N) currRot -= 360.0;
        break;
    }
    N = n;
}

// KSP/UI/Screens/Tumbler.cs:52 TumblerObject.Update
void Tumbler::TumblerObject::Update(float deltaTime, float sharpness) {
    const double k = static_cast<double>(f32store(fx(sharpness) * fx(deltaTime)));
    if (k > 1.0) {
        currRot = tgtRot;
    } else {
        currRot += (tgtRot - currRot) * k;
    }
    localRotation = UnityNative::Euler(Vector3f(static_cast<float>(0.0 - currRot), 0.0f, 0.0f));
}

// KSP/UI/Screens/Tumbler.cs:92 Awake
Tumbler::Tumbler(int digits, bool hasUnitTumbler) {
    currValue = 0.0;
    tumblers.assign(static_cast<size_t>(digits), TumblerObject{});
    maxValue = Mathf::Pow(10.0f, static_cast<float>(digits));
    if (hasUnitTumbler) unitTumbler.emplace();
}

// KSP/UI/Screens/Tumbler.cs:106 LateUpdate
void Tumbler::LateUpdate(float deltaTime) {
    int num = static_cast<int>(tumblers.size());
    while (num-- > 0) tumblers[static_cast<size_t>(num)].Update(deltaTime, sharpness);
    if (unitTumbler) unitTumbler->UpdateDelta(deltaTime, sharpness);
}

// KSP/UI/Screens/Tumbler.cs:121 SetValue
void Tumbler::SetValue(double val) {
    double num = dotnet::Math::Abs(val);
    if (unitTumbler) {
        int num2 = 0;
        while (num >= static_cast<double>(maxValue)) {
            num /= 1000.0;
            val /= 1000.0;
            num2++;
        }
        unitTumbler->TumbleTo(num2, (num2 <= lastUnit) ? 1 : 0);
        lastUnit = num2;
    }
    if (dotnet::ConvToInt32(val) >= 0) {
        if (negative) negative = false;  // SetColor(positiveColor)
    } else if (!negative) {
        negative = true;  // SetColor(negativeColor)
    }
    int num3 = static_cast<int>(tumblers.size());
    while (num3-- > 0) {
        tumblers[static_cast<size_t>(num3)].TumbleTo(num / dotnet::Math::Pow(10.0, num3),
                                                     (!(num > dotnet::Math::Abs(currValue))) ? TumbleDirection::Down : TumbleDirection::Up);
    }
    currValue = val;
}

}  // namespace ksp::KSP::UI::Screens

namespace ksp::KSP::UI::Screens::Flight {

// AltitudeTumbler.cs:70 Start (the mode part)
void AltitudeTumbler::Start(std::optional<AltimeterDisplayState> activeVesselState) {
    aglMode = activeVesselState ? *activeVesselState : AltimeterDisplayState::ASL;
    SetModeTumbler(aglMode);
}

// AltitudeTumbler.cs:102 ChangeAltimeterMode
void AltitudeTumbler::ChangeAltimeterMode() {
    switch (aglMode) {
    case AltimeterDisplayState::AGL:
        aglMode = AltimeterDisplayState::ASL;
        aslSelected++;
        break;
    case AltimeterDisplayState::DEFAULT:
    case AltimeterDisplayState::ASL:
        aglMode = AltimeterDisplayState::AGL;
        aglSelected++;
        break;
    }
    SetModeTumbler(aglMode);
}

// AltitudeTumbler.cs:119 SetModeTumbler (the mode drum's TumbleTo and GameEvents.OnAltimeterDisplayModeToggle are presentation /
// analytics: not ported)
void AltitudeTumbler::SetModeTumbler(AltimeterDisplayState mode) {
    aglMode = mode;
    if (aglMode == AltimeterDisplayState::DEFAULT) aglMode = AltimeterDisplayState::ASL;
    if (vesselState) *vesselState = aglMode;
}

// AltitudeTumbler.cs:149 LateUpdate, the value given to tumbler.SetValue
std::optional<double> AltitudeTumbler::TumblerValue(bool ready, double radarAltitude, double altitude) const {
    if (!ready) return std::nullopt;
    if (aglMode == AltimeterDisplayState::AGL) return radarAltitude;
    return altitude * altitudeMultiplier;
}

// VerticalSpeedGauge.cs:26 LateUpdate
void VerticalSpeedGauge::LateUpdate(bool ready, double verticalSpeed) {
    if (!ready) return;
    if (sinkRateLEDOn) {
        if (verticalSpeed > SinkRateOff) sinkRateLEDOn = false;
    } else if (verticalSpeed < SinkRateOn) {
        sinkRateLEDOn = true;
    }
    gaugeValue = verticalSpeed;
}

}  // namespace ksp::KSP::UI::Screens::Flight
