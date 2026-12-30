// WP-UE-71: OverlayGenerator.cs (the planetary resource overlay texture) as a pure function of its inputs; OverlaySetup.cs's config.
// The Texture2D is modelled as ARGB32 pixels with wrap-around addressing (Unity's default wrap mode, which the C# relies on where it reads
// row `height` or writes it): SetPixel quantises every channel to a byte as round(clamp01(c) * 255) (the engine's native conversion, not
// in the decompile), GetPixel returns byte / 255.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "ksp/unity/color.hpp"

namespace ksp::resources {

// OverlaySetup.cs:8 MapConfig (RESOURCE_OVERLAY_CONFIGURATION_{LINES,DOTS,SOLID})
struct OverlayConfig {
    int MapResolution = 0;
    int InterpolationLevel = 0;
    float LoOpacity = 0, HiOpacity = 0, GridWeight = 0, LoColor = 0, HiColor = 0;
    int CapPixels = 0;
    int FilterMode = 0;
};

// MapDisplayTypes.cs
enum class MapDisplayTypes : int { Monochrome = 0, Inverse = 1, HeatMapGreen = 2, HeatMapBlue = 3 };

struct OverlayRequest {
    int style = 1;                 // OverlayStyle: 1 lines, 2 dots, 3 solid
    MapDisplayTypes mode = MapDisplayTypes::Monochrome;
    int cutoff = 0;                // per cent
    Color resourceColor;           // DisplayResource.color
    float maxAbundance = 0;        // GetMaxAbundance
    float minAbundance = 0;        // GetMinAbundance
    int seed = 0;                  // ResourceScenario.gameSettings.Seed
    // ResourceMap.GetAbundance at (latitude, longitude) in degrees; bypassCache = AbundanceRequest.ExcludeVariance
    std::function<float(double latitude, double longitude, bool bypassCache)> abundance;
};

struct OverlayTexture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;     // 4 per pixel, row 0 first (Unity's bottom row)
};

// OverlayGenerator.CreateTexture
OverlayTexture CreateOverlayTexture(const OverlayConfig& config, const OverlayRequest& request);

}  // namespace ksp::resources
