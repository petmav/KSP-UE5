// WP-UE-10d: see ksp/parts/part_shading.hpp.
#include "ksp/parts/part_shading.hpp"

#include "ksp/terrain/pqs_mods_color.hpp"  // GradientEvaluate (UnityEngine.Gradient, native)
#include "ksp/unity/mathf.hpp"

namespace ksp {

// PhysicsGlobals.cs:2676
Color GetBlackBodyRadiation(float temperature, float partAlphaMult) {
    PhysicsGlobals& g = *PhysicsGlobals::Instance();
    if (PhysicsGlobals::ThermalColorsDebug()) {
        const float time = Mathf::Clamp01(f32store(fx(temperature) / fx(3000.0f)));
        Color result = GradientEvaluate(g.blackBodyRadiation, time);
        result.a = 1.0f;
        return result;
    }
    const float num = g.blackBodyRadiationMin;
    const float time2 = Mathf::Clamp01(f32store((fx(temperature) - fx(num)) / (fx(g.blackBodyRadiationMax) - fx(num))));
    Color result2 = GradientEvaluate(g.blackBodyRadiation, time2);
    result2.a = f32store(fx(result2.a) * (fx(g.blackBodyRadiationAlphaMult) * fx(partAlphaMult)));
    return result2;
}

// TemperatureGauge.cs:142 (the highlight part of GaugeUpdate)
TemperatureEdge TemperatureGaugeEdge(double skinTemperature, double skinMaxTemp, double temperature, double maxTemp,
                                     float edgeHighlightThresholdMult, int gaugesMode) {
    TemperatureEdge out;
    float num = static_cast<float>(skinTemperature / skinMaxTemp);
    const float num2 = static_cast<float>(temperature / maxTemp);
    if (num2 > num) num = num2;
    num = Mathf::Clamp01(num);
    const float edge = PhysicsGlobals::Instance()->temperatureGaugeHighlightThreshold;
    const float from = f32store(fx(edge) * fx(edgeHighlightThresholdMult));
    if ((gaugesMode & 2) > 0 && num > from) {
        out.active = true;
        const float edgeRatio = Mathf::InverseLerp(from, 1.0f, num);
        const float colorScale = Mathf::Clamp01(f32store(fx(num) * fx(1.0f)));
        // XKCDColors.cs:3848 Red, XKCDColors.cs:1948 KSPNotSoGoodOrange
        const Color red(0.8980392f, 0.0f, 0.0f, 1.0f), orange(1.0f, 0.694f, 0.0f, 1.0f);
        out.color = Color::Lerp(red * colorScale, orange * colorScale, edgeRatio);
    }
    return out;
}

// Part.cs:7116
Color HighlightRimColor(const Color& highlight, float highlighterLimit) {
    return {highlight.r, highlight.g, highlight.b, f32store(fx(highlight.a) * fx(highlighterLimit))};
}

}  // namespace ksp
