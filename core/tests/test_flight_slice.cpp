// WP-UE-02: the game host behind the C ABI v2. Two things the pure-C ctest capi.flight_slice cannot say:
//   * the C++ path (GameHost driven directly) and the C ABI path (the extern "C" entry points) end a scripted PhysProf-M2 ascent in the
//     same snapshot hash, bit for bit; the hash the pure-C program wrote to a file (ctest capi.flight_slice) is the same too;
//   * kspcore_sim_destroy leaves nothing behind the unit-test hygiene checks (tests/test_hygiene.*) would flag, and a new sim can be made.
// The heavy case (the whole scripted ascent, three runs) runs only when KSPCORE_SLICE_TWIN is set (ctest capi.flight_slice_twin);
// the short case runs in every unit shard.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/modules/module_decouplers.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_c.h"
#include "test_hygiene.hpp"
#include "test_scratch.hpp"

namespace fs = std::filesystem;

namespace {

constexpr int kKeySpace = 32, kKeyT = 116, kKeyZ = 122;

struct Paths {
    std::string gameRoot = ksp::testing::GameRoot();
    std::string dataDir = KSPCORE_DATA_DIR;
    std::string reduced = KSPCORE_TEST_DATA_DIR;
    std::string craft = std::string(KSPCORE_PROJECT_ROOT) + "/analysis/physics/craft/PhysProf-M2.craft";
    std::string saves;
    Paths() {
        const fs::path p = kspcore_tests::ProcessScratch() / "wpue02_twin" / "saves";
        fs::create_directories(p);
        saves = p.generic_string();
    }
};

bool GameAvailable() { return fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad"); }

// the scripted input of the ascent: frame k carries the keys of C10's launch at k == settle
struct Script {
    int settle = 100;
    kspcore_input_frame Frame(int k, int32_t* down, int32_t* held) const {
        kspcore_input_frame in{};
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        in.real_time_since_startup = static_cast<float>(k) * 0.02f;
        if (k == settle) {
            down[0] = kKeyZ;
            down[1] = kKeyT;
            down[2] = kKeySpace;
            in.keys_down = down;
            in.keys_down_count = 3;
            held[0] = kKeyZ;
            in.keys_held = held;
            in.keys_held_count = 1;
        }
        return in;
    }
};

bool InitProcess(const Paths& p) {
    kspcore_game_config cfg{};
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  // repeatable ids (WP-FIX-11)
    cfg.game_root = p.gameRoot.c_str();
    cfg.data_dir = p.dataDir.c_str();
    cfg.reduced_model_dir = p.reduced.c_str();
    cfg.saves_dir = p.saves.c_str();
    return kspcore_game_init(&cfg) == 1 && kspcore_game_load_database(nullptr, nullptr) == 1;
}

// ---- the C ABI path ---------------------------------------------------------------------------------------------------------------
uint64_t RunAbi(const Paths& p, const char* save, int frames, uint32_t* parts = nullptr, double* altitude = nullptr) {
    kspcore_sim* sim = kspcore_sim_create();
    REQUIRE(sim != nullptr);
    REQUIRE(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save) == 1);
    REQUIRE(kspcore_game_launch_craft(sim, p.craft.c_str(), "LaunchPad") == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    REQUIRE(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(kspcore_snapshot(sim)->frame.ut == 0.0);  // the scene loads saves/<save>/persistent.sfs: this game's own, not one another process wrote
    const Script script;
    int32_t down[3], held[1];
    for (int k = 0; k < frames; ++k) {
        const kspcore_input_frame in = script.Frame(k, down, held);
        REQUIRE(kspcore_input_set_frame(sim, &in) == 1);
        REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    REQUIRE(s != nullptr);
    const uint64_t h = kspcore_snapshot_hash(s);
    if (parts != nullptr || altitude != nullptr)
        for (uint32_t i = 0; i < s->vessel_count; ++i)
            if ((s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) != 0) {
                if (parts != nullptr) *parts = s->vessels[i].part_count;
                if (altitude != nullptr) *altitude = s->vessels[i].altitude;
            }
    kspcore_sim_destroy(sim);
    return h;
}

// ---- the C++ path: the host class, no C layer -------------------------------------------------------------------------------------
uint64_t RunCpp(const char* save, int frames) {
    ksp::host::GameHost host;
    REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, save));
    const Paths p;
    REQUIRE(host.LaunchCraft(p.craft, "LaunchPad"));
    REQUIRE(host.Frame(0.02));
    REQUIRE(host.SceneLoaded(KSPCORE_SCENE_FLIGHT));
    const Script script;
    int32_t down[3], held[1];
    for (int k = 0; k < frames; ++k) {
        host.SetInput(script.Frame(k, down, held));
        REQUIRE(host.Frame(0.02));
    }
    return ksp::host::SnapshotHash(host.Snapshot());
}

std::vector<std::string>& LogLines() {
    static std::vector<std::string> v;
    return v;
}
void CaptureLog(int level, const char* message, void*) {
    (void)level;
    LogLines().emplace_back(message);
    if (std::getenv("KSPCORE_SLICE_LOG") != nullptr) std::fprintf(stderr, "[log] %s\n", message);
}

struct ProcessGuard {
    bool ok;
    explicit ProcessGuard(const Paths& p) : ok(InitProcess(p)) {}
    ~ProcessGuard() { kspcore_game_shutdown(); }
};

}  // namespace

TEST_CASE("WP-UE-02 sim destroy / re-create: the C ABI flight scene leaves nothing behind the hygiene checks, a second sim flies") {
    if (!GameAvailable()) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    uint32_t parts1 = 0, parts2 = 0;
    double alt1 = 0.0, alt2 = 0.0;
    const kspcore_tests::HygieneProbe probe;  // after kspcore_game_init / load_database: the process-level GameData's own listeners are the baseline
    const uint64_t h1 = RunAbi(p, "wpue02_a", 160, &parts1, &alt1);
    std::string what1, what2;
    const size_t leaks1 = probe.Leaks(&what1);
    const uint64_t h2 = RunAbi(p, "wpue02_b", 160, &parts2, &alt2);
    const size_t leaks2 = probe.Leaks(&what2);
    MESSAGE("sim #1: hash " << std::hex << h1 << std::dec << ", " << parts1 << " parts, altitude " << alt1 << " m, leaks " << leaks1 << "; sim #2: hash " << std::hex
                            << h2 << std::dec << ", " << parts2 << " parts, altitude " << alt2 << " m, leaks " << leaks2);
    CHECK(leaks1 == 0);
    CHECK(leaks2 == 0);
    CHECK(parts1 == 153);
    CHECK(parts2 == 153);
    // the same scripted run in a new sim in the same process ends in the same state (nothing leaked between the sims)
    CHECK(h1 == h2);
}

TEST_CASE("WP-UE-02 flight slice twin: the C++ path and the C ABI path end the scripted M2 ascent in the same state hash; so does the pure-C ctest") {
    if (!GameAvailable()) return;
    if (std::getenv("KSPCORE_SLICE_TWIN") == nullptr) return;  // the heavy case: ctest capi.flight_slice_twin
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    const kspcore_tests::HygieneProbe probe;
    const int frames = 100 + 4560;  // the C test's settle + C10 window
    const uint64_t viaAbi = RunAbi(p, "wpue02_twin_abi", frames);
    {
        std::string what;
        const size_t n = probe.Leaks(&what);
        INFO("after the ABI run: " << what);
        CHECK(n == 0);
    }
    const uint64_t viaCpp = RunCpp("wpue02_twin_cpp", frames);
    {
        std::string what;
        const size_t n = probe.Leaks(&what);
        INFO("after the C++ run: " << what);
        CHECK(n == 0);
    }
    MESSAGE("state hash after " << frames << " frames: ABI " << std::hex << viaAbi << ", C++ " << viaCpp << std::dec);
    CHECK(viaAbi == viaCpp);
    if (const char* f = std::getenv("KSPCORE_SLICE_HASH_FILE")) {
        std::ifstream in(f);
        std::string line;
        REQUIRE(static_cast<bool>(std::getline(in, line)));
        const uint64_t viaC = std::strtoull(line.c_str(), nullptr, 16);
        MESSAGE("the pure-C ctest wrote " << line);
        CHECK(viaC == viaCpp);
    }
}

TEST_CASE("WP-UE-02 quicksave / quickload through the ABI: F5 state saved, the flight scene torn down and rebuilt from the file, the vessel back where it was") {
    if (!GameAvailable()) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    const kspcore_tests::HygieneProbe probe;
    kspcore_sim* sim = kspcore_sim_create();
    REQUIRE(sim != nullptr);
    std::error_code ec;
    fs::remove_all(fs::path(p.saves) / "wpue02_qs", ec);  // a clean save folder: no quicksave from an earlier run
    REQUIRE(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "wpue02_qs") == 1);
    CHECK(kspcore_game_has_quicksave(sim) == 0);
    REQUIRE(kspcore_game_launch_craft(sim, p.craft.c_str(), "LaunchPad") == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    REQUIRE(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    Script script;
    script.settle = 130;
    int32_t down[3], held[1];
    auto activeOf = [](const kspcore_snapshot_view* s) -> const kspcore_vessel_state* {
        for (uint32_t i = 0; i < s->vessel_count; ++i)
            if ((s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) != 0) return &s->vessels[i];
        return nullptr;
    };
    // on the pad at rest (KSP refuses a quicksave under thrust, FlightGlobals.ClearToSave)
    for (int k = 0; k < 120; ++k) {
        const kspcore_input_frame in = script.Frame(k, down, held);
        REQUIRE(kspcore_input_set_frame(sim, &in) == 1);
        REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    const kspcore_vessel_state* v = activeOf(s);
    REQUIRE(v != nullptr);
    const double altSaved = v->altitude;
    const double utSaved = s->frame.ut;
    CHECK(v->situation == 4);  // PRELAUNCH
    REQUIRE(kspcore_game_quicksave(sim) == 1);
    CHECK(kspcore_game_has_quicksave(sim) == 1);
    for (int k = 120; k < 320; ++k) {
        const kspcore_input_frame in = script.Frame(k, down, held);
        REQUIRE(kspcore_input_set_frame(sim, &in) == 1);
        REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    v = activeOf(kspcore_snapshot(sim));
    REQUIRE(v != nullptr);
    CHECK(v->altitude > altSaved + 20.0);  // lifted off after the quicksave
    // quickload: the scene load is requested (event), the old scene goes at the next frame, the shell answers kspcore_scene_loaded
    LogLines().clear();
    kspcore_set_log_callback(&CaptureLog, nullptr);
    REQUIRE(kspcore_game_quickload(sim) == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    s = kspcore_snapshot(sim);
    bool requested = false;
    for (uint32_t i = 0; i < s->event_count; ++i) requested = requested || (s->events[i].kind == KSPCORE_EVENT_SCENE_LOAD_REQUESTED && s->events[i].a == KSPCORE_SCENE_FLIGHT);
    CHECK(requested);
    CHECK(s->vessel_count == 0);
    const int loaded = kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT);
    kspcore_set_log_callback(nullptr, nullptr);
    INFO(std::string(kspcore_last_error()));
    for (const std::string& l : LogLines()) INFO(l);
    REQUIRE(loaded == 1);
    for (int k = 0; k < 5; ++k) REQUIRE(kspcore_frame(sim, 0.02) == 1);
    s = kspcore_snapshot(sim);
    v = activeOf(s);
    REQUIRE(v != nullptr);
    MESSAGE("quicksaved on the pad at altitude " << altSaved << " m, UT " << utSaved << "; reloaded: altitude " << v->altitude << " m, UT " << s->frame.ut << ", " << v->part_count
                                      << " parts, " << s->vessel_count << " vessel(s)");
    CHECK(v->part_count == 153);
    CHECK(std::fabs(s->frame.ut - (utSaved + 5 * 0.02)) < 1e-3);  // the saved UT plus the five frames run since the reload
    CHECK(std::fabs(v->altitude - altSaved) < 1.0);  // back on the pad
    kspcore_sim_destroy(sim);
    std::string what;
    const size_t n = probe.Leaks(&what);
    INFO(what);
    CHECK(n == 0);
}

TEST_CASE("WP-UE-02 revert to launch through the ABI: the flight is torn down and the vessel is on the pad again") {
    if (!GameAvailable()) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    const kspcore_tests::HygieneProbe probe;
    kspcore_sim* sim = kspcore_sim_create();
    REQUIRE(sim != nullptr);
    REQUIRE(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "wpue02_rv") == 1);
    REQUIRE(kspcore_game_launch_craft(sim, p.craft.c_str(), "LaunchPad") == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    REQUIRE(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    Script script;
    script.settle = 40;  // FlightDriver.PostInit saves the revert state after 15 frames (FlightDriver.cs:376)
    int32_t down[3], held[1];
    for (int k = 0; k < 160; ++k) {
        const kspcore_input_frame in = script.Frame(k, down, held);
        REQUIRE(kspcore_input_set_frame(sim, &in) == 1);
        REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    const kspcore_vessel_state* v = nullptr;
    for (uint32_t i = 0; i < s->vessel_count; ++i)
        if ((s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) != 0) v = &s->vessels[i];
    REQUIRE(v != nullptr);
    CHECK(v->altitude > 110.0);  // in the air
    REQUIRE(kspcore_game_revert_to_launch(sim) == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    CHECK(kspcore_snapshot(sim)->vessel_count == 0);
    const int loaded = kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT);
    INFO(std::string(kspcore_last_error()));
    REQUIRE(loaded == 1);
    for (int k = 0; k < 30; ++k) REQUIRE(kspcore_frame(sim, 0.02) == 1);
    s = kspcore_snapshot(sim);
    v = nullptr;
    for (uint32_t i = 0; i < s->vessel_count; ++i)
        if ((s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) != 0) v = &s->vessels[i];
    REQUIRE(v != nullptr);
    MESSAGE("after the revert: altitude " << v->altitude << " m, situation " << v->situation << ", " << v->part_count << " parts, UT " << s->frame.ut);
    CHECK(v->part_count == 153);
    CHECK(v->altitude < 103.0);
    CHECK(v->situation == 4);  // PRELAUNCH
    kspcore_sim_destroy(sim);
    std::string what;
    const size_t n = probe.Leaks(&what);
    INFO(what);
    CHECK(n == 0);
}

TEST_CASE("WP-UE-02 the stock Kerbal X launches from the pad through the ABI: 73 parts, the throttle key and the stage key lift it") {
    if (!GameAvailable()) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    const std::string kerbalX = std::string(KSPCORE_PROJECT_ROOT) + "/harness/inputs/Ships/VAB/Kerbal X.craft";
    if (!fs::exists(kerbalX)) return;
    kspcore_sim* sim = kspcore_sim_create();
    REQUIRE(sim != nullptr);
    REQUIRE(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "wpue02_kx") == 1);
    const int launched = kspcore_game_launch_craft(sim, kerbalX.c_str(), "LaunchPad");
    INFO(std::string(kspcore_last_error()));
    REQUIRE(launched == 1);
    REQUIRE(kspcore_frame(sim, 0.02) == 1);
    LogLines().clear();
    kspcore_set_log_callback(&CaptureLog, nullptr);
    const int loaded = kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT);
    kspcore_set_log_callback(nullptr, nullptr);
    INFO(std::string(kspcore_last_error()));
    for (const std::string& l : LogLines()) INFO(l);
    REQUIRE(loaded == 1);
    Script script;
    script.settle = 60;
    int32_t down[3], held[1];
    double alt0 = 0.0, alt1 = 0.0;
    uint32_t parts = 0, partsBefore = 0;
    for (int k = 0; k < 400; ++k) {
        const kspcore_input_frame in = script.Frame(k, down, held);
        REQUIRE(kspcore_input_set_frame(sim, &in) == 1);
        REQUIRE(kspcore_frame(sim, 0.02) == 1);
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        for (uint32_t i = 0; i < s->vessel_count; ++i)
            if ((s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) != 0) {
                if (k == 59) {
                    alt0 = s->vessels[i].altitude;
                    partsBefore = s->vessels[i].part_count;
                }
                if (k == 399) alt1 = s->vessels[i].altitude;
                parts = s->vessels[i].part_count;
            }
    }
    MESSAGE("Kerbal X: " << partsBefore << " parts on the pad, " << parts << " after the first stage, altitude " << alt0 << " m before the launch keys, " << alt1 << " m 340 frames after");
    CHECK(partsBefore == 73);
    CHECK(parts == 70);  // the three launch clamps go (the next test looks at them)
    CHECK(alt1 > alt0 + 20.0);
    kspcore_sim_destroy(sim);
}

namespace {
struct PartDeaths {
    std::vector<std::string> names;
    PartDeaths() { ksp::events::GameEvents::onPartDie.Add(this, &PartDeaths::OnDie); }
    ~PartDeaths() { ksp::events::GameEvents::onPartDie.Remove(this, &PartDeaths::OnDie); }
    void OnDie(ksp::Part* p) { names.push_back(p->partInfo->name); }
};
double HeightOf(const ksp::Part& p) {
    const ksp::CelestialBody& body = *p.vessel->mainBody();
    return (ksp::Vector3d(p.partTransform.position) - body.position).magnitude() - body.Radius;
}
}  // namespace

// The Kerbal X hangs in three TT18-A clamps with its Mainsail 5 m above the pad. Staged without enough thrust it must come down: the clamps
// let go (LaunchClamp.cs OnActivate -> Release) and nothing else holds it. What the crash rule makes of the landing follows from the C#:
// a part whose collision is faster than its crashTolerance explodes (Part.cs:3613 HandleCollision; the Mainsail's is 7 m/s,
// GameData/Squad/Parts/Engine/liquidEngineMainsail_v2/liquidEngineMainsail_v2.cfg:42; the craft upgrade replaces the old liquidEngine1-2).
TEST_CASE("WP-UE-02 the stock Kerbal X staged on the pad below T/W 1: held at the VAB height, falls on its Mainsail; at half throttle it settles unbroken") {
    if (!GameAvailable()) return;
    const std::string kerbalX = std::string(KSPCORE_PROJECT_ROOT) + "/harness/inputs/Ships/VAB/Kerbal X.craft";
    if (!fs::exists(kerbalX)) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    // the pad surface of capture C6 (harness/captures/out2/thermal_step.json: PhysProf-S rests with its root at 79.28840435668826 m, its lowest
    // collider 6.869718 m below), and the root part's height over the VAB floor in the craft file: PutShipToGround keeps the two apart
    const double padSurface = 79.28840435668826 - 6.869718, rootInVab = 23.4957905;
    for (const float throttle : {0.0f, 0.5f}) {
        CAPTURE(throttle);
        ksp::host::GameHost host;
        REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, throttle > 0.0f ? "wpue02_kx_half" : "wpue02_kx_zero"));
        REQUIRE(host.LaunchCraft(kerbalX, "LaunchPad"));
        REQUIRE(host.Frame(0.02));
        REQUIRE(host.SceneLoaded(KSPCORE_SCENE_FLIGHT));
        Script script;
        script.settle = -1;
        int32_t down[3], held[1];
        int frame = 0;
        auto run = [&](int32_t key) {
            kspcore_input_frame in = script.Frame(frame++, down, held);
            if (key != 0) {
                down[0] = key;
                in.keys_down = down;
                in.keys_down_count = 1;
            }
            host.SetInput(in);
            REQUIRE(host.Frame(0.02));
        };
        PartDeaths deaths;
        for (int k = 0; k < 60; ++k) run(0);
        ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
        REQUIRE(v != nullptr);
        CHECK(v->parts.size() == 73);
        // GameSettings.cs:1226 PRELAUNCH_DEFAULT_THROTTLE = 0
        CHECK(v->ctrlState.mainThrottle == 0.0f);
        const double rest = HeightOf(*v->rootPart);
        CHECK(std::fabs(rest - (padSurface + rootInVab)) < 0.05);
        std::vector<std::pair<ksp::Part*, double>> clamps;
        for (ksp::Part* q : v->parts)
            if (q->partInfo->name == "launchClamp1") clamps.emplace_back(q, HeightOf(*q));
        REQUIRE(clamps.size() == 3);
        // the clamps hold it to the world (LaunchClamp.cs:268 SetJoint: every axis locked, no break limit), not only over the pad: twice its
        // weight pulling up for half a second does not move it
        const ksp::Vector3d up = (ksp::Vector3d(v->rootPart->partTransform.position) - v->mainBody()->position).normalized();
        for (int k = 0; k < 25; ++k) {
            for (ksp::Part* q : v->parts)
                ksp::ModuleDecouplerBase::addForce(*q, (up * (2.0 * 9.81 * static_cast<double>(q->fields.mass + q->GetResourceMass()))).ToVector3f());
            run(0);
        }
        CHECK(std::fabs(HeightOf(*v->rootPart) - rest) < 1e-3);
        CHECK(v->parts.size() == 73);

        ksp::FlightInputHandler::state.mainThrottle = throttle;
        run(kKeySpace);
        double mass = 0.0;
        for (ksp::Part* q : v->parts) mass += q->fields.mass + q->GetResourceMass();
        CHECK(v->parts.size() == 70);
        CHECK(std::fabs(mass - 128.65499877929688) < 3e-5);  // C5's stage 7 start mass (tests/data/wpue02_kerbal_x_stages.csv 4300A7AE), three kerbals in it
        // down to the ground: free fall takes sqrt(2 * 5.1 / 9.81) = 1.0 s, at T/W 0.95 it takes 5 s
        double fastest = 0.0, lowest = rest;
        const int frames = throttle > 0.0f ? 320 : 70;
        for (int k = 0; k < frames; ++k) {
            run(0);
            const double h = HeightOf(*v->rootPart);
            fastest = std::max(fastest, (lowest - h) / 0.02);
            lowest = std::min(lowest, h);
        }
        const auto mainsails = std::count(deaths.names.begin(), deaths.names.end(), "liquidEngineMainsail.v2");
        MESSAGE("throttle " << throttle << ": root at " << rest << " m, " << mass << " t after staging, sinks " << rest - lowest << " m, up to " << fastest
                            << " m/s, then " << v->parts.size() << " parts, " << deaths.names.size() << " died, landed " << v->Landed);
        for (const auto& [q, h] : clamps) {
            CHECK(q->vessel != v);
            CHECK(std::fabs(HeightOf(*q) - h) < 0.01);  // a released clamp stays where it stands
        }
        CHECK(rest - lowest > 4.9);
        if (throttle == 0.0f) {
            CHECK(fastest > 7.0);
            CHECK(mainsails == 1);
        } else {
            CHECK(fastest < 7.0);
            CHECK(deaths.names.empty());
            CHECK(v->parts.size() == 70);
            CHECK(v->Landed);
        }
    }
}

// WP-UE-02e item 4: the hosted flight attaches CelestialBody.pqsController. The expected heights are the running game's, from
// harness/captures/out2/terrain_height.json (the same samples tests/test_terrain.cpp pins): Kerbin at the KSC (scene_probe h_ksc), the
// vessel position of the capture's provenance, and the Mun at (-82, 102) with no quads built there.
TEST_CASE("WP-UE-02e hosted flight: every body has its PQS, and terrain heights under the vessel come from it") {
    if (!GameAvailable()) return;
    const Paths p;
    ProcessGuard pg(p);
    REQUIRE(pg.ok);
    ksp::host::GameHost host;
    REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, "wpue02e_pqs"));
    REQUIRE(host.LaunchCraft(p.craft, "LaunchPad"));
    REQUIRE(host.Frame(0.02));
    REQUIRE(host.SceneLoaded(KSPCORE_SCENE_FLIGHT));
    const Script script;
    int32_t down[3], held[1];
    for (int k = 0; k < 60; ++k) {
        host.SetInput(script.Frame(k, down, held));
        REQUIRE(host.Frame(0.02));
    }
    REQUIRE(ksp::FlightGlobals::bodies != nullptr);
    ksp::CelestialBody* kerbin = nullptr;
    ksp::CelestialBody* mun = nullptr;
    for (ksp::CelestialBody* b : *ksp::FlightGlobals::bodies) {
        if (b->bodyName == "Kerbin") kerbin = b;
        if (b->bodyName == "Mun") mun = b;
        // PSystem prefab: 15 of the 17 bodies carry a PQS (not the Sun, not Jool)
        CHECK_MESSAGE((b->pqsController != nullptr) == (b->bodyName != "Sun" && b->bodyName != "Jool"), b->bodyName);
    }
    REQUIRE(kerbin != nullptr);
    REQUIRE(mun != nullptr);
    CHECK(kerbin->TerrainAltitude(-0.09720779031430374, -74.55767983607595, true) == 64.78470540174749);
    CHECK(mun->TerrainAltitude(-82.0, 102.0, true) == 205384.67548674063 - mun->Radius);
    // the vessel on the pad: Vessel.PQSAltitude (Vessel.cs:2723) is the sphere's height under it (no longer -1)
    ksp::Vessel* v = ksp::FlightGlobals::ActiveVessel;
    REQUIRE(v != nullptr);
    CHECK(v->PQSAltitude() == kerbin->TerrainAltitude(v->latitude, v->longitude, true));
    CHECK(v->PQSAltitude() > 60.0);
    CHECK(v->PQSAltitude() < v->altitude);
}
