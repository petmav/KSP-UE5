// Test hygiene listener: see test_hygiene.hpp. Set KSP_HYGIENE_TRACE=1 to print what each test case left behind.
#include "test_hygiene.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "ksp/terrain/pqs_cache.hpp"
#include "ksp/ui/settings_screen.hpp"
#include "ksp/career/career_environment.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/career/career_environment.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/contracts/templates.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/physics/collision_enhancer.hpp"
#include "ksp/physics/flight_integrator.hpp"
#include "ksp/events/event_data.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/inventory/construction.hpp"
#include "ksp/fineprint/compatibility.hpp"
#include "ksp/kerbals/experience.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/science/science.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scene_drivers.hpp"

namespace kspcore_tests {
namespace {

using namespace ksp;
namespace LC = ksp::Contracts::Lite;

struct PrefabBaseline {
    std::vector<Vector3d> positions;
    bool taken = false;
};

PrefabBaseline& Baseline() {
    static PrefabBaseline b;
    return b;
}

// Listeners that exist before the first test case (installed by static initialisers of the library) belong to the process
std::map<std::string, size_t>& EventBaseline() {
    static std::map<std::string, size_t> m;
    return m;
}

void TakeBaseline() {
    PrefabBaseline& b = Baseline();
    if (b.taken) return;
    for (const CelestialBodyPrefab& p : KerbolSystemPrefab().bodies) b.positions.push_back(p.body.position);
    b.taken = true;
    ksp::events::BaseGameEvent::ForEachRegistered([](ksp::events::BaseGameEvent& e) { EventBaseline()[e.EventName()] = e.ListenerCount(); });
}

bool Trace() {
    static const bool on = std::getenv("KSP_HYGIENE_TRACE") != nullptr;
    return on;
}

size_t g_leaks = 0;  // WP-UE-02: the differences Restore() found (HygieneLeaks)

void Report(const char* what, const std::string& test) {
    ++g_leaks;
    if (Trace()) std::fprintf(stderr, "[hygiene] %s left by: %s\n", what, test.c_str());
}

// Compares the live state with the baseline; returns the number of differences found (and fixes them).
void Restore(const std::string& test) {
    TakeBaseline();
    const PrefabBaseline& b = Baseline();
    size_t i = 0;
    for (const CelestialBodyPrefab& p : KerbolSystemPrefab().bodies) {
        CelestialBody& body = const_cast<CelestialBody&>(p.body);
        if (i < b.positions.size() && !(body.position == b.positions[i])) {
            Report("KerbolSystemPrefab body position", test);
            body.position = b.positions[i];
        }
        ++i;
    }
    SaveEnvironment::Reset();
    // WP-29f: ShipConstruction.env.CurrentGame stands for HighLogic.CurrentGame (the C# has one static), so a pointer a case leaves there
    // outlives its game; WP-UE-03's use after free was one (STATUS, "Two order leaks"; the host now clears its own). editorShip likewise.
    if (ShipConstruction::env.CurrentGame != nullptr || ShipConstruction::env.editorShip != nullptr) {
        Report("ShipConstruction.env.CurrentGame / editorShip", test);
        ShipConstruction::env.CurrentGame = nullptr;
        ShipConstruction::env.editorShip = nullptr;
    }
    // WP-FIX-16: a manifest on a case's stack (random order 27 once crashed in the inventory host, which reads it in the editor)
    if (ShipConstruction::ShipManifest != nullptr || FlightDriver::newShipManifest != nullptr) {
        Report("ShipConstruction.ShipManifest / FlightDriver.newShipManifest", test);
        ShipConstruction::ShipManifest = nullptr;
        FlightDriver::newShipManifest = nullptr;
    }
    ShipConstruction::shipManifestOwner.reset();
    // WP-29f: GameSettings.configFilePath is what WriteCfg writes; a host case's Awake leaves it inside the game root (testdata/GameData-mirror,
    // once committed by accident). Every case starts with none (WriteCfg then writes nothing), and a settings.cfg left in the repository's
    // mirror is reported and removed (a real game root is never touched)
    GameSettings::configFilePath.clear();
    if (const std::filesystem::path root = ksp::testing::GameRoot(); root.string().rfind(KSPCORE_TESTDATA_DIR, 0) == 0) {
        std::error_code ec;
        if (std::filesystem::remove(root / "settings.cfg", ec)) Report("settings.cfg in the testdata game root", test);
    }
    // WP-20g: GameSettings at KSP's defaults in every case. KSP runs GameSettings.Awake (SetDefaultValues, GameSettings.cs:1529) once
    // when the game starts, so no code of the game sees the C# field initialisers (0 / false / null for most of the 447 fields); a host
    // does the same (GameSettings::Awake). Before this, the statics were 0 until a case ran SetDefaultValues (WP-50's InputFixture) and kept
    // whatever a case left: the WP-29c rover rode at 0.493 or 0.508 depending on the order, the anchor statics were 0 in the WP-20b / 19b /
    // 20d scenes. The input objects SetDefaultValues does not make (INPUT_DEVICES: GameSettings.Awake; the axis speed-multiplier list) and
    // the parsed keyboard layouts are reset to "not made yet", as WP-50's InputFixture does.
    GameSettings::OnDestroy();  // a case that ran GameSettings::Awake: its instance goes (fetch, the onGameStateSaved listener)
    GameSettings::SetDefaultValues();
    GameSettings::AXIS_INCREMENTAL_SPEED_MULTIPLIER_VALUES.reset();
    GameSettings::INPUT_DEVICES.reset();
    GameSettings::layoutConfigNodes.Clear();
    GameSettings::overrideSettings = false;
    GameSettings::saveOnGameSave = false;
    GameSettings::readOnlySettingsPath.clear();
    GameSettings::settingsFileOverride.clear();  // WP-50b: a shell's own settings.cfg, the preset hooks and the preset list
    GameSettings::host = GameSettings::Host{};
    PQSCache::PresetList.reset();
    ksp::ui::SettingsScreen::ResetStatics();
    // EVAConstructionModeController::hooks is static and test lambdas capture their stack locals: a hook left behind is a
    // use-after-return in the next case that opens the construction panel (found as a g++ SIGSEGV in test_construction_flow.cpp)
    ksp::EVAConstructionModeController::hooks = ksp::EVAConstructionModeController::Hooks{};
    // AutopilotSkill / RepairSkill.SkillsReadable (C# static initialisers over Localizer.Format)
    ksp::Experience::Effects::ReadableSkillsCache::ResetForTests();
    // ResearchAndDevelopment.experiments (ResearchAndDevelopment.cs:21) is filled on first use from the GameDatabase of that moment:
    // a test that asked before its database was wired would leave an empty cache for the next one
    ResearchAndDevelopment::ResetStatics();
    KSP::Localization::Localizer::Shutdown();  // a test that formats #autoLOC tags loads the dictionary itself (LocalizerScope)
    // the per-module-class ReflectedAttributes.isStageable (PartModule.cs:25) is shared by every instance and written by
    // ModuleServiceModule / ModuleJettison.UpdateStaging and the decouplers (faithful to KSP, so a test must not leak it)
    PartModule::ResetReflectedAttributesForTests();
    // the contract template seams (FP::InstallAll() fills them, World38 only installs FP::Install(): a stale hook changes
    // what ExplorationContract unlocks)
    ksp::Contracts::Templates::TemplateEnvironment::Reset();
    // WP-FIX-16: a coroutine a case leaves in the process-wide schedulers runs in the next case that advances a frame, when the objects it uses
    // are gone (unit.random_order.42 crashed so on GitHub), and a scheduler of the case's own must not stay the target of later ones
    if (CoroutineScheduler* const own = std::exchange(CareerEnvironment::Current().scheduler, nullptr); own != nullptr) Report("CareerEnvironment scheduler", test);
    if (CoroutineScheduler* const own = std::exchange(ScienceEnvironment::scheduler, nullptr); own != nullptr) Report("ScienceEnvironment scheduler", test);
    if (CoroutineScheduler* const own = std::exchange(HighLogic::scheduler, nullptr); own != nullptr) Report("HighLogic scheduler", test);
    for (CoroutineScheduler* const shared : {&CareerEnvironment::Current().Scheduler(), &ScienceEnvironment::Scheduler()}) {
        if (shared->Pending() != 0) Report("coroutines in a process-wide scheduler", test);
        *shared = CoroutineScheduler();
    }
    if (FlightGlobals::ready || FlightGlobals::ActiveVessel != nullptr || !FlightGlobals::VesselsLoaded.empty() ||
        FlightGlobals::currentMainBody != nullptr || FlightGlobals::overrideOrbit) {
        Report("FlightGlobals state", test);
        FlightGlobals::ready = false;
        FlightGlobals::ActiveVessel = nullptr;
        FlightGlobals::VesselsLoaded.clear();
        FlightGlobals::currentMainBody = nullptr;
        FlightGlobals::overrideOrbit = false;
    }
    // FlightGlobals' navball speed modes (FlightGlobals.cs:128-130) follow the active vessel's altitude in every FlightGlobals.Update (a flight
    // scene with a vessel in orbit leaves Orbit; WP-19a's FlightGlobals tick case expects the Surface default); FlightIntegrator.ActiveVesselFI
    // (WP-20d) is a static pointer to a vessel module of the last scene
    if (FlightGlobals::speedDisplayMode() != FlightGlobals_SpeedDisplayModes::Surface) Report("FlightGlobals speed mode", test);
    FlightGlobals::ResetSpeedModesForTests();
    ksp::physics::FlightIntegrator::ActiveVesselFI = nullptr;
    // WP-20e: the collision statics (CheatOptions.NoCrashDamage, the FX / wheel-damage hooks, CollisionEnhancer.bypass)
    ksp::PartContactEnvironment::Reset();
    ksp::physics::CollisionEnhancer::bypass = false;
    // InputLockManager's lock stack and mask (InputLockManager.cs:8-10) are static: a lock a case leaves behind (WP-32's parachute-state walk
    // enters KerbalEVA states that set ControlPanelLock_<id> without their OnLeave) blocks VESSEL_SWITCHING and the ship controls in every
    // later case (WP-19a's VesselSwitching.Update returned nothing after it under --order-by=rand -rs=27)
    if (InputLockManager::lockMask != 0 || InputLockManager::lockStack.Count() != 0) {
        ++g_leaks;
        if (Trace()) std::fprintf(stderr, "[hygiene] InputLockManager locks %s left by: %s\n", InputLockManager::PrintLockStack().c_str(), test.c_str());
        InputLockManager::Reset();
    }
    // GameEvents / any named event: a listener holds a raw pointer to its target, so one left behind by a destroyed
    // object is a dangling call for every later test that fires the event (and a live one changes what it sees)
    ksp::events::BaseGameEvent::ForEachRegistered([&](ksp::events::BaseGameEvent& e) {
        const auto it = EventBaseline().find(e.EventName());
        const size_t keep = it == EventBaseline().end() ? 0 : it->second;
        if (e.ListenerCount() <= keep) return;
        ++g_leaks;
        if (Trace()) std::fprintf(stderr, "[hygiene] event %s: %zu listener(s) left by: %s\n", e.EventName().c_str(), e.ListenerCount() - keep, test.c_str());
        e.TruncateListenersForTests(keep);
    });
    // WP-FIX-18: CareerEnvironment's own coroutine queue (HighLogic::Scheduler() falls back to it). A routine a case leaves waiting holds the
    // case's objects: UpgradeableFacility.SetLevel starts waitForLevelSpawn (UpgradeableFacility.cs:85-103), WP-54d's PRELAUNCH case never
    // advances a frame, and the next case that did resumed it on a facility that was gone (a SIGSEGV in WP-12d's KSC case, not in every run,
    // under --order-by=rand -rs=27). A scheduler a case set belongs to that case: not read here, it may be gone
    CareerEnvironment& career = CareerEnvironment::Current();
    if (career.scheduler != nullptr || career.Scheduler().Pending() != 0) {
        ++g_leaks;
        if (Trace())
            std::fprintf(stderr, "[hygiene] CareerEnvironment: %s left by: %s\n",
                         career.scheduler != nullptr ? "a scheduler" : (std::to_string(career.Scheduler().Pending()) + " waiting coroutine(s)").c_str(), test.c_str());
        CareerEnvironment::Reset();
    }
    // CompatibilityUtilities.majorVersion / minorVersion / revisionVersion (CompatibilityUtilities.cs:9-13) start at int.MaxValue
    // ("not an old save"); OldCareerSave overwrites them with the version of the save it was asked about
    if (LC::CompatibilityUtilities::majorVersion != 2147483647 || LC::CompatibilityUtilities::minorVersion != 2147483647 ||
        LC::CompatibilityUtilities::revisionVersion != 2147483647) {
        Report("CompatibilityUtilities version", test);
        LC::CompatibilityUtilities::majorVersion = LC::CompatibilityUtilities::minorVersion = LC::CompatibilityUtilities::revisionVersion = 2147483647;
    }
}

struct HygieneListener : doctest::IReporter {
    explicit HygieneListener(const doctest::ContextOptions&) {}
    std::string current;
    void report_query(const doctest::QueryData&) override {}
    void test_run_start() override { TakeBaseline(); }
    void test_run_end(const doctest::TestRunStats&) override {}
    void test_case_start(const doctest::TestCaseData& tc) override {
        current = tc.m_name;
        Restore("(before the test case) " + current);
    }
    void test_case_reenter(const doctest::TestCaseData&) override {}
    void test_case_end(const doctest::CurrentTestCaseStats&) override { Restore(current); }
    void test_case_exception(const doctest::TestCaseException&) override {}
    void subcase_start(const doctest::SubcaseSignature&) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData&) override {}
    void log_message(const doctest::MessageData&) override {}
    void test_case_skipped(const doctest::TestCaseData&) override {}
};

}  // namespace

void ResetSharedTestState() { Restore("(explicit)"); }

HygieneProbe::HygieneProbe() {
    TakeBaseline();
    ksp::events::BaseGameEvent::ForEachRegistered([&](ksp::events::BaseGameEvent& e) { listeners_[e.EventName()] = e.ListenerCount(); });
}

// The checks of Restore() that report, without putting anything back (a sim that was made and destroyed after this probe was taken)
size_t HygieneProbe::Leaks(std::string* what) const {
    size_t n = 0;
    auto note = [&](const std::string& s) {
        ++n;
        if (what != nullptr) *what += s + "; ";
    };
    const PrefabBaseline& b = Baseline();
    size_t i = 0;
    for (const CelestialBodyPrefab& p : KerbolSystemPrefab().bodies) {
        if (i < b.positions.size() && !(p.body.position == b.positions[i])) note("KerbolSystemPrefab body position " + std::to_string(i));
        ++i;
    }
    if (FlightGlobals::ready || FlightGlobals::ActiveVessel != nullptr || !FlightGlobals::VesselsLoaded.empty() || FlightGlobals::currentMainBody != nullptr ||
        FlightGlobals::overrideOrbit)
        note("FlightGlobals state");
    if (FlightGlobals::speedDisplayMode() != FlightGlobals_SpeedDisplayModes::Surface) note("FlightGlobals speed mode");
    if (ksp::physics::FlightIntegrator::ActiveVesselFI != nullptr) note("FlightIntegrator::ActiveVesselFI");
    if (InputLockManager::lockMask != 0 || InputLockManager::lockStack.Count() != 0) note("InputLockManager locks");
    if (GameSettings::Ready()) note("GameSettings instance");
    ksp::events::BaseGameEvent::ForEachRegistered([&](ksp::events::BaseGameEvent& e) {
        const auto it = listeners_.find(e.EventName());
        const size_t keep = it == listeners_.end() ? 0 : it->second;
        if (e.ListenerCount() > keep) note("event " + e.EventName() + ": " + std::to_string(e.ListenerCount() - keep) + " listener(s)");
    });
    return n;
}

size_t HygieneLeaks(const std::string& who) {
    const size_t before = g_leaks;
    Restore(who);
    return g_leaks - before;
}

void LoadStockLocalizer() {
    KSP::Localization::Localizer::Shutdown();
    KSP::Localization::Localizer::Init();
    ConfigNode::NodePtr root = ConfigNode::Load(ksp::testing::GameRoot() + "/GameData/Squad/Localization/dictionary.cfg");
    REQUIRE(root);
    std::vector<ConfigNode*> nodes{root->GetNode("Localization")};
    KSP::Localization::Localizer::Instance()->AddTagValuesForLanguage(nodes, "en-us");
}

LocalizerScope::~LocalizerScope() { KSP::Localization::Localizer::Shutdown(); }

// ctest runs one case in several processes at once: below %TEMP% each process needs a folder of its own (test_scratch.hpp, or a random name)
TEST_CASE("test hygiene: no test keeps its files in a fixed folder below %TEMP%") {
    const std::string call = std::string("temp_directory") + "_path";
    int files = 0, calls = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(std::filesystem::path(KSPCORE_PROJECT_ROOT) / "core" / "tests")) {
        const std::string ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".hpp" && ext != ".c" && ext != ".h") continue;
        ++files;
        std::ifstream in(entry.path());
        int number = 0;
        for (std::string line; std::getline(in, line);) {
            ++number;
            if (line.find(call) == std::string::npos) continue;
            ++calls;
            INFO(entry.path().filename().string() << ":" << number << ": " << line);
            CHECK((line.find("random_device{}()") != std::string::npos || line.find("std::to_string(rd())") != std::string::npos));
        }
    }
    CHECK(files > 100);
    CHECK(calls > 0);
}

}  // namespace kspcore_tests

DOCTEST_REGISTER_LISTENER("hygiene", 1, kspcore_tests::HygieneListener);
