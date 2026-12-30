// WP-54c / WP-54d: MissionSystem (Assembly-CSharp/Expansions/Missions/Runtime/MissionSystem.cs). See include/ksp/missions/mission_system.hpp.
#include "ksp/dotnet/safe_file.hpp"
#include "ksp/missions/mission_system.hpp"

#include <algorithm>
#include <filesystem>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/exceptions.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/prebuilt_spawn.hpp"
#include "ksp/kerbals/crew_manifest.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/missions/mission_actions.hpp"
#include "ksp/missions/mission_actions2.hpp"
#include "ksp/missions/mission_awards.hpp"
#include "ksp/missions/mission_data.hpp"
#include "ksp/missions/mission_node.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/save/ship_construct.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_link.hpp"
#include "../save/save_util.hpp"
#include "mission_system_settings.hpp"

namespace ksp::Expansions::Missions {

// MissionsUtils.cs:177
int MissionsUtils::GetFacilityLimit(const std::string& facilityName, int defaultLevel) {
    static const std::pair<const char*, int MissionParamsFacilities::*> table[] = {
        {"ResearchAndDevelopment", &MissionParamsFacilities::facilityLevelRD}, {"AstronautComplex", &MissionParamsFacilities::facilityLevelAC},
        {"Runway", &MissionParamsFacilities::facilityLevelRunway},             {"LaunchPad", &MissionParamsFacilities::facilityLevelLaunchpad},
        {"Administration", &MissionParamsFacilities::facilityLevelAdmin},      {"TrackingStation", &MissionParamsFacilities::facilityLevelTS},
        {"SpaceplaneHangar", &MissionParamsFacilities::facilityLevelSPH},      {"MissionControl", &MissionParamsFacilities::facilityLevelMC},
        {"VehicleAssemblyBuilding", &MissionParamsFacilities::facilityLevelVAB}};
    for (const auto& [name, member] : table) {
        if (facilityName != name) continue;
        Game* g = HighLogic::CurrentGame();
        if (g == nullptr || !g->Parameters) throw NullReferenceException("HighLogic.CurrentGame.Parameters");
        return g->Parameters->CustomParams<MissionParamsFacilities>().*member;
    }
    return defaultLevel;
}

}  // namespace ksp::Expansions::Missions

namespace ksp::Expansions::Missions::Runtime {

using GE = events::GameEvents;
using Loc = KSP::Localization::Localizer;
using Env = MissionSystemEnvironment;
using SpawnEnv = Contracts::Lite::PreBuiltSpawnEnvironment;
namespace fs = std::filesystem;

void MissionSystemEnvironment::Reset() {
    switchScene = nullptr;
    loadingMask = nullptr;
    missionEndDialog = nullptr;
    generateLaunchSites = nullptr;
    hostParameters = nullptr;
    missionCriticalError = nullptr;
    cameraMode = nullptr;
    setCameraMode = nullptr;
    trackingStationSetVessel = nullptr;
    collisionBypass = nullptr;
}

namespace {
bool MakingHistoryOrSigned(const Mission& mission) {
    // ExpansionsLoader.IsExpansionInstalled("MakingHistory", hashBytes, signature)
    if (MissionsEnvironment::MakingHistoryInstalled()) return true;
    return !mission.HashBytes().empty() && mission.Signature() && !mission.Signature()->empty() && MissionsEnvironment::makingHistorySignedMission &&
           MissionsEnvironment::makingHistorySignedMission();
}
GameScenes Scene() { return SpawnEnv::loadedScene ? SpawnEnv::loadedScene() : SaveEnvironment::Current().loadedScene; }
void SwitchScene(GameScenes scene) {
    if (Env::switchScene) {
        Env::switchScene(scene);
    } else if (PSystemSetup::Instance != nullptr) {
        PSystemSetup::Instance->OnSceneChange(scene);
        PSystemSetup::Instance->OnLevelLoaded(scene);
    }
}
void Mask(const std::string& text) {
    if (Env::loadingMask) Env::loadingMask(text);
}
void CopyOver(const std::string& from, const std::string& to) {
    std::string error;
    if (!dotnet::CopyFileSafe(from, to, &error)) throw std::runtime_error(error);  // File.Copy throws
}
bool Exists(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}
bool DirExists(const std::string& path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}
// Directory.GetFiles(path, "*.craft") (sorted: the order of the C# is the file system's)
std::vector<std::string> CraftFiles(const std::string& path) {
    std::vector<std::string> out;
    for (const auto& e : fs::directory_iterator(path))
        if (e.is_regular_file() && dotnet::EqualsOrdinalIgnoreCase(e.path().extension().string(), ".craft")) out.push_back(e.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}
}  // namespace

MissionSystem::MissionSystem() : ScenarioModule("MissionSystem") {
    static int next = 0x4d530000;
    owner_ = ++next;
}
MissionSystem::~MissionSystem() {
    if (Instance == this) {
        OnDestroy();
        Instance = nullptr;
    }
    HighLogic::Scheduler().StopAllCoroutines(owner_);
}

void MissionSystem::SetTestMode(bool value) {
    IsTestMode = value;
    MissionsUtils::Paths::isTestMode = value;
}

// MissionSystem.cs:87
void MissionSystem::OnAwake() {
    if (Instance != nullptr && Instance != this) return;  // Object.Destroy(this)
    Instance = this;
    IsActive = false;
    missions.clear();
    missionScoreInfo = MissionScoreInfo::LoadScores();
    GE::Mission::onStarted.Add(this, &MissionSystem::onMissionStarted);
    GE::Mission::onFinished.Add(this, &MissionSystem::onMissionEnded);
    GE::Mission::onActiveNodeChanged.Add(this, &MissionSystem::onMissionNodeChanged);
    GE::onVesselLoaded.Add(this, &MissionSystem::onVesselLoaded);
    GE::onGameSceneLoadRequested.Add(this, &MissionSystem::onGameSceneLoadRequested);
    RemoveMissionObjects();
    Game* game = HighLogic::CurrentGame();
    if (game != nullptr && (missionToStartObject || game->missionToStart)) {
        std::unique_ptr<Mission> mission = std::move(missionToStartObject);
        if (!mission) {
            mission = std::make_unique<Mission>();
            mission->Load(*game->missionToStart);
        }
        if (!MakingHistoryOrSigned(*mission)) {
            log::Error("[MissionSystem]: Unable to add mission to missions list: " + mission->title() +
                       " Making History DLC is not installed, or mission is not an allowed stock mission.");
            game->missionToStart = nullptr;
            Instance = nullptr;  // Object.Destroy(Instance)
            return;
        }
        mission->InitMission();
        missions.push_back(mission.get());
        missionObjects.push_back(std::move(mission));
        game->missionToStart = nullptr;
    }
    if (HighLogic::LoadedSceneIsEditor && game != nullptr && game->Mode == Game::Modes::MISSION_BUILDER && missionToEdit) {
        AddMission(missionToEdit);
        missionToEdit = nullptr;
    }
}

// MissionSystem.cs:133
void MissionSystem::Update() {
    if (IsActive && Instance != nullptr && HighLogic::LoadedSceneHasPlanetarium()) UpdateMissions();
}

// MissionSystem.cs:141
void MissionSystem::OnDestroy() {
    Game* game = HighLogic::CurrentGame();
    if (game != nullptr && (game->Mode == Game::Modes::MISSION || game->Mode == Game::Modes::MISSION_BUILDER))
        for (Mission* m : missions) m->situation->DestroySituation();
    RemoveMissionObjects(true);
    GE::Mission::onStarted.Remove(this, &MissionSystem::onMissionStarted);
    GE::Mission::onFinished.Remove(this, &MissionSystem::onMissionEnded);
    GE::Mission::onActiveNodeChanged.Remove(this, &MissionSystem::onMissionNodeChanged);
    GE::onVesselLoaded.Remove(this, &MissionSystem::onVesselLoaded);
    GE::onGameSceneLoadRequested.Remove(this, &MissionSystem::onGameSceneLoadRequested);
}

// MissionSystem.cs:158
bool MissionSystem::AddMission(const std::shared_ptr<MissionFileInfo>& missionInfo) {
    try {
        Mission* mission = LoadMission(missionInfo, false, true);
        if (mission == nullptr) throw NullReferenceException("mission");
        if (!MakingHistoryOrSigned(*mission)) {
            log::Error("[MissionSystem]: Unable to add mission to misions list: " + missionInfo->folderName +
                       " Making History DLC is not installed, or mission is not an allowed stock mission.");
            return false;
        }
        missions.push_back(mission);
        return true;
    } catch (const std::exception&) {
        log::Error("[MissionSystem]: Unable to add mission to misions list: " + missionInfo->folderName);
        return false;
    }
}

// MissionSystem.cs:178
Mission* MissionSystem::LoadMission(const std::shared_ptr<MissionFileInfo>& missionInfo, bool loadSavedMission, bool initMission, bool simple) {
    RemoveMissonObject(*missionInfo);
    auto owned = std::make_unique<Mission>(missionInfo);
    Mission* component = owned.get();
    missionObjects.push_back(std::move(owned));
    IsActive = false;
    component->isSimple = simple;
    const std::string text = loadSavedMission ? missionInfo->SaveFolderPath() + "persistent.sfs" : missionInfo->FilePath();
    if (Exists(text)) {
        try {
            ConfigNode::NodePtr configNode = ConfigNode::Load(text);  // bypassLocalization
            if (configNode) {
                const ConfigNode* source = configNode.get();
                if (loadSavedMission) {
                    source = extractmissionNode(*configNode);
                    if (source == nullptr) {
                        log::Info("[MissionSystem]: Unable to load mission: " + text + " Mission Node not found in file.");
                        return nullptr;
                    }
                }
                component->Load(*source, simple);
                if (initMission) component->InitMission();
                return component;
            }
            log::Info("[MissionSystem]: <b><color=orange>Mission path:</color></b> " + text);
        } catch (const std::exception& ex) {
            log::Error("[MissionSystem]: Unable to load mission: " + text + "\r\n" + ex.what());
        }
    } else if (missionInfo->missionType != MissionTypes::Steam) {
        log::Info("[MissionSystem]: <b><color=orange>Mission file not found:</color></b> " + text);
    }
    return nullptr;
}

// MissionSystem.cs:224
const ConfigNode* MissionSystem::extractmissionNode(const ConfigNode& node) {
    const ConfigNode* configNode = nullptr;
    if (node.HasNode("GAME")) {
        const ConfigNode* node2 = node.GetNode("GAME");
        for (const ConfigNode* n : node2->GetNodes("SCENARIO")) {
            const std::string value = n->GetValue("name").value_or("");
            if (value == "MissionSystem" && n->HasNode("MISSIONS")) {
                const ConfigNode* node3 = n->GetNode("MISSIONS");
                if (node3->HasNode("MISSION")) {
                    configNode = node3->GetNode("MISSION");
                    break;
                }
            }
        }
        if (configNode == nullptr && node2->HasNode("MISSIONTOSTART")) configNode = node2->GetNode("MISSIONTOSTART");
    }
    return configNode;
}

// MissionSystem.cs:305
Enumerator MissionSystem::SetupMissionGame(std::shared_ptr<MissionFileInfo> missionInfo, bool playMission, bool testMode, std::function<void()> onSuccess,
                                           std::function<void()> onFail, std::string overrideSaveFile, bool trackingStation) {
    bool planetariumTimePaused = false;
    if (!missionInfo) {
        log::Error("[MissionSystem]: missionInfo is null. Cannot build mission.");
        if (onFail) onFail();
        co_return;
    }
    Mask("#autoLOC_8002118");
    SetTestMode(testMode);
    auto restorePause = [&planetariumTimePaused] {
        if (Planetarium::fetch != nullptr) Planetarium::fetch->pause = planetariumTimePaused;
    };
    auto fail = [&] {
        Mask("");
        if (onFail) onFail();
        restorePause();
    };
    if (playMission) {
        // (the mission builder's action pane, ScaledSpace and ScaledCamera resets are the editor scene's)
        if (Scene() != GameScenes::MAINMENU) SwitchScene(GameScenes::MAINMENU);
        co_yield YieldInstruction::Null();
        SetupCraftSaveFiles(*missionInfo);
    }
    Mission* newMission = LoadMission(missionInfo, false, true);
    co_yield YieldInstruction::Null();
    if (Planetarium::fetch != nullptr) {
        if (newMission == nullptr) throw NullReferenceException("newMission");
        Planetarium::SetUniversalTime(newMission->situation->startUT);
        planetariumTimePaused = Planetarium::fetch->pause;
        Planetarium::fetch->pause = true;
        Planetarium::fetch->UpdateCBs();
        co_yield YieldInstruction::Null();
    }
    if (newMission == nullptr) throw NullReferenceException("newMission");
    if (Env::generateLaunchSites) Env::generateLaunchSites(*newMission);
    co_yield YieldInstruction::Null();
    if (playMission && !trackingStation && newMission->BlockPlayMission()) {
        fail();
        co_return;
    }
    const bool hasSave = Exists(missionInfo->SaveFolderPath() + "persistent.sfs");
    std::shared_ptr<Game> game;
    if (playMission && hasSave) {
        const std::string text = overrideSaveFile.empty() ? std::string("persistent") : overrideSaveFile;
        const std::string saveFolder = MissionsUtils::SavesPath() + missionInfo->folderName;
        ConfigNode::NodePtr configNode = GamePersistence::LoadSFSFile(text, saveFolder);
        game = GamePersistence::LoadGameCfg(configNode, text, true, false);
        HighLogic::currentGameOwner = game;
        HighLogic::CurrentGame(game.get());
        HighLogic::SaveFolder(saveFolder);
        if (!game) throw NullReferenceException("HighLogic.CurrentGame");
        GamePersistence::UpdateScenarioModules(*game, KSPScenarioType::GetAllScenarioTypesInAssemblies());
        if (configNode) GE::onGameStatePostLoad.Fire(configNode.get());
        GamePersistence::SaveGame(*game, "persistent", saveFolder, SaveMode::OVERWRITE);
        co_yield YieldInstruction::Null();
    } else {
        if (!newMission->situation) {
            log::Error("[MissionSystem]: Unable to start mission " + missionInfo->folderName + " as mission file would not load");
            if (playMission) SwitchScene(Scene());
            fail();
            co_return;
        }
        GenerateBriefingDialogNode(*newMission);
        co_yield YieldInstruction::Null();
        MissionSituation& newSituation = *newMission->situation;
        std::string saveFolder;
        if (Env::hostParameters && newSituation.gameParameters) Env::hostParameters(*newSituation.gameParameters);
        game = GamePersistence::CreateNewGame(newMission->PersistentSaveName(), playMission ? Game::Modes::MISSION : Game::Modes::MISSION_BUILDER,
                                              newSituation.gameParameters, "", newSituation.startScene(), newSituation.startFacility(),
                                              KSPScenarioType::GetAllScenarioTypesInAssemblies(), saveFolder);
        HighLogic::currentGameOwner = game;
        HighLogic::CurrentGame(game.get());
        HighLogic::SaveFolder(saveFolder);
        co_yield YieldInstruction::Null();
        game->flagURL = newMission->flagURL;
        newSituation.FillVesselSituationList(newMission->startNode(), false, trackingStation);
        co_yield YieldInstruction::Null();
        SetupMissionParameters(*newMission);
        co_yield YieldInstruction::Null();
        if (newSituation.crewRoster) {
            newSituation.crewRoster->UpdateExperience();
            game->CrewRoster = newSituation.crewRoster;
            ValidateCrewAssignments(*newMission);
        } else {
            game->CrewRoster = KerbalRoster::GenerateInitialCrewRoster(playMission ? Game_Modes::MISSION : Game_Modes::MISSION_BUILDER);
        }
        co_yield YieldInstruction::Null();
        if (playMission && newSituation.VesselsArePending() && !trackingStation) {
            VesselSituation* current = newSituation.CurrentVesselToBuild();
            if (current == nullptr) throw NullReferenceException("CurrentVesselToBuild");
            const bool sph = current->location->facility == EditorFacility::SPH;
            newSituation.startType = sph ? MissionSituation::StartTypeEnum::SPH : MissionSituation::StartTypeEnum::VAB;
            game->editorFacility = sph ? EditorFacility::SPH : EditorFacility::VAB;
            game->Parameters->Editor.startUpMode = 0;
            game->missionToStart = ConfigNode::Create("MISSIONTOSTART");
            newMission->Save(*game->missionToStart);
            GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE, GameScenes::EDITOR);
            CopyOver(missionInfo->SaveFolderPath() + "persistent.sfs", missionInfo->SaveFolderPath() + "reset.missionsfs");
            TakeMissionToStart(*newMission);
            Mask("");
            if (onSuccess) onSuccess();
            restorePause();
            co_return;
        }
        co_yield YieldInstruction::Null();
        if (playMission && (newSituation.startType == MissionSituation::StartTypeEnum::VesselList ||
                            newSituation.startType == MissionSituation::StartTypeEnum::SpaceCenter || trackingStation)) {
            setupFlightState_ = false;
            Mask("#autoLOC_8002116");
            co_yield YieldInstruction::Wait(HighLogic::Scheduler().StartCoroutine(SetupFlight(*newMission), owner_));
            co_yield YieldInstruction::Null();
            if (!setupFlightState_) {
                SwitchScene(Scene());
                if (Env::missionCriticalError) Env::missionCriticalError(*newMission, "");
                fail();
                co_return;
            }
            if (!trackingStation) {
                newMission->StartMission();
                co_yield YieldInstruction::Null();
            }
        }
        co_yield YieldInstruction::Null();
        game->missionToStart = ConfigNode::Create("MISSIONTOSTART");
        newMission->Save(*game->missionToStart);
        if (playMission) {
            const std::string savedName = GamePersistence::SaveGame("persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE, newSituation.startScene());
            co_yield YieldInstruction::Null();
            if (!savedName.empty())
                CopyOver(missionInfo->SaveFolderPath() + "persistent.sfs", missionInfo->SaveFolderPath() + "reset.missionsfs");
            if ((HighLogic::LoadedSceneIsMissionBuilder || Scene() == GameScenes::MAINMENU) && !savedName.empty() && game->flightState &&
                !game->flightState->protoVessels.empty()) {
                const VesselType vesselType = game->flightState->protoVessels.at(static_cast<size_t>(game->flightState->activeVesselIdx))->vesselType;
                if (vesselType > VesselType::Unknown && vesselType != VesselType::Flag && vesselType != VesselType::DeployedScienceController &&
                    vesselType != VesselType::DeployedSciencePart) {
                    const std::string dir = KSPUtil::ApplicationRootPath() + "saves/" + HighLogic::SaveFolder() + "/";
                    fs::remove(dir + "lastcreatevesselspawn.missionsfs");
                    co_yield YieldInstruction::Null();
                    CopyOver(dir + "persistent.sfs", dir + "lastcreatevesselspawn.missionsfs");
                    co_yield YieldInstruction::Null();
                    fs::remove(dir + "startcreatevesselspawn.missionsfs");
                    co_yield YieldInstruction::Null();
                    CopyOver(dir + "persistent.sfs", dir + "startcreatevesselspawn.missionsfs");
                    co_yield YieldInstruction::Null();
                }
            }
        }
        TakeMissionToStart(*newMission);
    }
    if (playMission && !testMode && MissionsEnvironment::analytics)
        // the C# reads missionInfo.HasSave (a File.Exists) again here, in MissionSystem.SetupMissionGame: a game created above already has its save
        MissionsEnvironment::analytics(Exists(missionInfo->SaveFolderPath() + "persistent.sfs") ? "LogSaveGameResumed" : "LogSaveGameCreated",
                                       newMission);
    Mask("");
    if (onSuccess) onSuccess();
}

// HighLogic.CurrentGame.missionToStart keeps the object alive: moved out of the MissionsGameObject list
void MissionSystem::TakeMissionToStart(Mission& mission) {
    for (auto it = missionObjects.begin(); it != missionObjects.end(); ++it) {
        if (it->get() != &mission) continue;
        missionToStartObject = std::move(*it);
        missionObjects.erase(it);
        return;
    }
}

// MissionSystem.cs:533
CelestialBody* MissionSystem::GetFlightStateActiveBody(Mission& newMission) {
    VesselSituation* situation = newMission.GetVesselSituationByVesselID(newMission.situation->startVesselID);
    if (situation != nullptr && situation->location) {
        switch (situation->location->situation) {
            case VesselLocation::VesselStartSituations::ORBITING: return situation->location->orbitSnapShot->Body();
            case VesselLocation::VesselStartSituations::PRELAUNCH: {
                if (PSystemSetup::Instance == nullptr) throw NullReferenceException("PSystemSetup.Instance");
                CelestialBody* launchSiteBody = PSystemSetup::Instance->GetLaunchSiteBody(situation->location->launchSite);
                return launchSiteBody != nullptr ? launchSiteBody : FlightGlobals::GetHomeBody();
            }
            case VesselLocation::VesselStartSituations::LANDED: return situation->location->vesselGroundLocation->targetBody;
        }
    }
    return FlightGlobals::GetHomeBody();
}

// MissionSystem.cs:558
void MissionSystem::SetupCraftSaveFiles(const MissionFileInfo& missionInfo) {
    for (const char* facility : {"VAB/", "SPH/"}) {
        const std::string path = missionInfo.ShipFolderPath() + facility;
        const std::string text = missionInfo.SaveFolderPath() + "Ships/" + facility;
        if (!DirExists(path)) continue;
        fs::create_directories(text);
        for (const std::string& fileName : CraftFiles(path)) CopyOver(path + fileName, text + fileName);
    }
    const std::string bannerPath = missionInfo.BannerPath();
    const std::string text2 = missionInfo.SaveFolderPath() + "Banners/";
    if (!DirExists(bannerPath)) return;
    fs::create_directories(text2);
    // missionInfo.SimpleMission
    Mission* simple = LoadMission(std::make_shared<MissionFileInfo>(missionInfo), Exists(missionInfo.SaveFolderPath() + "persistent.sfs"), false, true);
    if (simple == nullptr) throw NullReferenceException("missionInfo.SimpleMission");
    for (MEBannerType type : {MEBannerType::Menu, MEBannerType::Success, MEBannerType::Fail}) {
        const char* name = type == MEBannerType::Menu ? "Menu" : (type == MEBannerType::Success ? "Success" : "Fail");
        const std::string text3 = text2 + "/" + name + "/";
        fs::create_directories(text3);
        MEBannerEntry* banner = simple->GetBanner(type);
        if (banner == nullptr) throw NullReferenceException("banner");
        const std::string full = banner->FullPath(MissionsUtils::Paths::applicationRootPath);
        if (Exists(full)) CopyOver(full, text3 + fs::path(banner->fileName).filename().string());
    }
}

// MissionSystem.cs:617
void MissionSystem::GenerateBriefingDialogNode(Mission& newMission) {
    if (!newMission.situation->showBriefing) return;
    MENode* mENode = MENode::Spawn(&newMission);
    mENode->AddAction("ActionDialogMessage", nullptr);
    Actions::ActionDialogMessage* action =
        mENode->actionModules.empty() ? nullptr : dynamic_cast<Actions::ActionDialogMessage*>(mENode->actionModules[0].get());
    if (action != nullptr) {
        mENode->SetTitle("MissionBriefingMessage");
        newMission.startNode()->dockedNodes.push_back(mENode);
        mENode->dockParentNode = newMission.startNode();
        action->messageHeading = Loc::Format("#autoLOC_8002028");
        action->message = newMission.briefing;
        action->missionInstructor = newMission.situation->missionInstructor;
        action->isBriefingMessage = true;
        action->autoGrowDialogHeight = true;
        newMission.nodes.Add(mENode->id(), mENode);
        newMission.briefingNodeActive = true;
    }
    // else gameObject.DestroyGameObject(): the node stays owned by the mission, outside its node list
}

// MissionSystem.cs:644
void MissionSystem::CheckFireBriefingDialog(Mission& mission, bool chckMissionStarted) {
    if (!mission.situation->showBriefing || ((!chckMissionStarted || mission.isStarted()) && chckMissionStarted) || mission.startNode()->dockedNodes.empty())
        return;
    for (Actions::ActionDialogMessage* action : mission.GetAllActionModules<Actions::ActionDialogMessage>()) {
        if (action->node->IsDockedToStartNode() && action->node->Title() == "MissionBriefingMessage") {
            MissionsEnvironment::StartCoroutine(action->Fire());
            return;
        }
    }
}

// MissionSystem.cs:668
void MissionSystem::SetupMissionParameters(Mission& mission) {
    Game* game = HighLogic::CurrentGame();
    if (game == nullptr || !game->Parameters) throw NullReferenceException("HighLogic.CurrentGame.Parameters");
    GameParameters& p = *game->Parameters;
    const auto& extras = p.CustomParams<MissionParamsExtras>();
    p.SpaceCenter.CanGoToAstronautC = extras.facilityOpenAC;
    p.SpaceCenter.CanGoInSPH = extras.facilityOpenEditor;
    p.SpaceCenter.CanGoInVAB = extras.facilityOpenEditor;
    p.SpaceCenter.CanGoToRnD = false;
    p.SpaceCenter.CanGoToAdmin = false;
    p.SpaceCenter.CanGoToMissionControl = false;
    p.Difficulty.AutoHireCrews = mission.situation->autoGenerateCrew;
}

// MissionSystem.cs:679
Enumerator MissionSystem::SetupFlight(Mission& mission, bool trackingStation, std::function<void(Mission&)> onCompleted,
                                      std::function<void(Mission&, const std::string&)> onFailed) {
    const std::string message;
    MissionSituation& situation = *mission.situation;
    ConfigNode flightstateNode("FLIGHTSTATE");
    flightstateNode.AddValue("version", dotnet::FormatInt64(Versioning::version_major) + "." + dotnet::FormatInt64(Versioning::version_minor) + "." +
                                            dotnet::FormatInt64(Versioning::Revision));
    flightstateNode.AddValue("UT", situation.startUT);
    if (Scene() != GameScenes::MAINMENU) SwitchScene(GameScenes::MAINMENU);
    co_yield YieldInstruction::Null();
    if (Planetarium::fetch != nullptr) {
        Planetarium::SetUniversalTime(situation.startUT);
        Planetarium::fetch->UpdateCBs();
    }
    co_yield YieldInstruction::Null();
    std::vector<ConfigNode::NodePtr> vesselsNodes;
    int startVslIndx = 0;
    int totalVslIndex = 0;
    bool failedtobuildVessel = false;
    for (int i = 0; i < static_cast<int>(situation.VesselSituationList().Count()); ++i) {
        VesselSituation* vesselSituation = situation.VesselSituationList().KeyAt(i);
        if ((vesselSituation->readyToLaunch && !vesselSituation->launched) || trackingStation) {
            ConstructShip(*situation.VesselSituationList().KeyAt(i), mission, false);
            co_yield YieldInstruction::Null();
            if (vesselConfigNode) {
                vesselsNodes.push_back(vesselConfigNode);
                if (situation.VesselSituationList().KeyAt(i)->persistentId == situation.startVesselID) startVslIndx = totalVslIndex;
                totalVslIndex++;
            } else {
                failedtobuildVessel = true;
            }
        }
        co_yield YieldInstruction::Null();
    }
    if (failedtobuildVessel && vesselsNodes.empty()) {
        log::Warning("[MissionSystem]: Setup FlightMode failed. Cannot start mission.");
        if (onFailed) onFailed(mission, message);
        setupFlightState_ = false;
        co_return;
    }
    for (size_t i = 0; i < situation.startingActions.size(); ++i) {
        IActionModule* action = situation.startingActions[i];
        if (auto* asteroid = dynamic_cast<Actions::ActionCreateAsteroid*>(action)) {
            if (asteroid->location->locationChoice == ParamChoices_VesselSimpleLocation::Choices::orbit) {
                asteroid->location->orbit->Body()->inverseRotation = false;
                asteroid->location->orbit->Body()->CBUpdate();
                co_yield YieldInstruction::Null();
            }
            vesselsNodes.push_back(asteroid->GetProtoVesselNode());
            if (asteroid->GetPersistentID() == situation.startVesselID) startVslIndx = totalVslIndex;
            totalVslIndex++;
        } else if (auto* comet = dynamic_cast<Actions::ActionCreateComet*>(action)) {
            if (comet->location->locationChoice == ParamChoices_VesselSimpleLocation::Choices::orbit) {
                comet->location->orbit->Body()->inverseRotation = false;
                comet->location->orbit->Body()->CBUpdate();
                co_yield YieldInstruction::Null();
            }
            vesselsNodes.push_back(comet->GetProtoVesselNode());
            if (comet->GetPersistentID() == situation.startVesselID) startVslIndx = totalVslIndex;
            totalVslIndex++;
        } else if (auto* kerbal = dynamic_cast<Actions::ActionCreateKerbal*>(action)) {
            if (kerbal->location->locationChoice == ParamChoices_VesselSimpleLocation::Choices::orbit) {
                kerbal->location->orbit->Body()->inverseRotation = false;
                kerbal->location->orbit->Body()->CBUpdate();
                co_yield YieldInstruction::Null();
            }
            vesselsNodes.push_back(kerbal->SpawnKerbal(false));
            if (kerbal->persistentId == situation.startVesselID) startVslIndx = totalVslIndex;
            totalVslIndex++;
        } else if (auto* flag = dynamic_cast<Actions::ActionCreateFlag*>(action)) {
            vesselsNodes.push_back(flag->GetProtoVesselNode());
            totalVslIndex++;
        }
        co_yield YieldInstruction::Null();
    }
    situation.RemoveLaunchedVessels();
    co_yield YieldInstruction::Null();
    situation.startingActions.clear();
    flightstateNode.AddValue("activeVessel", startVslIndx);
    flightstateNode.AddValue("mapViewFiltering", -1026);
    flightstateNode.AddValue("commNetUIModeTracking", "Network");
    for (const ConfigNode::NodePtr& n : vesselsNodes) {
        if (!n) throw NullReferenceException("vesselsNodes");
        ConfigNode* added = flightstateNode.AddNode("VESSEL");
        n->CopyTo(*added);
    }
    Game* game = HighLogic::CurrentGame();
    if (game == nullptr) throw NullReferenceException("HighLogic.CurrentGame");
    game->flightState = std::make_shared<FlightState>(flightstateNode, game);
    if (onCompleted) onCompleted(mission);
    setupFlightState_ = true;
    co_yield YieldInstruction::Null();
}

// MissionSystem.cs:809
void MissionSystem::ConstructShip(VesselSituation& vesselSituation, Mission& newMission, bool instantiateVessel) {
    using Start = Contracts::Lite::PreBuiltVesselSituation::StartSituation;
    log::Info("[MissionSystem]: Constructing Ship (" + Loc::Format(vesselSituation.vesselName) + ")");
    returnVessel = nullptr;
    vesselConfigNode = nullptr;
    newMission.situation->VesselSituationLaunched(&vesselSituation);
    ConfigNode::NodePtr node = ConfigNode::Create();
    auto shipOut = std::make_unique<ShipConstruct>();
    bool flag = false;
    errorString = "";
    bool resetCBRequired = false;
    bool originalCBInverseRotation = false;
    MissionCraft* missionCraft = nullptr;
    ConfigNode::NodePtr emptyNode = ConfigNode::Create();
    const ConfigNode* configNode = emptyNode.get();
    const std::string facilityName = dotnet::EnumToString(vesselSituation.location->facility);
    for (int i = 0; i < newMission.craftFileList.Count(); ++i) {
        const std::shared_ptr<MissionCraft>& craft = newMission.craftFileList.At(i);
        if (!dotnet::EqualsOrdinalIgnoreCase(craft->craftFile, vesselSituation.craftFile)) continue;
        missionCraft = craft.get();
        configNode = craft->CraftNode();
        if (configNode == nullptr) throw NullReferenceException("CraftNode");
        if (craft->facility != facilityName) continue;
        if (shipOut->LoadShipWithParts(*configNode, vesselSituation.persistentId, true, errorString)) {
            flag = true;
            if (shipOut->steamPublishedFileId == 0 && ShipConstruction::env.steamIdFromSteamFolder)
                shipOut->steamPublishedFileId = ShipConstruction::env.steamIdFromSteamFolder(craft->craftFolder);
        }
        break;
    }
    if (!flag) {
        if (configNode->nodes().Count() > 0 && shipOut->LoadShipWithParts(*configNode, vesselSituation.persistentId, true, errorString)) {
            flag = true;
            if (shipOut->steamPublishedFileId == 0 && missionCraft != nullptr && missionCraft->craftFile == vesselSituation.craftFile &&
                ShipConstruction::env.steamIdFromSteamFolder)
                shipOut->steamPublishedFileId = ShipConstruction::env.steamIdFromSteamFolder(missionCraft->craftFolder);
        }
        if (!flag) {
            log::Error("[MissionsExpansion] Failed to load mission vessel: " + vesselSituation.vesselName);
            log::Error(errorString);
            newMission.situation->VesselSituationLaunched(&vesselSituation);
            return;
        }
    }
    VesselLocation& location = *vesselSituation.location;
    Contracts::Lite::PreBuiltVesselSituation sit;
    sit.situation = location.situation == VesselLocation::VesselStartSituations::LANDED
                        ? Start::LANDED
                        : (location.situation == VesselLocation::VesselStartSituations::PRELAUNCH ? Start::PRELAUNCH : Start::ORBITING);
    sit.playerCreated = vesselSituation.playerCreated;
    sit.craftFile = vesselSituation.craftFile;
    sit.focusOnSpawn = vesselSituation.focusonSpawn;
    sit.vesselName = vesselSituation.vesselName;
    sit.brakesOn = location.brakesOn;
    sit.launchSite = location.launchSite;
    if (location.vesselGroundLocation) {
        sit.targetBody = location.vesselGroundLocation->targetBody;
        sit.latitude = location.vesselGroundLocation->latitude;
        sit.longitude = location.vesselGroundLocation->longitude;
        sit.splashed = location.vesselGroundLocation->splashed;
        // MissionQuaternion.quaternion = Quaternion.Euler(eulerAngles)
        sit.rotation = UnityNative::Euler(location.vesselGroundLocation->rotation->eulerAngles());
    }
    auto clampCheck = [&](bool overrideSituationCheck) {
        return SpawnEnv::checkLaunchClamps ? SpawnEnv::checkLaunchClamps(*shipOut, sit, overrideSituationCheck) : true;
    };
    const std::string clampMessage = "[MissionsExpansion] Failed to build mission vessel: " + vesselSituation.vesselName +
                                     " as it contains launch clamps and has a starting situation of Orbiting.";
    if (!vesselSituation.playerCreated) {
        shipOut->shipName = Loc::Format(vesselSituation.vesselName);
        if (sit.situation == Start::ORBITING && !clampCheck(false)) {
            log::Error(clampMessage);
            return;
        }
    }
    Game* game = HighLogic::CurrentGame();
    if (game == nullptr || !game->CrewRoster) throw NullReferenceException("HighLogic.CurrentGame.CrewRoster");
    std::shared_ptr<VesselCrewManifest> crewManifest = VesselCrewManifest::FromConfigNode(*configNode);
    crewManifest->AddCrewMembers(vesselSituation.vesselCrew, *game->CrewRoster);
    if (vesselSituation.autoGenerateCrew) {
        const bool autoHireCrews = game->Parameters->Difficulty.AutoHireCrews;
        game->Parameters->Difficulty.AutoHireCrews = vesselSituation.autoGenerateCrew;
        crewManifest = game->CrewRoster->DefaultCrewForVessel(*configNode, crewManifest.get(), true, true);
        game->Parameters->Difficulty.AutoHireCrews = autoHireCrews;
    }
    vesselSituation.SetVesselCrew(*game->CrewRoster, *crewManifest);
    ShipConstruction::ShipManifest = crewManifest.get();  // MissionSystem.cs:889
    ShipConstruction::shipManifestOwner = crewManifest;   // after it: the one before goes now
    const bool flag4 = sit.situation == Start::LANDED;
    const bool flag6 = sit.situation == Start::PRELAUNCH;
    const bool flag7 = sit.situation == Start::ORBITING;
    if (flag7) setBodyRotation(*location.orbitSnapShot->Body(), resetCBRequired, originalCBInverseRotation);
    Orbit orbit = location.orbitSnapShot->RelativeOrbit(&newMission);
    if (flag4 || flag6) {
        if (flag6) {
            if (PSystemSetup::Instance == nullptr) throw NullReferenceException("PSystemSetup.Instance");
            CelestialBody* launchSiteBody = PSystemSetup::Instance->GetLaunchSiteBody(location.launchSite);
            if (launchSiteBody != nullptr) location.vesselGroundLocation->targetBody = launchSiteBody;
            sit.targetBody = location.vesselGroundLocation->targetBody;
        }
        orbit.referenceBody = location.vesselGroundLocation->targetBody;
    }
    Contracts::Lite::SpawnPlacement placed;
    if (flag4) {
        Contracts::Lite::PlaceLanded(*shipOut, sit, sit.targetBody, configNode->GetValue("type").value_or(""), [&] {
            if (vesselSituation.playerCreated) return true;
            shipOut->shipName = Loc::Format(vesselSituation.vesselName);
            EditorDriver::editorFacility = location.facility;
            return clampCheck(true);
        }, placed);
        if (!placed.error.empty()) {
            log::Error(clampMessage);
            return;
        }
    }
    if (flag6) {
        Contracts::Lite::PlacePrelaunch(*shipOut, sit, placed);
        if (!placed.error.empty()) {
            log::Error(placed.error);
            return;
        }
    }
    const std::string flagURL = shipOut->missionFlag != "" ? shipOut->missionFlag : newMission.flagURL;
    LaunchPlacement rootPlacement;
    if (!shipOut->liveParts.empty()) {
        rootPlacement.rootPosition = shipOut->liveParts[0]->partTransform.position;
        rootPlacement.rootRotation = shipOut->liveParts[0]->partTransform.rotation;
    }
    struct CurrentGameScope {
        Game* previous;
        explicit CurrentGameScope(Game* g) : previous(ShipConstruction::env.CurrentGame) {
            if (previous == nullptr) ShipConstruction::env.CurrentGame = g;
        }
        ~CurrentGameScope() { ShipConstruction::env.CurrentGame = previous; }
    } currentGameScope(game);
    std::unique_ptr<Vessel> vessel2;
    try {
        vessel2 = ShipConstruction::AssembleForLaunch(*shipOut, placed.landedAt, placed.displaylandedAt, flagURL, *game, crewManifest.get(), true, false,
                                                      flag4 || flag6, !instantiateVessel, std::make_shared<Orbit>(orbit), flag7, placed.splashed,
                                                      rootPlacement);
        ToggleVesselComponents(*vessel2, false);
    } catch (const std::exception& e) {
        log::Error("[MissionSystem]: Unable to Assemble Vessel :" + vesselSituation.vesselName + " Vessel spawning Failed [" + e.what() + "]");
        return;
    }
    ProtoVessel* proto = vessel2->OwnedProtoVessel();
    if (proto == nullptr) throw NullReferenceException("vessel2.protoVessel");
    Contracts::Lite::FinishAssembled(*vessel2, *proto, sit, placed, flagURL);
    if (flag7 && !instantiateVessel) setVesselOrbitPosition(*vessel2);
    proto->Save(*node);
    FlightRegistry::RemoveVessel(vessel2.get());
    if (resetCBRequired) {
        if (flag7 && !HighLogic::LoadedSceneIsFlight) {
            location.orbitSnapShot->Body()->inverseRotation = originalCBInverseRotation;
            location.orbitSnapShot->Body()->CBUpdate();
        } else if (!flag7) {
            location.vesselGroundLocation->targetBody->inverseRotation = originalCBInverseRotation;
            location.vesselGroundLocation->targetBody->CBUpdate();
        }
    }
    if (instantiateVessel) {
        proto->Load(game->flightState.get(), vessel2.get());
        if (flag7 && HighLogic::LoadedSceneIsFlight) setVesselOrbit(*vessel2);
        returnVessel = proto->vesselRef != nullptr ? proto->vesselRef : vessel2.get();
        if (Scene() != GameScenes::FLIGHT) {
            game->flightState->protoVessels.push_back(proto->shared_from_this());
            if (vesselSituation.focusonSpawn)
                game->flightState->activeVesselIdx = static_cast<int>(game->flightState->protoVessels.size()) - 1;
            GE::onNewVesselCreated.Fire(vessel2.get());
        }
        if (HighLogic::LoadedSceneIsFlight && !vesselSituation.focusonSpawn) {
            ToggleVesselComponents(*vessel2, false);
            vessel2->GoOnRails();
            if (placed.setPosition) {
                vessel2->SetPosition(placed.position);
                vessel2->CoMD = placed.position;
                vessel2->CoM = placed.position.ToVector3f();
                proto->CoM = vessel2->CoM;
            }
        }
        // (outside FLIGHT the C#'s vessel2.gameObject was destroyed: no reactivation)
        if (Scene() == GameScenes::FLIGHT) {
            Vessel* raw = vessel2.get();
            HighLogic::Scheduler().StartCoroutine([](VesselLink v) -> Enumerator {  // null once the vessel is destroyed (WP-FIX-16)
                co_yield YieldInstruction::WaitForEndOfFrame();
                if (v != nullptr && !v->parts.empty()) ToggleVesselComponents(*v, true);
            }(raw), owner_);
        }
        Contracts::Lite::PreBuiltShipSpawner::spawned.push_back({std::move(vessel2)});  // the scene owns the Vessel objects
    }
    vesselConfigNode = node;
    if (Scene() == GameScenes::SPACECENTER && SpawnEnv::resetKSCMarkers) SpawnEnv::resetKSCMarkers();
}

// MissionSystem.cs:1276
void MissionSystem::ToggleVesselComponents(Vessel& vessel, bool toggleValue) {
    if (SpawnEnv::toggleVesselComponents) SpawnEnv::toggleVesselComponents(vessel, toggleValue);
}

// MissionSystem.cs:1302
void MissionSystem::setVesselOrbit(Vessel& vessel) {
    FlightGlobals::overrideOrbit = true;
    HighLogic::Scheduler().StartCoroutine([]() -> Enumerator {
        co_yield YieldInstruction::WaitForSeconds(2.0f);  // Invoke("disableOverride", 2f) (MissionSystem.cs:1346)
        if (Env::collisionBypass) Env::collisionBypass(false);
        FlightGlobals::overrideOrbit = false;
    }(), owner_);
    setVesselOrbitPosition(vessel);
    vessel.SetIgnoreCollisionsFrames(60);
    if (Env::collisionBypass) Env::collisionBypass(true);
    // vessel.protoVessel = new ProtoVessel(vessel, preCreate: true)
    auto replaced = std::make_shared<ProtoVessel>(vessel, true);
    vessel.protoVessel = replaced.get();
    orbitProtoVessels_.push_back(std::move(replaced));
}

// MissionSystem.cs:1312
void MissionSystem::setVesselOrbitPosition(Vessel& vessel) {
    vessel.mainBody()->CBUpdate();
    const double sma = dotnet::Math::Min(vessel.mainBody()->sphereOfInfluence * 0.99, vessel.orbit().semiMajorAxis);
    const Vector3d positionAtUT = vessel.orbit().getPositionAtUT(Planetarium::GetUniversalTime());
    double lat = 0.0, lon = 0.0, alt = 0.0;
    vessel.orbit().referenceBody->GetLatLonAlt(positionAtUT, lat, lon, alt);
    ProtoVessel* proto = vessel.protoVessel != nullptr ? vessel.protoVessel : vessel.OwnedProtoVessel();
    if (proto == nullptr) throw NullReferenceException("vessel.protoVessel");
    vessel.latitude = (proto->latitude = lat);
    vessel.longitude = (proto->longitude = lon);
    vessel.altitude = (proto->altitude = alt);
    vessel.skipGroundPositioning = true;
    Orbit& o = vessel.orbit();
    o.SetOrbit(o.inclination, o.eccentricity, sma, o.LAN, o.argumentOfPeriapsis, o.meanAnomalyAtEpoch, Planetarium::GetUniversalTime(), vessel.mainBody());
    if (vessel.orbitDriver) {
        vessel.orbitDriver->updateFromParameters();
        vessel.orbitDriver->SetOrbitMode(OrbitDriver::UpdateMode::UPDATE);
    }
    vessel.vesselTransform.position = vessel.orbit().referenceBody->GetWorldSurfacePosition(lat, lon, alt).ToVector3f();
    vessel.SetPosition(positionAtUT);
    vessel.CoMD = positionAtUT;
    vessel.CoM = positionAtUT.ToVector3f();
    vessel.vesselTransform.position = positionAtUT.ToVector3f();
}

// MissionSystem.cs:1333
void MissionSystem::setBodyRotation(CelestialBody& body, bool& resetCBRequired, bool& originalCBInverseRotation) {
    resetCBRequired = false;
    originalCBInverseRotation = body.inverseRotation;
    if (Scene() == GameScenes::SPACECENTER && body.inverseRotation) {
        resetCBRequired = true;
        originalCBInverseRotation = body.inverseRotation;
        body.inverseRotation = false;
        body.CBUpdate();
    }
}

// MissionSystem.cs:1382
void MissionSystem::ValidateCrewAssignments(Mission& mission) {
    KerbalRoster* roster = mission.situation->crewRoster.get();
    for (VesselSituation* s : mission.GetAllVesselSituations()) {
        MissionCraft* craft = mission.GetCraftBySituationsVesselID(s->persistentId);
        auto setStatus = [&](ProtoCrewMember::RosterStatus status) {
            for (size_t j = 0; j < s->vesselCrew.size(); ++j) {
                for (size_t k = 0; k < s->vesselCrew[j].crewNames.size(); ++k) {
                    if (roster == nullptr) throw NullReferenceException("situation.crewRoster");
                    KerbalRoster::PCM pcm = (*roster)[s->vesselCrew[j].crewNames[k]];
                    if (pcm) pcm->set_rosterStatus(status);
                }
            }
        };
        if (craft != nullptr) {
            const ConfigNode* craftNode = craft->CraftNode();
            if (craftNode == nullptr || roster == nullptr) throw NullReferenceException("CraftNode");
            VesselCrewManifest::FromConfigNode(*craftNode)->AddCrewMembers(s->vesselCrew, *roster);
        } else {
            setStatus(ProtoCrewMember::RosterStatus::Available);
            s->vesselCrew.clear();
        }
        setStatus(ProtoCrewMember::RosterStatus::Assigned);
    }
}

// MissionSystem.cs:1422 (UpdateMission is not called on a mission that has ended: DoEndMissionActions runs once)
void MissionSystem::UpdateMissions() {
    for (size_t i = 0; i < missions.size(); ++i) {
        Mission* mission = missions[i];
        if (mission != nullptr && !mission->isEnded()) mission->UpdateMission();
    }
}

// MissionSystem.cs:1434
void MissionSystem::OnLoad(ConfigNode& node) {
    HighLogic::Scheduler().StartCoroutine(OnLoadRoutine(node.CreateCopy()), owner_);
}

// MissionSystem.cs:1439
Enumerator MissionSystem::OnLoadRoutine(ConfigNode::NodePtr node) {
    co_yield YieldInstruction::Null();
    save_detail::TryGetEnum(*node, "cameraLockOptions", cameraLockOptions_, MissionCameraLockOptions::NoChange);
    save_detail::TryGetEnum(*node, "cameraLockMode", cameraLockMode_, MissionCameraModeOptions::NoChange);
    if (!missionScoreInfo) missionScoreInfo = MissionScoreInfo::LoadScores();
    if (node->HasNode("MISSIONS")) {
        for (const ConfigNode* configNode : node->GetNode("MISSIONS")->GetNodes("MISSION")) {
            bool duplicate = false;
            if (configNode->HasValue("id")) {
                const Guid guid = Guid::Parse(*configNode->GetValue("id"));
                for (Mission* m : missions) {
                    if (m->id() == guid) {
                        log::Error("[MissionSystem]: Attempting to load duplicate mission with id: (" + guid.ToString() + ") Skipping..");
                        duplicate = true;
                    }
                }
            }
            if (duplicate) continue;
            auto mission = std::make_unique<Mission>();
            mission->Load(*configNode);
            if (!MakingHistoryOrSigned(*mission)) {
                log::Error("[MissionSystem]: Unable to add mission to misions list: " + mission->title() +
                           " Making History DLC is not installed, or mission is not an allowed stock mission.");
                missionObjects.push_back(std::move(mission));
                continue;
            }
            mission->InitMission();
            missions.push_back(mission.get());
            missionObjects.push_back(std::move(mission));
        }
    }
    for (size_t k = 0; k < missions.size(); ++k) missions[k]->ResumeMission();
    IsActive = true;
    if (CameraLockMode() == MissionCameraModeOptions::IVA) MissionsEnvironment::PostScreenMessage(Loc::Format("#autoLOC_8003106"), 3.0f);  // UPPER_CENTER
    GE::Mission::onMissionsLoaded.Fire();
}

// MissionSystem.cs:1496
void MissionSystem::OnSave(ConfigNode& node) {
    ConfigNode* configNode = node.AddNode("MISSIONS");
    for (Mission* m : missions) m->Save(*configNode->AddNode("MISSION"));
    node.AddValue("cameraLockOptions", dotnet::EnumToString(cameraLockOptions_));
    node.AddValue("cameraLockMode", dotnet::EnumToString(cameraLockMode_));
}

// MissionSystem.cs:1509
void MissionSystem::CreateCheckpoint(MENode& node, bool addUTStamp) {
    if (!MissionsEnvironment::MakingHistoryInstalled()) return;
    for (auto& group : node.testGroups)
        for (auto& module : group->testModules)
            if (!module->ShouldCreateCheckpoint()) return;
    const ClearToSaveStatus status = FlightGlobals::ActiveVessel == nullptr ? ClearToSaveStatus::NOT_WHILE_MOVING_OVER_SURFACE : FlightGlobals::ClearToSave();
    if (status != ClearToSaveStatus::CLEAR && !settings::CanAlwaysQuicksave() &&
        (status == ClearToSaveStatus::NOT_WHILE_ON_A_LADDER || status == ClearToSaveStatus::NOT_WHILE_MOVING_OVER_SURFACE || node.isStartNode)) {
        MissionsEnvironment::PostScreenMessage(FlightGlobals::GetNotClearToSaveStatusReason(status, "Checkpoint"), 2.0f);
        return;
    }
    Game* current = HighLogic::CurrentGame();
    if (current == nullptr) throw NullReferenceException("HighLogic.CurrentGame");
    Game& game = current->Updated(GameScenes::FLIGHT);
    game.startScene = GameScenes::FLIGHT;
    // string.Format("checkpoint_{0}[_{1:F2}]", node.id, node.activatedUT)
    std::string name = "checkpoint_" + node.id().ToString();
    if (addUTStamp) name += "_" + dotnet::FormatDoubleF(node.activatedUT, 2);
    GamePersistence::SaveGame(game, name, HighLogic::SaveFolder(), SaveMode::BACKUP);
    MissionsEnvironment::PostScreenMessage(Loc::Format("#autoLOC_8005069"), 2.0f);
    if (status == ClearToSaveStatus::CLEAR) GamePersistence::SaveGame(game, "persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
}

// MissionSystem.cs:1549
void MissionSystem::onGameSceneLoadRequested(GameScenes) { IsActive = false; }

// MissionSystem.cs:1554
void MissionSystem::onMissionStarted(Mission*) { log::Info("[MissionSystem]: Mission Started - MissionSystem"); }

// MissionSystem.cs:1559
void MissionSystem::onMissionEnded(Mission* mission) {
    DisplayMissionEndMessage(*mission);
    if (!IsTestMode) {
        missionScoreInfo->AddScore(*mission);
        missionScoreInfo->SaveScores();
    }
}

// MissionSystem.cs:1569
void MissionSystem::onMissionNodeChanged(Mission* mission, events::GameEvents::FromToAction<MENode*, MENode*> nodeChanges) {
    if (settings::LogNodeActivations()) {
        log::Info("[MissionSystem]: Node Changed in Mission: " + Loc::Format(mission->title()));
        log::Info("[MissionSystem]: fromNode: " + Loc::Format(nodeChanges.from->Title()));
        log::Info("[MissionSystem]: toNode: " + Loc::Format(nodeChanges.to->Title()));
    }
    if (IsTestMode && settings::TestAutomaticCheckpoints()) CreateCheckpoint(*nodeChanges.to);
}

// MissionSystem.cs:1583
void MissionSystem::onVesselLoaded(Vessel* v) {
    if (!v->isEVA() || v->GetDiscoveryInfo().Level() == DiscoveryLevels::Owned) return;
    if (v->loaded) {
        if (v->GetDiscoveryInfo().Level() != DiscoveryLevels::Owned) v->GetDiscoveryInfo().SetLevel(DiscoveryLevels::Owned);
        return;
    }
    ProtoVessel* protoVessel = v->protoVessel;
    if (protoVessel == nullptr || !protoVessel->discoveryInfo) throw NullReferenceException("protoVessel.discoveryInfo");
    int discoveryLevels = static_cast<int>(DiscoveryLevels::None);
    if (protoVessel->discoveryInfo->HasValue("state")) discoveryLevels = dotnet::ParseInt32(*protoVessel->discoveryInfo->GetValue("state"));
    if (discoveryLevels != static_cast<int>(DiscoveryLevels::Owned)) protoVessel->discoveryInfo->SetValue("state", "-1", true);
}

// MissionSystem.cs:1609
void MissionSystem::DisplayMissionEndMessage() {
    for (Mission* m : missions) {
        if (m->isEnded()) {
            DisplayMissionEndMessage(*m);
            return;
        }
    }
}

// MissionSystem.cs:1629
void MissionSystem::DisplayMissionEndMessage(Mission& finishedMission) {
    log::Info("[MissionSystem]: Mission Finished - " + finishedMission.gameObjectName);
    if (Env::missionEndDialog) Env::missionEndDialog(finishedMission);
}

// MissionSystem.cs:1635
bool MissionSystem::HasFinishedMission() {
    return std::any_of(missions.begin(), missions.end(), [](Mission* m) { return m->isEnded(); });
}

// MissionSystem.cs:1650
void MissionSystem::RemoveMissionObjects(bool removeAll) {
    // MissionEditorLogic.Instance's mission: MissionsEnvironment::editorMission
    Mission* editorMission = MissionsEnvironment::editorMission ? MissionsEnvironment::editorMission() : nullptr;
    for (int num = static_cast<int>(missionObjects.size()) - 1; num >= 0; --num) {
        Mission* component = missionObjects[static_cast<size_t>(num)].get();
        const bool listed = std::find(missions.begin(), missions.end(), component) != missions.end();
        // (missionToStart is held apart from the list, so `missionToStart != component` is always true for a listed object)
        if (component != editorMission && (!listed || removeAll || component->isSimple)) {
            std::erase(missions, component);
            missionObjects.erase(missionObjects.begin() + num);
        }
    }
}

// MissionSystem.cs:1667
void MissionSystem::RemoveMissonObject(const MissionFileInfo& fileInfo) {
    for (int num = static_cast<int>(missionObjects.size()) - 1; num >= 0; --num) {
        Mission* component = missionObjects[static_cast<size_t>(num)].get();
        if (component->missionInfo.get() == &fileInfo) {
            std::erase(missions, component);
            missionObjects.erase(missionObjects.begin() + num);
        }
    }
}

// MissionSystem.cs:1684
void MissionSystem::SetLockedCamera(Mission* mission, MissionCameraModeOptions newCameraMode, MissionCameraLockOptions newCameraLock) {
    if (Instance != nullptr) Instance->UpdateLockedCameraSettings(mission, newCameraMode, newCameraLock);
}

// MissionSystem.cs:1692
void MissionSystem::UpdateLockedCameraSettings(Mission* mission, MissionCameraModeOptions newCameraMode, MissionCameraLockOptions newCameraLock) {
    for (Mission* m : missions) {
        if (mission != nullptr && !(m->id() == mission->id())) {
            if (newCameraLock != MissionCameraLockOptions::NoChange) mission->cameraLockOptions = MissionCameraLockOptions::NoChange;
            if (newCameraMode != MissionCameraModeOptions::NoChange) mission->cameraLockMode = MissionCameraModeOptions::NoChange;
        }
    }
    if (newCameraLock != MissionCameraLockOptions::NoChange) cameraLockOptions_ = newCameraLock;
    if (newCameraMode != MissionCameraModeOptions::NoChange) {
        cameraLockMode_ = newCameraMode;
        return;
    }
    if (cameraLockOptions_ != MissionCameraLockOptions::LockAllowMap && cameraLockOptions_ != MissionCameraLockOptions::LockDisableMap) return;
    const std::optional<MissionCameraMode> current = Env::cameraMode ? Env::cameraMode() : std::nullopt;
    if (!current) return;
    if (*current == MissionCameraMode::Flight) {
        cameraLockMode_ = MissionCameraModeOptions::Flight;
        if (mission != nullptr) mission->cameraLockMode = MissionCameraModeOptions::Flight;
    } else if (*current == MissionCameraMode::IVA || *current == MissionCameraMode::Internal) {
        cameraLockMode_ = MissionCameraModeOptions::IVA;
        if (mission != nullptr) mission->cameraLockMode = MissionCameraModeOptions::Flight;
    }
}

// MissionSystem.cs:1741
bool MissionSystem::AllowCameraSwitch(MissionCameraMode newCameraMode) {
    if (Instance == nullptr || !MissionsEnvironment::MakingHistoryInstalled()) return true;
    const bool unlocked = Instance->cameraLockOptions_ == MissionCameraLockOptions::NoChange || Instance->cameraLockOptions_ == MissionCameraLockOptions::Unlock;
    switch (newCameraMode) {
        case MissionCameraMode::Flight: return unlocked || Instance->cameraLockMode_ == MissionCameraModeOptions::Flight;
        case MissionCameraMode::Map: return Instance->cameraLockOptions_ != MissionCameraLockOptions::LockDisableMap;
        case MissionCameraMode::IVA:
        case MissionCameraMode::Internal: return unlocked || Instance->cameraLockMode_ == MissionCameraModeOptions::IVA;
        default: return false;
    }
}

// MissionSystem.cs:1769
void MissionSystem::EnforceCameraModeAndLocks() {
    if (Instance == nullptr || !MissionsEnvironment::MakingHistoryInstalled()) return;
    const std::optional<MissionCameraMode> current = Env::cameraMode ? Env::cameraMode() : std::nullopt;
    if (!current || (Instance->cameraLockOptions_ == MissionCameraLockOptions::LockAllowMap && *current == MissionCameraMode::Map)) return;
    auto enforce = [&](MissionCameraMode mode) {
        if (*current != mode) {
            if (Env::setCameraMode) Env::setCameraMode(mode);
        } else if (Instance->cameraLockOptions_ == MissionCameraLockOptions::Unlock) {
            ClearCameraModeAndLocks();
        }
    };
    if (Instance->cameraLockMode_ == MissionCameraModeOptions::Flight) enforce(MissionCameraMode::Flight);
    if (Instance->cameraLockMode_ == MissionCameraModeOptions::IVA) enforce(MissionCameraMode::IVA);
}

// MissionSystem.cs:1802
void MissionSystem::ClearCameraModeAndLocks() {
    Instance->cameraLockMode_ = MissionCameraModeOptions::NoChange;
    Instance->cameraLockOptions_ = MissionCameraLockOptions::NoChange;
    Instance->UpdateLockedCameraSettings(nullptr, MissionCameraModeOptions::NoChange, MissionCameraLockOptions::NoChange);
}

void MissionSystem::Register() {
    ScenarioModuleFactory::Register("MissionSystem", [](const std::string&) { return std::unique_ptr<ScenarioModule>(new MissionSystem()); });
    MissionsEnvironment::missionSystemActive = [] { return IsActive; };
    MissionsEnvironment::checkFireBriefingDialog = [](Mission* m) {
        if (Instance != nullptr) Instance->CheckFireBriefingDialog(*m, false);
    };
    MissionsEnvironment::setLockedCamera = [](Mission* m, MissionCameraModeOptions mode, MissionCameraLockOptions lock) { SetLockedCamera(m, mode, lock); };
    HighLogic::removeMissionObjects = [] { RemoveMissionObjects(true); };
    HighLogic::removeMissionToStartObject = [] { missionToStartObject.reset(); };
}

void MissionSystem::ResetStatics() {
    missions.clear();
    missionObjects.clear();
    missionToStartObject.reset();
    missionScoreInfo.reset();
    orbitProtoVessels_.clear();
    awardDefinitions = nullptr;
    missionToEdit.reset();
    Instance = nullptr;
    IsActive = false;
    SetTestMode(false);
    MissionSystemEnvironment::Reset();
}

}  // namespace ksp::Expansions::Missions::Runtime
