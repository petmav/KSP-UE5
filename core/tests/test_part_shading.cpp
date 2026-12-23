// WP-UE-10d: the heat glow and the highlight colours of the parts. The expected values of the colour functions come from
// tools/wpue10d/ref_part_colors.py, written from the C# (PhysicsGlobals.cs:2676, TemperatureGauge.cs:142, Part.cs:7116); the second case
// flies a craft and checks that the snapshot of the C ABI carries them for the right parts.
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "test_hygiene.hpp"
#include "test_scratch.hpp"

#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "ksp/host/game_host.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_shading.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/vessel/vessel.hpp"

using namespace ksp;

namespace {

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> out;
    std::stringstream in(line);
    for (std::string cell; std::getline(in, cell, ',');) out.push_back(cell);
    return out;
}

float Bits(const std::string& hex) { return std::bit_cast<float>(static_cast<uint32_t>(std::stoul(hex, nullptr, 16))); }

bool Same(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }

}  // namespace

TEST_CASE("WP-UE-10d heat glow and edge highlight against the reference written from the C#") {
    PhysicsGlobals pg;
    PhysicsGlobals* before = PhysicsGlobals::Instance();
    PhysicsGlobals::SetInstance(&pg);
    std::ifstream file(std::string(KSPCORE_PROJECT_ROOT) + "/core/testdata/wpue10d/part_colors.csv");
    REQUIRE(file.good());
    int heat = 0, edge = 0, active = 0, mismatches = 0;
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> c = Split(line);
        if (c[0] == "heat") {
            const Color got = GetBlackBodyRadiation(Bits(c[1]), Bits(c[2]));
            if (!(Same(got.r, Bits(c[3])) && Same(got.g, Bits(c[4])) && Same(got.b, Bits(c[5])) && Same(got.a, Bits(c[6])))) ++mismatches;
            ++heat;
        } else {
            const TemperatureEdge got = TemperatureGaugeEdge(Bits(c[1]), Bits(c[2]), Bits(c[3]), Bits(c[4]), Bits(c[5]), std::stoi(c[6]));
            const Color rim = got.active ? HighlightRimColor(got.color, Bits(c[7])) : Color();
            if (got.active != (c[8] == "1") || !(Same(rim.r, Bits(c[9])) && Same(rim.g, Bits(c[10])) && Same(rim.b, Bits(c[11])) && Same(rim.a, Bits(c[12]))))
                ++mismatches;
            ++edge;
            active += got.active ? 1 : 0;
        }
    }
    PhysicsGlobals::SetInstance(before);
    CHECK(heat == 57);
    CHECK(edge == 28);
    CHECK(active > 10);
    CHECK(mismatches == 0);
}

TEST_CASE("WP-UE-10d the snapshot carries the colours of the heated part") {
    namespace fs = std::filesystem;
    if (!fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad")) return;
    const fs::path saves = kspcore_tests::ProcessScratch() / "wpue10d" / "saves";
    fs::create_directories(saves);
    const std::string gameRoot = ksp::testing::GameRoot(), dataDir = KSPCORE_DATA_DIR, reduced = KSPCORE_TEST_DATA_DIR,
                      savesDir = saves.generic_string();
    const std::string craft = std::string(KSPCORE_PROJECT_ROOT) + "/analysis/physics/craft/PhysProf-M2.craft";
    kspcore_game_config cfg{};
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  // repeatable ids (WP-FIX-11)
    cfg.game_root = gameRoot.c_str();
    cfg.data_dir = dataDir.c_str();
    cfg.reduced_model_dir = reduced.c_str();
    cfg.saves_dir = savesDir.c_str();
    REQUIRE(kspcore_game_init(&cfg) == 1);
    REQUIRE(kspcore_game_load_database(nullptr, nullptr) == 1);
    {
        ksp::host::GameHost host;
        REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, "wpue10d"));
        REQUIRE(host.LaunchCraft(craft, "LaunchPad"));
        REQUIRE(host.Frame(0.02));
        REQUIRE(host.SceneLoaded(KSPCORE_SCENE_FLIGHT));
        for (int k = 0; k < 20; ++k) REQUIRE(host.Frame(0.02));
        const kspcore_snapshot_view cold = host.Snapshot();
        REQUIRE(cold.part_count > 1);
        for (uint32_t i = 0; i < cold.part_count; ++i) {
            CHECK(cold.parts[i].temperature_color[3] == 0.0f);  // below blackBodyRadiationMin
            CHECK(cold.parts[i].thermal_glow == 0.0f);
            CHECK(cold.parts[i].highlight[3] == 0.0f);
            CHECK(cold.parts[i].highlight_falloff == 0.0f);
        }
        Part* hot = FlightGlobals::ActiveVessel->parts.front();
        hot->fields.skinTemperature = 0.9 * hot->fields.skinMaxTemp;  // past the gauge's 0.75 edge, and glowing
        REQUIRE(host.Frame(0.02));
        const kspcore_snapshot_view warm = host.Snapshot();
        const float temperature = static_cast<float>(hot->fields.skinTemperature);
        REQUIRE(temperature > 1500.0f);
        int glowing = 0, highlighted = 0;
        for (uint32_t i = 0; i < warm.part_count; ++i) {
            const kspcore_part_state& p = warm.parts[i];
            glowing += p.thermal_glow > 0.0f ? 1 : 0;
            highlighted += p.highlight[3] > 0.0f ? 1 : 0;
            if (p.id != hot->fields.flightID) continue;
            const Color want = GetBlackBodyRadiation(temperature, hot->fields.blackBodyRadiationAlphaMult);
            CHECK(Same(p.temperature_color[0], want.r));
            CHECK(Same(p.temperature_color[1], want.g));
            CHECK(Same(p.temperature_color[3], want.a));
            CHECK(p.thermal_glow == p.temperature_color[3]);
            CHECK(p.highlight[0] > 0.7f);  // between XKCD red and orange, scaled by the temperature ratio
            CHECK(p.highlight[2] == 0.0f);
            CHECK(p.highlight_falloff == 2.0f);
        }
        CHECK(glowing == 1);
        CHECK(highlighted == 1);
    }
    kspcore_game_shutdown();
}
