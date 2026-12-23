// WP-FIX-11: the host's seams of Guid.NewGuid(). Two sims stand for two play sessions: with GameConfig.guidSeed 0 (a player) nothing
// they draw may repeat, with a seed everything must (tests, the parity hash). capi.unique_ids_* shows the same through the C ABI with
// two processes and one save.
#include <filesystem>
#include <set>
#include <string>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/unique_ids_host.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/missions/mission_types.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/unity/random.hpp"
#include "kspcore/kspcore_game.h"
#include "test_scratch.hpp"

namespace fs = std::filesystem;

namespace {

struct Drawn {
    std::string vessel, part, mission, persistent;
    uint32_t unity = 0;
};

// what one session draws first, after a new game at the space center
Drawn Session(const char* save) {
    Drawn d;
    ksp::host::GameHost host;
    REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, save));
    REQUIRE(host.Frame(0.02));
    REQUIRE(host.SceneLoaded(KSPCORE_SCENE_SPACECENTER));
    ksp::UnityRandom unity;
    unity.SetState(ksp::UnityRandom::Global().state());
    d.unity = unity.NextUInt();
    d.vessel = ksp::host::NewEnvironmentGuid().ToString('N');
    REQUIRE(static_cast<bool>(ksp::InventoryEnvironment::newGuidN));
    d.part = ksp::InventoryEnvironment::newGuidN();
    d.mission = ksp::Expansions::Missions::MissionsEnvironment::NewGuid().ToString('N');
    d.persistent = std::to_string(ksp::SaveEnvironment::Current().persistentIds.GetUniquepersistentId());
    return d;
}

void Run(uint32_t seed, Drawn& a, Drawn& b) {
    const std::string gameRoot = ksp::testing::GameRoot();
    const fs::path saves = kspcore_tests::ProcessScratch() / "wpfix11" / "saves";
    fs::create_directories(saves);
    const std::string savesDir = saves.generic_string();
    kspcore_game_config cfg{};
    cfg.struct_size = sizeof cfg;
    cfg.game_root = gameRoot.c_str();
    cfg.data_dir = KSPCORE_DATA_DIR;
    cfg.reduced_model_dir = KSPCORE_TEST_DATA_DIR;
    cfg.saves_dir = savesDir.c_str();
    cfg.guid_seed = seed;
    REQUIRE(kspcore_game_init(&cfg) == 1);
    struct Guard {
        ~Guard() { kspcore_game_shutdown(); }
    } guard;
    REQUIRE(kspcore_game_load_database(nullptr, nullptr) == 1);
    a = Session("wpfix11_a");
    b = Session("wpfix11_b");
}

}  // namespace

TEST_CASE("WP-FIX-11: two sessions draw different ids, a fixed seed repeats them") {
    if (!fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad")) return;
    Drawn a, b;
    Run(0, a, b);
    CHECK(a.vessel != b.vessel);
    CHECK(a.part != b.part);
    CHECK(a.part != std::string(32, '0'));
    CHECK(a.mission != b.mission);
    CHECK(a.persistent != b.persistent);
    CHECK(a.unity != b.unity);

    Run(4242, a, b);
    CHECK(a.vessel == b.vessel);
    CHECK(a.part == b.part);
    CHECK(a.part != std::string(32, '0'));
    CHECK(a.mission == b.mission);
    CHECK(a.persistent == b.persistent);
}
