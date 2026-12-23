// WP-54e: the ported mission system (ksp/missions) in the hosted game, and the parts of the KSP scene objects it reaches.
// What is wired and what stays a named gap: STATUS.md WP-54e.
#include "mission_host.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <stdexcept>

#include "../missions/mission_system_settings.hpp"
#include "host_internal.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/log.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/space_objects.hpp"
#include "ksp/host/unique_ids_host.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/missions/mission_actions.hpp"
#include "ksp/missions/mission_actions2.hpp"
#include "ksp/missions/mission_adjusters.hpp"
#include "ksp/missions/mission_awards.hpp"
#include "ksp/missions/mission_score.hpp"
#include "ksp/missions/vessel_restrictions.hpp"
#include "ksp/missions/mission_data.hpp"
#include "ksp/missions/mission_node.hpp"
#include "ksp/missions/mission_system.hpp"
#include "ksp/missions/mission_tests2.hpp"
#include "ksp/missions/missions.hpp"
#include "ksp/missions/node_library.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/resources/resource_flow_host.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
namespace M = ksp::Expansions::Missions;
namespace settings = ksp::Expansions::Missions::Runtime::settings;
using Sys = M::Runtime::MissionSystem;
using SysEnv = M::Runtime::MissionSystemEnvironment;
using SpawnEnv = Contracts::Lite::PreBuiltSpawnEnvironment;
using Loc = KSP::Localization::Localizer;

struct MissionHost::Owned {
    Upgradeables::UpgradeableFacility facility;  // the launch pad's UpgradeableFacility: three levels
    std::vector<std::shared_ptr<ProtoVessel>> protos;
    std::vector<std::unique_ptr<Vessel>> vessels;  // made by ActionCreate* while a flight runs
    std::unique_ptr<CometManager> comets;
    bool spawnHooks = false;

    void InstallSpawnHooks(MissionHostScene& scene) {
        if (spawnHooks) return;
        spawnHooks = true;
        SpawnEnv::facilityCity = [&scene](PSystemSetup::SpaceCenterFacility&) { return scene.MissionKscCity(); };
        SpawnEnv::facilityComponent = [this](PSystemSetup::SpaceCenterFacility&) { return &facility; };
        SpawnEnv::spawnTransform = [&scene](const std::string& name) { return scene.MissionSpawnPose(name); };
        ShipConstruction::env.colliderBounds = [&scene](Part& part) { scene.MissionColliderBounds(part); };
    }
    // the seams are ContractSystem's too: they are the mission's only while a mission is in play
    void RemoveSpawnHooks() {
        if (!spawnHooks) return;
        spawnHooks = false;
        SpawnEnv::facilityCity = nullptr;
        SpawnEnv::facilityComponent = nullptr;
        SpawnEnv::spawnTransform = nullptr;
        ShipConstruction::env.colliderBounds = nullptr;
    }
};

MissionHost::MissionHost(MissionHostScene& scene) : scene_(scene), owned_(std::make_unique<Owned>()) {
    owned_->facility.UpgradeLevels().resize(3);
    std::error_code ec;
    // IsExpansionInstalled (ExpansionsLoader.cs:328), here for "MakingHistory": the expansion's folder, its signature unchecked
    expansionInstalled_ = fs::is_directory(fs::path(GameProcess::Config().gameRoot) / "GameData" / "SquadExpansion" / "MakingHistory", ec);
    Install();
}

MissionHost::~MissionHost() {
    owned_->RemoveSpawnHooks();
    Sys::ResetStatics();  // also SetTestMode(false) and MissionSystemEnvironment::Reset
    M::MissionsEnvironment::Reset();
    M::ActionCreateEnvironment::Reset();
    M::NodeLibraryEnvironment::Reset();
    M::MissionDataEnvironment::generateAsteroidName = nullptr;
    M::MissionDataEnvironment::generateCometName = nullptr;
    M::MissionDataEnvironment::launchSiteDisplayName = nullptr;
    M::MissionDataEnvironment::partTitle = nullptr;
    M::MissionTestsEnvironment::currentMainBody = nullptr;
    M::MissionTestsEnvironment::shipObtVelocity = nullptr;
    M::MissionsUtils::Paths::applicationRootPath.clear();
    M::MissionsUtils::Paths::gameDataRootPath.clear();
    M::MissionsUtils::Paths::expansionsGameDataPath = "GameData/SquadExpansion/";
    Game::missionSignatureVerified = nullptr;
}

void MissionHost::Install() {
    Sys::Register();  // ScenarioModuleFactory "MissionSystem" and the seams that name MissionSystem
    M::RegisterNodeLibrary();
    M::RegisterScoreModules();
    M::RegisterAwardModules();
    M::Adjusters::RegisterAdjusters();
    M::RegisterVesselRestrictions();

    const std::string gameRoot = fs::path(GameProcess::Config().gameRoot).generic_string() + "/";
    M::MissionsUtils::Paths::applicationRootPath = KSPUtil::ApplicationRootPath();
    M::MissionsUtils::Paths::gameDataRootPath = gameRoot;
    M::MissionsUtils::Paths::expansionsGameDataPath = gameRoot + "GameData/SquadExpansion/";
    Game::missionSignatureVerified = [this](const Game&) { return expansionInstalled_; };

    // ---- MissionsEnvironment ----
    using E = M::MissionsEnvironment;
    E::makingHistoryInstalled = [this] { return expansionInstalled_; };
    E::newGuid = &NewEnvironmentGuid;  // WP-FIX-11 (Mission.cs:257 Guid.NewGuid()): unique over sessions
    // DateTime.Now.Ticks (Mission.InitSeed): 100 ns since 0001-01-01
    E::nowTicks = [] {
        const auto t = std::chrono::system_clock::now().time_since_epoch();
        return int64_t{621355968000000000} + std::chrono::duration_cast<std::chrono::nanoseconds>(t).count() / 100;
    };
    E::postScreenMessage = [this](const std::string& text, float duration) { scene_.MissionScreenMessage(Loc::Format(text), duration); };
    E::validatorSetting = M::Editor::ValidatorMode::AutoAfterRun;  // GameSettings.MISSION_VALIDATOR_MODE's default
    E::craftFileBookkeeping = true;
    E::loadedPartNames = [] {
        std::vector<std::string> names;
        for (const auto& p : ProcessGameData().parts.loadedParts)
            if (p != nullptr) names.push_back(p->name);
        return names;
    };
    // FlightGlobals.SetActiveVessel (Mission.UpdateMission, Mission.cs:859)
    E::setActiveVessel = [this](Vessel* v) {
        if (v != nullptr) scene_.MissionSetActiveVessel(*v);
    };
    // Mission.cs:869-885
    E::saveRevertToVesselSpawn = [](M::Mission*) {
        const std::string saved = GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE, HighLogic::LoadedScene());
        const std::string dir = KSPUtil::ApplicationRootPath() + "saves/" + HighLogic::SaveFolder() + "/";
        std::error_code ec;
        fs::remove(dir + "lastcreatevesselspawn.missionsfs", ec);
        if (!saved.empty())
            fs::copy_file(dir + "persistent.sfs", dir + "lastcreatevesselspawn.missionsfs", fs::copy_options::overwrite_existing, ec);
        else
            log::Info("[Mission]: Unable to save revert to vessel spawn for mission as autosave is not available.");
    };
    // FlightGlobals.PersistentVesselIds (Mission.CurrentVesselID, Mission.cs:2258). partVessel stays unset: a live part of this port
    // carries no persistentId, so PersistentLoadedPartIds has no answer.
    E::persistentVesselIdExists = [](uint32_t id) {
        Vessel* v = nullptr;
        return FlightGlobals::FindVessel(id, v);
    };
    // Mission.UpdateMissionFileInfo (Mission.cs:1204): the folder of a loaded game's mission file
    E::updateMissionFileInfo = [](M::Mission& mission, const std::string& path) {
        auto info = std::make_shared<M::MissionFileInfo>();
        info->folderName = fs::path(path).parent_path().filename().generic_string();
        info->missionType = path.rfind(M::MissionsUtils::UsersMissionsPath(), 0) == 0   ? M::MissionTypes::User
                            : path.rfind(M::MissionsUtils::StockMissionsPath(), 0) == 0 ? M::MissionTypes::Stock
                                                                                        : M::MissionTypes::Base;
        info->title = mission.title();
        info->idName = mission.idName();
        return info;
    };

    // ---- ActionCreateEnvironment ----
    using A = M::ActionCreateEnvironment;
    A::createVesselNode = &SpaceObjectNodes::CreateVesselNode;
    // ProtoVessel.CreatePartNode (ProtoVessel.cs:903): persistentId from FlightGlobals.GetUniquepersistentId
    A::createPartNode = [](const std::string& name, uint32_t id, const std::vector<A::PCM>& crew) {
        ConfigNode::NodePtr node = ProtoVesselNodes::CreatePartNode(nullptr, name, id, crew);
        node->SetValue("persistentId", SaveEnvironment::Current().persistentIds.GetUniquepersistentId());
        return node;
    };
    A::createDiscoveryNode = &SpaceObjectNodes::CreateDiscoveryNode;
    // Game.AddVessel (Game.cs:695)
    A::addVessel = [this](const ConfigNode& node) -> Vessel* {
        Game* game = HighLogic::CurrentGame();
        auto proto = std::make_shared<ProtoVessel>(node, game);
        std::unique_ptr<Vessel> vessel = proto->Load(game != nullptr ? game->flightState.get() : nullptr);
        Vessel* raw = vessel.get();
        owned_->protos.push_back(std::move(proto));
        owned_->vessels.push_back(std::move(vessel));
        events::GameEvents::onNewVesselCreated.Fire(raw);
        return raw;
    };
    A::surfaceHeight = [](CelestialBody* body, const Vector3d& n) {
        if (body->pqsController == nullptr) throw std::runtime_error("no PQS on " + body->bodyName);
        return body->pqsController->GetSurfaceHeight(n, true);
    };
    // CometManager.GenerateDefinition(...).CreateVesselNode(false, 0, true) (ActionCreateComet.cs:114)
    A::cometVesselNode = [this](const std::string& type, UntrackedObjectClass objClass, int seed) {
        if (CometManager::Instance == nullptr) {
            owned_->comets = std::make_unique<CometManager>();
            owned_->comets->Awake();
            owned_->comets->Start();
        }
        const std::shared_ptr<CometOrbitType> orbitType = CometManager::GetCometOrbitType(type);
        if (!orbitType) {
            log::Error("[MissionHost]: no comet orbit type \"" + type + "\"");
            return std::make_shared<ConfigNode>("COMET");
        }
        return CometManager::GenerateDefinition(*orbitType, objClass, seed).CreateVesselNode(false, 0.0f, true);
    };
    A::evaDefaultHelmetOn = [] { return settings::EvaDefaultHelmetOn(); };
    A::evaDefaultNeckRingOn = [] { return settings::EvaDefaultNeckRingOn(); };

    // ---- the other seams with a real implementation here ----
    M::MissionDataEnvironment::generateAsteroidName = [] { return DiscoverableObjectsUtil::GenerateAsteroidName(); };
    M::MissionDataEnvironment::generateCometName = [] { return DiscoverableObjectsUtil::GenerateCometName(); };
    M::MissionDataEnvironment::launchSiteDisplayName = [](const std::string& name) {
        return PSystemSetup::Instance != nullptr ? PSystemSetup::Instance->GetLaunchSiteDisplayName(name) : name;
    };
    M::MissionDataEnvironment::partTitle = [](const std::string& name) {
        const AvailablePart* p = ProcessGameData().parts.getPartInfoByName(name);
        return p != nullptr ? p->title : name;
    };
    M::MissionTestsEnvironment::currentMainBody = [] { return FlightGlobals::currentMainBody; };
    M::MissionTestsEnvironment::shipObtVelocity = [] {
        return FlightGlobals::ActiveVessel != nullptr ? FlightGlobals::ActiveVessel->obt_velocity : Vector3d();
    };
    M::NodeLibraryEnvironment::postScreenMessage = [this](const M::NodeLibraryEnvironment::ScreenMessage& m) {
        scene_.MissionScreenMessage(Loc::Format(m.text), m.duration);
    };
    M::NodeLibraryEnvironment::forceSetActiveVessel = [](Vessel* v) { FlightGlobals::ForceSetActiveVessel(v); };
    // WP-FIX-20: the nodes that act on a vessel only recorded what they would do (ActionPartExplode.cs:70, :94, ActionVesselExplode.cs:39,
    // ActionPartResourceAmount.cs:39, ActionPartResourceDrain.cs:225, ActionVesselStage.cs:21)
    M::NodeLibraryEnvironment::findLoadedPart = [](uint32_t id) {
        Part* p = nullptr;
        return FlightGlobals::FindLoadedPart(id, p) ? p : nullptr;
    };
    M::NodeLibraryEnvironment::findNearestControllableVessel = [](Vessel* v) { return FlightGlobals::FindNearestControllableVessel(v); };
    M::NodeLibraryEnvironment::explodePart = [](Part* p) {
        for (Vessel* v : FlightGlobals::VesselsLoaded)  // ActionVesselExplode waits between its parts: one of them can be gone by now
            if (std::find(v->parts.begin(), v->parts.end(), p) != v->parts.end()) return p->explode();
    };
    M::NodeLibraryEnvironment::vesselRequestResource = [](Vessel* v, Part* part, int id, double demand, bool usePriority) {
        IResourceVessel* sets = ResourceFlowEnvironment::vesselHost ? ResourceFlowEnvironment::vesselHost(v) : nullptr;
        return sets != nullptr ? sets->RequestResource(part, id, demand, usePriority, false) : 0.0;
    };
    M::NodeLibraryEnvironment::activateNextStage = [] { StageManager::ActivateNextStage(); };
    // MessageNodeDialog.Spawn: the dialog is the user interface's (kspcore_mission_close_dialog presses its button)
    M::NodeLibraryEnvironment::spawnMessageDialog = [this](M::NodeLibraryEnvironment::DialogMessage&& d) {
        dialogs_.push_back(Dialog{d.heading, d.message, d.buttonLabel, std::move(d.dialogClosed)});
    };
    // host choice, the same as GameHost::NewGame's (not KSP's default): CommNet off. The network is not run by this host, and with
    // CommNet on a probe core has no control level (Vessel.GetControlLevel, Vessel.cs:1384). STATUS.md WP-54e "Not done".
    SysEnv::hostParameters = [](GameParameters& p) { p.Difficulty.EnableCommNet = false; };
    // MissionEndDialog.Display
    SysEnv::missionEndDialog = [this](M::Mission&) { ++endSerial_; };
}

void MissionHost::Update() {
    Sys* system = Sys::Instance;
    if (system == nullptr) return;
    owned_->InstallSpawnHooks(scene_);
    system->Update();
}

void MissionHost::OnSceneEnd() {
    dialogs_.clear();  // their callbacks belong to the mission's action modules
    owned_->RemoveSpawnHooks();
    owned_->vessels.clear();
    owned_->protos.clear();
    Contracts::Lite::PreBuiltShipSpawner::spawned.clear();
    Sys::orbitProtoVessels_.clear();
}

bool MissionHost::Start(const std::string& folder, int type, int flags, std::string& error) {
    if (folder.empty()) return error = "folder is empty", false;
    if (type != KSPCORE_MISSION_STOCK && type != KSPCORE_MISSION_USER && type != KSPCORE_MISSION_BASE) return error = "unknown mission type", false;
    if (!expansionInstalled_) return error = "Making History is not installed (kspcore_mission_set_expansion_installed)", false;
    const bool test = (flags & KSPCORE_MISSION_START_TEST) != 0;
    auto info = std::make_shared<M::MissionFileInfo>();
    info->folderName = folder;
    info->missionType = static_cast<M::MissionTypes>(type);
    std::error_code ec;
    if (!fs::exists(info->FilePath(), ec) && !fs::exists(info->SaveFolderPath() + "persistent.sfs", ec))
        return error = "no such mission: " + info->FilePath(), false;

    scene_.MissionLeaveScene();
    dialogs_.clear();
    // MainMenu.Start (MainMenu.cs:178): no game in the main menu. A game left over would make the new mission read the OLD one's save
    // folder (Mission.MissionLoadedFromSFS, Mission.cs:166)
    HighLogic::CurrentGame(nullptr);
    HighLogic::currentGameOwner.reset();
    Sys::SetTestMode(test);  // the save folder of the mission depends on it (MissionsUtils.cs:194)
    bool success = false, failed = false;
    std::string critical;
    SysEnv::missionCriticalError = [&critical](M::Mission&, const std::string& text) { critical = text; };
    try {
        scene_.MissionInLaunchWorld([&] {
            owned_->InstallSpawnHooks(scene_);
            // the main menu's MissionSystem (ScenarioRunner.AddMainMenuScenarios), else one for this call
            std::unique_ptr<Sys> own;
            Sys* system = Sys::Instance;
            if (system == nullptr) {
                own = std::make_unique<Sys>();
                system = own.get();
                system->OnAwake();
            }
            CoroutineScheduler& scheduler = HighLogic::Scheduler();
            scheduler.StartCoroutine(system->SetupMissionGame(info, true, test, [&success] { success = true; }, [&failed] { failed = true; }));
            // MissionPlayDialog's frames: the routine only waits for the next frame or for its own inner routine
            for (int i = 0; i < 10000 && !success && !failed; ++i) {
                scheduler.AdvanceFrame(0.02f);
                scheduler.RunDelayedDynamicFrameRate();
                scheduler.RunEndOfFrame();
            }
        });
    } catch (...) {
        owned_->RemoveSpawnHooks();
        SysEnv::missionCriticalError = nullptr;
        throw;
    }
    owned_->RemoveSpawnHooks();
    OnSceneEnd();
    SysEnv::missionCriticalError = nullptr;
    if (Planetarium::fetch != nullptr) Planetarium::fetch->pause = false;  // the new scene's Planetarium
    if (!success) {
        error = "the mission could not be set up (see the log)" + (critical.empty() ? std::string() : ": " + critical);
        return false;
    }
    // MissionPlayDialog.onMissionLoadSuccess (MissionPlayDialog.cs:626)
    if (HighLogic::CurrentGame() == nullptr) return error = "the mission set up no game", false;
    HighLogic::CurrentGame()->Start();
    Sys::RemoveMissionObjects();
    return true;
}

namespace {
M::Mission* CurrentMission() {
    if (Sys::Instance != nullptr && !Sys::missions.empty()) return Sys::missions.front();
    return nullptr;
}
}  // namespace

bool MissionHost::State(kspcore_mission_state& o, std::string& error) {
    M::Mission* m = CurrentMission();
    if (m == nullptr) return error = "no mission is running in this scene", false;
    M::MENode* node = m->activeNode();
    stateText_.clear();
    stateText_.reserve(16);  // the pointers below must stay
    auto keep = [this](std::string text) {
        stateText_.push_back(std::move(text));
        return stateText_.back().c_str();
    };
    o.state = m->isEnded() ? (m->isSuccesful() ? KSPCORE_MISSION_SUCCEEDED : KSPCORE_MISSION_FAILED)
                           : (m->isStarted() ? KSPCORE_MISSION_RUNNING : KSPCORE_MISSION_NOT_STARTED);
    o.title = keep(Loc::Format(m->title()));
    o.briefing = keep(Loc::Format(m->briefing));
    o.active_node_id = keep(node != nullptr ? node->id().ToString() : std::string());
    o.active_node_title = keep(node != nullptr ? Loc::Format(node->Title()) : std::string());
    o.active_node_description = keep(node != nullptr ? Loc::Format(node->description) : std::string());
    o.score_enabled = m->isScoreEnabled ? 1 : 0;
    o.score = m->currentScore;
    o.max_score = m->maxScore;
    o.objective_count = static_cast<int32_t>(M::MissionsUtils::GetNodesOrdered(m, true).size());
    // MissionEndDialog (MissionEndDialog.cs:146-151)
    o.end_message = keep(m->isEnded() && node != nullptr ? Loc::Format(node->message) : std::string());
    o.end_score_text = keep(m->isEnded() ? m->PrintScoreObjectives(true, false, true) : std::string());
    o.end_serial = endSerial_;
    o.dialog_count = static_cast<int32_t>(dialogs_.size());
    const Dialog* d = dialogs_.empty() ? nullptr : &dialogs_.front();
    o.dialog_heading = keep(d != nullptr ? Loc::Format(d->heading) : std::string());
    o.dialog_message = keep(d != nullptr ? Loc::Format(d->message) : std::string());
    o.dialog_button = keep(d != nullptr ? Loc::Format(d->button) : std::string());
    return true;
}

bool MissionHost::Objective(int index, kspcore_mission_objective& o, std::string& error) {
    M::Mission* m = CurrentMission();
    if (m == nullptr) return error = "no mission is running in this scene", false;
    const std::vector<M::MENode*> nodes = M::MissionsUtils::GetNodesOrdered(m, true);
    if (index < 0 || index >= static_cast<int>(nodes.size())) return error = "no such objective", false;
    M::MENode* n = nodes[static_cast<size_t>(index)];
    objectiveText_ = {n->id().ToString(), Loc::Format(n->Title()), Loc::Format(n->description)};
    o.node_id = objectiveText_[0].c_str();
    o.title = objectiveText_[1].c_str();
    o.description = objectiveText_[2].c_str();
    o.reached = n->HasBeenActivated() ? 1 : 0;
    o.active = m->activeNode() == n ? 1 : 0;
    o.next = n->isNextObjective() ? 1 : 0;
    return true;
}

const char* MissionHost::ObjectivesText() {
    M::Mission* m = CurrentMission();
    objectivesText_ = m != nullptr && m->activeNode() != nullptr ? m->PrintObjectives(false, false) : std::string();
    return objectivesText_.c_str();
}

bool MissionHost::CloseDialog(std::string& error) {
    if (dialogs_.empty()) return error = "no dialog is open", false;
    const std::function<void()> closed = std::move(dialogs_.front().closed);
    dialogs_.pop_front();
    if (closed) closed();
    return true;
}

}  // namespace ksp::host
