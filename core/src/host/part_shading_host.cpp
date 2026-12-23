// WP-UE-10d: see ksp/host/part_shading_host.hpp.
#include "ksp/host/part_shading_host.hpp"

#include "ksp/input/game_settings.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_shading.hpp"

namespace ksp::host {

// The colours of the part's renderers in flight. Part.cs:4323 (Update): the heat glow of every part, every frame.
// TemperatureGaugeSystem.cs:36 and :203: the gauges, and with them the edge highlight, exist for the parts with a thermal mass of the
// active vessel while the flight camera is on. KerbalEVA takes no rim colour (Part.cs:7117).
void ShadePart(Part& p, bool gaugesOn, kspcore_part_state& ps) {
    const Color heat = GetBlackBodyRadiation(static_cast<float>(p.fields.skinTemperature), p.fields.blackBodyRadiationAlphaMult);
    ps.temperature_color[0] = heat.r;
    ps.temperature_color[1] = heat.g;
    ps.temperature_color[2] = heat.b;
    ps.temperature_color[3] = heat.a;
    ps.thermal_glow = heat.a;
    if (!gaugesOn || GameSettings::TEMPERATURE_GAUGES_MODE < 1 || p.fields.thermalMass == 0.0 || p.isVesselEVA()) return;
    const TemperatureEdge edge = TemperatureGaugeEdge(p.fields.skinTemperature, p.fields.skinMaxTemp, p.fields.temperature, p.fields.maxTemp,
                                                      p.fields.edgeHighlightThresholdMult, GameSettings::TEMPERATURE_GAUGES_MODE);
    if (!edge.active) return;
    const Color rim = HighlightRimColor(edge.color, GameSettings::PART_HIGHLIGHTER_BRIGHTNESSFACTOR);
    ps.highlight[0] = rim.r;
    ps.highlight[1] = rim.g;
    ps.highlight[2] = rim.b;
    ps.highlight[3] = rim.a;
    ps.highlight_falloff = kHighlightRimFalloff;
}

}  // namespace ksp::host
