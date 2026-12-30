// WP-UE-71: OverlayGenerator.cs, the texture part (include/ksp/resources/resource_overlay.hpp).
#include "ksp/resources/resource_overlay.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/resources/planetary_resources.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::resources {
namespace {

float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Texture2D(ARGB32) with wrapMode Repeat
class Texture {
public:
    Texture(int w, int h) : out_{w, h, std::vector<uint8_t>(static_cast<size_t>(w) * static_cast<size_t>(h) * 4)} {}
    int width() const { return out_.width; }
    int height() const { return out_.height; }
    Color Get(int x, int y) const {
        const uint8_t* p = out_.rgba.data() + At(x, y);
        return {f32store(fx(p[0]) / 255.0), f32store(fx(p[1]) / 255.0), f32store(fx(p[2]) / 255.0), f32store(fx(p[3]) / 255.0)};
    }
    void Set(int x, int y, const Color& c) {
        uint8_t* p = out_.rgba.data() + At(x, y);
        const float v[4] = {c.r, c.g, c.b, c.a};
        for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(Clamp01(v[i]) * 255.0f + 0.5f);
    }
    OverlayTexture Take() { return std::move(out_); }

private:
    size_t At(int x, int y) const {
        x %= out_.width;
        if (x < 0) x += out_.width;
        y %= out_.height;
        if (y < 0) y += out_.height;
        return (static_cast<size_t>(y) * static_cast<size_t>(out_.width) + static_cast<size_t>(x)) * 4;
    }
    OverlayTexture out_;
};

// UnityEngine.Color.Lerp
Color Lerp(const Color& a, const Color& b, float t) {
    t = Clamp01(t);
    return {f32store(fx(a.r) + (fx(b.r) - fx(a.r)) * fx(t)), f32store(fx(a.g) + (fx(b.g) - fx(a.g)) * fx(t)),
            f32store(fx(a.b) + (fx(b.b) - fx(a.b)) * fx(t)), f32store(fx(a.a) + (fx(b.a) - fx(a.a)) * fx(t))};
}

Color Scaled(const Color& c, float k) { return {f32store(fx(c.r) * fx(k)), f32store(fx(c.g) * fx(k)), f32store(fx(c.b) * fx(k)), f32store(fx(c.a) * fx(k))}; }

struct Generator {
    const OverlayConfig& config;
    const OverlayRequest& request;
    KSPRandom rng;  // ResetRNG: new KSPRandom(seed) at the start of every texture
    float num = 0;  // the cutoff abundance of GetPoint

    // OverlayGenerator.cs:382
    float GetLerp(int lerpStep) {
        if (lerpStep == 0) return 0.5f;
        const float base = f32store(fx(static_cast<float>(lerpStep)) / 100.0);
        return f32store(fx(base) + fx(static_cast<float>(rng.Next(100 - lerpStep * 2))) / 100.0);
    }

    // OverlayGenerator.cs:491
    float GetPoint(float x, float y, bool bypassCache) {
        const double longitude = ResourceUtilities::Rad2Lon(fx(x));
        const double latitude = ResourceUtilities::Rad2Lat(fx(y));
        float low = request.minAbundance;
        low = f32store(fx(low) + fx(request.maxAbundance) * (fx(static_cast<float>(request.cutoff)) / 100.0));
        float abundance = request.abundance(latitude, longitude, bypassCache);
        if (abundance <= low) return 0.0f;
        const float range = f32store(fx(request.maxAbundance) - fx(low));
        abundance = f32store(fx(abundance) - fx(low));
        return f32store(fx(abundance) / fx(range));
    }

    // OverlayGenerator.cs:266
    Color GetColor(float point, const Color& startColor, const Color& endColor) const {
        Color result{0.0f, 0.0f, 0.0f, 0.0f};
        if (static_cast<double>(point) > 1E-09) {
            const float a = f32store((fx(config.HiOpacity) + fx(config.HiOpacity)) / 2.0);
            result = Lerp(startColor, endColor, point);
            if (request.mode == MapDisplayTypes::HeatMapBlue)
                result = {f32store(2.0 * fx(point)), 0.0f, f32store(2.0 * (1.0 - fx(point))), a};
            if (request.mode == MapDisplayTypes::HeatMapGreen)
                result = {f32store(2.0 * fx(point)), f32store(2.0 * (1.0 - fx(point))), 0.0f, a};
        }
        return result;
    }

    // OverlayGenerator.cs:317
    void Interpolate(Texture& tex, bool fuzzyEdges, int xOff, int yOff, int step, bool isEmpty = false, bool xOnly = false) {
        for (int i = yOff; i < tex.height() + yOff; i += 2 * step) {
            for (int j = xOff; j < tex.width() + xOff; j += 2 * step) {
                int left = j - step;
                if (left < 0) left += tex.width();
                int right = j + step;
                if (right >= tex.width()) right -= tex.width();
                int below = i - step;
                if (below < 0) below = 0;
                int above = i + step;
                if (above >= tex.height()) above = tex.height() - 1;
                const int lerpStep = fuzzyEdges ? step * 2 : 0;
                Color a = Lerp(tex.Get(j, below), tex.Get(j, above), GetLerp(lerpStep));
                Color b = Lerp(tex.Get(right, i), tex.Get(left, i), GetLerp(lerpStep));
                if (xOff == yOff) {
                    a = Lerp(tex.Get(left, below), tex.Get(right, above), GetLerp(lerpStep));
                    b = Lerp(tex.Get(right, below), tex.Get(left, above), GetLerp(lerpStep));
                }
                if (xOnly) a = b;
                Color mixed = Lerp(a, b, GetLerp(lerpStep));
                if (isEmpty) mixed = {0.0f, 0.0f, 0.0f, 0.0f};
                tex.Set(j, i, mixed);
            }
        }
    }

    // OverlayGenerator.cs:285
    void AverageLine(Texture& tex) const {
        for (int i = 0; i < tex.height(); ++i)
            for (int j = 0; j < tex.width(); ++j)
                if (i % 2 != 0) tex.Set(j, i, Scaled(tex.Get(j, i + 1), config.GridWeight));
    }

    // OverlayGenerator.cs:301
    void AverageDots(Texture& tex) const {
        for (int i = 0; i < tex.height(); ++i)
            for (int j = 0; j < tex.width(); ++j)
                if (i % 2 != 0 || j % 2 != 0) tex.Set(j, i, Scaled(tex.Get(j, i + 1), config.GridWeight));
    }
};

struct ScanPoint {
    float x, y;
};

// OverlayGenerator.cs:170
ScanPoint GenerateScanPoint(float lon, float lat) {
    float x = lon;
    float y = f32store(fx(lat) - 90.0);
    if (lon <= 180.0f)
        x = f32store(180.0 - fx(lon));
    else
        x = f32store((fx(lon) - 180.0) * -1.0);
    x = f32store(fx(x) - 90.0);
    if (x < -180.0f) x = f32store(fx(x) + 360.0);
    y = f32store(ResourceUtilities::Deg2Rad(ResourceUtilities::clampLat(fx(y))));
    x = f32store(ResourceUtilities::Deg2Rad(ResourceUtilities::clampLon(fx(x))));
    return {x, y};
}

}  // namespace

// OverlayGenerator.cs:192
OverlayTexture CreateOverlayTexture(const OverlayConfig& config, const OverlayRequest& request) {
    const int height = config.MapResolution;
    const int width = height * 2;
    const int spacing = static_cast<int>(dotnet::Math::Pow(2.0, config.InterpolationLevel));
    const float lonStep = f32store(360.0 / fx(static_cast<float>(width)));
    const float latStep = f32store(180.0 / fx(static_cast<float>(height)));
    // FetchOverlayColor (:514) and InvertColor (:524); Color == compares with a squared distance of 1e-10
    Color color = request.resourceColor;
    if (request.mode != MapDisplayTypes::Monochrome) {
        const Color d{color.r - 1.0f, color.g - 1.0f, color.b - 1.0f, color.a - 1.0f};
        if (d.r * d.r + d.g * d.g + d.b * d.b + d.a * d.a < 9.99999944e-11f)
            color = {1.0f, 0.0f, 1.0f, 1.0f};  // Color.magenta
        else
            color = {f32store(1.0 - fx(color.r)), f32store(1.0 - fx(color.g)), f32store(1.0 - fx(color.b)), color.a};
    }
    OverlayRequest scaled = request;
    if (static_cast<double>(std::fabs(f32store(fx(request.maxAbundance) - fx(request.minAbundance)))) < 1E-09) {
        scaled.maxAbundance = f32store(fx(request.maxAbundance) * fx(1.1f));
        scaled.minAbundance = f32store(fx(request.minAbundance) * fx(0.9f));
    }
    Generator gen{config, scaled, KSPRandom(request.seed)};
    Texture tex(width, height);
    Color startColor = Scaled(color, config.LoColor);
    startColor.a = config.LoOpacity;
    Color endColor = Scaled(color, config.HiColor);
    endColor.a = config.HiOpacity;
    for (int i = 0; i < height; ++i) {
        for (int j = 0; j < width; ++j) {
            Color pixel{0.0f, 0.0f, 0.0f, 0.0f};
            if (j % spacing == 0 && i % spacing == 0) {
                const ScanPoint p = GenerateScanPoint(f32store(fx(lonStep) * j), f32store(fx(latStep) * i));
                pixel = gen.GetColor(gen.GetPoint(p.x, p.y, false), startColor, endColor);
            }
            tex.Set(j, i, pixel);
        }
    }
    const ScanPoint pole = GenerateScanPoint(89.0f, 89.0f);
    const float point = gen.GetPoint(pole.x, pole.y, true);
    for (int k = 0; k < config.CapPixels; ++k) {
        for (int l = 0; l < width; ++l) {
            const Color c = gen.GetColor(point, startColor, endColor);
            tex.Set(l, k, c);
            tex.Set(l, height - k, c);
        }
    }
    for (int step = spacing / 2; step > 1; step /= 2) {
        gen.Interpolate(tex, true, step, step, step);
        gen.Interpolate(tex, true, 0, step, step);
        gen.Interpolate(tex, true, step, 0, step);
    }
    if (request.style == 1) {
        gen.Interpolate(tex, true, 1, 0, 1, false, true);
        gen.AverageLine(tex);
    }
    if (request.style == 2) gen.AverageDots(tex);
    if (request.style == 3) {
        gen.Interpolate(tex, true, 1, 1, 1);
        gen.Interpolate(tex, true, 0, 1, 1);
        gen.Interpolate(tex, true, 1, 0, 1);
    }
    return tex.Take();
}

}  // namespace ksp::resources
