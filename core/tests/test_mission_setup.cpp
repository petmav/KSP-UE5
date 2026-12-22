// WP-54d: the parts of MissionSystem that touch files and scenes: LoadMission, SetupCraftSaveFiles, GenerateBriefingDialogNode,
// SetupMissionGame, SetupFlight, CreateCheckpoint, setVesselOrbit, the LANDED / ORBITING branches of ConstructShip and the FLIGHT /
// TRACKSTATION branches of ActionCreateVessel.Fire. Values come from tools/wp54d/ref54d.py (written from the C#) or are the C#'s order of
// calls and files (MissionSystem.cs, ActionCreateVessel.cs). Every file is written below a temporary directory. The .mission files are
// SYNTHETIC: the stock ones in the mirror (Squad/Missions/*/persistent.mission) are empty.
#include "mission_world54d.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include <nlohmann/json.hpp>

#include "ksp/missions/mission_actions.hpp"
#include "ksp/missions/mission_tests.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/util/ksp_util.hpp"

using namespace ksp::mtest54d;
using ksp::events::GameEvents;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

using Env = Runtime::MissionSystemEnvironment;
using SEnv = LT::PreBuiltSpawnEnvironment;
using Start = VesselLocation::VesselStartSituations;

const json& Ref() {
    static const json ref = [] {
        std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wp54d_reference.json", std::ios::binary);
        return json::parse(in);
    }();
    return ref;
}

void Write(const std::string& path, const std::string& text) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
std::string Read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
std::vector<std::string> Listing(const std::string& root, bool directories) {
    std::vector<std::string> out;
    if (!fs::is_directory(root)) return out;
    for (const auto& e : fs::recursive_directory_iterator(root))
        if (directories ? e.is_directory() : e.is_regular_file()) out.push_back(fs::relative(e.path(), root).generic_string());
    std::sort(out.begin(), out.end());
    return out;
}

// SpawnWorld54d with the game's root folder below %TEMP%: saves/ and Missions/ are written there
struct SetupWorld54d : SpawnWorld54d {
    std::string root;
    std::string oldData, oldRoot;
    Sys system;
    std::vector<std::string> log;
    explicit SetupWorld54d(const std::string& tag) {
        const fs::path base = fs::temp_directory_path() / "kspcore_wp54d_setup" / tag;
        fs::remove_all(base);
        fs::create_directories(base / "KSP_x64_Data");
        root = base.generic_string() + "/";
        oldData = KSPUtil::ApplicationDataPath;
        oldRoot = MissionsUtils::Paths::applicationRootPath;
        KSPUtil::ApplicationDataPath = root + "KSP_x64_Data";
        MissionsUtils::Paths::applicationRootPath = root;
        MissionsUtils::Paths::isTestMode = false;
        MissionsEnvironment::createSituationDefaults = true;  // as in the game: a situation has parameters and a roster
        MissionsEnvironment::craftFileBookkeeping = true;     // Mission.Load fills craftFileList from Ships/ (WP-54c)
        Sys::Instance = &system;
        Scene(GameScenes::MAINMENU);
        Env::switchScene = [this](GameScenes s) {
            log.push_back("scene " + std::to_string(static_cast<int>(s)));
            Scene(s);
        };
        Env::loadingMask = [this](const std::string& text) { log.push_back("mask " + text); };
        Env::generateLaunchSites = [this](Mission&) { log.push_back("launchSites"); };
        Env::missionCriticalError = [this](Mission&, const std::string&) { log.push_back("criticalError"); };
    }
    ~SetupWorld54d() {
        ActionCreateEnvironment::createPartNode = nullptr;
        Sys::Instance = nullptr;
        Scene(GameScenes::LOADING);
        KSPUtil::ApplicationDataPath = oldData;
        MissionsUtils::Paths::applicationRootPath = oldRoot;
        MissionsUtils::Paths::isTestMode = false;
        FlightRegistry::ActiveVessel = nullptr;
        FlightRegistry::ready = false;
    }
    static void Scene(GameScenes s) {
        SaveEnvironment::Current().loadedScene = s;
        HighLogic::LoadedSceneIsFlight = s == GameScenes::FLIGHT;
    }
    std::shared_ptr<MissionFileInfo> Info(const std::string& folder) {
        auto info = std::make_shared<MissionFileInfo>();
        info->folderName = folder;
        info->missionType = MissionTypes::User;
        return info;
    }
    // runs a coroutine to its end on the game's scheduler
    bool Run(Enumerator routine, const std::function<bool()>& done) {
        CoroutineScheduler& s = HighLogic::Scheduler();
        s.StartCoroutine(std::move(routine));
        for (int i = 0; i < 400 && !done(); ++i) {
            s.AdvanceFrame(0.25f);
            s.RunDelayedDynamicFrameRate();
            s.RunEndOfFrame();
        }
        return done();
    }
};

// SYNTHETIC mission file: a start node with one docked create-vessel node
struct MissionText {
    std::string startType = "VesselList";
    bool playerCreated = false;
    std::string craftFile = "PhysProf-S.craft";
    bool showBriefing = true;
    std::string banners;
};
const char* const kStartId = "11111111-2222-3333-4444-555555555555";
const char* const kDockId = "66666666-7777-8888-9999-aaaaaaaaaaaa";
std::string Text(const MissionText& m) {
    std::string t = "MISSION\n{\n\tid = 01234567-89ab-cdef-0123-456789abcdef\n\ttitle = Synthetic mission\n\tbriefing = Go to the pad.\n";
    t += "\texpansionVersion = 1.12.0\n" + m.banners + "\tSITUATION\n\t{\n\t\tstartType = " + m.startType + "\n\t\tstartVessel = 4242\n";
    t += "\t\tstartUT = 7200\n\t\tshowBriefing = " + std::string(m.showBriefing ? "True" : "False") + "\n\t}\n\tNODES\n\t{\n";
    t += "\t\tNODE\n\t\t{\n\t\t\ttitle = Start\n\t\t\tid = " + std::string(kStartId) + "\n\t\t\tisStartNode = True\n";
    t += "\t\t\tDOCKEDNODEIDS\n\t\t\t{\n\t\t\t\tnodeID = " + std::string(kDockId) + "\n\t\t\t}\n\t\t}\n";
    t += "\t\tNODE\n\t\t{\n\t\t\ttitle = Spawn\n\t\t\tid = " + std::string(kDockId) + "\n\t\t\tdockParentNodeID = " + kStartId + "\n";
    t += "\t\t\tACTIONS\n\t\t\t{\n\t\t\t\tACTIONMODULE\n\t\t\t\t{\n\t\t\t\t\tname = ActionCreateVessel\n\t\t\t\t\tVESSELSITUATION\n\t\t\t\t\t{\n";
    t += "\t\t\t\t\t\tpersistentId = 4242\n\t\t\t\t\t\tship = Pad vessel\n\t\t\t\t\t\tfocusonSpawn = True\n";
    t += "\t\t\t\t\t\tplayerCreated = " + std::string(m.playerCreated ? "True" : "False") + "\n";
    if (!m.craftFile.empty()) t += "\t\t\t\t\t\tcraftFile = " + m.craftFile + "\n";
    t += "\t\t\t\t\t\tLOCATION\n\t\t\t\t\t\t{\n\t\t\t\t\t\t\tsit = PRELAUNCH\n\t\t\t\t\t\t\tlaunchSite = LaunchPad\n\t\t\t\t\t\t\tfacility = VAB\n";
    t += "\t\t\t\t\t\t}\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";
    return t;
}
void WriteMission(SetupWorld54d& s, const std::string& folder, const MissionText& m) {
    Write(s.root + "Missions/" + folder + "/persistent.mission", Text(m));
    Write(s.root + "Missions/" + folder + "/Ships/VAB/PhysProf-S.craft", Read(s.dir + "/PhysProf-S.craft"));
}

}  // namespace

TEST_CASE("WP-54d LoadMission: a .mission from disk, from the save's scenario node, and the failures") {
    SetupWorld54d s("load");
    MissionText m;
    WriteMission(s, "Synth", m);
    const std::shared_ptr<MissionFileInfo> info = s.Info("Synth");
    CHECK(info->FilePath() == s.root + "Missions/Synth/persistent.mission");
    CHECK(info->SaveFolderPath() == s.root + "saves/missions/Synth/");

    Mission* mission = s.system.LoadMission(info, false, true);
    REQUIRE(mission != nullptr);
    CHECK(mission->title() == "Synthetic mission");
    CHECK(mission->briefing == "Go to the pad.");
    CHECK(mission->situation->startUT == 7200.0);
    CHECK(mission->situation->startType == MissionSituation::StartTypeEnum::VesselList);
    CHECK(mission->nodes.Count() == 2);
    REQUIRE(mission->startNode() != nullptr);
    CHECK(mission->startNode()->id().ToString() == kStartId);
    REQUIRE(mission->startNode()->dockedNodes.size() == 1);
    VesselSituation* vs = mission->GetVesselSituationByVesselID(4242);
    REQUIRE(vs != nullptr);
    CHECK(vs->craftFile == "PhysProf-S.craft");
    CHECK(vs->location->situation == Start::PRELAUNCH);

    // loadSavedMission: the MISSION node of the save's MissionSystem scenario, else MISSIONTOSTART (MissionSystem.cs:224)
    std::string inner = Text(m);
    inner = inner.substr(inner.find('{') + 1);
    inner = inner.substr(0, inner.rfind('}'));
    auto with = [&](const std::string& title) {
        std::string t = inner;
        t.replace(t.find("title = Synthetic mission"), std::string("title = Synthetic mission").size(), "title = " + title);
        return t;
    };
    Write(info->SaveFolderPath() + "persistent.sfs", "GAME\n{\n\tSCENARIO\n\t{\n\t\tname = MissionSystem\n\t\tMISSIONS\n\t\t{\n\t\t\tMISSION\n\t\t\t{" +
                                                        with("From the scenario") + "}\n\t\t}\n\t}\n\tMISSIONTOSTART\n\t{" + with("To start") + "}\n}\n");
    Mission* fromSave = s.system.LoadMission(info, true, false);
    REQUIRE(fromSave != nullptr);
    CHECK(fromSave->title() == "From the scenario");
    Write(info->SaveFolderPath() + "persistent.sfs", "GAME\n{\n\tMISSIONTOSTART\n\t{" + with("To start") + "}\n}\n");
    Mission* toStart = s.system.LoadMission(info, true, false);
    REQUIRE(toStart != nullptr);
    CHECK(toStart->title() == "To start");
    Write(info->SaveFolderPath() + "persistent.sfs", "GAME\n{\n}\n");
    CHECK(s.system.LoadMission(info, true, false) == nullptr);
    CHECK(s.system.LoadMission(s.Info("Nothing"), false, true) == nullptr);
    CHECK_FALSE(s.system.AddMission(s.Info("Nothing")));
    const size_t before = s.system.missions.size();
    CHECK(s.system.AddMission(info));
    CHECK(s.system.missions.size() == before + 1);
}

TEST_CASE("WP-54d SetupCraftSaveFiles: the craft and banner files under the mission's save folder") {
    SetupWorld54d s("craft");
    const json& ref = Ref()["craftCopy"];
    MissionText m;
    m.banners = "\tbannerMenu = default.png\n\tbannerSuccess = default.png\n";
    Write(s.root + "Missions/Synth/persistent.mission", Text(m));
    for (const json& p : ref["inputs"]) Write(s.root + "Missions/Synth/" + p.get<std::string>(), p.get<std::string>());
    const std::shared_ptr<MissionFileInfo> info = s.Info("Synth");

    s.system.SetupCraftSaveFiles(*info);
    const std::string save = info->SaveFolderPath();
    const auto files = ref["files"].get<std::vector<std::string>>();
    CHECK(Listing(save, false) == files);
    std::vector<std::string> dirs = Listing(save, true);
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(), [](const std::string& d) { return d == "Ships" || d == "Banners"; }), dirs.end());
    CHECK(dirs == ref["dirs"].get<std::vector<std::string>>());
    for (const std::string& f : files) CHECK(Read(save + f) == f);

    // with a save, the banners are the saved mission's (MissionFileInfo.cs:62: SimpleMission loads with HasSave)
    MissionText savedText;
    savedText.banners = "\tbannerMenu = saved.png\n";
    std::string inner = Text(savedText);
    Write(save + "persistent.sfs", "GAME\n{\n\tMISSIONTOSTART\n\t{" + inner.substr(inner.find('{') + 1, inner.rfind('}') - inner.find('{') - 1) + "}\n}\n");
    Write(s.root + "Missions/Synth/Banners/Menu/saved.png", "saved");
    s.system.SetupCraftSaveFiles(*info);
    CHECK(Read(save + "Banners/Menu/saved.png") == "saved");

    // no folders in the mission: nothing is written
    Write(s.root + "Missions/Empty/persistent.mission", Text(m));
    s.system.SetupCraftSaveFiles(*s.Info("Empty"));
    CHECK_FALSE(fs::exists(s.Info("Empty")->SaveFolderPath()));
}

TEST_CASE("WP-54d GenerateBriefingDialogNode: the docked dialog node, and the node ids the mission saves") {
    SetupWorld54d s("briefing");
    MissionText m;
    WriteMission(s, "Synth", m);
    Mission* mission = s.system.LoadMission(s.Info("Synth"), false, true);
    REQUIRE(mission != nullptr);
    const int nodes = mission->nodes.Count();
    s.system.GenerateBriefingDialogNode(*mission);
    REQUIRE(mission->nodes.Count() == nodes + 1);
    CHECK(mission->briefingNodeActive);
    REQUIRE(mission->startNode()->dockedNodes.size() == 2);
    MENode* dialog = mission->startNode()->dockedNodes.back();
    CHECK(dialog->Title() == "MissionBriefingMessage");
    CHECK(dialog->dockParentNode == mission->startNode());
    REQUIRE(dialog->actionModules.size() == 1);
    auto* action = dynamic_cast<Actions::ActionDialogMessage*>(dialog->actionModules[0].get());
    REQUIRE(action != nullptr);
    CHECK(action->messageHeading == KSP::Localization::Localizer::Format("#autoLOC_8002028"));
    CHECK(action->messageHeading != "#autoLOC_8002028");  // the stock dictionary has the text
    CHECK(action->message == "Go to the pad.");
    CHECK(action->isBriefingMessage);
    CHECK(action->autoGrowDialogHeight);
    // MENode.Save of the start node lists both docked ids, the new one last
    ConfigNode start("NODE");
    mission->startNode()->Save(start);
    REQUIRE(start.GetNode("DOCKEDNODEIDS") != nullptr);
    const std::vector<std::string> ids = start.GetNode("DOCKEDNODEIDS")->GetValuesList("nodeID");
    REQUIRE(ids.size() == 2);
    CHECK(ids[0] == kDockId);
    CHECK(ids[1] == dialog->id().ToString());

    MissionText quiet;
    quiet.showBriefing = false;
    WriteMission(s, "Quiet", quiet);
    Mission* other = s.system.LoadMission(s.Info("Quiet"), false, true);
    REQUIRE(other != nullptr);
    s.system.GenerateBriefingDialogNode(*other);
    CHECK(other->nodes.Count() == nodes);
    CHECK_FALSE(other->briefingNodeActive);
}

namespace {

// the calls SetupMissionGame makes, in order, with the outcome callbacks
struct Outcome {
    int success = 0, fail = 0;
};
bool Setup(SetupWorld54d& s, const std::string& folder, Outcome& out, bool play = true, bool test = false, bool tracking = false) {
    Enumerator routine = s.system.SetupMissionGame(
        s.Info(folder), play, test,
        [&] {
            ++out.success;
            s.log.push_back("success");
        },
        [&] {
            ++out.fail;
            s.log.push_back("fail");
        },
        "", tracking);
    return s.Run(std::move(routine), [&] { return out.success + out.fail > 0; });
}
std::string Scene(GameScenes g) { return "scene " + std::to_string(static_cast<int>(g)); }

}  // namespace

TEST_CASE("WP-54d SetupMissionGame: a new game with a vessel list, then the same mission with its save") {
    SetupWorld54d s("new");
    MissionText m;
    WriteMission(s, "Synth", m);
    SetupWorld54d::Scene(GameScenes::SPACECENTER);
    const std::string save = s.root + "saves/missions/Synth/";
    std::vector<std::string> analytics;
    MissionsEnvironment::analytics = [&](const std::string& what, Mission*) { analytics.push_back(what); };
    int started = 0;
    auto onStarted = ksp::Delegate<void(Mission*)>::Lambda(&s, [&](Mission*) {
        ++started;
        s.log.push_back("missionStarted");
    });
    GameEvents::Mission::onStarted.Add(onStarted);

    Outcome out;
    REQUIRE(Setup(s, "Synth", out));
    GameEvents::Mission::onStarted.Remove(onStarted);
    std::string joined;
    for (const std::string& line : s.log) joined += line + "|";
    INFO(joined);
    CHECK(out.success == 1);
    // MissionSystem.cs:305-530: mask, main menu, launch sites, SetupFlight under its own mask, StartMission, hide, onSuccess
    CHECK(s.log == std::vector<std::string>{"mask #autoLOC_8002118", Scene(GameScenes::MAINMENU), "launchSites", "mask #autoLOC_8002116",
                                            "missionStarted", "mask ", "success"});
    CHECK(started == 1);
    // :516 HasSave is read after the new save was written
    CHECK(analytics == std::vector<std::string>{"LogMissionStart", "LogSaveGameResumed"});
    CHECK(HighLogic::SaveFolder() == "missions/Synth");
    for (const char* f : {"persistent.sfs", "reset.missionsfs", "lastcreatevesselspawn.missionsfs", "startcreatevesselspawn.missionsfs",
                          "Ships/VAB/PhysProf-S.craft"})
        CHECK_MESSAGE(fs::is_regular_file(save + f), f);
    CHECK(fs::is_directory(save + "Ships/SPH"));
    CHECK(Read(save + "reset.missionsfs") == Read(save + "persistent.sfs"));
    CHECK(Read(save + "lastcreatevesselspawn.missionsfs") == Read(save + "persistent.sfs"));
    CHECK(Read(save + "startcreatevesselspawn.missionsfs") == Read(save + "persistent.sfs"));
    Game* game = HighLogic::CurrentGame();
    REQUIRE(game != nullptr);
    CHECK(game->Mode == Game::Modes::MISSION);
    REQUIRE(game->flightState);
    REQUIRE(game->flightState->protoVessels.size() == 1);
    CHECK(game->flightState->protoVessels[0]->persistentId == 4242);
    CHECK(game->flightState->universalTime == 7200.0);
    REQUIRE(game->missionToStart);
    CHECK(game->missionToStart->GetValue("title") == "Synthetic mission");
    ConfigNode::NodePtr sfs = ConfigNode::Load(save + "persistent.sfs");
    REQUIRE(sfs);
    REQUIRE(sfs->GetNode("GAME") != nullptr);
    CHECK(sfs->GetNode("GAME")->GetValue("Mode") == "MISSION");
    CHECK(sfs->GetNode("GAME")->GetNode("MISSIONTOSTART") != nullptr);

    // second time: the save is loaded and written again; the revert files are not touched
    Write(save + "reset.missionsfs", "kept");
    s.log.clear();
    analytics.clear();
    int loaded = 0;
    auto onLoaded = ksp::Delegate<void(ConfigNode*)>::Lambda(&s, [&](ConfigNode*) {
        ++loaded;
        s.log.push_back("postLoad");
    });
    GameEvents::onGameStatePostLoad.Add(onLoaded);
    Outcome again;
    REQUIRE(Setup(s, "Synth", again));
    GameEvents::onGameStatePostLoad.Remove(onLoaded);
    CHECK(again.success == 1);
    CHECK(s.log == std::vector<std::string>{"mask #autoLOC_8002118", "launchSites", "postLoad", "mask ", "success"});
    CHECK(loaded == 1);
    CHECK(analytics == std::vector<std::string>{"LogSaveGameResumed"});
    CHECK(Read(save + "reset.missionsfs") == "kept");
}

TEST_CASE("WP-54d SetupMissionGame: a player-built vessel stops in the editor; blocked, missing and test-mode missions") {
    SetupWorld54d s("editor");
    std::vector<std::string> analytics;
    MissionsEnvironment::analytics = [&](const std::string& what, Mission*) { analytics.push_back(what); };
    Planetarium::fetch->pause = false;

    MissionText built;
    built.playerCreated = true;
    built.craftFile = "";
    built.startType = "VAB";
    WriteMission(s, "Build", built);
    Outcome out;
    REQUIRE(Setup(s, "Build", out));
    CHECK(out.success == 1);
    CHECK(s.log == std::vector<std::string>{"mask #autoLOC_8002118", "launchSites", "mask ", "success"});
    CHECK(analytics.empty());  // MissionSystem.cs:432 yield break before the analytics
    CHECK_FALSE(Planetarium::fetch->pause);
    const std::string save = s.root + "saves/missions/Build/";
    CHECK(Read(save + "reset.missionsfs") == Read(save + "persistent.sfs"));
    CHECK_FALSE(fs::exists(save + "lastcreatevesselspawn.missionsfs"));
    ConfigNode::NodePtr sfs = ConfigNode::Load(save + "persistent.sfs");
    REQUIRE(sfs);
    ConfigNode* game = sfs->GetNode("GAME");
    REQUIRE(game != nullptr);
    CHECK(game->GetValue("scene") == std::to_string(static_cast<int>(GameScenes::EDITOR)));
    CHECK(game->GetNode("MISSIONTOSTART") != nullptr);
    REQUIRE(HighLogic::CurrentGame() != nullptr);
    CHECK(HighLogic::CurrentGame()->editorFacility == EditorFacility::VAB);
    CHECK(HighLogic::CurrentGame()->Parameters->Editor.startUpMode == 0);

    MissionText blocked;
    blocked.craftFile = "";
    WriteMission(s, "Blocked", blocked);
    s.log.clear();
    Outcome no;
    REQUIRE(Setup(s, "Blocked", no));
    CHECK(no.fail == 1);
    CHECK(s.log == std::vector<std::string>{"mask #autoLOC_8002118", "launchSites", "mask ", "fail"});
    CHECK_FALSE(fs::exists(s.root + "saves/missions/Blocked/persistent.sfs"));

    s.log.clear();
    Outcome none;
    Enumerator routine = s.system.SetupMissionGame(nullptr, true, false, [&] { ++none.success; }, [&] { ++none.fail; });
    REQUIRE(s.Run(std::move(routine), [&] { return none.fail + none.success > 0; }));
    CHECK(none.fail == 1);
    CHECK(s.log.empty());

    // the mission builder's test run: saves/test_missions/, no analytics
    // a current game in MISSION mode would name the folder (Mission.cs:154-180, MissionLoadedFromSFS): back to the career game
    HighLogic::CurrentGame(&s.w.game);
    MissionText test;
    WriteMission(s, "Trial", test);
    analytics.clear();
    Outcome tried;
    REQUIRE(Setup(s, "Trial", tried, true, true));
    CHECK(tried.success == 1);
    CHECK(analytics == std::vector<std::string>{"LogMissionStart"});  // no save-game event in test mode
    CHECK(HighLogic::SaveFolder() == "test_missions/Trial");
    CHECK(fs::is_regular_file(s.root + "saves/test_missions/Trial/persistent.sfs"));
    CHECK_FALSE(fs::exists(s.root + "saves/missions/Trial"));
}

namespace {

// the mission of the placement cases: one create-vessel node per name, the stock craft, at the given situation
struct Spawns {
    std::unique_ptr<Mission> mission;
    std::vector<VesselSituation*> vessels;
    std::vector<ActionCreateVessel*> actions;
};
Spawns MakeSpawns(SetupWorld54d& s, int count) {
    Spawns out;
    VesselSituation* situation = nullptr;
    ActionCreateVessel* action = nullptr;
    out.mission = s.PadMission(situation, action);
    out.vessels.push_back(situation);
    out.actions.push_back(action);
    for (int i = 1; i < count; ++i) {
        MENode* node = MENode::Spawn(out.mission.get());
        out.mission->nodes.Add(node->id(), node);
        action = dynamic_cast<ActionCreateVessel*>(node->AddAction("ActionCreateVessel", nullptr));
        VesselSituation* vs = action->GetVesselSituation();
        vs->playerCreated = false;
        vs->craftFile = "PhysProf-S.craft";
        vs->persistentId = 4242 + i;
        vs->location->situation = Start::PRELAUNCH;
        vs->location->launchSite = "LaunchPad";
        vs->location->facility = EditorFacility::VAB;
        out.vessels.push_back(vs);
        out.actions.push_back(action);
    }
    for (size_t i = 0; i < out.vessels.size(); ++i) out.vessels[i]->vesselName = "Vessel " + std::to_string(i);
    return out;
}

double D(const ConfigNode& n, const char* key) {
    double v = std::numeric_limits<double>::quiet_NaN();
    n.TryGetValue(key, v);
    return v;
}
void Near(double got, double want, double tolerance) {
    CAPTURE(got);
    CAPTURE(want);
    CHECK(std::abs(got - want) <= tolerance);
}
void NearAngle(double got, double want, double tolerance) {
    CAPTURE(got);
    CAPTURE(want);
    CHECK(std::abs(std::remainder(got - want, 360.0)) <= tolerance);
}

// the ORBITING location of one reference row (MissionOrbit.Load reads MNA in radians)
void Orbiting(VesselSituation& vs, const json& c, CelestialBody& body) {
    const std::vector<CelestialBody*> bodies = NodeLibraryEnvironment::Bodies();
    const auto at = std::find(bodies.begin(), bodies.end(), &body);
    REQUIRE(at != bodies.end());
    ConfigNode location("LOCATION");
    location.AddValue("sit", "ORBITING");
    location.AddValue("facility", "VAB");
    ConfigNode& orbit = *location.AddNode("ORBIT");
    for (const auto& [key, name] : {std::pair{"SMA", "sma"}, {"ECC", "ecc"}, {"INC", "inc"}, {"LPE", "argpe"}, {"LAN", "lan"}, {"MNA", "mna"}, {"EPH", "epoch"}})
        orbit.AddValue(key, c[name].get<double>());
    orbit.AddValue("REF", static_cast<int>(at - bodies.begin()));
    vs.location->Load(location);
}

}  // namespace

TEST_CASE("WP-54d MissionSystem.ConstructShip ORBITING: the orbit at the mission's start time, placed where the orbit is now") {
    SetupWorld54d s("orbit");
    CelestialBody& kerbin = *s.kerbin;
    REQUIRE(kerbin.Radius == 600000.0);
    REQUIRE(kerbin.gravParameter == doctest::Approx(3.5316e12).epsilon(1e-9));
    REQUIRE(kerbin.sphereOfInfluence == doctest::Approx(84159286.0).epsilon(1e-6));
    SetupWorld54d::Scene(GameScenes::SPACECENTER);
    int row = 0;
    for (const json& c : Ref()["orbit"]) {
        const int index = row++;
        CAPTURE(index);
        Spawns m = MakeSpawns(s, 1);
        Orbiting(*m.vessels[0], c, kerbin);
        m.mission->situation->startUT = c["startUT"].get<double>();
        Planetarium::SetUniversalTime(c["ut"].get<double>());
        kerbin.inverseRotation = true;  // MissionSystem.cs:1333: cleared for the assembly in the space centre, then restored
        kerbin.CBUpdate();
        s.system.ConstructShip(*m.vessels[0], *m.mission, false);
        INFO(s.system.errorString);
        REQUIRE(s.system.vesselConfigNode);
        CHECK(kerbin.inverseRotation);
        const ConfigNode& v = *s.system.vesselConfigNode;
        const json& want = c["spawned"];
        CHECK(v.GetValue("sit") == "ORBITING");
        CHECK(v.GetValue("landed") == "False");
        const ConfigNode* o = v.GetNode("ORBIT");
        REQUIRE(o != nullptr);
        // the ORBIT node is the assembly's snapshot (ProtoVessel.cs:163): neither clamped nor re-epoched by setVesselOrbitPosition
        Near(D(*o, "SMA"), c["sma"].get<double>(), 0.0);
        Near(D(*o, "EPH"), c["epoch"].get<double>(), 0.0);
        Near(D(*o, "ECC"), c["ecc"].get<double>(), 0.0);
        NearAngle(D(*o, "INC"), c["inc"].get<double>(), 1e-9);
        NearAngle(D(*o, "LPE"), c["argpe"].get<double>(), 1e-9);
        NearAngle(D(*o, "LAN"), c["lan"].get<double>(), 1e-9);
        Near(D(*o, "MNA"), c["relative"]["mna"].get<double>(), 1e-9 * (1.0 + std::abs(c["relative"]["mna"].get<double>())));
        // lat / alt are setVesselOrbitPosition's, from the position the copied orbit still has (see the reference)
        Near(D(v, "lat"), c["assembled"]["lat"].get<double>(), 1e-7);
        Near(D(v, "alt"), c["assembled"]["alt"].get<double>(), 1e-4 + 1e-9 * std::abs(c["assembled"]["alt"].get<double>()));
        kerbin.inverseRotation = false;
        kerbin.CBUpdate();
    }
    CHECK(row == static_cast<int>(Ref()["orbit"].size()));
}

TEST_CASE("WP-54d MissionSystem.setVesselOrbit: the orbit override for two seconds, then the vessel on its orbit") {
    SetupWorld54d s("setorbit");
    CelestialBody& kerbin = *s.kerbin;
    kerbin.inverseRotation = false;
    kerbin.CBUpdate();
    std::vector<bool> bypass;
    Env::collisionBypass = [&](bool b) { bypass.push_back(b); };
    SetupWorld54d::Scene(GameScenes::SPACECENTER);
    Spawns m = MakeSpawns(s, 1);
    Orbiting(*m.vessels[0], Ref()["orbit"][0], kerbin);
    s.system.ConstructShip(*m.vessels[0], *m.mission, true);
    REQUIRE(s.system.returnVessel != nullptr);
    Vessel& vessel = *s.system.returnVessel;
    int row = 0;
    for (const json& c : Ref()["orbit"]) {
        const int index = row++;
        CAPTURE(index);
        Planetarium::SetUniversalTime(c["ut"].get<double>());
        vessel.orbit().SetOrbit(c["inc"].get<double>(), c["ecc"].get<double>(), c["sma"].get<double>(), c["lan"].get<double>(), c["argpe"].get<double>(),
                                c["relative"]["mna"].get<double>(), c["epoch"].get<double>(), &kerbin);
        bypass.clear();
        FlightGlobals::overrideOrbit = false;
        ProtoVessel* before = vessel.protoVessel;
        s.system.setVesselOrbit(vessel);
        const json& want = c["spawned"];
        CHECK(FlightGlobals::overrideOrbit);
        CHECK(bypass == std::vector<bool>{true});
        CHECK(vessel.protoVessel != before);
        CHECK(vessel.skipGroundPositioning);
        Near(vessel.orbit().semiMajorAxis, want["sma"].get<double>(), 1e-8 * want["sma"].get<double>());  // the reference has SOI rounded
        Near(vessel.orbit().epoch, want["epoch"].get<double>(), 0.0);
        Near(vessel.latitude, want["lat"].get<double>(), 1e-7);
        // the body-fixed longitude is the inertial one less the body's rotation angle
        const double rotation = kerbin.initialRotation + 360.0 / kerbin.rotationPeriod * c["ut"].get<double>();
        NearAngle(vessel.longitude, want["lonInertial"].get<double>() - rotation, 1e-6);
        Near(vessel.altitude, want["alt"].get<double>(), 1e-4 + 1e-9 * want["alt"].get<double>());
        const double radius = (vessel.CoMD - kerbin.position).magnitude();
        Near(radius, 600000.0 + want["alt"].get<double>(), 1e-3 + 1e-9 * radius);
        // Invoke("disableOverride", 2f) (MissionSystem.cs:1346)
        CoroutineScheduler& sch = HighLogic::Scheduler();
        for (int i = 0; i < 7; ++i) {
            sch.AdvanceFrame(0.25f);
            sch.RunDelayedDynamicFrameRate();
        }
        CHECK(FlightGlobals::overrideOrbit);
        for (int i = 0; i < 2; ++i) {
            sch.AdvanceFrame(0.25f);
            sch.RunDelayedDynamicFrameRate();
        }
        CHECK_FALSE(FlightGlobals::overrideOrbit);
        CHECK(bypass == std::vector<bool>{true, false});
    }
}

TEST_CASE("WP-54d MissionSystem.ConstructShip LANDED: the ground point, the splashed rule and the craft's rotation") {
    SetupWorld54d s("landed");
    CelestialBody& kerbin = *s.kerbin;
    SetupWorld54d::Scene(GameScenes::SPACECENTER);
    double height = 0.0;
    SEnv::surfaceHeight = [&](CelestialBody* b, const Vector3d&) { return b->Radius + height; };
    Vector3f putPosition;
    Quaternionf putRotation;
    SEnv::putShipToGround = [&](ShipConstruct&, const LT::PreBuiltVesselSituation&, const Vector3f& p, const Quaternionf& q) {
        putPosition = p;
        putRotation = q;
    };
    int row = 0;
    for (const json& c : Ref()["landed"]) {
        const int index = row++;
        CAPTURE(index);
        Spawns m = MakeSpawns(s, 1);
        ConfigNode location("LOCATION");
        location.AddValue("sit", "LANDED");
        location.AddValue("facility", "VAB");
        location.AddValue("brakesOn", c["brakes"].get<bool>() ? "True" : "False");
        ConfigNode& point = *location.AddNode("GROUNDPOINT");
        point.AddValue("bodyName", "Kerbin");
        point.AddValue("lat", c["lat"].get<double>());
        point.AddValue("lon", c["lon"].get<double>());
        point.AddValue("splashed", c["splashed"].get<bool>() ? "True" : "False");
        const auto rot = c["rotation"].get<std::vector<double>>();
        char text[96];
        std::snprintf(text, sizeof text, "%.17g,%.17g,%.17g", rot[0], rot[1], rot[2]);
        point.AddValue("rot", text);
        m.vessels[0]->location->Load(location);
        height = c["height"].get<double>();
        kerbin.directRotAngle = c["drot"].get<double>();
        s.system.ConstructShip(*m.vessels[0], *m.mission, false);
        INFO(s.system.errorString);
        REQUIRE(s.system.vesselConfigNode);
        const json& want = c["expect"];
        const bool splashed = want["splashed"].get<bool>();
        const double lat = want["lat"].get<double>(), lon = want["lon"].get<double>(), alt = want["alt"].get<double>();
        const Vector3d world = kerbin.GetWorldSurfacePosition(lat, lon, alt);  // gated: WP-03
        Near((Vector3d(putPosition) - world).magnitude(), 0.0, 0.1);
        const auto q = want["quat"].get<std::vector<double>>();
        const double dot = putRotation.x * q[0] + putRotation.y * q[1] + putRotation.z * q[2] + putRotation.w * q[3];
        CAPTURE(dot);
        CHECK(std::abs(dot) > 1.0 - 1e-5);
        const ConfigNode& v = *s.system.vesselConfigNode;
        CHECK(v.GetValue("sit") == (splashed ? "SPLASHED" : "LANDED"));
        CHECK(v.GetValue("landed") == (splashed ? "False" : "True"));
        CHECK(v.GetValue("splashed") == (splashed ? "True" : "False"));
        CHECK(v.GetValue("landedAt").value_or("") == "");
        Near(D(v, "lat"), lat, 1e-9);
        Near(D(v, "lon"), lon, 1e-9);
        Near(D(v, "alt"), alt, 1e-6);
    }
    CHECK(row == static_cast<int>(Ref()["landed"].size()));
}

TEST_CASE("WP-54d MissionSystem.SetupFlight: which vessels are built, the active one, and the flight state") {
    int row = 0;
    for (const json& c : Ref()["flight"]) {
        const int index = row++;
        CAPTURE(index);
        CAPTURE(c.dump());
        SetupWorld54d s("flight" + std::to_string(index));
        SetupWorld54d::Scene(GameScenes::SPACECENTER);
        // the flag's part node: the part-loader path of ProtoVessel.CreatePartNode (the seam the host fills)
        ActionCreateEnvironment::createPartNode = [](const std::string& name, uint32_t id, const std::vector<std::shared_ptr<ProtoCrewMember>>& crew) {
            return ProtoVesselNodes::CreatePartNode(nullptr, name, id, crew);
        };
        const json& vessels = c["vessels"];
        Spawns m = MakeSpawns(s, static_cast<int>(vessels.size()));
        for (size_t i = 0; i < vessels.size(); ++i) {
            VesselSituation* vs = m.vessels[i];
            if (!vessels[i]["ok"].get<bool>()) vs->craftFile = "missing.craft";
            vs->readyToLaunch = vessels[i]["ready"].get<bool>();
            vs->launched = vessels[i]["launched"].get<bool>();
            m.mission->situation->vesselSituationList.Add(vs, m.actions[i]->node->id());
        }
        m.mission->situation->startVesselID = m.vessels[c["start"].get<size_t>()]->persistentId;
        m.mission->situation->startUT = c["startUT"].get<double>();
        for (int f = 0; f < c["flags"].get<int>(); ++f) {  // starting actions of the mission
            MENode* node = MENode::Spawn(m.mission.get());
            m.mission->nodes.Add(node->id(), node);
            auto* flag = dynamic_cast<Actions::ActionCreateFlag*>(node->AddAction("ActionCreateFlag", nullptr));
            REQUIRE(flag != nullptr);
            m.mission->situation->startingActions.push_back(flag);
        }
        const size_t flightBefore = s.w.game.flightState->protoVessels.size();
        int completed = 0, failed = 0;
        Enumerator routine = s.system.SetupFlight(*m.mission, c["trackingStation"].get<bool>(), [&](Mission&) { ++completed; },
                                                  [&](Mission&, const std::string&) { ++failed; });
        REQUIRE(s.Run(std::move(routine), [&] { return completed + failed > 0; }));
        CHECK(s.log.front() == Scene(GameScenes::MAINMENU));
        const json& want = c["expect"];
        REQUIRE(failed == (want["failed"].get<bool>() ? 1 : 0));
        if (failed) {
            CHECK(s.w.game.flightState->protoVessels.size() == flightBefore);
            continue;
        }
        FlightState& state = *s.w.game.flightState;
        CHECK(state.universalTime == c["startUT"].get<double>());
        CHECK(state.activeVesselIdx == want["activeVessel"].get<int>());
        CHECK(state.mapViewFilterState == -1026);
        const auto names = want["vessels"].get<std::vector<std::string>>();
        REQUIRE(state.protoVessels.size() == names.size() + want["flags"].get<size_t>());
        for (size_t i = 0; i < names.size(); ++i) CHECK(state.protoVessels[i]->vesselName == names[i]);
        for (size_t i = names.size(); i < state.protoVessels.size(); ++i) CHECK(state.protoVessels[i]->vesselType == VesselType::Flag);
        std::vector<std::string> remaining;
        for (int i = 0; i < m.mission->situation->VesselSituationList().Count(); ++i)
            remaining.push_back(m.mission->situation->VesselSituationList().KeyAt(i)->vesselName);
        CHECK(remaining == want["remaining"].get<std::vector<std::string>>());
        CHECK(m.mission->situation->startingActions.empty());
    }
    CHECK(row == static_cast<int>(Ref()["flight"].size()));
}

TEST_CASE("WP-54d MissionSystem.CreateCheckpoint: the file names, when it is refused, and the persistent save") {
    SetupWorld54d s("checkpoint");
    HighLogic::SaveFolder("cp");
    const std::string dir = s.root + "saves/cp/";
    std::vector<std::string> messages;
    MissionsEnvironment::postScreenMessage = [&](const std::string& text, float) { messages.push_back(text); };
    Vessel vessel;
    vessel.loaded = true;
    vessel.situation = Vessel::Situations::ORBITING;
    Spawns m = MakeSpawns(s, 1);
    auto node = [&](const json& c, bool start) {
        MENode* n = MENode::Spawn(m.mission.get());
        ConfigNode cfg("NODE");
        cfg.AddValue("id", c["id"].get<std::string>());
        cfg.AddValue("activatedUT", c["ut"].get<double>());
        cfg.AddValue("isStartNode", start ? "True" : "False");
        n->Load(cfg);
        return n;
    };
    FlightGlobals::ActiveVessel = &vessel;
    const std::string saved = KSP::Localization::Localizer::Format("#autoLOC_8005069");
    for (const json& c : Ref()["checkpoint"]) {
        fs::remove_all(dir);
        messages.clear();
        CAPTURE(c.dump());
        Runtime::MissionSystem::CreateCheckpoint(*node(c, false), c["stamp"].get<bool>());
        const std::string name = c["name"].get<std::string>() + ".sfs";
        std::vector<std::string> files = {name, "persistent.sfs"};
        std::sort(files.begin(), files.end());
        CHECK(Listing(dir, false) == files);
        CHECK(messages == std::vector<std::string>{saved});
        ConfigNode::NodePtr sfs = ConfigNode::Load(dir + name);
        REQUIRE(sfs);
        CHECK(sfs->GetNode("GAME")->GetValue("scene") == std::to_string(static_cast<int>(GameScenes::FLIGHT)));
    }
    const json& c = Ref()["checkpoint"][0];
    const std::string name = "checkpoint_" + c["id"].get<std::string>() + ".sfs";
    // flying: not clear to save. The checkpoint is written, persistent is not; the start node writes nothing (MissionSystem.cs:1530)
    vessel.situation = Vessel::Situations::FLYING;
    vessel.heightFromTerrain = -1.0f;
    fs::remove_all(dir);
    messages.clear();
    Runtime::MissionSystem::CreateCheckpoint(*node(c, false), false);
    CHECK(Listing(dir, false) == std::vector<std::string>{name});
    CHECK(messages == std::vector<std::string>{saved});
    fs::remove_all(dir);
    messages.clear();
    Runtime::MissionSystem::CreateCheckpoint(*node(c, true), false);
    CHECK(Listing(dir, false).empty());
    CHECK(messages == std::vector<std::string>{FlightGlobals::GetNotClearToSaveStatusReason(ClearToSaveStatus::NOT_IN_ATMOSPHERE, "Checkpoint")});
    // moving over the ground, or no active vessel: refused for every node
    vessel.situation = Vessel::Situations::LANDED;
    vessel.Landed = true;
    vessel.srf_velocity = Vector3d(5.0, 0.0, 0.0);
    for (Vessel* active : {&vessel, static_cast<Vessel*>(nullptr)}) {
        FlightGlobals::ActiveVessel = active;
        messages.clear();
        Runtime::MissionSystem::CreateCheckpoint(*node(c, false), false);
        CHECK(Listing(dir, false).empty());
        CHECK(messages ==
              std::vector<std::string>{FlightGlobals::GetNotClearToSaveStatusReason(ClearToSaveStatus::NOT_WHILE_MOVING_OVER_SURFACE, "Checkpoint")});
    }
    // without Making History nothing happens (MissionSystem.cs:1511)
    MissionsEnvironment::makingHistoryInstalled = [] { return false; };
    messages.clear();
    FlightGlobals::ActiveVessel = &vessel;
    vessel.situation = Vessel::Situations::ORBITING;
    vessel.Landed = false;
    Runtime::MissionSystem::CreateCheckpoint(*node(c, false), false);
    CHECK(Listing(dir, false).empty());
    CHECK(messages.empty());
    FlightGlobals::ActiveVessel = nullptr;
}

TEST_CASE("WP-54d ActionCreateVessel.Fire in FLIGHT and in the tracking station, with focus on the new vessel") {
    SetupWorld54d s("fire");
    std::vector<Vessel*> shown;
    Env::trackingStationSetVessel = [&](Vessel* v) { shown.push_back(v); };
    std::vector<std::string> camera;
    Env::cameraMode = [] { return std::optional<Runtime::MissionCameraMode>(Runtime::MissionCameraMode::IVA); };
    Env::setCameraMode = [&](Runtime::MissionCameraMode mode) { camera.push_back(mode == Runtime::MissionCameraMode::Flight ? "Flight" : "other"); };
    Spawns m = MakeSpawns(s, 3);
    for (VesselSituation* vs : m.vessels) vs->focusonSpawn = true;
    CoroutineScheduler& sch = HighLogic::Scheduler();
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) {
            sch.AdvanceFrame(0.25f);
            sch.RunDelayedDynamicFrameRate();
            sch.RunEndOfFrame();
        }
    };

    // FLIGHT, nothing at the pad: the vessel is built and the switch is left for Mission.Update (not immediate); camera out of IVA
    SetupWorld54d::Scene(GameScenes::FLIGHT);
    sch.StartCoroutine(m.actions[0]->Fire());
    Vessel* first = s.system.returnVessel;
    REQUIRE(first != nullptr);
    CHECK(camera == std::vector<std::string>{"Flight"});
    CHECK(m.mission->saveRevertOnSwitchActiveVessel);
    CHECK(m.mission->switchActiveVessel);
    CHECK(m.mission->vesselToSwitchActive == first);
    CHECK(s.log.empty());
    frames(3);
    CHECK(s.log.empty());  // WaitForSeconds(1)
    frames(2);
    CHECK(s.log == std::vector<std::string>{"mask "});

    // FLIGHT with the active vessel on the pad: it is switched away at once and then recovered. The first vessel is in the flight state by the
    // host's capture (Game.Updated, seam SaveEnvironment::captureFlightState), stood in for here
    s.w.game.flightState->protoVessels.push_back(first->protoVessel->shared_from_this());
    FlightRegistry::ActiveVessel = first;
    FlightRegistry::ready = true;
    FlightGlobals::ActiveVessel = first;
    std::vector<std::string> events;
    auto onRecovered = ksp::Delegate<void(ProtoVessel*, bool)>::Lambda(&s, [&](ProtoVessel* pv, bool) { events.push_back("recovered " + pv->vesselName); });
    GameEvents::onVesselRecovered.Add(onRecovered);
    s.log.clear();
    sch.StartCoroutine(m.actions[1]->Fire());
    Vessel* secondVessel = s.system.returnVessel;
    REQUIRE(secondVessel != nullptr);
    CHECK(secondVessel != first);
    CHECK(FlightGlobals::ActiveVessel == secondVessel);
    CHECK(events == std::vector<std::string>{"recovered Vessel 0"});
    frames(5);
    CHECK(s.log == std::vector<std::string>{"mask Show", "mask "});
    GameEvents::onVesselRecovered.Remove(onRecovered);
    FlightGlobals::ActiveVessel = nullptr;
    FlightRegistry::ActiveVessel = nullptr;
    FlightRegistry::ready = false;

    // tracking station: two frames later the list's selection is the new vessel
    SetupWorld54d::Scene(GameScenes::TRACKSTATION);
    sch.StartCoroutine(m.actions[2]->Fire());
    Vessel* third = s.system.returnVessel;
    REQUIRE(third != nullptr);
    CHECK(shown.empty());
    frames(1);
    CHECK(shown.empty());
    frames(1);
    CHECK(shown == std::vector<Vessel*>{third});
}

TEST_CASE("WP-54d MissionSystem: the start vessel's body, the briefing dialog, mission end and the mission objects") {
    SetupWorld54d s("misc");
    CelestialBody& kerbin = *s.kerbin;
    CelestialBody& mun = s.w.Body("Mun");
    Spawns m = MakeSpawns(s, 1);
    VesselSituation& vs = *m.vessels[0];
    m.mission->situation->startVesselID = vs.persistentId;
    // MissionSystem.cs:533: the start vessel's orbit body, ground body or launch site body; else the home body
    Orbiting(vs, Ref()["orbit"][0], mun);
    CHECK(s.system.GetFlightStateActiveBody(*m.mission) == &mun);
    vs.location->situation = Start::LANDED;
    vs.location->vesselGroundLocation->targetBody = &mun;
    CHECK(s.system.GetFlightStateActiveBody(*m.mission) == &mun);
    vs.location->situation = Start::PRELAUNCH;
    vs.location->launchSite = "Nowhere";
    CHECK(s.system.GetFlightStateActiveBody(*m.mission) == &kerbin);
    m.mission->situation->startVesselID = 999;
    CHECK(s.system.GetFlightStateActiveBody(*m.mission) == &kerbin);

    // the briefing dialog fires once while the mission has not started (MissionSystem.cs:644)
    MissionText text;
    WriteMission(s, "Synth", text);
    REQUIRE(s.system.AddMission(s.Info("Synth")));
    Mission& mission = *s.system.missions.back();
    int fired = 0;
    s.system.CheckFireBriefingDialog(mission, true);
    MissionsEnvironment::startCoroutine = [&](Enumerator) { ++fired; };
    s.system.GenerateBriefingDialogNode(mission);
    s.system.CheckFireBriefingDialog(mission, true);
    CHECK(fired == 1);
    s.system.CheckFireBriefingDialog(mission, false);
    CHECK(fired == 2);
    MissionsEnvironment::startCoroutine = nullptr;

    // mission end: the dialog seam, and HasFinishedMission
    std::vector<Mission*> ended;
    Env::missionEndDialog = [&](Mission& done) { ended.push_back(&done); };
    CHECK_FALSE(s.system.HasFinishedMission());
    s.system.DisplayMissionEndMessage();
    CHECK(ended.empty());
    s.system.DisplayMissionEndMessage(mission);
    CHECK(ended == std::vector<Mission*>{&mission});

    // RemoveMissionObjects (MissionSystem.cs:1650): a simple or unlisted mission goes, a listed one stays unless removeAll
    Mission* simple = s.system.LoadMission(s.Info("Synth"), false, false, true);
    REQUIRE(simple != nullptr);
    const size_t objects = s.system.missionObjects.size();
    s.system.missions.push_back(simple);
    const size_t listed = s.system.missions.size();
    s.system.RemoveMissionObjects(false);
    CHECK(s.system.missions.size() == listed - 1);
    CHECK(s.system.missionObjects.size() < objects);
    s.system.RemoveMissionObjects(true);
    CHECK(s.system.missions.empty());
    CHECK(s.system.missionObjects.empty());
}
