// WP-FIX-30: CBAttributeMapSO.GetPixelColor / GetAtt (Assembly-CSharp/CBAttributeMapSO.cs) over a run-length raster. Managed float code
// follows the Mono rule (ksp/dotnet/mono_float.hpp).
#include "ksp/terrain/biome_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/terrain/map_so.hpp"

namespace ksp {

// ---------------------------------------------------------------------------------------------------------------------
// the file

std::unique_ptr<BiomeRaster> BiomeRaster::Load(const std::string& path) {
    std::ifstream f(dotnet::PathFromUtf8(path), std::ios::binary);
    if (!f) return nullptr;
    const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t pos = 8;
    const auto have = [&](size_t n) { return n <= b.size() - pos; };
    const auto u8 = [&] { return b[pos++]; };
    const auto u16 = [&] {
        const uint32_t lo = u8();
        return lo | (static_cast<uint32_t>(u8()) << 8);
    };
    const auto u32 = [&] {
        const uint32_t lo = u16();
        return lo | (u16() << 16);
    };
    if (b.size() < 20 || std::memcmp(b.data(), "KSPBIOM1", 8) != 0) return nullptr;
    const uint32_t width = u32(), height = u32(), colours = u32();
    if (width == 0 || width > 0xFFFF || height == 0 || height > 0xFFFF || colours == 0 || colours > 256 || !have(colours * 3)) return nullptr;
    auto r = std::make_unique<BiomeRaster>();
    r->width_ = static_cast<int>(width);
    r->height_ = static_cast<int>(height);
    r->palette_.resize(colours);
    for (auto& c : r->palette_) c = {u8(), u8(), u8()};
    r->rowStart_.reserve(height + 1);
    for (uint32_t y = 0; y < height; y++) {
        r->rowStart_.push_back(static_cast<uint32_t>(r->runStart_.size()));
        if (!have(2)) return nullptr;
        const uint32_t runs = u16();
        if (!have(static_cast<size_t>(runs) * 3)) return nullptr;
        uint32_t x = 0;
        for (uint32_t i = 0; i < runs; i++) {
            const uint8_t colour = u8();
            const uint32_t length = u16();
            if (colour >= colours || length == 0 || length > width - x) return nullptr;
            r->runStart_.push_back(static_cast<uint16_t>(x));
            r->runColour_.push_back(colour);
            x += length;
        }
        if (x != width) return nullptr;
    }
    r->rowStart_.push_back(static_cast<uint32_t>(r->runStart_.size()));
    r->runStart_.shrink_to_fit();
    r->runColour_.shrink_to_fit();
    return r;
}

size_t BiomeRaster::MemoryBytes() const {
    return palette_.size() * 3 + rowStart_.size() * 4 + runStart_.size() * 2 + runColour_.size();
}

Color BiomeRaster::PixelColor(int x, int y) const {
    const int64_t pixel = static_cast<int64_t>(x) + static_cast<int64_t>(y) * width_;
    if (pixel < 0 || pixel >= static_cast<int64_t>(width_) * height_) throw std::out_of_range("Index was outside the bounds of the array.");
    const int row = static_cast<int>(pixel / width_);
    const uint16_t column = static_cast<uint16_t>(pixel % width_);
    const auto first = runStart_.begin() + rowStart_[static_cast<size_t>(row)];
    const auto last = runStart_.begin() + rowStart_[static_cast<size_t>(row) + 1];
    const size_t run = static_cast<size_t>(std::upper_bound(first, last, column) - runStart_.begin()) - 1;
    const std::array<uint8_t, 3>& c = palette_[runColour_[run]];
    // new Color(Byte2Float * (float)(int)_data[index], ..., 1f)
    const auto f = [](uint8_t v) { return f32store(fx(MapSO::Byte2Float) * static_cast<double>(v)); };
    return Color(f(c[0]), f(c[1]), f(c[2]), 1.0f);
}

std::vector<uint8_t> BiomeRaster::Decode() const {
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 3);
    for (int y = 0; y < height_; y++) {
        for (uint32_t i = rowStart_[static_cast<size_t>(y)]; i < rowStart_[static_cast<size_t>(y) + 1]; i++) {
            const uint32_t end = i + 1 < rowStart_[static_cast<size_t>(y) + 1] ? runStart_[i + 1] : static_cast<uint32_t>(width_);
            const std::array<uint8_t, 3>& c = palette_[runColour_[i]];
            for (uint32_t x = runStart_[i]; x < end; x++) out.insert(out.end(), c.begin(), c.end());
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// the loaded maps

namespace biome_maps {
namespace {
struct Library {
    std::mutex mutex;
    std::vector<std::string> directories;
    std::map<std::string, std::unique_ptr<BiomeRaster>> maps;  // nullptr: no directory has it
};
Library& Get() {
    static Library library;
    return library;
}
}  // namespace

void SetDirectories(std::vector<std::string> directories) {
    Library& l = Get();
    const std::lock_guard<std::mutex> lock(l.mutex);
    if (directories == l.directories) return;
    l.directories = std::move(directories);
    l.maps.clear();
}

const BiomeRaster* Find(const std::string& assetName) {
    Library& l = Get();
    const std::lock_guard<std::mutex> lock(l.mutex);
    auto it = l.maps.find(assetName);
    if (it == l.maps.end()) {
        std::unique_ptr<BiomeRaster> raster;
        for (const std::string& directory : l.directories) {
            raster = BiomeRaster::Load(directory + "/" + assetName + ".kspbiome");
            if (raster) break;
        }
        it = l.maps.emplace(assetName, std::move(raster)).first;
    }
    return it->second.get();
}
}  // namespace biome_maps

// ---------------------------------------------------------------------------------------------------------------------
// CBAttributeMapSO

// CBAttributeMapSO.cs:54
void CBAttributeMapSO::FormatLocalizationTags() {
    for (size_t num = Attributes.size(); num-- > 0;) Attributes[num].displayname = KSP::Localization::Localizer::Format(Attributes[num].localizationTag);
}

namespace {

// The override of GetPixelColor (CBAttributeMapSO.cs:63; notNear is a field of the attributes in C#; GetAtt is its only reader and every call writes all of them, so it is a
// local here and the look-up stays thread-safe)
Color PixelColorAt(const CBAttributeMapSO& m, const BiomeRaster& raster, double x, double y, uint8_t* notNear) {
    const MapSO::BilinearCoords c = MapSO::BilinearCoordsOf(x, y, raster.Width(), raster.Height());
    const Color nearColors[4] = {raster.PixelColor(c.minX, c.minY), raster.PixelColor(c.maxX, c.minY), raster.PixelColor(c.minX, c.maxY),
                                 raster.PixelColor(c.maxX, c.maxY)};
    bool flag = true;
    for (size_t num = m.Attributes.size(); num-- > 0;) {
        const Color& mapColor = m.Attributes[num].mapColor;
        if (!(CBAttributeMapSO::RGBColorSqrMag(mapColor, nearColors[0]) < m.neighborColorThresh) &&
            !(CBAttributeMapSO::RGBColorSqrMag(mapColor, nearColors[1]) < m.neighborColorThresh) &&
            !(CBAttributeMapSO::RGBColorSqrMag(mapColor, nearColors[2]) < m.neighborColorThresh) &&
            CBAttributeMapSO::RGBColorSqrMag(mapColor, nearColors[3]) >= m.neighborColorThresh) {
            notNear[num] = 1;
            continue;
        }
        notNear[num] = 0;
        flag = false;
    }
    const Color lerpColor = Color::Lerp(Color::Lerp(nearColors[0], nearColors[1], c.midX), Color::Lerp(nearColors[2], nearColors[3], c.midX), c.midY);
    if (flag) {
        std::fill_n(notNear, m.Attributes.size(), uint8_t{0});
        return lerpColor;
    }
    Color result = nearColors[0];
    float num3 = std::numeric_limits<float>::max();
    for (int i = 0; i < 3; i++) {  // sic: the fourth neighbour is not a candidate
        const Color color = nearColors[i];
        const float dr = f32store(fx(color.r) - fx(lerpColor.r));
        const float dg = f32store(fx(color.g) - fx(lerpColor.g));
        const float db = f32store(fx(color.b) - fx(lerpColor.b));
        const float da = f32store(fx(color.a) - fx(lerpColor.a));
        const float sqrMagnitude = f32store(fx(dr) * fx(dr) + fx(dg) * fx(dg) + fx(db) * fx(db) + fx(da) * fx(da));
        if (sqrMagnitude < num3) {
            num3 = sqrMagnitude;
            result = color;
        }
    }
    return result;
}

// UnityEngine.Color ==: Vector4 ==, whose squared difference must be below kEpsilon * kEpsilon
bool UnityColorEquals(const Color& a, const Color& b) {
    const float dr = f32store(fx(a.r) - fx(b.r));
    const float dg = f32store(fx(a.g) - fx(b.g));
    const float db = f32store(fx(a.b) - fx(b.b));
    const float da = f32store(fx(a.a) - fx(b.a));
    return f32store(fx(dr) * fx(dr) + fx(dg) * fx(dg) + fx(db) * fx(db) + fx(da) * fx(da)) < 9.99999944e-11f;
}

}  // namespace

// CBAttributeMapSO.cs:109
const CBAttributeMapSO::MapAttribute* CBAttributeMapSO::GetAtt(double lat, double lon) const {
    const BiomeRaster* raster = biome_maps::Find(origin.name);
    if (raster == nullptr || Attributes.empty() || raster->Width() != width || raster->Height() != height) return nullptr;
    constexpr double kPi = 3.141592653589793;
    lon -= kPi / 2.0;
    lon = UtilMath::WrapAround(lon, 0.0, kPi * 2.0);
    const double y = lat * (1.0 / kPi) + 0.5;
    const double x = 1.0 - lon * (1.0 / (2.0 * kPi));
    // (int)Math.Floor of a NaN is int.MinValue in .NET and the array read throws
    if (!std::isfinite(x) || !std::isfinite(y)) throw std::out_of_range("Index was outside the bounds of the array.");
    // (the stock maps have at most 17 attributes: no allocation per look-up)
    uint8_t stack[32] = {};
    std::vector<uint8_t> heap(Attributes.size() > 32 ? Attributes.size() : 0);
    uint8_t* notNear = heap.empty() ? stack : heap.data();
    const Color pixelColor = PixelColorAt(*this, *raster, x, y, notNear);
    const MapAttribute* result = &Attributes[0];
    if (exactSearch) {
        for (size_t i = 0; i < Attributes.size(); i++) {
            if (!notNear[i] && UnityColorEquals(pixelColor, Attributes[i].mapColor)) {
                result = &Attributes[i];
                break;
            }
        }
    } else {
        float num2 = std::numeric_limits<float>::max();
        for (size_t j = 0; j < Attributes.size(); j++) {
            if (!notNear[j]) {
                const float num4 = RGBColorSqrMag(pixelColor, Attributes[j].mapColor);
                if (num4 < num2 && (nonExactThreshold == -1.0f || num4 < nonExactThreshold)) {
                    result = &Attributes[j];
                    num2 = num4;
                }
            }
        }
    }
    return result;
}

}  // namespace ksp
