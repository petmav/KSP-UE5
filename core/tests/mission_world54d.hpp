#pragma once
// WP-54d: the world of the MissionSystem scene tests: the stock Kerbol system (World38b), HighLogic, the KSC launch pad as a SYNTHETIC
// stand-in (the KSC placement values are gated in test_mission_system.cpp) and synthetic ground contact for the craft.
#include <doctest/doctest.h>

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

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

namespace ksp::mtest54d {

using namespace ksp;
using namespace ksp::Expansions::Missions;
using ksp::Expansions::Missions::Actions::ActionCreateVessel;
namespace LT = ksp::Contracts::Lite;
using Sys = Runtime::MissionSystem;

// The tests' folder below %TEMP%, one per process and removed at its end: ctest runs the same cases in several processes at once
inline const std::filesystem::path& Scratch54d() {
    struct Dir {
        std::filesystem::path path = std::filesystem::temp_directory_path() / ("kspcore_wp54d_" + std::to_string(std::random_device{}()));
        ~Dir() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    };
    static const Dir dir;
    return dir.path;
}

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
        dir = (Scratch54d() / "world" / "VAB").string();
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

inline size_t AtPad(Game& game) { return ShipConstruction::FindVesselsLandedAt(game.flightState.get(), "LaunchPad").size(); }

}  // namespace ksp::mtest54d
