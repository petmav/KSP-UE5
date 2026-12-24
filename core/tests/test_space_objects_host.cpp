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
#include <cstdio>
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
#include "ksp/config/config_node.hpp"
#include "ksp/contracts/agents.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/contracts/parameters.hpp"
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

// module failures and this package's warnings, as the game logged them
std::vector<std::string>& Logged() {
    static std::vector<std::string> lines;
    return lines;
}
void CollectLog(int, const char* message, void*) {
    const std::string m(message);
    if (m.find("WP-38e") != std::string::npos || m.find("threw") != std::string::npos) Logged().push_back(m);
}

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
        Logged().clear();
        kspcore_set_log_callback(CollectLog, nullptr);
        sim = kspcore_sim_create();
        REQUIRE(sim != nullptr);
        available = true;
    }
    ~Hosted() {
        kspcore_set_log_callback(nullptr, nullptr);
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
    // the shell's part of a scene change: the frame that asks for it, then "the scene is built"
    void Loaded(int scene) {
        Frames(1);
        REQUIRE(kspcore_scene_loaded(sim, scene) == 1);
        Frames(3);
    }
    void Scene(int scene) {
        REQUIRE(kspcore_game_load_scene(sim, scene) == 1);
        Loaded(scene);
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
    h.Loaded(KSPCORE_SCENE_SPACECENTER);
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
        h.Loaded(KSPCORE_SCENE_MAINMENU);
        REQUIRE(kspcore_game_load(h.sim, "wp38e", "wp38e-mid") == 1);
        h.Loaded(KSPCORE_SCENE_SPACECENTER);
        // the scenario's daemon runs as the scene starts: at most one new object
        const std::set<std::string> loaded = Names();
        CHECK(std::includes(loaded.begin(), loaded.end(), saved.begin(), saved.end()));
        CHECK(loaded.size() <= saved.size() + 1);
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

    // only owned vessels can be flown (SpaceTracking.cs:586)
    h.Command(KSPCORE_CMD_TRACKING_FLY, static_cast<int>(kept));
    CHECK(kspcore_tracking_get(h.sim)->last_ok == 0);

    // flying there: a craft on the asteroid's orbit, about 3 km behind it, written into the save
    h.Scene(KSPCORE_SCENE_SPACECENTER);
    const std::string craft = std::string(KSPCORE_HARNESS_DIR) + "/inputs/Ships/VAB/Kerbal 1.craft";
    REQUIRE(kspcore_game_launch_craft(h.sim, craft.c_str(), "LaunchPad") == 1);
    h.Loaded(KSPCORE_SCENE_FLIGHT);
    h.Frames(60);
    REQUIRE(FlightGlobals::ActiveVessel != nullptr);
    const uint32_t ship = FlightGlobals::ActiveVessel->persistentId;
    REQUIRE(kspcore_game_save(h.sim, "wp38e", "wp38e-visit") == 1);
    REQUIRE(kspcore_game_exit_to_main_menu(h.sim) == 1);
    h.Loaded(KSPCORE_SCENE_MAINMENU);
    {
        const std::string file = (h.root / "saves" / "wp38e" / "wp38e-visit.sfs").generic_string();
        const ConfigNode::NodePtr save = ConfigNode::Load(file);
        REQUIRE(save != nullptr);
        ConfigNode *mine = nullptr, *theirs = nullptr;
        for (ConfigNode* v : save->GetNode("GAME")->GetNode("FLIGHTSTATE")->GetNodes("VESSEL")) {
            const std::string pid = v->GetValue("persistentId").value_or("");
            if (pid == std::to_string(ship)) mine = v;
            if (pid == std::to_string(kept)) theirs = v;
        }
        REQUIRE(mine != nullptr);
        REQUIRE(theirs != nullptr);
        for (const char* name : {"SMA", "ECC", "INC", "LPE", "LAN", "MNA", "EPH", "REF"})
            REQUIRE(mine->GetNode("ORBIT")->SetValue(name, theirs->GetNode("ORBIT")->GetValue(name).value_or("")));
        double mna = 0.0;
        REQUIRE(dotnet::TryParseDouble(theirs->GetNode("ORBIT")->GetValue("MNA").value_or(""), mna));
        char text[40];
        std::snprintf(text, sizeof text, "%.17g", mna - 2.0e-7);
        mine->GetNode("ORBIT")->SetValue("MNA", std::string(text));
        mine->SetValue("sit", std::string("ORBITING"));
        mine->SetValue("landed", std::string("False"));
        mine->SetValue("splashed", std::string("False"));
        mine->SetValue("landedAt", std::string(""));
        REQUIRE(save->Save(file));
    }
    REQUIRE(kspcore_game_load(h.sim, "wp38e", "wp38e-visit") == 1);
    h.Loaded(KSPCORE_SCENE_SPACECENTER);
    h.Scene(KSPCORE_SCENE_TRACKSTATION);
    h.Command(KSPCORE_CMD_TRACKING_FLY, static_cast<int>(ship));
    h.Loaded(KSPCORE_SCENE_FLIGHT);
    h.Frames(200);
    Vessel* flown = Find(kept);
    REQUIRE(flown != nullptr);
    REQUIRE(FlightGlobals::ActiveVessel != nullptr);
    CHECK(FlightGlobals::ActiveVessel->persistentId == ship);
    REQUIRE(flown->loaded);
    REQUIRE(flown->parts.size() == 1);
    Part* rock = flown->parts.front();
    PartModule* module = rock->FindModuleOfClass("ModuleAsteroid");
    REQUIRE(module != nullptr);
    for (const std::string& line : Logged()) CHECK(line.find("ModuleAsteroid") == std::string::npos);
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
}

TEST_CASE("WP-38e fifty years in the tracking station: the number of objects stays bounded") {
    RandomGuard guard;
    Hosted h;
    if (!h.available) return;
    REQUIRE(kspcore_game_new(h.sim, KSPCORE_MODE_SANDBOX, "wp38e-long") == 1);
    h.Loaded(KSPCORE_SCENE_SPACECENTER);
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

namespace {

// a contract without requirements of its own, so that the test decides what completes it
class RecoveryProbe : public Contracts::Contract {
public:
    std::string TypeName() const override { return "RecoveryProbe"; }
    bool MeetRequirements() override { return true; }
    bool Generate() override { return true; }
    std::string GetTitle() override { return "Recovery probe"; }
    std::string GetSynopsys() override { return "probe"; }
    std::vector<CelestialBody*> WeightBodies() override { return {}; }
    bool HasWeightBodies() override { return false; }
};

}  // namespace

TEST_CASE("WP-38e contracts go on in the tracking station: completion by recovery, offers and deadlines that run out, messages") {
    RandomGuard guard;
    Hosted h;
    if (!h.available) return;
    REQUIRE(kspcore_game_new(h.sim, KSPCORE_MODE_CAREER, "wp38e-career") == 1);
    h.Loaded(KSPCORE_SCENE_SPACECENTER);
    const std::string craft = std::string(KSPCORE_HARNESS_DIR) + "/inputs/Ships/VAB/Kerbal 1.craft";
    REQUIRE(kspcore_game_launch_craft(h.sim, craft.c_str(), "LaunchPad") == 1);
    h.Loaded(KSPCORE_SCENE_FLIGHT);
    h.Frames(60);
    Vessel* pad = FlightGlobals::ActiveVessel;
    REQUIRE(pad != nullptr);
    REQUIRE_FALSE(pad->GetVesselCrew().empty());
    const uint32_t id = pad->persistentId;
    const std::string pilot = pad->GetVesselCrew().front()->name().value_or("");
    REQUIRE(kspcore_game_save(h.sim, "wp38e-career", "persistent") == 1);
    h.Scene(KSPCORE_SCENE_SPACECENTER);
    h.Scene(KSPCORE_SCENE_TRACKSTATION);
    Contracts::ContractSystem* cs = Contracts::ContractSystem::Instance;
    REQUIRE(cs != nullptr);
    REQUIRE(Funding::Instance != nullptr);

    const auto add = [&](double funds, double offerSeconds, double deadlineSeconds) {
        auto c = std::make_unique<RecoveryProbe>();
        Contracts::Contract* raw = c.get();
        REQUIRE(Contracts::Agents::AgentList::Instance != nullptr);
        raw->agent = Contracts::Agents::AgentList::Instance->GetSuitableAgentForContract(*raw);
        REQUIRE(raw->agent != nullptr);
        raw->FundsCompletion = funds;
        raw->FundsFailure = 100.0;
        raw->TimeExpiry = offerSeconds;
        raw->TimeDeadline = deadlineSeconds;
        auto p = std::make_unique<Contracts::Parameters::RecoverKerbal>("Recover the pilot");
        p->AddKerbal(deadlineSeconds > 1.0e6 ? pilot : std::string("Nobody Kerman"));
        raw->AddParameter(std::move(p));
        cs->contracts.push_back(std::move(c));
        REQUIRE(raw->Offer());
        return raw;
    };
    Contracts::Contract* won = add(4000.0, 1.0e9, 2.0e7);
    Contracts::Contract* late = add(10.0, 1.0e9, 3000.0);
    Contracts::Contract* offer = add(10.0, 5000.0, 2.0e7);
    REQUIRE(won->Accept());
    REQUIRE(late->Accept());
    // Contract.cs:1379 registers the parameters before the state is Active, so a parameter that listens only for an active contract
    // (RecoverKerbal.cs:82) does so from the next load on; this is that registration
    won->Register();
    const double before = Funding::Instance->Funds();
    const int messages = kspcore_space_message_count(h.sim);

    h.Command(KSPCORE_CMD_TRACKING_RECOVER, static_cast<int>(id));
    h.Frames(5);
    CHECK(Find(id) == nullptr);
    CHECK(won->ContractState() == Contracts::Contract::State::Completed);
    CHECK(Funding::Instance->Funds() >= before + 4000.0);

    // ContractSystem's update daemon: the offer expires, the accepted one misses its deadline
    const double t0 = Planetarium::GetUniversalTime();
    Warp(h, 600, [&] { return Planetarium::GetUniversalTime() > t0 + 20000.0; });
    h.Frames(100);
    CHECK(late->ContractState() == Contracts::Contract::State::DeadlineExpired);
    // an expired offer is removed (and destroyed): only the pointer's value is looked for
    CHECK(std::none_of(cs->contracts.begin(), cs->contracts.end(), [&](const auto& c) { return c.get() == offer; }));

    CHECK(kspcore_space_message_count(h.sim) > messages);
    uint32_t serial = 0;
    for (int i = 0; i < kspcore_space_message_count(h.sim); ++i) {
        kspcore_space_message m{};
        REQUIRE(kspcore_space_message_get(h.sim, i, &m) == 1);
        CHECK(m.serial > serial);
        serial = m.serial;
        MESSAGE("message " << m.serial << ": " << std::string(m.title));
    }
}
