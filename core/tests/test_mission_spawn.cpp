// WP-54d: MissionSystem.ConstructShip and the scene branch of ActionCreateVessel.Fire on a stock craft (harness/inputs/Ships) in the stock
// Kerbol system. A test of the bookkeeping the C# does (ActionCreateVessel.cs:35-132, MissionSystem.cs:836-1274); the launch pad itself is a
// SYNTHETIC stand-in (the KSC placement values are gated in test_mission_system.cpp) and so is the ground contact of the craft.
#include <doctest/doctest.h>

#include <filesystem>

#include "world38b.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/missions/mission_actions2.hpp"
#include "ksp/missions/mission_data.hpp"
#include "ksp/missions/mission_node.hpp"
#include "ksp/missions/mission_system.hpp"
#include "ksp/missions/missions.hpp"
#include "ksp/fineprint/prebuilt_spawn.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/launch_site.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/terrain/pqs.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/wheels/wheel_modules.hpp"

using namespace ksp;
using namespace ksp::Expansions::Missions;
using ksp::Expansions::Missions::Actions::ActionCreateVessel;

namespace {

namespace LT = ksp::Contracts::Lite;
using Sys = Runtime::MissionSystem;

struct SpawnWorld54d {
    World38b w;
    HighLogic hl;  // HighLogic.CurrentGame
    PQS pqs;
    PSystemSetup setup;
    Upgradeables::UpgradeableFacility facility;
    std::unique_ptr<PQSCity> ksc;
    std::string dir;
    CelestialBody* kerbin = nullptr;
    SpawnWorld54d() {
        HighLogic::ResetStatics();
        hl.Awake();
        HighLogic::CurrentGame(&w.game);
        Sys::ResetStatics();
        Runtime::MissionSystemEnvironment::Reset();
        MissionsEnvironment::Reset();
        MissionsEnvironment::createSituationDefaults = false;
        MissionsEnvironment::makingHistoryInstalled = [] { return true; };
        RegisterNodeLibrary();
        kerbin = &w.Body("Kerbin");
        Planetarium::fetch->UpdateCBsRecursive(Planetarium::fetch->Sun);
        if (!w.game.Parameters) w.game.Parameters = std::make_shared<GameParameters>();
        w.game.flagURL = "Squad/Flags/default";
        dir = (std::filesystem::temp_directory_path() / "kspcore_wp54d" / "VAB").string();
        std::filesystem::create_directories(dir);
        std::filesystem::copy_file(std::string(KSPCORE_HARNESS_DIR) + "/inputs/Ships/VAB/PhysProf-S.craft", dir + "/PhysProf-S.craft",
                                   std::filesystem::copy_options::overwrite_existing);

        pqs.radius = kerbin->Radius;
        for (const PQSCityPrefab& p : StockPQSCities())
            if (std::string(p.bodyName) == "Kerbin" && std::string(p.name) == "KSC") ksc = std::make_unique<PQSCity>(p, kerbin, &pqs);
        REQUIRE(ksc);
        ksc->Orientate();
        PSystemSetup::Instance = &setup;
        facility.UpgradeLevels().resize(3);
        PSystemSetup::SpaceCenterFacility f;
        f.name = f.facilityName = f.facilityDisplayName = "LaunchPad";
        f.pqsName = "Kerbin";
        f.hostBody = kerbin;
        PSystemSetup::SpaceCenterFacility::SpawnPoint sp;
        sp.name = "LaunchPad";
        sp.spawnTransformURL = "Facility/LaunchPad_spawn";
        f.spawnPoints.push_back(sp);
        setup.facilities.push_back(f);
        setup.facilities[0].spawnPoints[0].Setup(&setup.facilities[0]);
        const Vector3d pad = kerbin->position + Vector3d(ksc->localPosition);
        space_center::SceneGraph::FindChild = [pad](const std::string&, const std::string&, const std::string&) { return std::optional<Vector3d>(pad); };
        LT::PreBuiltSpawnEnvironment::facilityCity = [this](PSystemSetup::SpaceCenterFacility&) { return ksc.get(); };
        LT::PreBuiltSpawnEnvironment::facilityComponent = [this](PSystemSetup::SpaceCenterFacility&) { return &facility; };
        LT::PreBuiltSpawnEnvironment::spawnTransform = [this, pad](const std::string&) {
            LT::SpawnTransformPose pose;
            pose.position = pad.ToVector3f();
            pose.rotation = ksc->localRotation;
            return std::optional<LT::SpawnTransformPose>(pose);
        };
        LT::PreBuiltSpawnEnvironment::surfaceHeight = [](CelestialBody* b, const Vector3d&) { return b->Radius + 70.0; };
        // SYNTHETIC ground contact: the mirror has no part models, so the collider bounds PutShipToGround reads are empty
        ShipConstruction::env.onPutToGround = [](Part&, PartHeightQuery& q) { q.lowestPoint = 0.0f; };
    }
    ~SpawnWorld54d() {
        ShipConstruction::env.onPutToGround = nullptr;
        LT::PreBuiltSpawnEnvironment::Reset();
        LT::PreBuiltShipSpawner::Reset();
        space_center::SceneGraph::Reset();
        PSystemSetup::Instance = nullptr;
        Sys::ResetStatics();
        Runtime::MissionSystemEnvironment::Reset();
        MissionsEnvironment::Reset();
        HighLogic::ResetStatics();
        FlightRegistry::Clear();
    }

    // a mission with one ActionCreateVessel node holding the stock craft, PRELAUNCH at the launch pad
    std::unique_ptr<Mission> PadMission(VesselSituation*& situation, ActionCreateVessel*& action) {
        auto mission = std::make_unique<Mission>();
        ConfigNode cfg("MISSION");
        cfg.AddValue("title", "pad (synthetic)");
        mission->Load(cfg, false);
        if (!mission->situation) mission->situation = std::make_unique<MissionSituation>(mission.get());
        MENode* node = MENode::Spawn(mission.get());
        REQUIRE(node != nullptr);
        mission->nodes.Add(node->id(), node);
        action = dynamic_cast<ActionCreateVessel*>(node->AddAction("ActionCreateVessel", nullptr));
        REQUIRE(action != nullptr);
        situation = action->GetVesselSituation();
        situation->playerCreated = false;
        situation->craftFile = "PhysProf-S.craft";
        situation->vesselName = "Pad vessel";
        situation->persistentId = 4242;
        situation->location->situation = VesselLocation::VesselStartSituations::PRELAUNCH;
        situation->location->launchSite = "LaunchPad";
        situation->location->facility = EditorFacility::VAB;
        auto craft = std::make_shared<MissionCraft>(dir, "PhysProf-S.craft");
        mission->craftFileList.Add("PhysProf-S.craft", craft);
        return mission;
    }
};

size_t AtPad(Game& game) { return ShipConstruction::FindVesselsLandedAt(game.flightState.get(), "LaunchPad").size(); }

}  // namespace

TEST_CASE("WP-54d MissionSystem.ConstructShip: PRELAUNCH at the pad, with and without instantiating the vessel") {
    SpawnWorld54d s;
    Sys system;
    Sys::Instance = &system;
    VesselSituation* situation = nullptr;
    ActionCreateVessel* action = nullptr;
    std::unique_ptr<Mission> mission = s.PadMission(situation, action);
    const size_t before = s.w.game.flightState->protoVessels.size();

    system.ConstructShip(*situation, *mission, false);
    INFO(system.errorString);
    REQUIRE(system.vesselConfigNode);
    CHECK(system.returnVessel == nullptr);
    CHECK(s.w.game.flightState->protoVessels.size() == before);
    CHECK(system.vesselConfigNode->GetValue("name") == "Pad vessel");
    CHECK(system.vesselConfigNode->GetValue("landedAt") == "LaunchPad");
    CHECK(system.vesselConfigNode->GetValue("sit") == "PRELAUNCH");
    CHECK(system.vesselConfigNode->GetValue("persistentId") == "4242");

    system.ConstructShip(*situation, *mission, true);
    REQUIRE(system.returnVessel != nullptr);
    CHECK(s.w.game.flightState->protoVessels.size() == before + 1);
    CHECK(AtPad(s.w.game) == 1);
    CHECK(system.returnVessel->persistentId == 4242);
    // GetFacilityLimit is the mission's parameter (default parameters here); the facility shows that level
    const int limit = s.w.game.Parameters->CustomParams<MissionParamsFacilities>().facilityLevelLaunchpad;
    CHECK(s.facility.FacilityLevel() == std::min(limit, 3) - 1);
    Sys::Instance = nullptr;
}

TEST_CASE("WP-54d ActionCreateVessel.Fire: recovers the vessel at the site, spawns the mission vessel, arms the revert save") {
    SpawnWorld54d s;
    Sys system;
    Sys::Instance = &system;
    VesselSituation* first = nullptr;
    VesselSituation* second = nullptr;
    ActionCreateVessel* a1 = nullptr;
    ActionCreateVessel* a2 = nullptr;
    std::unique_ptr<Mission> m1 = s.PadMission(first, a1);
    std::unique_ptr<Mission> m2 = s.PadMission(second, a2);
    second->persistentId = 4343;
    second->vesselName = "Second vessel";
    const size_t before = s.w.game.flightState->protoVessels.size();

    HighLogic::Scheduler().StartCoroutine(a1->Fire());
    CHECK(first->launched);
    REQUIRE(s.w.game.flightState->protoVessels.size() == before + 1);
    CHECK(m1->saveRevertOnSwitchActiveVessel);  // not focusonSpawn
    CHECK(system.returnVessel != nullptr);

    HighLogic::Scheduler().StartCoroutine(a2->Fire());
    CHECK(second->launched);
    CHECK(s.w.game.flightState->protoVessels.size() == before + 1);  // the first one was recovered
    CHECK(AtPad(s.w.game) == 1);
    CHECK(s.w.game.flightState->protoVessels.back()->persistentId == 4343);
    CHECK(s.w.game.flightState->protoVessels.back()->vesselName == "Second vessel");

    // a launched situation does nothing
    HighLogic::Scheduler().StartCoroutine(a2->Fire());
    CHECK(s.w.game.flightState->protoVessels.size() == before + 1);
    Sys::Instance = nullptr;
}
