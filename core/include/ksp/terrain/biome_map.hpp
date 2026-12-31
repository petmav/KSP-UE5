// WP-FIX-30: the pixels of a body's biome map (CBAttributeMapSO._data) and CBAttributeMapSO.GetAtt over them.
//
// KSP keeps 3 bytes per pixel (kerbin: 24 MB, all 15 bodies: 160 MB). The maps have 3 to 17 colours in long runs, so core keeps them as
// runs per row: 3 bytes per run plus 4 bytes per row (Kerbin 0.4 MB, all 15 bodies 2.9 MB). A look-up reads at most 4 pixels, each a binary
// search in one row (at most 12 steps). A body's file is read when the body is first asked.
//
// Files: <directory>/<asset name>.kspbiome, written by ue5/Tools/extract_biome_maps.py from the user's game
// (KSP_x64_Data/sharedassets9.assets; the PathIDs are in ksp/celestial's catalog and in <directory>/manifest.json). The repository holds a
// copy in core/testdata/biomes for the tests.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ksp/unity/color.hpp"

namespace ksp {

// The raster of one MapSO of depth RGB, row 0 first.
class BiomeRaster {
public:
    // Reads <path>; nullptr when there is no such file or it is not a whole, well-formed one.
    static std::unique_ptr<BiomeRaster> Load(const std::string& path);

    int Width() const { return width_; }
    int Height() const { return height_; }
    int Colours() const { return static_cast<int>(palette_.size()); }
    size_t MemoryBytes() const;

    // MapSO.cs:601 GetPixelColor(int, int) of an RGB map: the pixel at byte index x * 3 + y * rowWidth (x == width reads the next row, as the
    // array does; outside the array: std::out_of_range).
    Color PixelColor(int x, int y) const;
    // The whole _data again (RGB, row 0 first): the debug window's biome overlay (CBAttributeMapSO.CompileToTexture) and the tests.
    std::vector<uint8_t> Decode() const;

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<std::array<uint8_t, 3>> palette_;
    std::vector<uint32_t> rowStart_;  // height + 1
    std::vector<uint16_t> runStart_;  // first x of the run
    std::vector<uint8_t> runColour_;
};

// Where the rasters come from: the first of the directories that has <name>.kspbiome. Loaded maps are kept until the directories change.
// Thread-safe.
namespace biome_maps {
void SetDirectories(std::vector<std::string> directories);
const BiomeRaster* Find(const std::string& assetName);
}  // namespace biome_maps

}  // namespace ksp
