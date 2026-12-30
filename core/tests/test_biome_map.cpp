// WP-FIX-30: CBAttributeMapSO.GetAtt over the game's biome maps (testdata/biomes, ue5/Tools/extract_biome_maps.py) against an independent
// reference (tools/wpfix30/biome_reference.py: the C# again in Python, fed straight from the game's assets).
#include <doctest/doctest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ksp/celestial/celestial_system.hpp"
#include "ksp/terrain/biome_map.hpp"

using namespace ksp;

namespace {

const std::string kDir = std::string(KSPCORE_TESTDATA_DIR) + "/biomes";

// the maps are the process's: every other test runs without them
struct UseMaps {
    explicit UseMaps(const std::string& directory = kDir) { biome_maps::SetDirectories({directory}); }
    ~UseMaps() { biome_maps::SetDirectories({}); }
};

std::map<std::string, CBAttributeMapSO> CatalogMaps() {
    std::map<std::string, CBAttributeMapSO> out;
    for (const CelestialBodyPrefab& p : KerbolSystemPrefab().bodies)
        if (p.body.BiomeMap) out.emplace(p.body.BiomeMap->origin.name, *p.body.BiomeMap);
    return out;
}

uint64_t Fnv1a64(const std::vector<uint8_t>& data) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (const uint8_t b : data) h = (h ^ b) * 0x100000001b3ull;
    return h;
}

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> out;
    std::stringstream s(line);
    for (std::string part; std::getline(s, part, '\t');) out.push_back(part);
    return out;
}

}  // namespace

TEST_CASE("wpfix30: GetAtt agrees with the reference on every body with a biome map") {
    const UseMaps use;
    const std::map<std::string, CBAttributeMapSO> maps = CatalogMaps();
    CHECK(maps.size() == 15);
    std::ifstream f(kDir + "/reference.tsv");
    REQUIRE(f);
    std::map<std::string, int> rows;
    int wrong = 0, total = 0;
    size_t memory = 0;
    for (std::string line; std::getline(f, line);) {
        const std::vector<std::string> p = Split(line);
        if (p.empty() || (p[0][0] == '#' && p[0] != "#map")) continue;  // (ore and pad rows: other tests)
        if (p[0] == "#map") {
            const BiomeRaster* raster = biome_maps::Find(p[1]);
            REQUIRE_MESSAGE(raster != nullptr, p[1]);
            CHECK(raster->Width() == std::stoi(p[2]));
            CHECK(raster->Height() == std::stoi(p[3]));
            CHECK_MESSAGE(Fnv1a64(raster->Decode()) == std::stoull(p[4], nullptr, 16), p[1]);  // lossless
            CHECK(raster->Colours() == std::stoi(p[5]));
            memory += raster->MemoryBytes();
            continue;
        }
        REQUIRE(p.size() == 8);
        const CBAttributeMapSO& m = maps.at(p[0]);
        const double lat = std::strtod(p[1].c_str(), nullptr), lon = std::strtod(p[2].c_str(), nullptr);
        const CBAttributeMapSO::MapAttribute* a = m.GetAtt(lat, lon);
        REQUIRE(a != nullptr);
        const int index = static_cast<int>(a - m.Attributes.data());
        if (index != std::stoi(p[3]) || a->name != p[4]) {
            if (wrong++ < 5) MESSAGE(p[0] << " " << lat << " " << lon << ": " << a->name << " for " << p[4]);
        }
        total++;
        rows[p[0]]++;
    }
    CHECK(wrong == 0);
    CHECK(total >= 15 * 1000);
    CHECK(rows.size() == 15);
    MESSAGE(total << " points, " << memory << " bytes of rasters");
    CHECK(memory < 3 * 1024 * 1024);
}

TEST_CASE("wpfix30: biome names at known places") {
    const UseMaps use;
    const std::map<std::string, CBAttributeMapSO> maps = CatalogMaps();
    const auto at = [&](const char* body, double latDeg, double lonDeg) {
        const CBAttributeMapSO::MapAttribute* a = maps.at(body).GetAtt(latDeg * 0.01745329238474369, lonDeg * 0.01745329238474369);
        return a != nullptr ? a->name : std::string();
    };
    // the launch pad (the KSC's own ground is Shores on the map; the pad's name comes from the launch site, not from the map)
    CHECK(at("kerbin_biome", -0.0972, -74.5577) == "Shores");
    CHECK(at("kerbin_biome", -0.0972, -30.0) == "Water");
    CHECK(at("kerbin_biome", 89.0, 0.0) == "Northern Ice Shelf");
}

TEST_CASE("wpfix30: a missing map gives no attribute, a NaN position throws") {
    const std::map<std::string, CBAttributeMapSO> maps = CatalogMaps();
    {
        const UseMaps none(kDir + "/nothing_here");
        CHECK(maps.at("mun_biome").GetAtt(0.0, 0.0) == nullptr);
    }
    const UseMaps use;
    CHECK(maps.at("mun_biome").GetAtt(0.0, 0.0) != nullptr);
    CHECK_THROWS_AS(maps.at("mun_biome").GetAtt(std::nan(""), 0.0), std::out_of_range);
}

TEST_CASE("wpfix30: the cost of a look-up") {
    const UseMaps use;
    const std::map<std::string, CBAttributeMapSO> maps = CatalogMaps();
    const CBAttributeMapSO& kerbin = maps.at("kerbin_biome");
    REQUIRE(kerbin.GetAtt(0.0, 0.0) != nullptr);
    constexpr int n = 100000;
    size_t sum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < n; i++) sum += static_cast<size_t>(kerbin.GetAtt((i % 997) * 0.003 - 1.5, i * 0.0131)->name.size());
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / n;
    MESSAGE("GetAtt: " << us << " us per look-up (" << sum << ")");
}
