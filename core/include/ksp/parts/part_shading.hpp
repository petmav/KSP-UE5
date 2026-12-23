// WP-UE-10d: the colours KSP puts on a part's renderers besides the textures: the heat glow (_TemperatureColor) and the rim
// highlight (_RimColor, _RimFalloff). The shell's part masters evaluate the game's shader formulas with them.
#pragma once

#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/color.hpp"

namespace ksp {

// PhysicsGlobals.cs:2676 GetBlackBodyRadiation (partAlphaMult = Part.blackBodyRadiationAlphaMult)
Color GetBlackBodyRadiation(float temperature, float partAlphaMult);

// Part.cs:7156 (CreateRendererLists): the rim falloff of a part that has been highlighted once
constexpr float kHighlightRimFalloff = 2.0f;

// What TemperatureGauge.GaugeUpdate (KSP/UI/Screens/Flight/TemperatureGauge.cs:142) asks a part to glow with when it is close to
// its maximum temperature.
struct TemperatureEdge {
    bool active = false;
    Color color;  // the highlight colour, before Part.Highlight applies Highlighter.HighlighterLimit
};
TemperatureEdge TemperatureGaugeEdge(double skinTemperature, double skinMaxTemp, double temperature, double maxTemp,
                                     float edgeHighlightThresholdMult, int gaugesMode);

// Part.cs:7116: the _RimColor of a highlight colour
Color HighlightRimColor(const Color& highlight, float highlighterLimit);

}  // namespace ksp
