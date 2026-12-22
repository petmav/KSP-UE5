// WP-54c / WP-54d: Assembly-CSharp/Expansions/Missions/Runtime/MissionSystem.cs (Expansions.Missions.Runtime.MissionSystem), the ScenarioModule that
// owns the running missions. Ported: state, load / save, mission lookup and ownership, craft save files, the briefing node, SetupMissionGame,
// SetupFlight, ConstructShip, vessel / crew bookkeeping, the event handlers, the camera lock rules, checkpoints and end-of-mission handling.
// Scene work (scene switches, dialogs, camera, loading mask, KSC markers, launch site generation) goes through MissionSystemEnvironment;
// the ship placement seams are the ones of PreBuiltSpawnEnvironment (ksp/fineprint/prebuilt_spawn.hpp). Not ported: LoadMetaMission
// (the .loadmeta profile of MissionPlayDialog, a UI class).
//
// Ownership: the C# missions are MonoBehaviours on children of the "MissionsGameObject"; here MissionSystem owns them in `missionObjects`.
// HighLogic.CurrentGame.missionToStart is a Mission in the C# and a MISSIONTOSTART ConfigNode in kspcore's Game: `missionToStartObject` is the
// live object that goes with it (absent: OnAwake loads the node).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/missions/mission.hpp"
#include "ksp/missions/mission_extras.hpp"
#include "ksp/save/game.hpp"

namespace ksp {
class CelestialBody;
class Game;
class ProtoVessel;
class ScenarioModule;
class ShipConstruct;
class Vessel;
class VesselCrewManifest;
}  // namespace ksp

namespace ksp::Expansions::Missions {
class Awards;
class VesselSituation;

namespace MissionsUtils {
// MissionsUtils.cs:177
int GetFacilityLimit(const std::string& facilityName, int defaultLevel);
}  // namespace MissionsUtils
}  // namespace ksp::Expansions::Missions

namespace ksp::Expansions::Missions::Runtime {

// CameraManager.CameraMode values the lock rules read (CameraManager.cs)
enum class MissionCameraMode { Flight = 0, Map = 1, External = 2, IVA = 3, Internal = 4 };

struct MissionSystemEnvironment {
    // PSystemSetup.OnSceneChange(scene) + OnLevelLoaded(scene). Unset: PSystemSetup::Instance when there is one.
    static inline std::function<void(GameScenes)> switchScene;
    // LoadingBufferMask: a text key or "Show" shows it, "" hides it
    static inline std::function<void(const std::string& text)> loadingMask;
    // MissionEndDialog.Display(mission)
    static inline std::function<void(Mission&)> missionEndDialog;
    // mission.GenerateMissionLaunchSites(null) (MakingHistory launch site objects)
    static inline std::function<void(Mission&)> generateLaunchSites;
    // mission.MissionCriticalError(errorString) (popup and scene reset)
    static inline std::function<void(Mission&, const std::string&)> missionCriticalError;
    // CameraManager.Instance.currentCameraMode (nullopt = no CameraManager) / SetCameraMode
    static inline std::function<std::optional<MissionCameraMode>()> cameraMode;
    static inline std::function<void(MissionCameraMode)> setCameraMode;
    // KSCVesselMarkers.fetch.RefreshMarkers() is PreBuiltSpawnEnvironment::resetKSCMarkers.
    // SpaceTracking.Instance.SetVessel(vessel, keepFocus: true)
    static inline std::function<void(Vessel*)> trackingStationSetVessel;
    // CollisionEnhancer.bypass
    static inline std::function<void(bool)> collisionBypass;
    static void Reset();
};

class MissionSystem : public ScenarioModule {
public:
    MissionSystem();
    ~MissionSystem() override;

    // MissionSystem.cs:30 (public static List<Mission>)
    static inline std::vector<Mission*> missions;
    static inline std::vector<std::unique_ptr<Mission>> missionObjects;   // the MissionsGameObject children
    static inline std::unique_ptr<Mission> missionToStartObject;          // HighLogic.CurrentGame.missionToStart
    static inline std::vector<std::shared_ptr<ProtoVessel>> orbitProtoVessels_;  // setVesselOrbit's new ProtoVessel objects
    static inline std::unique_ptr<MissionScoreInfo> missionScoreInfo;     // :32
    static inline Awards* awardDefinitions = nullptr;                     // :35 (the MEAwards prefab: the host's)
    static inline std::shared_ptr<MissionFileInfo> missionToEdit;         // :37
    static inline MissionSystem* Instance = nullptr;                      // :55
    static inline bool IsActive = false;                                  // :57
    static inline bool IsTestMode = false;                                // :59
    static bool HasMissions() { return !missions.empty(); }               // :61

    Vessel* returnVessel = nullptr;                                       // :47
    std::string errorString;                                              // :49
    ConfigNode::NodePtr vesselConfigNode;                                 // :51

    MissionCameraModeOptions CameraLockMode() const { return cameraLockMode_; }     // :84
    MissionCameraLockOptions CameraLockOptions() const { return cameraLockOptions_; }  // :86
    static void SetTestMode(bool value);

    void OnAwake() override;                                              // :88
    void Update();                                                        // :137
    void OnDestroy();                                                     // :145
    bool AddMission(const std::shared_ptr<MissionFileInfo>& missionInfo); // :164
    // :183 (nullptr when the file is missing or does not load); the mission is owned by missionObjects
    static Mission* LoadMission(const std::shared_ptr<MissionFileInfo>& missionInfo, bool loadSavedMission = false, bool initMission = false, bool simple = false);
    static const ConfigNode* extractmissionNode(const ConfigNode& node);  // :228
    // :320
    Enumerator SetupMissionGame(std::shared_ptr<MissionFileInfo> missionInfo, bool playMission, bool testMode, std::function<void()> onSuccess = nullptr,
                                std::function<void()> onFail = nullptr, std::string overrideSaveFile = "", bool trackingStation = false);
    CelestialBody* GetFlightStateActiveBody(Mission& newMission);        // :545
    void SetupCraftSaveFiles(const MissionFileInfo& missionInfo);        // :571
    void GenerateBriefingDialogNode(Mission& newMission);                // :634
    void CheckFireBriefingDialog(Mission& mission, bool chckMissionStarted);  // :660
    static void SetupMissionParameters(Mission& mission);                // :683
    // :694
    Enumerator SetupFlight(Mission& mission, bool trackingStation = false, std::function<void(Mission&)> onCompleted = nullptr,
                           std::function<void(Mission&, const std::string&)> onFailed = nullptr);
    void ConstructShip(VesselSituation& vesselSituation, Mission& newMission, bool instantiateVessel);  // :836 (no yield before its end: a function)
    static void ToggleVesselComponents(Vessel& vessel, bool toggleValue);  // :1276
    void setVesselOrbit(Vessel& vessel);                                  // :1301
    static void setVesselOrbitPosition(Vessel& vessel);                   // :1312
    static void setBodyRotation(CelestialBody& body, bool& resetCBRequired, bool& originalCBInverseRotation);  // :1333
    void ValidateCrewAssignments(Mission& mission);                       // :1378
    void UpdateMissions();                                                // :1431
    void OnLoad(ConfigNode& node) override;                               // :1443
    void OnSave(ConfigNode& node) override;                               // :1503
    static void CreateCheckpoint(MENode& node, bool addUTStamp = false);  // :1516
    static void DisplayMissionEndMessage();                               // :1642
    static void DisplayMissionEndMessage(Mission& finishedMission);       // :1661
    static bool HasFinishedMission();                                     // :1667
    static void RemoveMissionObjects(bool removeAll = false);             // :1681
    static void RemoveMissonObject(const MissionFileInfo& fileInfo);      // :1697
    static void TakeMissionToStart(Mission    static void RemoveMissonObject(const MissionFileInfo& fileInfo);      // :1697 mission);                     // missionToStart = newMission
    static void SetLockedCamera(Mission* mission, MissionCameraModeOptions newCameraMode, MissionCameraLockOptions newCameraLock);  // :1717
    static bool AllowCameraSwitch(MissionCameraMode newCameraMode);       // :1759
    static void EnforceCameraModeAndLocks();                              // :1776
    // ScenarioModuleFactory "MissionSystem" and the MissionsEnvironment seams that name MissionSystem (MissionsUtils::Paths::isTestMode,
    // missionSystemActive, checkFireBriefingDialog, setLockedCamera, toStart objects, HighLogic::removeMission*)
    static void Register();
    static void ResetStatics();

private:
    void UpdateLockedCameraSettings(Mission* mission, MissionCameraModeOptions newCameraMode, MissionCameraLockOptions newCameraLock);  // :1725
    static void ClearCameraModeAndLocks();                                // :1801
    Enumerator OnLoadRoutine(ConfigNode::NodePtr node);                   // :1449
    void onGameSceneLoadRequested(GameScenes scene);                      // :1561
    void onMissionStarted(Mission* mission);                              // :1566
    void onMissionEnded(Mission* mission);                                // :1571
    void onMissionNodeChanged(Mission* mission, GameEvents::FromToAction<MENode*, MENode*> nodeChanges);  // :1581
    void onVesselLoaded(Vessel* v);                                       // :1595

    MissionCameraModeOptions cameraLockMode_ = MissionCameraModeOptions::NoChange;          // :39
    MissionCameraLockOptions cameraLockOptions_ = MissionCameraLockOptions::Unlock;         // :41
    bool setupFlightState_ = false;                                       // :43 _setupFlightState
    std::shared_ptr<VesselCrewManifest> shipManifest_;                    // ShipConstruction.ShipManifest's owner
    int owner_ = 0;
};

}  // namespace ksp::Expansions::Missions::Runtime
