// WP-UE-11: the vertex colours of the stock PQS mods against tools/wpue11b/colour_reference.py (independent Python from the
// C#; tests/data/wpue11b_reference.json). Per body the colour writers of the evaluated stack run in order on the same vertex
// inputs, one vertex after another with vbData persisting, as BuildQuad does. 0 ULP.
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "ksp/terrain/pqs_mods.hpp"
#include "ksp/terrain/pqs_mods_color.hpp"
#include "ksp/terrain/pqs_prefab.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/simplex.hpp"

using namespace ksp;

namespace {

const std::string kTerrainData = std::string(KSPCORE_DATA_DIR) + "/terrain";

struct Restore {  // every Simplex(seed) reseeds UnityEngine.Random and rewrites the static permutation table
    std::array<int, 256> simplexP = Simplex::StaticPermutation();
    UnityRandom::State random = UnityRandom::Global().state();
    ~Restore() {
        Simplex::StaticPermutation() = simplexP;
        UnityRandom::Global().SetState(random);
    }
};

double D(const nlohmann::json& j) {
    const uint64_t u = std::stoull(j.get<std::string>(), nullptr, 16);
    double d;
    std::memcpy(&d, &u, 8);
    return d;
}
float F(const std::string& s) {
    const uint32_t u = static_cast<uint32_t>(std::stoul(s, nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
std::string Hex(const Color& c) {
    std::string out;
    for (const float v : {c.r, c.g, c.b, c.a}) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        char buf[16];
        std::snprintf(buf, sizeof buf, "%08x", u);
        out += buf;
    }
    return out;
}

bool Writes(const PQSMod& m) {
    for (const char* c : {"PQSLandControl", "PQSMod_VertexColorMap", "PQSMod_VertexColorMapBlend", "PQSMod_HeightColorMap",
                          "PQSMod_VertexSimplexNoiseColor", "PQSMod_VoronoiCraters", "PQSMod_VertexPlanet", "PQSMod_MapDecal",
                          "PQSMod_MapDecalTangent", "PQSMod_AltitudeAlpha"})
        if (m.className == c) return true;
    return false;
}

}  // namespace

namespace {

// the writers of every body in `cases` on `maps`, 0 ULP
void CheckBodies(const nlohmann::json& cases, terrain::MapLibrary& maps, size_t wantBodies) {
    size_t bodies = 0, vertices = 0, colours = 0;
    std::map<std::string, size_t> perClass;
    for (const auto& b : cases) {
        const std::string name = b.at("body").get<std::string>();
        INFO(name);
        auto pqs = terrain::CreateStockPQS(name, maps);
        pqs->SetupForHeight();
        pqs->radiusMin = D(b.at("radiusMin"));
        pqs->radiusDelta = D(b.at("radiusDelta"));
        std::map<const PQSMod*, int> index;
        for (size_t i = 0; i < pqs->childMods.size(); i++) index[pqs->childMods[i].get()] = static_cast<int>(i);
        // the writers, in evaluated order, as the reference lists them
        std::vector<std::pair<int, std::string>> expected, actual;
        for (const auto& w : b.at("writers")) expected.emplace_back(w[0].get<int>(), w[1].get<std::string>());
        const auto writes = [&](PQSMod& m) {
            if (auto* lc = dynamic_cast<PQSLandControl*>(&m)) return lc->createColors;
            if (auto* d = dynamic_cast<PQSMod_MapDecalBase*>(&m)) return d->colorMap != nullptr;
            return Writes(m);
        };
        for (PQSMod* m : pqs->mods)
            if (Writes(*m) && writes(*m)) actual.emplace_back(index.at(m), m->className);
        REQUIRE(actual == expected);

        PQSVertexBuildData data;  // persists from vertex to vertex
        size_t bad = 0;
        std::string first;
        for (const auto& row : b.at("vertices")) {
            data.directionFromCenter = Vector3d(D(row.at("dir")[0]), D(row.at("dir")[1]), D(row.at("dir")[2]));
            data.u = D(row.at("u"));
            data.v = D(row.at("v"));
            pqs->sx = data.u;
            pqs->sy = data.v;
            data.vertHeight = D(row.at("h"));
            data.allowScatter = false;
            std::map<int, std::array<double, 3>> decal;
            for (const auto& d : row.at("decal"))
                decal[d[0].get<int>()] = {static_cast<double>(d[1].get<int>()), static_cast<double>(F(d[2].get<std::string>())),
                                          static_cast<double>(F(d[3].get<std::string>()))};
            for (PQSMod* m : pqs->mods) {
                if (dynamic_cast<PQSLandControl*>(m) != nullptr) {
                    m->OnVertexBuildHeight(data);
                } else if (dynamic_cast<PQSMod_VoronoiCraters*>(m) != nullptr) {
                    const double h = data.vertHeight;  // only the r it leaves for the colour is under test
                    m->OnVertexBuildHeight(data);
                    data.vertHeight = h;
                } else if (auto* vp = dynamic_cast<PQSMod_VertexPlanet*>(m)) {
                    vp->continentialHeightPreSmooth = D(row.at("pre"));
                } else if (dynamic_cast<PQSMod_MapDecalBase*>(m) != nullptr) {
                    const double* p = decal.at(index.at(m)).data();
                    m->LoadBuildState(p);
                }
            }
            if (data.vertHeight != D(row.at("heightOut"))) {
                if (first.empty()) first = "height after the land control, vertex " + std::to_string(vertices);
                bad++;
            }
            size_t step = 0;
            for (PQSMod* m : pqs->mods) {
                if (!Writes(*m)) continue;
                const std::string before = Hex(data.vertColor);
                m->OnVertexBuild(data);
                if (!writes(*m)) {
                    CHECK(Hex(data.vertColor) == before);
                    continue;
                }
                const std::string want = row.at("colors")[step++].get<std::string>();
                colours++;
                perClass[m->className]++;
                if (Hex(data.vertColor) != want) {
                    if (first.empty()) first = m->className + " vertex " + std::to_string(vertices) + ": " + Hex(data.vertColor) + " != " + want;
                    bad++;
                }
            }
            CHECK(step == row.at("colors").size());
            vertices++;
        }
        INFO(first);
        CHECK(bad == 0);
        bodies++;
    }
    CHECK(bodies == wantBodies);
    for (const auto& [cls, n] : perClass) MESSAGE(cls << ": " << n << " colours");
    MESSAGE(bodies << " bodies, " << vertices << " vertices, " << colours << " colours compared");
}

nlohmann::json Reference() {
    return nlohmann::json::parse(std::ifstream(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue11b_reference.json"));
}

}  // namespace

TEST_CASE("WP-UE-11 PQS vertex colours: every stock body against the independent reference, 0 ULP") {
    Restore restore;
    const nlohmann::json root = Reference();
    // the reference's stand-in colour maps (bytes of extracted height maps), added over whatever MapLibrary has for the key
    terrain::MapLibrary maps(kTerrainData);
    for (const auto& [key, s] : root.at("standIns").items()) {
        const auto source = maps.Get(s.at("source").get<std::string>());
        const int w = s.at("width").get<int>(), h = s.at("height").get<int>(), bpp = s.at("bpp").get<int>();
        std::vector<uint8_t> bytes(source->Data().begin(), source->Data().begin() + static_cast<std::ptrdiff_t>(w) * h * bpp);
        maps.Add(key, std::make_shared<const MapSO>(MapSO::FromSerialized(key, w, h, bpp, w * bpp, std::move(bytes))));
    }
    CheckBodies(root.at("bodies"), maps, 15);
}

TEST_CASE("WP-UE-11 PQS vertex colours: the seven bodies with colour maps on the game's maps, 0 ULP") {
    Restore restore;
    terrain::MapLibrary maps(kTerrainData);
    CheckBodies(Reference().at("realMapBodies"), maps, 7);
}
