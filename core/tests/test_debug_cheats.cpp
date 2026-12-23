// WP-58a: what CheatOptions switches off, at unit level: Part's temperature / pressure / g limits (Part.cs:4196-4265) against the Python
// reference (tools/wp58a/part_limits_reference.py, tests/data/wp58a_part_limits.csv), and the joints under CheatOptions.UnbreakableJoints.
#include <fstream>
#include <map>
#include <sstream>

#include "doctest/doctest.h"
#include "ksp/core/cheat_options.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/random.hpp"
#include "vessel_physics_fixture.hpp"

using namespace ksp;
using namespace wp20b;

namespace {

struct SceneAndCheats {
    HighLogic highLogic;  // HighLogic.CurrentGame is null without its instance
    Game* const saved = SaveEnvironment::Current().currentGame;
    const GameScenes scene = SaveEnvironment::Current().loadedScene;
    const UnityRandom::State random = UnityRandom::Global().state();
    const float fixedDelta = Time::fixedDeltaTime;
    SceneAndCheats() { highLogic.Awake(); }
    ~SceneAndCheats() {
        CheatOptions::Reset();
        SaveEnvironment::Current().loadedScene = scene;
        SaveEnvironment::Current().currentGame = saved;
        highLogic.OnDestroy();
        UnityRandom::Global().SetState(random);
        Time::fixedDeltaTime = fixedDelta;
    }
};

}  // namespace

TEST_CASE("WP-58a part limits: temperature, pressure and g against Part.cs:4196-4265, with IgnoreMaxTemperature and NoCrashDamage") {
    if (!GameAvailable()) return;
    SceneAndCheats restore;
    World w;
    auto v = w.Craft("PhysProf-S");
    Part& p = *v->parts.front();
    p.fields.started = true;
    Game game;
    game.Parameters = GameParameters::GetDefaultParameters(Game_Modes::SANDBOX, GameParameters::Preset::Normal);
    HighLogic::CurrentGame(&game);
    REQUIRE(HighLogic::CurrentGame() == &game);
    SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;
    auto& advanced = game.Parameters->CustomParams<GameParameters::AdvancedParams>();

    std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wp58a_part_limits.csv");
    REQUIRE(in.good());
    std::string line;
    std::vector<std::string> keys;
    int rows = 0, mismatches = 0, exploded = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> cells;
        std::stringstream ss(line);
        for (std::string c; std::getline(ss, c, ',');) cells.push_back(c);
        if (keys.empty()) {
            keys = cells;
            continue;
        }
        std::map<std::string, std::string> row;
        for (size_t i = 0; i < keys.size(); ++i) row[keys[i]] = cells.at(i);
        auto d = [&](const char* k) { return std::stod(row.at(k)); };
        const int32_t seed = static_cast<int32_t>(d("seed"));
        UnityRandom::Global().InitState(seed);
        Time::fixedDeltaTime = static_cast<float>(d("dt"));
        p.fields.temperature = d("temp");
        p.fields.maxTemp = d("max_temp");
        p.fields.skinTemperature = d("skin");
        p.fields.skinMaxTemp = d("skin_max");
        p.fields.tempExplodeChance = static_cast<float>(d("temp_chance"));
        p.fields.staticPressureAtm = d("static");
        p.fields.dynamicPressurekPa = d("dynamic");
        p.fields.maxPressure = d("max_pres");
        p.fields.presExplodeChance = static_cast<float>(d("pres_chance"));
        p.fields.gTolerance = d("g_tol");
        p.fields.gExplodeChance = static_cast<float>(d("g_chance"));
        p.set_ShieldedFromAirstream(d("shielded") != 0.0);
        v->geeForce = d("gee");
        v->partMaxPresThresh = 0.0;
        v->partMaxGThresh = 0.0;
        advanced.PressurePartLimits = d("pres_limits") != 0.0;
        advanced.GPartLimits = d("g_limits") != 0.0;
        CheatOptions::IgnoreMaxTemperature = d("ignore_temp") != 0.0;
        CheatOptions::NoCrashDamage = d("no_crash") != 0.0;
        p.explodeOverheat = false;
        const bool boom = p.CheckPartLimits();
        // the state after as many draws as the reference made
        UnityRandom expected(seed);
        for (int i = 0; i < static_cast<int>(d("draws")); ++i) expected.NextUInt();
        const std::string& result = row.at("result");
        const bool same = boom == (result != "none") && p.explodeOverheat == (result == "temp") && v->partMaxPresThresh == d("pres_thresh") &&
                          v->partMaxGThresh == d("g_thresh") && UnityRandom::Global().state().s3 == expected.state().s3 &&
                          UnityRandom::Global().state().s0 == expected.state().s0;
        mismatches += same ? 0 : 1;
        exploded += boom ? 1 : 0;
        ++rows;
    }
    MESSAGE(rows << " rows, " << exploded << " explode, " << mismatches << " mismatches");
    CHECK(rows == 600);
    CHECK(mismatches == 0);
}

TEST_CASE("WP-58a unbreakable joints: a force that breaks a joint breaks none with CheatOptions.UnbreakableJoints") {
    if (!GameAvailable()) return;
    SceneAndCheats restore;
    size_t broken[2] = {0, 0};
    for (int on = 0; on < 2; ++on) {
        World w;
        auto v = w.Craft("PhysProf-S");
        PhysicsWorld world;
        VesselPhysics vp(world, *v, VesselPose{}, {});
        CheatOptions::UnbreakableJoints = on != 0;
        Part* booster = nullptr;
        for (Part* p : v->parts)
            if (p->isAnchoredDecoupler()) booster = p;
        REQUIRE(booster != nullptr);
        for (int i = 0; i < 3; ++i) {
            vp.AddForce(*booster, Vector3d(1.0e7, 0.0, 0.0));
            vp.Flush(0.02f);
            world.Step(0.02f);
            vp.AfterStep();
            broken[on] += vp.Breaks().size();
        }
    }
    MESSAGE("breaks without / with the cheat: " << broken[0] << " / " << broken[1]);
    CHECK(broken[0] > 0);
    CHECK(broken[1] == 0);
}
