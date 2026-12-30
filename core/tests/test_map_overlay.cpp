// WP-UE-71: the planetary resource overlay texture (ksp/resources/resource_overlay.hpp, OverlayGenerator.cs) against the independent
// Python port core/tools/wpue71/overlay_reference.py (testdata/reference/wpue71_overlay.json), over the same synthetic abundance.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "ksp/resources/resource_overlay.hpp"

using nlohmann::json;
using namespace ksp::resources;

TEST_CASE("WP-UE-71 resource overlay: CreateTexture equals the Python port byte for byte") {
    std::ifstream in(std::string(KSPCORE_TESTDATA_DIR) + "/reference/wpue71_overlay.json");
    REQUIRE(in);
    const json reference = json::parse(in);
    REQUIRE(reference.at("cases").size() == 4);
    for (const json& c : reference.at("cases")) {
        CAPTURE(c.at("name").get<std::string>());
        const json& cfg = c.at("config");
        OverlayConfig config;
        config.MapResolution = cfg.at("MapResolution").get<int>();
        config.InterpolationLevel = cfg.at("InterpolationLevel").get<int>();
        config.LoOpacity = cfg.at("LoOpacity").get<float>();
        config.HiOpacity = cfg.at("HiOpacity").get<float>();
        config.GridWeight = cfg.at("GridWeight").get<float>();
        config.LoColor = static_cast<float>(cfg.at("LoColor").get<double>());
        config.HiColor = cfg.at("HiColor").get<float>();
        config.CapPixels = cfg.at("CapPixels").get<int>();
        OverlayRequest request;
        request.style = c.at("style").get<int>();
        request.mode = static_cast<MapDisplayTypes>(c.at("mode").get<int>());
        request.cutoff = c.at("cutoff").get<int>();
        const json& color = c.at("color");
        request.resourceColor = {color[0].get<float>(), color[1].get<float>(), color[2].get<float>(), color[3].get<float>()};
        request.minAbundance = c.at("min").get<float>();
        request.maxAbundance = c.at("max").get<float>();
        request.seed = c.at("seed").get<int>();
        request.abundance = [](double latitude, double longitude, bool bypass) {
            const long long a = (static_cast<long long>(std::floor(latitude)) + 90) * 7 + (static_cast<long long>(std::floor(longitude)) + 180) * 3;
            return static_cast<float>(static_cast<double>(a % 101) / 400.0 + (bypass ? 0.01 : 0.0));
        };
        const OverlayTexture t = CreateOverlayTexture(config, request);
        REQUIRE(t.height == config.MapResolution);
        REQUIRE(t.width == 2 * config.MapResolution);
        uint64_t hash = 0xcbf29ce484222325ull;
        for (const uint8_t b : t.rgba) hash = (hash ^ b) * 0x100000001b3ull;
        char text[17];
        std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
        for (const auto& [key, value] : c.at("pixels").items()) {
            const int x = std::stoi(key), y = std::stoi(key.substr(key.find(',') + 1));
            CAPTURE(key);
            for (int k = 0; k < 4; ++k) CHECK(int(t.rgba[(static_cast<size_t>(y) * t.width + x) * 4 + k]) == value[k].get<int>());
        }
        CHECK(std::string(text) == c.at("fnv1a64").get<std::string>());
    }
}
