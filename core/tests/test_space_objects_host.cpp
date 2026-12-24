// WP-38e: asteroids, comets and contracts in the hosted game (space center, tracking station, flight), and the procedural size of an
// object against tools/wp38e/reference.py (written from the C#, on synthetic prefabs).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "test_scratch.hpp"

#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_space.h"
#include "kspcore/kspcore_tracking.h"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/modules/space_object_prefabs.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/simplex.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"

using namespace ksp;
namespace fs = std::filesystem;

namespace {

// the process-wide noise table and Unity random state
struct RandomGuard {
    std::array<int, 256> table = Simplex::StaticPermutation();
    UnityRandom::State state = UnityRandom::Global().state();
    ~RandomGuard() {
        Simplex::StaticPermutation() = table;
        UnityRandom::Global().SetState(state);
        SetSpaceObjectPrefabRoot("");
    }
};

}  // namespace

TEST_CASE("WP-38e the procedural size of an object against reference.py") {
    RandomGuard guard;
    const std::string dir = std::string(KSPCORE_PROJECT_ROOT) + "/core/tests/data/wp38e";
    SetSpaceObjectPrefabRoot("");
    SetSpaceObjectPrefabRoot(dir);
    REQUIRE(FindSpaceObjectPrefab("PA_C") != nullptr);
    REQUIRE(FindSpaceObjectPrefab("PC_E") != nullptr);
    CHECK(FindSpaceObjectPrefab("PA_A") == nullptr);
    std::ifstream file(dir + "/volumes.tsv");
    REQUIRE(file.good());
    // the reference starts from the permutation table of Simplex.cs:23 and carries it from row to row, as the C# statics do
    Simplex::StaticPermutation()[255] = 180;
    int rows = 0, different = 0;
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::string name;
        int seed = 0;
        float radius = 0.0f, volume = 0.0f, mass = 0.0f;
        in >> name >> seed >> radius >> volume >> mass;
        const SpaceObjectPrefab* p = FindSpaceObjectPrefab(name);
        REQUIRE(p != nullptr);
        const float got = GenerateSpaceObjectVolume(*p, seed, radius);
        ++rows;
        if (got != volume) {
            ++different;
            MESSAGE(name << " seed " << seed << ": volume " << got << ", reference " << volume);
        }
    }
    CHECK(rows == 20);
    CHECK(different == 0);
}

namespace {

// One game in one process: the C ABI's process configuration with a scratch saves folder and, as the extraction, synthetic prefabs whose
// noise has no amplitude (a sphere of the drawn radius, so the mass has the closed form 0.03 * 4.1887903 r^3)
struct Hosted {
    bool available = false;
    fs::path root = kspcore_tests::ProcessScratch() / "wp38e";
    kspcore_sim* sim = nullptr;
    std::vector<kspcore_command> queue;

    Hosted() {
        if (!fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad")) return;
        fs::create_directories(root / "saves");
        fs::create_directories(root / "extraction" / "space_objects");
        std::ofstream prefabs(root / "extraction" / "space_objects" / "prefabs.cfg");
        prefabs << "SPHERE\n{\n\tname = one\n\tv = 0,1,0\n}\n";
        const float radii[] = {3.24f, 5.4f, 9.0f, 15.0f, 25.0f};
        for (int i = 0; i < 5; ++i)
            prefabs << "PREFAB\n{\n\tname = PA_" << static_cast<char>('A' + i) << "\n\tradius = " << radii[i] << "\n\tvisualSphere = one\n}\n";
        prefabs.close();
        const std::string gameRoot = ksp::testing::GameRoot(), dataDir = KSPCORE_DATA_DIR, reduced = KSPCORE_TEST_DATA_DIR,
                          savesDir = (root / "saves").generic_string(), extraction = (root / "extraction").generic_string();
        kspcore_game_config cfg{};
        cfg.struct_size = sizeof cfg;
        cfg.guid_seed = 4242u;
        cfg.game_root = gameRoot.c_str();
        cfg.data_dir = dataDir.c_str();
        cfg.reduced_model_dir = reduced.c_str();
        cfg.saves_dir = savesDir.c_str();
        cfg.extraction_root = extraction.c_str();
        REQUIRE(kspcore_game_init(&cfg) == 1);
        REQUIRE(kspcore_game_load_database(nullptr, nullptr) == 1);
        sim = kspcore_sim_create();
        REQUIRE(sim != nullptr);
        available = true;
    }
    ~Hosted() {
        if (sim != nullptr) kspcore_sim_destroy(sim);
        if (available) kspcore_game_shutdown();
        SetSpaceObjectPrefabRoot("");
    }

    void Frames(int n) {
        for (int i = 0; i < n; ++i) REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    void Command(int kind, int i0 = 0, int i1 = 0) {
        kspcore_command c{};
        c.struct_size = sizeof c;
        c.kind = kind;
        c.i0 = i0;
        c.i1 = i1;
        REQUIRE(kspcore_commands_submit(sim, &c, 1) == 1);
        Frames(1);
    }
    void Scene(int scene) {
        REQUIRE(kspcore_game_load_scene(sim, scene) == 1);
        Frames(2);
        REQUIRE(kspcore_scene_loaded(sim, scene) == 1);
    }
};

std::vector<Vessel*> Objects() {
    std::vector<Vessel*> out;
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && v->vesselType == VesselType::SpaceObject) out.push_back(v);
    return out;
}

Vessel* Find(uint32_t id) {
    Vessel* v = nullptr;
    return FlightGlobals::FindVessel(id, v) ? v : nullptr;
}

std::set<std::string> Names() {
    std::set<std::string> out;
    for (Vessel* v : Objects()) out.insert(v->vesselName);
    return out;
}

// frames at the highest on-rails rate until `done` or `limit` frames
template <class F>
int Warp(Hosted& h, int limit, F&& done) {
    int n = 0;
    TimeWarp::SetRate(7, true, false);
    for (; n < limit && !done(); ++n) h.Frames(1);
    TimeWarp::SetRate(0, true, false);
    h.Frames(1);
    return n;
}

}  // namespace

TEST_CASE("WP-38e asteroids appear in the tracking station, are tracked, saved, expire and come to life") {
    RandomGuard guard;
    Hosted h;
    if (!h.available) return;
    REQUIRE(kspcore_game_new(h.sim, KSPCORE_MODE_SANDBOX, "wp38e") == 1);
    h.Frames(3);
    h.Scene(KSPCORE_SCENE_TRACKSTATION);

    // a sandbox game has every facility at its highest level: the scenario finds objects (ScenarioDiscoverableObjects.cs:159)
    Warp(h, 4000, [] { return Objects().size() >= 2; });
    REQUIRE(Objects().size() >= 2);
    const uint32_t kept = Objects().front()->persistentId;
    CHECK(Objects().front()->GetDiscoveryInfo().Level() == DiscoveryLevels::Presence);
    h.Command(KSPCORE_CMD_TRACKING_TRACK, static_cast<int>(kept), 1);
    Vessel* tracked = Find(kept);
    REQUIRE(tracked != nullptr);
    CHECK(tracked->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors));
    const std::string keptName = tracked->vesselName;

    // the space center runs it too, and a save and reload keeps the objects and the scenario
    h.Scene(KSPCORE_SCENE_SPACECENTER);
    REQUIRE(Find(kept) != nullptr);
    h.Frames(5);
    REQUIRE(kspcore_game_save(h.sim, "wp38e", "wp38e-mid") == 1);
    const std::set<std::string> saved = Names();
    std::vector<std::set<std::string>> runs;
    for (int run = 0; run < 2; ++run) {
        REQUIRE(kspcore_game_exit_to_main_menu(h.sim) == 1);
        h.Frames(1);
        REQUIRE(kspcore_game_load(h.sim, "wp38e", "wp38e-mid") == 1);
        h.Frames(3);
        CHECK(Names() == saved);
        h.Scene(KSPCORE_SCENE_TRACKSTATION);
        Warp(h, 600, [] { return false; });
        runs.push_back(Names());
    }
    CHECK(runs[0] == runs[1]);  // the same save goes on in the same way

    // 40 days later the untracked ones of the start are gone (lifetime at most 20 days), the tracked one is not
    std::set<std::string> before = Names();
    const double t0 = Planetarium::GetUniversalTime();
    Warp(h, 20000, [&] { return Planetarium::GetUniversalTime() > t0 + 40.0 * 21600.0; });
    REQUIRE(Find(kept) != nullptr);
    CHECK(Find(kept)->vesselName == keptName);
    int survivors = 0;
    for (const std::string& n : Names()) survivors += before.count(n) != 0 && n != keptName ? 1 : 0;
    CHECK(survivors == 0);

    // forgetting it: its signal ages again
    h.Command(KSPCORE_CMD_TRACKING_TRACK, static_cast<int>(kept), 0);
    CHECK_FALSE(Find(kept)->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors));
    h.Command(KSPCORE_CMD_TRACKING_TRACK, static_cast<int>(kept), 1);

    // flying there: ModuleAsteroid.OnStart gives it its size's mass (here a sphere of the drawn radius)
    h.Command(KSPCORE_CMD_TRACKING_FLY, static_cast<int>(kept));
    h.Frames(10);
    REQUIRE(kspcore_scene_loaded(h.sim, KSPCORE_SCENE_FLIGHT) == 1);
    h.Frames(20);
    Vessel* flown = FlightGlobals::ActiveVessel;
    REQUIRE(flown != nullptr);
    REQUIRE(flown->persistentId == kept);
    REQUIRE(flown->loaded);
    REQUIRE(flown->parts.size() == 1);
    Part* rock = flown->parts.front();
    PartModule* module = rock->FindModuleOfClass("ModuleAsteroid");
    REQUIRE(module != nullptr);
    const float radius = [&] {
        const float base = FindSpaceObjectPrefab(module->Get<std::string>("prefabBaseURL").substr(11))->radius;
        const UnityRandom::State state = UnityRandom::Global().state();
        UnityRandom::Global().InitState(module->Get<int32_t>("seed"));
        const float r = static_cast<float>(static_cast<double>(base) * static_cast<double>(UnityRandom::Global().Range(0.75f, 1.25f)));
        UnityRandom::Global().SetState(state);
        return r;
    }();
    const double mass = 0.03 * 4.1887903 * radius * radius * radius;
    CHECK(std::fabs(rock->fields.mass - mass) <= 1e-5 * mass);
    CHECK(rock->fields.mass != 150.0f);
    CHECK(flown->GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::Appearance));
}

TEST_CASE("WP-38e fifty years in the tracking station: the number of objects stays bounded") {
    RandomGuard guard;
    Hosted h;
    if (!h.available) return;
    REQUIRE(kspcore_game_new(h.sim, KSPCORE_MODE_SANDBOX, "wp38e-long") == 1);
    h.Frames(3);
    h.Scene(KSPCORE_SCENE_TRACKSTATION);
    const double t0 = Planetarium::GetUniversalTime(), span = 50.0 * 426.0 * 21600.0;
    size_t most = 0, mostHeld = 0, spawned = 0;
    uint32_t last = 0;
    const auto start = std::chrono::steady_clock::now();
    const int frames = Warp(h, 400000, [&] {
        const std::vector<Vessel*> now = Objects();
        most = std::max(most, now.size());
        mostHeld = std::max(mostHeld, Vessel::SpawnedVessels().size());
        if (!now.empty() && now.back()->persistentId != last) {
            last = now.back()->persistentId;
            ++spawned;
        }
        return Planetarium::GetUniversalTime() > t0 + span;
    });
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    MESSAGE("WP-38e 50 years: " << frames << " frames, " << seconds << " s, at most " << most << " objects at once, at most " << mostHeld
                                << " vessels held, at least " << spawned << " spawns");
    REQUIRE(Planetarium::GetUniversalTime() > t0 + span);
    CHECK(most >= 3);
    CHECK(most <= 20);
    CHECK(mostHeld <= most + 2);
    CHECK(spawned > 100);
}
