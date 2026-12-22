// WP-UE-11c: see ksp/terrain/pqs_ocean.hpp.
#include "ksp/terrain/pqs_ocean.hpp"

#include <fstream>
#include <stdexcept>

#include "nlohmann/json.hpp"

#include "ksp/terrain/pqs_mods_quad.hpp"

namespace ksp::terrain {

std::unique_ptr<PQS> LoadOceanPQS(const std::string& bodyName, const std::string& extractionRoot) {
    if (extractionRoot.empty()) return nullptr;
    const std::string path = extractionRoot + "/pqs/ocean_spheres.json";
    std::ifstream in(path, std::ios::binary);
    if (!in) return nullptr;
    try {
        const nlohmann::json doc = nlohmann::json::parse(in);
        if (doc.at("schema").get<std::string>() != "ksp-ue5-ocean/1") throw std::runtime_error("unknown schema");
        const auto it = doc.at("oceans").find(bodyName);
        if (it == doc.at("oceans").end()) return nullptr;
        const nlohmann::json& f = it->at("pqs");
        auto pqs = std::make_unique<PQS>();
        pqs->name = it->at("gameObject").get<std::string>();
        pqs->radius = f.at("radius").get<double>();
        pqs->seed = f.at("seed").get<int>();
        pqs->frameTimeDelta = f.at("frameTimeDelta").get<float>();
        pqs->maxFrameTime = f.at("maxFrameTime").get<float>();
        pqs->minLevel = f.at("minLevel").get<int>();
        pqs->maxLevel = f.at("maxLevel").get<int>();
        pqs->maxQuadLenghtsPerFrame = f.at("maxQuadLenghtsPerFrame").get<float>();
        pqs->subdivisionThreshold = f.at("subdivisionThreshold").get<double>();
        pqs->collapseSeaLevelValue = f.at("collapseSeaLevelValue").get<double>();
        pqs->collapseAltitudeValue = f.at("collapseAltitudeValue").get<double>();
        pqs->collapseAltitudeMax = f.at("collapseAltitudeMax").get<double>();
        pqs->visRadSeaLevelValue = f.at("visRadSeaLevelValue").get<double>();
        pqs->visRadAltitudeValue = f.at("visRadAltitudeValue").get<double>();
        pqs->visRadAltitudeMax = f.at("visRadAltitudeMax").get<double>();
        pqs->detailSeaLevelQuads = f.at("detailSeaLevelQuads").get<double>();
        pqs->detailAltitudeQuads = f.at("detailAltitudeQuads").get<double>();
        pqs->detailAltitudeMax = f.at("detailAltitudeMax").get<double>();
        pqs->minDetailDistance = f.at("minDetailDistance").get<double>();
        pqs->maxDetailDistance = f.at("maxDetailDistance").get<double>();
        pqs->surfaceRelativeQuads = f.at("surfaceRelativeQuads").get<int>() != 0;
        pqs->buildTangents = f.at("buildTangents").get<int>() != 0;
        pqs->isFakeBuild = f.at("isFakeBuild").get<int>() != 0;
        pqs->lodSettingsFromPrefab = true;
        auto uv = std::make_unique<PQSMod_UVPlanetRelativePosition>();
        uv->order = 100;
        pqs->childMods.push_back(std::move(uv));
        return pqs;
    } catch (const std::exception& e) {
        throw std::runtime_error(path + ": " + e.what());
    }
}

}  // namespace ksp::terrain
