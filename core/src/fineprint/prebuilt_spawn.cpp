// WP-38d: ContractSystem.SpawnPreBuiltShip / ConstructShip. See include/ksp/fineprint/prebuilt_spawn.hpp.
#include <cmath>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/career/career_environment.hpp"
#include "ksp/core/exceptions.hpp"
#include "ksp/core/log.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/prebuilt_spawn.hpp"
#include "ksp/kerbals/crew_manifest.hpp"
#include "ksp/missions/mission_data.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/missions/mission_system.hpp"
#include "ksp/space_center/launch_site.hpp"
#include "ksp/modules/base_event.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/save/ship_construct.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_link.hpp"
#include "ksp/wheels/wheel_modules.hpp"

namespace ksp::Contracts::Lite {

using GE = events::GameEvents;

void PreBuiltSpawnEnvironment::Reset() {
    putShipToGround = nullptr;
    checkLaunchClamps = nullptr;
    surfaceHeight = nullptr;
    toggleVesselComponents = nullptr;
    setVesselOrbit = nullptr;
    resetKSCMarkers = nullptr;
    loadedScene = nullptr;
    facilityCity = nullptr;
    facilityComponent = nullptr;
    spawnTransform = nullptr;
}

namespace {
using Env = PreBuiltSpawnEnvironment;
GameScenes Scene() { return Env::loadedScene ? Env::loadedScene() : SaveEnvironment::Current().loadedScene; }
void Toggle(Vessel& v, bool on) {
    if (Env::toggleVesselComponents) Env::toggleVesselComponents(v, on);
}
// MissionSystem.putShiptoGround with spawnPointTransform == null (MissionSystem.cs:1352)
void PutShipToGround(ShipConstruct& ship, const PreBuiltVesselSituation& sit, const Vector3f& pos, const Quaternionf& rot) {
    if (Env::putShipToGround) {
        Env::putShipToGround(ship, sit, pos, rot);
        return;
    }
    SpawnPoint sp;
    sp.position = pos;
    sp.rotation = rot;
    ShipConstruction::PutShipToGround(ship, sp);
}
PreBuiltSpawnResult Fail(const std::string& message) {
    log::Error(message);
    PreBuiltSpawnResult r;
    r.error = message;
    return r;
}
}  // namespace

// ContractSystem.cs:1234
void PlaceLanded(ShipConstruct& ship, const PreBuiltVesselSituation& situation, CelestialBody* targetBody, const std::string& craftType,
                 const std::function<bool()>& clampCheck, SpawnPlacement& placed) {
    CelestialFrame cf;
    CelestialFrame::SetFrame(0.0, 0.0, 0.0, cf);
    const Vector3d surfaceNVector = LatLonGetSurfaceNVector(cf, situation.latitude, situation.longitude);
    // the temporary "TempObject" GameObject parented to the body only fed alt below (it is destroyed at the end); its transform is not read
    double alt = 0.0;
    if (Env::surfaceHeight) {
        alt = Env::surfaceHeight(targetBody, surfaceNVector) - targetBody->Radius;
    } else {
        if (targetBody->pqsController == nullptr) throw NullReferenceException("targetBody.pqsController");
        alt = targetBody->pqsController->GetSurfaceHeight(surfaceNVector, true) - targetBody->Radius;
    }
    placed.splashed = situation.splashed;
    if (placed.splashed) {
        if (alt < 0.0) {
            alt = 0.0;
            // EditorDriver.editorFacility = vesselSituation.location.facility (the launch clamp check reads it)
            if (!clampCheck()) {
                placed.error = "launch clamps";
                return;
            }
        } else {
            placed.splashed = false;
        }
    }
    placed.altitude = alt;
    placed.latitude = static_cast<float>(situation.latitude);
    placed.longitude = static_cast<float>(situation.longitude);
    const double lat = static_cast<double>(placed.latitude), lon = static_cast<double>(placed.longitude);
    const Vector3d worldSurfacePosition = targetBody->GetWorldSurfacePosition(lat, lon, alt);
    const Vector3d relSurfacePosition = targetBody->GetRelSurfacePosition(lat, lon + targetBody->directRotAngle, alt);
    const Quaternionf quaternion2 = (craftType == "VAB") ? UnityNative::Euler(Vector3f(-90.0f, -90.0f, -90.0f)) : UnityNative::Euler(Vector3f(0.0f, -90.0f, -90.0f));
    // Quaternion.LookRotation(relSurfacePosition) * quaternion * quaternion2 (the Vector3d converts to Vector3; the product is QuaternionD-converted and back)
    const Quaternionf quaternionD = (UnityNative::LookRotation(relSurfacePosition.ToVector3f(), Vector3f::up()) * situation.rotation) * quaternion2;
    PutShipToGround(ship, situation, worldSurfacePosition.ToVector3f(), quaternionD);
    const double num3 = (worldSurfacePosition - Vector3d()).magnitude();
    if (num3 > 10000.0) {
        placed.setPosition = true;
        placed.position = worldSurfacePosition;
        log::Info("[MissionSystem]: Vessel " + ship.shipName + ". Distance " + std::to_string(num3) + " Setting pos to a vector");
    }
}

namespace {
// spawnPoint.GetSpawnPointTransform(): false = fail (no seam); nullopt pose = the Transform is null
bool SpawnPose(const std::string& name, bool found, std::optional<SpawnTransformPose>& pose, SpawnPlacement& placed) {
    pose.reset();
    if (!found) return true;
    if (!Env::spawnTransform) {
        placed.error = "[MissionSystem]: Vessel Spawning failed, no spawnTransform seam for the spawn point " + name;
        return false;
    }
    pose = Env::spawnTransform(name);
    return true;
}
// MissionSystem.putShiptoGround with a spawn point transform (MissionSystem.cs:1352)
void PutShipAt(ShipConstruct& ship, const SpawnTransformPose& pose) {
    SpawnPoint sp;
    sp.position = pose.position;
    sp.rotation = pose.rotation;
    ShipConstruction::PutShipToGround(ship, sp);
}
float Float(double v) { return static_cast<float>(v); }
}  // namespace

// ContractSystem.cs:1264
void PlacePrelaunch(ShipConstruct& ship, const PreBuiltVesselSituation& situation, SpawnPlacement& placed) {
    PSystemSetup* setup = PSystemSetup::Instance;
    if (setup == nullptr) throw NullReferenceException("PSystemSetup.Instance");
    const std::string& site = situation.launchSite;
    const std::string noSpawnPoint = "[MissionSystem]: Unable to find Facility spawn point for Vessel :" + situation.vesselName + " Vessel spawning Failed";
    placed.landedAt = site;
    placed.displaylandedAt = setup->GetLaunchSiteDisplayName(placed.landedAt);
    PSystemSetup::SpaceCenterFacility* facility = setup->GetSpaceCenterFacility(site);
    std::optional<SpawnTransformPose> pose;
    if (facility != nullptr) {
        PQSCity* componentInParent = Env::facilityCity ? Env::facilityCity(*facility) : nullptr;
        if (componentInParent == nullptr) throw NullReferenceException("facilityTransform.GetComponentInParent<PQSCity>()");
        componentInParent->Orientate();
        Upgradeables::UpgradeableFacility* component = nullptr;
        if (Env::facilityComponent) {
            component = Env::facilityComponent(*facility);
        } else if (setup->facilityUpgradeableObject) {
            component = dynamic_cast<Upgradeables::UpgradeableFacility*>(setup->facilityUpgradeableObject(*facility));
        }
        if (component == nullptr) throw NullReferenceException("facilityTransform.GetComponent<UpgradeableFacility>()");
        component->SetupLevels();
        component->SetLevel(Expansions::Missions::MissionsUtils::GetFacilityLimit(site, component->MaxLevel() + 1) - 1);
        facility->SetSpawnPointsLatLonAlt();
        PSystemSetup::SpaceCenterFacility::SpawnPoint* spawnPoint = facility->GetSpawnPoint(site);
        if (spawnPoint == nullptr) {
            placed.error = noSpawnPoint;
            return;
        }
        if (!SpawnPose(site, spawnPoint->GetSpawnPointTransform().has_value(), pose, placed)) return;
        if (!pose) return;
        PutShipAt(ship, *pose);
        const float num4 = (pose->position - Vector3f()).magnitude();
        if (num4 > 10000.0f) {
            placed.setPosition = true;
            // sphere.PrecisePosition is the body's position (CelestialBody.cs:316)
            placed.position = componentInParent->body->position + componentInParent->PlanetRelativePosition() + Vector3d(pose->localPosition);
            log::Info("[MissionSystem]: Vessel " + ship.shipName + ". Distance " + std::to_string(num4) + " KSC spawnPosition Setting pos to a vector");
        }
        if (spawnPoint->latlonaltSet) {
            placed.latitude = Float(spawnPoint->latitude);
            placed.longitude = Float(spawnPoint->longitude);
            placed.altitude = Float(spawnPoint->altitude);
        } else {
            double lat = 0.0, lon = 0.0;
            componentInParent->body->GetLatLonAlt(placed.position, lat, lon, placed.altitude);
        }
        return;
    }
    LaunchSite* launchSite = setup->GetLaunchSite(site);
    if (launchSite == nullptr) {
        placed.error = "[MissionSystem]: Unable to find LaunchSite for Vessel :" + situation.vesselName + " Vessel spawning Failed";
        return;
    }
    if (launchSite->pqsCity != nullptr) {
        launchSite->pqsCity->Orientate();
    } else if (launchSite->pqsCity2 != nullptr) {
        launchSite->pqsCity2->Orientate();
    } else {
        placed.error = "[MissionSystem]: Unable to find PQSCity for Vessel :" + situation.vesselName + " Vessel spawning Failed";
        return;
    }
    LaunchSite::SpawnPoint* spawnPoint2 = launchSite->GetSpawnPoint(site);
    if (spawnPoint2 == nullptr) {
        placed.error = noSpawnPoint;
        return;
    }
    if (!SpawnPose(site, spawnPoint2->GetSpawnPointTransform().has_value(), pose, placed)) return;
    if (!pose) return;
    PutShipAt(ship, *pose);
    const float num5 = (pose->position - Vector3f()).magnitude();
    if (num5 > 10000.0f) {
        placed.setPosition = true;
        if (launchSite->isPQSCity()) {
            placed.position = launchSite->pqsCity->body->position + launchSite->pqsCity->PlanetRelativePosition() + Vector3d(pose->localPosition);
        } else if (launchSite->isPQSCity2()) {
            placed.position = launchSite->pqsCity2->body->position + launchSite->pqsCity2->PlanetRelativePosition() + Vector3d(pose->localPosition);
        }
        log::Info("[MissionSystem]: Vessel " + ship.shipName + ". Distance " + std::to_string(num5) + " spawnPosition Setting pos to a vector");
    }
    auto ground = [&](double cityLat, double cityLon, double cityAlt) {
        if (spawnPoint2->latlonaltSet) {
            placed.latitude = Float(spawnPoint2->latitude);
            placed.longitude = Float(spawnPoint2->longitude);
            if (placed.setPosition) placed.altitude = Float(spawnPoint2->altitude);
        } else {
            placed.latitude = Float(cityLat);
            placed.longitude = Float(cityLon);
            if (placed.setPosition) placed.altitude = Float(cityAlt);
        }
    };
    if (launchSite->isPQSCity()) ground(launchSite->pqsCity->lat, launchSite->pqsCity->lon, launchSite->pqsCity->alt);
    if (launchSite->isPQSCity2()) ground(launchSite->pqsCity2->lat, launchSite->pqsCity2->lon, launchSite->pqsCity2->alt);
}

// ContractSystem.cs:1362
void FinishAssembled(Vessel& vessel, ProtoVessel& proto, const PreBuiltVesselSituation& situation, const SpawnPlacement& placed, const std::string& flagURL) {
    using Start = PreBuiltVesselSituation::StartSituation;
    const bool landed = situation.situation == Start::LANDED;
    const bool prelaunch = situation.situation == Start::PRELAUNCH;
    if (placed.splashed) {
        proto.altitude = placed.altitude;
        proto.situation = Vessel::Situations::SPLASHED;
        proto.skipGroundPositioning = true;
        proto.vesselSpawning = false;
    } else {
        // Enum.Parse(Vessel.Situations, location.situation.ToString())
        proto.situation = landed ? Vessel::Situations::LANDED : (prelaunch ? Vessel::Situations::PRELAUNCH : Vessel::Situations::ORBITING);
        proto.skipGroundPositioning = vessel.skipGroundPositioning;
        proto.vesselSpawning = vessel.vesselSpawning;
    }
    if (landed || prelaunch) {
        if (placed.splashed) {
            proto.landed = false;
            proto.splashed = true;
        } else {
            proto.landed = true;
            proto.landedAt = vessel.landedAt;
            proto.displaylandedAt = vessel.displaylandedAt;
            proto.PQSminLevel = 0;
            vessel.PQSminLevel = 0;
            proto.PQSmaxLevel = 0;
            vessel.PQSmaxLevel = 0;
        }
        vessel.latitude = (proto.latitude = static_cast<double>(placed.latitude));
        vessel.longitude = (proto.longitude = static_cast<double>(placed.longitude));
        if (placed.setPosition) vessel.altitude = (proto.altitude = placed.altitude);
    }
    if (prelaunch) {
        vessel.launchedFrom = placed.landedAt;
        proto.launchedFrom = placed.landedAt;
    }
    // the wheel brakes: brakeInput, the Brakes action group and the proto vessel's ACTIONGROUPS node
    std::vector<PartModule*> list = vessel.FindPartModulesImplementing([](PartModule& m) { return dynamic_cast<ModuleWheels::ModuleWheelBrakes*>(&m) != nullptr; });
    if (!list.empty()) {
        for (PartModule* m : list) static_cast<ModuleWheels::ModuleWheelBrakes*>(m)->Set<float>("brakeInput", situation.brakesOn ? 1.0f : 0.0f);
        if (situation.brakesOn) {
            vessel.ActionGroups().SetGroup(KSPActionGroup::Brakes, true);
            const int groupIndex = BaseAction::GetGroupIndex(static_cast<int64_t>(KSPActionGroup::Brakes));
            vessel.ActionGroups().cooldownTimes[static_cast<size_t>(groupIndex)] = 0.0;
            proto.actionGroups = ConfigNode::Create();
            vessel.ActionGroups().Save(*proto.actionGroups);
        }
    }
    proto.ResetProtoPartSnapShots();
    int num6 = 0;
    for (size_t j = 0; j < proto.protoPartSnapshots.size(); ++j) {
        ProtoPartSnapshot& pps = *proto.protoPartSnapshots[j];
        pps.flagURL = flagURL;
        if (pps.inverseStageIndex > num6) num6 = pps.inverseStageIndex;
    }
    proto.stage = num6 + 1;
    proto.refTransform = vessel.referenceTransformId;
}

// ContractSystem.cs:1120
void PreBuiltShipSpawner::SpawnPreBuiltShip(PreBuiltCraftDefinition& craftDef, const PreBuiltVesselSituation& vesselSit) { last = ConstructShip(craftDef, vesselSit); }

// ContractSystem.cs:1125
PreBuiltSpawnResult PreBuiltShipSpawner::ConstructShip(PreBuiltCraftDefinition& craftDef, const PreBuiltVesselSituation& vesselSituation) {
    std::string value;
    craftDef.craftNode->TryGetValue("shipName", value);
    log::Info("[ContractSystem]: Constructing Ship (" + value + ")");
    SaveEnvironment& senv = SaveEnvironment::Current();
    Game* game = senv.currentGame;
    if (game == nullptr) throw NullReferenceException("HighLogic.CurrentGame");
    const uint32_t uniquepersistentId = senv.persistentIds.GetUniquepersistentId();
    ConfigNode::NodePtr node = ConfigNode::Create();
    auto shipOut = std::make_unique<ShipConstruct>();
    std::string message;
    bool resetCBRequired = false;
    bool originalCBInverseRotation = false;
    if (!shipOut->LoadShipWithParts(*craftDef.craftNode, uniquepersistentId, true, message)) {
        log::Error("[ContractSystem] Failed to load vessel: " + value);
        return Fail(message);
    }
    if (!vesselSituation.playerCreated) {
        shipOut->shipName = vesselSituation.vesselName;
        if (vesselSituation.situation == PreBuiltVesselSituation::StartSituation::ORBITING) {
            const bool ok = Env::checkLaunchClamps ? Env::checkLaunchClamps(*shipOut, vesselSituation, false) : true;
            if (!ok)
                return Fail("[MissionsExpansion] Failed to build mission vessel: " + vesselSituation.vesselName +
                            " as it contains launch clamps and has a starting situation of Orbiting.");
        }
    }
    VesselCrewManifest crewManifest;
    const bool flag3 = vesselSituation.situation == PreBuiltVesselSituation::StartSituation::LANDED;
    const bool flag5 = vesselSituation.situation == PreBuiltVesselSituation::StartSituation::PRELAUNCH;
    const bool flag6 = vesselSituation.situation == PreBuiltVesselSituation::StartSituation::ORBITING;
    CelestialBody* targetBody = vesselSituation.targetBody;
    // the orbit snapshot: new MissionOrbit(orbit) (orbiting) / new MissionOrbit(targetBody) (landed)
    Expansions::Missions::MissionOrbit snapshot = vesselSituation.hasOrbit ? Expansions::Missions::MissionOrbit(vesselSituation.orbit)
                                                                           : Expansions::Missions::MissionOrbit(targetBody);
    if (flag6) {
        // MissionSystem.setBodyRotation(orbitSnapShot.Body, ...) (MissionSystem.cs:1333)
        CelestialBody* body = snapshot.Body();
        originalCBInverseRotation = body->inverseRotation;
        if (Scene() == GameScenes::SPACECENTER && body->inverseRotation) {
            resetCBRequired = true;
            body->inverseRotation = false;
            body->CBUpdate();
        }
    }
    Orbit orbit = snapshot.RelativeOrbit(nullptr);
    if (flag3 || flag5) {
        if (flag5) {
            if (PSystemSetup::Instance == nullptr) throw NullReferenceException("PSystemSetup.Instance");
            CelestialBody* launchSiteBody = PSystemSetup::Instance->GetLaunchSiteBody(vesselSituation.launchSite);
            if (launchSiteBody != nullptr) targetBody = launchSiteBody;
        }
        orbit.referenceBody = targetBody;
    }
    SpawnPlacement placed;
    if (flag3) {
        PlaceLanded(*shipOut, vesselSituation, targetBody, craftDef.craftNode->GetValue("type").value_or(""),
                    [&] { return Env::checkLaunchClamps ? Env::checkLaunchClamps(*shipOut, vesselSituation, true) : true; }, placed);
        if (!placed.error.empty())
            return Fail("[MissionsExpansion] Failed to build mission vessel: " + value + " as it contains launch clamps and has a starting situation of Orbiting.");
    }
    if (flag5) {
        PlacePrelaunch(*shipOut, vesselSituation, placed);
        if (!placed.error.empty()) return Fail(placed.error);
    }
    // AssembleForLaunch over the ship the placement left: the root part's world transform is the launch placement
    const std::string flagURL = shipOut->missionFlag != "" ? shipOut->missionFlag : game->flagURL.value_or("");
    LaunchPlacement placement;
    if (!shipOut->liveParts.empty()) {
        placement.rootPosition = shipOut->liveParts[0]->partTransform.position;
        placement.rootRotation = shipOut->liveParts[0]->partTransform.rotation;
    }
    // ShipConstruction reads HighLogic.CurrentGame (launchID++): the environment record points at it while ConstructShip runs
    struct CurrentGameScope {
        Game* previous;
        explicit CurrentGameScope(Game* g) : previous(ShipConstruction::env.CurrentGame) {
            if (previous == nullptr) ShipConstruction::env.CurrentGame = g;
        }
        ~CurrentGameScope() { ShipConstruction::env.CurrentGame = previous; }
    } currentGameScope(game);
    std::unique_ptr<Vessel> vessel2;
    try {
        vessel2 = ShipConstruction::AssembleForLaunch(*shipOut, placed.landedAt, placed.displaylandedAt, flagURL, *game, &crewManifest, true, false,
                                                      flag3 || flag5, false, std::make_shared<Orbit>(orbit), flag6, placed.splashed, placement);
        Toggle(*vessel2, false);  // vessel2.gameObject.SetActive(false); MissionSystem.ToggleVesselComponents(vessel2, false)
    } catch (const std::exception& e) {
        PreBuiltSpawnResult failed = Fail("[MissionSystem]: Unable to Assemble Vessel :" + vesselSituation.vesselName + " Vessel spawning Failed");
        failed.error += std::string(" [") + e.what() + "]";  // (C++ addition: the C# swallows the exception)
        return failed;
    }
    ProtoVessel* proto = vessel2->OwnedProtoVessel();
    if (proto == nullptr) return Fail("[MissionSystem]: Unable to Assemble Vessel :" + vesselSituation.vesselName + " Vessel spawning Failed");
    FinishAssembled(*vessel2, *proto, vesselSituation, placed, flagURL);
    vessel2->vesselType = shipOut->vesselType;
    proto->vesselType = shipOut->vesselType;
    proto->Save(*node);
    FlightRegistry::RemoveVessel(vessel2.get());
    // (outside FLIGHT the C# also DestroyImmediate's vessel2.gameObject; the Vessel object lives on here and is reloaded below)
    if (resetCBRequired) {
        if (flag6 && Scene() != GameScenes::FLIGHT) {
            snapshot.Body()->inverseRotation = originalCBInverseRotation;
            snapshot.Body()->CBUpdate();
        } else if (!flag6) {
            targetBody->inverseRotation = originalCBInverseRotation;
            targetBody->CBUpdate();
        }
    }
    proto->Load(game->flightState.get(), vessel2.get());
    if (flag6 && Scene() == GameScenes::FLIGHT) {
        // ContractSystem.setVesselOrbit (:1527) = MissionSystem.setVesselOrbit
        if (Env::setVesselOrbit) Env::setVesselOrbit(*vessel2);
        else if (Expansions::Missions::Runtime::MissionSystem::Instance != nullptr)
            Expansions::Missions::Runtime::MissionSystem::Instance->setVesselOrbit(*vessel2);
    }
    if (Scene() != GameScenes::FLIGHT) {
        proto->persistentId = senv.persistentIds.CheckVesselpersistentId(proto->persistentId, nullptr, false, true);
        vessel2->persistentId = proto->persistentId;
        for (size_t k = 0; k < proto->protoPartSnapshots.size(); ++k) {
            ProtoPartSnapshot& pps = *proto->protoPartSnapshots[k];
            pps.persistentId = senv.persistentIds.CheckProtoPartSnapShotpersistentId(pps.persistentId, nullptr, false, true, proto->persistentId);
        }
        // flightState.protoVessels.Add(vessel2.protoVessel): the list owns its ProtoVessel objects here, the Vessel keeps its own: a ProtoVessel of the saved node joins the list
        ConfigNode registered;
        proto->Save(registered);
        game->flightState->protoVessels.push_back(std::make_unique<ProtoVessel>(registered, game));
        if (vesselSituation.focusOnSpawn) game->flightState->activeVesselIdx = static_cast<int>(game->flightState->protoVessels.size()) - 1;
        GE::onNewVesselCreated.Fire(vessel2.get());
    }
    Vessel* returnVessel = proto->vesselRef != nullptr ? proto->vesselRef : vessel2.get();
    if (Scene() == GameScenes::FLIGHT && !vesselSituation.focusOnSpawn) {
        Toggle(*vessel2, false);
        vessel2->GoOnRails();
        if (placed.setPosition) {
            vessel2->SetPosition(placed.position);
            vessel2->CoMD = placed.position;
            vessel2->CoM = placed.position.ToVector3f();
            proto->CoM = vessel2->CoM;
        }
    }
    // vessel2.gameObject.SetActive(true); StartCoroutine(ReactivateComponents(vessel2)): WaitForEndOfFrame, then ToggleVesselComponents(vessel, true)
    Vessel* raw = vessel2.get();
    CareerEnvironment::Current().Scheduler().StartCoroutine([](VesselLink v) -> Enumerator {  // null once the vessel is destroyed (WP-FIX-16)
        co_yield YieldInstruction::WaitForEndOfFrame();
        if (v != nullptr && !v->parts.empty()) Toggle(*v, true);
    }(raw));
    if (Scene() == GameScenes::SPACECENTER && Env::resetKSCMarkers) Env::resetKSCMarkers();
    PreBuiltSpawnResult result;
    result.spawned = true;
    result.vessel = returnVessel;
    result.vesselConfigNode = node;
    spawned.push_back({std::move(vessel2)});
    GE::Contract::onContractPreBuiltVesselSpawned.Fire(returnVessel);
    return result;
}

void PreBuiltShipSpawner::Install() {
    PreBuiltEnvironment::spawnPreBuiltShip = [](PreBuiltCraftDefinition& d, const PreBuiltVesselSituation& s) { SpawnPreBuiltShip(d, s); };
}
void PreBuiltShipSpawner::Uninstall() { PreBuiltEnvironment::spawnPreBuiltShip = nullptr; }
void PreBuiltShipSpawner::Reset() {
    last = PreBuiltSpawnResult();
    spawned.clear();
}

}  // namespace ksp::Contracts::Lite
