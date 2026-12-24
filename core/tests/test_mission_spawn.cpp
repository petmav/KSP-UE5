// WP-54d: MissionSystem.ConstructShip and the scene branch of ActionCreateVessel.Fire on a stock craft (harness/inputs/Ships) in the stock
// Kerbol system. A test of the bookkeeping the C# does (ActionCreateVessel.cs:35-132, MissionSystem.cs:836-1274); the launch pad itself is a
// SYNTHETIC stand-in (the KSC placement values are gated in test_mission_system.cpp) and so is the ground contact of the craft.
#include "mission_world54d.hpp"

using namespace ksp::mtest54d;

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

// ShipConstruction.ShipManifest is static (ShipConstruction.cs:18) and MissionSystem.cs:889 leaves the mission ship's manifest in it: the next editor
// reads it, long after the MissionSystem of the mission has gone (here the host's own ends with kspcore_mission_start)
TEST_CASE("WP-FIX-16 the crew manifest of a mission ship outlives its MissionSystem") {
    SpawnWorld54d s;
    auto system = std::make_unique<Sys>();
    Sys::Instance = system.get();
    VesselSituation* situation = nullptr;
    ActionCreateVessel* action = nullptr;
    std::unique_ptr<Mission> mission = s.PadMission(situation, action);
    system->ConstructShip(*situation, *mission, true);
    INFO(system->errorString);
    REQUIRE(system->returnVessel != nullptr);
    REQUIRE(ShipConstruction::ShipManifest != nullptr);
    std::vector<uint32_t> ids;
    for (const auto& pm : ShipConstruction::ShipManifest->PartManifests()) ids.push_back(pm->PartID());
    REQUIRE_FALSE(ids.empty());
    system.reset();
    // memory of the same size: a freed manifest would be one of these now
    std::vector<std::shared_ptr<VesselCrewManifest>> others;
    for (int i = 0; i < 256; ++i) others.push_back(std::make_shared<VesselCrewManifest>());
    for (const auto& o : others) REQUIRE(o.get() != ShipConstruction::ShipManifest);
    REQUIRE(ShipConstruction::ShipManifest->PartManifests().size() == ids.size());
    for (size_t i = 0; i < ids.size(); ++i) CHECK(ShipConstruction::ShipManifest->PartManifests()[i]->PartID() == ids[i]);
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
