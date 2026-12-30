// WP-UE-11c: see ksp/terrain/pqs_ocean.hpp.
#include "ksp/terrain/pqs_ocean.hpp"

#include <fstream>
#include <stdexcept>

#include "nlohmann/json.hpp"

#include "ksp/celestial/celestial_system.hpp"
#include "ksp/terrain/pqs_mods_quad.hpp"
#include "ksp/terrain/pqs_prefab.hpp"

namespace ksp::terrain {

namespace {

// The key in MapLibrary of the map a PQSMod_RemoveQuadMap of this body reads: the prefab's reference, kept with the body's assets
// (tools/extract_body_assets.py), unless the file names one itself.
std::string RemoveQuadMapKey(const std::string& bodyName, const std::string& gameObject, const nlohmann::json& mod) {
    if (mod.contains("map")) return mod.at("map").get<std::string>();
    const std::string role = "pqs:" + bodyName + "/" + gameObject + ":PQSMod_RemoveQuadMap.map";
    for (const CelestialBodyPrefab& b : KerbolSystemPrefab().bodies)
        for (const GameAssetRef& a : b.body.assets)
            if (a.role == role) return a.name + "." + std::to_string(a.pathID);
    throw std::runtime_error("no map is known for " + role);
}

}  // namespace

std::unique_ptr<PQS> LoadOceanPQS(const std::string& bodyName, const std::string& extractionRoot, MapLibrary& maps) {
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
        if (const auto mods = it->find("mods"); mods != it->end())
            for (const nlohmann::json& m : *mods) {
                if (m.at("class").get<std::string>() != "PQSMod_RemoveQuadMap") continue;
                const nlohmann::json& v = m.at("fields");
                if (v.at("modEnabled").get<int>() == 0) continue;  // PQS.SetupMods drops it: Kerbin's
                auto remove = std::make_unique<PQSMod_RemoveQuadMap>();
                remove->className = "PQSMod_RemoveQuadMap";
                remove->gameObjectPath = m.at("gameObject").get<std::string>();
                remove->order = v.at("order").get<int>();
                remove->mapDeformity = v.at("mapDeformity").get<float>();
                remove->minHeight = v.at("minHeight").get<float>();
                remove->maxHeight = v.at("maxHeight").get<float>();
                remove->map = maps.Get(RemoveQuadMapKey(bodyName, remove->gameObjectPath, m));
                pqs->childMods.push_back(std::move(remove));
            }
        return pqs;
    } catch (const std::exception& e) {
        throw std::runtime_error(path + ": " + e.what());
    }
}

}  // namespace ksp::terrain
