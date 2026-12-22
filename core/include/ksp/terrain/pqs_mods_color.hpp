// WP-UE-11: the PQS mods that only write vertex colour (rows of data/terrain/pqs_prefab.json), and Gradient.Evaluate for
// PQSMod_VoronoiCraters. The colour statements of the mods that also change height (VoronoiCraters, VertexPlanet,
// MapDecal, MapDecalTangent, LandControl) are members of those classes (pqs_mods.hpp).
#pragma once

#include <string>
#include <vector>

#include "ksp/physics/physics_globals.hpp"
#include "ksp/terrain/pqs_mods.hpp"
#include "ksp/unity/color.hpp"
#include "ksp/util/simplex.hpp"

namespace ksp {

// UnityEngine.Gradient.Evaluate (native Unity code, no C# source; NOT verified against the game): Blend mode, colour and
// alpha keys interpolated separately in float32 over the 16-bit key times / 65535; constant outside the first and last key.
Color GradientEvaluate(const Gradient& g, float time);
void VisitGradient(const SerializedFieldVisitor& v, const std::string& path, const Gradient& g);

// PQSMod_VertexColorMap.cs
class PQSMod_VertexColorMap : public PQSMod {
public:
    std::string vertexColorMapKey;
    MapSORef vertexColorMap;  // null when the map is not extracted: the colour is left as it is (C# would throw)
    void OnSetup() override;
    void OnVertexBuild(PQSVertexBuildData& data) override;
    void VisitSerialized(const SerializedFieldVisitor& v) const override;
};

// PQSMod_VertexColorMapBlend.cs
class PQSMod_VertexColorMapBlend : public PQSMod {
public:
    std::string vertexColorMapKey;
    MapSORef vertexColorMap;  // as above
    float blend = 1.0f;
    void OnSetup() override;
    void OnVertexBuild(PQSVertexBuildData& data) override;
    void VisitSerialized(const SerializedFieldVisitor& v) const override;
};

// PQSMod_HeightColorMap.cs
class PQSMod_HeightColorMap : public PQSMod {
public:
    struct LandClass {
        std::string name;
        double altStart = 0.0, altEnd = 0.0;
        Color color;
        bool lerpToNext = false;
    };
    std::vector<LandClass> landClasses;
    float blend = 1.0f;
    int lcCount = 0;
    const LandClass* lcSelected = nullptr;
    int lcSelectedIndex = 0;
    double vHeight = 0.0;
    void OnSetup() override;
    void OnVertexBuild(PQSVertexBuildData& data) override;
    void SelectLandClassByHeight(double height);
    void VisitSerialized(const SerializedFieldVisitor& v) const override;
};

// PQSMod_VertexSimplexNoiseColor.cs
class PQSMod_VertexSimplexNoiseColor : public PQSMod {
public:
    int seed = 0;
    float blend = 1.0f;
    Color colorStart, colorEnd;
    double octaves = 3.0, persistence = 0.5, frequency = 1.0;
    std::shared_ptr<Simplex> simplex;
    void OnSetup() override;
    void OnVertexBuild(PQSVertexBuildData& data) override;
    void VisitSerialized(const SerializedFieldVisitor& v) const override;
};

}  // namespace ksp
