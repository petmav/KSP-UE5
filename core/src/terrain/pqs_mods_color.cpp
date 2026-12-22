// WP-UE-11: PQSMod_VertexColorMap, VertexColorMapBlend, HeightColorMap, VertexSimplexNoiseColor. Managed C#: Mono float rule.
#include "ksp/terrain/pqs_mods_color.hpp"

#include <algorithm>

#include "ksp/dotnet/mono_float.hpp"

namespace ksp {

namespace {
using V = SerializedValue;

void VisitBase(const PQSMod& m, const SerializedFieldVisitor& v) { m.PQSMod::VisitSerialized(v); }

V MapKey(const std::string& key) {
    V s;
    s.kind = V::Kind::Map;
    s.text = key;
    return s;
}
}  // namespace

// native Unity code (per-operation float32, not the Mono rule)
Color GradientEvaluate(const Gradient& g, float time) {
    const float t = std::min(std::max(time, 0.0f), 1.0f);
    // index and fraction of the segment that holds t
    const auto find = [t](const uint16_t* times, int count, int& a, int& b) {
        for (b = 0; b < count; b++)
            if (t <= static_cast<float>(times[b]) / 65535.0f) break;
        if (b == 0) {
            a = 0;
            return 0.0f;
        }
        if (b == count) {
            a = b = count - 1;
            return 0.0f;
        }
        a = b - 1;
        const float t0 = static_cast<float>(times[a]) / 65535.0f;
        const float t1 = static_cast<float>(times[b]) / 65535.0f;
        return (t - t0) / (t1 - t0);
    };
    int a = 0, b = 0;
    float f = find(g.ctime, g.numColorKeys, a, b);
    Color out;
    out.r = g.key[a].r + (g.key[b].r - g.key[a].r) * f;
    out.g = g.key[a].g + (g.key[b].g - g.key[a].g) * f;
    out.b = g.key[a].b + (g.key[b].b - g.key[a].b) * f;
    f = find(g.atime, g.numAlphaKeys, a, b);
    out.a = g.key[a].a + (g.key[b].a - g.key[a].a) * f;
    return out;
}

void VisitGradient(const SerializedFieldVisitor& v, const std::string& path, const Gradient& g) {
    for (int i = 0; i < 8; i++) {
        const std::string n = std::to_string(i);
        v(path + ".key" + n, V::Of(g.key[i]));
        v(path + ".ctime" + n, V::Of(static_cast<int>(g.ctime[i])));
        v(path + ".atime" + n, V::Of(static_cast<int>(g.atime[i])));
    }
    v(path + ".m_Mode", V::Of(static_cast<int>(g.mode)));
    v(path + ".m_NumColorKeys", V::Of(static_cast<int>(g.numColorKeys)));
    v(path + ".m_NumAlphaKeys", V::Of(static_cast<int>(g.numAlphaKeys)));
}

// PQSMod_VertexColorMap.cs:8
void PQSMod_VertexColorMap::OnSetup() { requirements = PQS::MeshColorChannel; }

// PQSMod_VertexColorMap.cs:13
void PQSMod_VertexColorMap::OnVertexBuild(PQSVertexBuildData& data) {
    if (vertexColorMap != nullptr) data.vertColor = vertexColorMap->GetPixelColor(data.u, data.v);
}

void PQSMod_VertexColorMap::VisitSerialized(const SerializedFieldVisitor& v) const {
    VisitBase(*this, v);
    v("vertexColorMap", MapKey(vertexColorMapKey));
}

// PQSMod_VertexColorMapBlend.cs:15
void PQSMod_VertexColorMapBlend::OnSetup() { requirements = PQS::MeshColorChannel; }

// PQSMod_VertexColorMapBlend.cs:20
void PQSMod_VertexColorMapBlend::OnVertexBuild(PQSVertexBuildData& data) {
    if (vertexColorMap != nullptr) data.vertColor = Color::Lerp(data.vertColor, vertexColorMap->GetPixelColor(data.u, data.v), blend);
}

void PQSMod_VertexColorMapBlend::VisitSerialized(const SerializedFieldVisitor& v) const {
    VisitBase(*this, v);
    v("vertexColorMap", MapKey(vertexColorMapKey));
    v("blend", V::Of(blend));
}

// PQSMod_HeightColorMap.cs:61
void PQSMod_HeightColorMap::OnSetup() {
    requirements = PQS::MeshColorChannel;
    lcCount = static_cast<int>(landClasses.size());
}

// PQSMod_HeightColorMap.cs:67
void PQSMod_HeightColorMap::OnVertexBuild(PQSVertexBuildData& data) {
    vHeight = (data.vertHeight - sphere->radiusMin) / sphere->radiusDelta;
    SelectLandClassByHeight(vHeight);
    if (lcSelected->lerpToNext) {
        const Color& next = landClasses.at(static_cast<size_t>(lcSelectedIndex) + 1).color;
        const float t = static_cast<float>((vHeight - lcSelected->altStart) / (lcSelected->altEnd - lcSelected->altStart));
        data.vertColor = Color::Lerp(data.vertColor, Color::Lerp(lcSelected->color, next, t), blend);
    } else {
        data.vertColor = Color::Lerp(data.vertColor, lcSelected->color, blend);
    }
}

// PQSMod_HeightColorMap.cs:81 (none matches: the last class)
void PQSMod_HeightColorMap::SelectLandClassByHeight(double height) {
    for (int i = 0; i < lcCount; i++) {
        const LandClass& lc = landClasses[static_cast<size_t>(i)];
        if (height >= lc.altStart && !(height > lc.altEnd)) {
            lcSelected = &lc;
            lcSelectedIndex = i;
            return;
        }
    }
    lcSelectedIndex = lcCount - 1;
    lcSelected = &landClasses.at(static_cast<size_t>(lcSelectedIndex));
}

void PQSMod_HeightColorMap::VisitSerialized(const SerializedFieldVisitor& v) const {
    VisitBase(*this, v);
    for (size_t i = 0; i < landClasses.size(); i++) {
        const std::string p = "landClasses[" + std::to_string(i) + "].";
        const LandClass& lc = landClasses[i];
        v(p + "name", V::Of(lc.name));
        v(p + "altStart", V::Of(lc.altStart));
        v(p + "altEnd", V::Of(lc.altEnd));
        v(p + "color", V::Of(lc.color));
        v(p + "lerpToNext", V::Of(lc.lerpToNext));
    }
    v("blend", V::Of(blend));
    v("lcCount", V::Of(lcCount));
}

// PQSMod_VertexSimplexNoiseColor.cs:34
void PQSMod_VertexSimplexNoiseColor::OnSetup() {
    requirements = PQS::MeshColorChannel;
    simplex = std::make_shared<Simplex>(seed, octaves, persistence, frequency);
}

// PQSMod_VertexSimplexNoiseColor.cs:40
void PQSMod_VertexSimplexNoiseColor::OnVertexBuild(PQSVertexBuildData& data) {
    const float n = static_cast<float>(
        (simplex->noise(data.directionFromCenter.x, data.directionFromCenter.y, data.directionFromCenter.z) + 1.0) / 2.0);
    data.vertColor = Color::Lerp(data.vertColor, Color::Lerp(colorStart, colorEnd, n), blend);
}

void PQSMod_VertexSimplexNoiseColor::VisitSerialized(const SerializedFieldVisitor& v) const {
    VisitBase(*this, v);
    v("seed", V::Of(seed));
    v("blend", V::Of(blend));
    v("colorStart", V::Of(colorStart));
    v("colorEnd", V::Of(colorEnd));
    v("octaves", V::Of(octaves));
    v("persistence", V::Of(persistence));
    v("frequency", V::Of(frequency));
}

}  // namespace ksp
