// WP-54d: MissionSystem and the PRELAUNCH spawn placement against tools/wp54d/ref54d.py (written from the C#; synthetic scenarios except
// the "ksc" rows, which come from the game's scenery data, core/data/scenery/scenery_colliders.json).
#include <doctest/doctest.h>

#include <fstream>

#include "missions2_world.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/prebuilt_spawn.hpp"
#include "ksp/missions/mission_system.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/ship_construct.hpp"
#include "ksp/space_center/launch_site.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/space_center/scenery_colliders.hpp"
#include "ksp/terrain/pqs.hpp"

using namespace ksp;
using namespace ksp::Expansions::Missions;
using namespace ksp::mtest;
using namespace ksp::mtest54b;

namespace {

namespace LT = ksp::Contracts::Lite;
using Sys = Runtime::MissionSystem;
using SysEnv = Runtime::MissionSystemEnvironment;
using CamMode = Runtime::MissionCameraMode;

const json& Ref54d() {
    static const json doc = [] {
        std::ifstream in(std::string(KSPCORE_TESTDATA_DIR) + "/../tests/data/wp54d_reference.json", std::ios::binary);
        REQUIRE(in.good());
        return json::parse(in);
    }();
    return doc;
}

struct System54d {
    Fixture54b fx;
    System54d() {
        Sys::ResetStatics();
        SysEnv::Reset();
        Sys::Register();
    }
    ~System54d() {
        FlightRegistry::Clear();
        Sys::ResetStatics();
        SysEnv::Reset();
        LT::PreBuiltSpawnEnvironment::Reset();
    }
};

void Pump() {
    CoroutineScheduler& s = HighLogic::Scheduler();
    s.AdvanceFrame(0.02f);
    s.RunDelayedDynamicFrameRate();
}

ConfigNode::NodePtr Tree(const json& j) {
    ConfigNode::NodePtr n = ConfigNode::Create(j["name"].get<std::string>());
    for (const json& v : j["values"]) n->AddValue(v[0].get<std::string>(), v[1].get<std::string>());
    for (const json& c : j["nodes"]) n->AddNode(Tree(c));
    return n;
}

std::unique_ptr<Mission> EndNodeMission() {
    auto mission = std::make_unique<Mission>();
    ConfigNode cfg("MISSION");
    cfg.AddValue("title", "end node (synthetic)");
    ConfigNode* s = cfg.AddNode("NODES")->AddNode("NODE");
    s->AddValue("title", "Start and end");
    s->AddValue("id", GuidOf(61));
    s->AddValue("isStartNode", true);
    s->AddValue("isEndNode", true);
    s->AddValue("missionEndOptions", "Success");
    mission->Load(cfg, false);
    return mission;
}

struct Finished {
    int count = 0;
    void On(Mission*) { ++count; }
};

}  // namespace

TEST_CASE("WP-54d MissionsUtils.GetFacilityLimit") {
    System54d s;
    s.fx.game.Parameters = std::make_shared<GameParameters>();
    for (const json& c : Ref54d()["facility"]) {
        MissionParamsFacilities& p = s.fx.game.Parameters->CustomParams<MissionParamsFacilities>();
        const json& v = c["values"];
        p.facilityLevelRD = v["RD"];
        p.facilityLevelAC = v["AC"];
        p.facilityLevelRunway = v["Runway"];
        p.facilityLevelLaunchpad = v["Launchpad"];
        p.facilityLevelAdmin = v["Admin"];
        p.facilityLevelTS = v["TS"];
        p.facilityLevelSPH = v["SPH"];
        p.facilityLevelMC = v["MC"];
        p.facilityLevelVAB = v["VAB"];
        CHECK(MissionsUtils::GetFacilityLimit(c["name"].get<std::string>(), c["default"].get<int>()) == c["expect"].get<int>());
    }
    s.fx.game.Parameters = nullptr;
}

TEST_CASE("WP-54d MissionSystem camera locks") {
    System54d s;
    for (const json& script : Ref54d()["camera"]) {
        Sys::ResetStatics();
        Sys sys;
        Sys::Instance = &sys;
        Mission a, b;
        Sys::missions = {&a, &b};
        std::optional<CamMode> camera = CamMode::Flight;
        json calls = json::array();
        SysEnv::cameraMode = [&camera] { return camera; };
        SysEnv::setCameraMode = [&](CamMode m) {
            camera = m;
            calls.push_back(static_cast<int>(m));
        };
        for (const json& step : script) {
            const std::string op = step["op"].get<std::string>();
            if (op == "set") {
                const int m = step["mission"].get<int>();
                Sys::SetLockedCamera(m < 0 ? nullptr : (m == 0 ? &a : &b), static_cast<MissionCameraModeOptions>(step["mode"].get<int>()),
                                     static_cast<MissionCameraLockOptions>(step["lock"].get<int>()));
            } else if (op == "camera") {
                const int cm = step["camera"].get<int>();
                camera = cm < 0 ? std::optional<CamMode>() : std::optional<CamMode>(static_cast<CamMode>(cm));
            } else {
                Sys::EnforceCameraModeAndLocks();
            }
            const json state = {static_cast<int>(sys.CameraLockMode()),  static_cast<int>(sys.CameraLockOptions()), static_cast<int>(a.cameraLockMode),
                                static_cast<int>(a.cameraLockOptions),   static_cast<int>(b.cameraLockMode),        static_cast<int>(b.cameraLockOptions)};
            REQUIRE(state == step["state"]);
            json allow = json::array();
            for (int k = 0; k < 5; ++k) allow.push_back(Sys::AllowCameraSwitch(static_cast<CamMode>(k)) ? 1 : 0);
            REQUIRE(allow == step["allow"]);
            REQUIRE(calls == step["calls"]);
            REQUIRE((camera ? static_cast<int>(*camera) : -1) == step["camera_after"].get<int>());
        }
        Sys::missions.clear();
        Sys::Instance = nullptr;
    }
}

TEST_CASE("WP-54d MissionSystem OnLoad camera values, OnSave round trip") {
    System54d s;
    for (const json& c : Ref54d()["onload"]) {
        Sys sys;
        ConfigNode node("SCENARIO");
        if (!c["options"].is_null()) node.AddValue("cameraLockOptions", c["options"].get<std::string>());
        if (!c["mode"].is_null()) node.AddValue("cameraLockMode", c["mode"].get<std::string>());
        sys.OnLoad(node);
        Pump();
        CAPTURE(c.dump());
        CHECK(static_cast<int>(sys.CameraLockOptions()) == c["expect"][0].get<int>());
        CHECK(static_cast<int>(sys.CameraLockMode()) == c["expect"][1].get<int>());
        CHECK(Sys::IsActive);
    }
    // a saved mission comes back with its title and the camera values; a second load of the same id is skipped
    Sys sys;
    s.fx.game.Mode = Game::Modes::CAREER;  // Mission.Load in MISSION mode needs a SITUATION node
    std::unique_ptr<Mission> m = EndNodeMission();
    Sys::missions.push_back(m.get());
    ConfigNode saved("SCENARIO");
    sys.OnSave(saved);
    Sys::missions.clear();
    CHECK(saved.GetValue("cameraLockOptions") == "Unlock");
    CHECK(saved.GetValue("cameraLockMode") == "NoChange");
    REQUIRE(saved.HasNode("MISSIONS"));
    sys.OnLoad(saved);
    Pump();
    REQUIRE(Sys::missions.size() == 1);
    CHECK(Sys::missions[0]->id() == m->id());
    CHECK(Sys::missions[0]->title() == m->title());
    sys.OnLoad(saved);
    Pump();
    CHECK(Sys::missions.size() == 1);
    Sys::missions.clear();
    Sys::missionObjects.clear();
    s.fx.game.Mode = Game::Modes::MISSION;
}

TEST_CASE("WP-54d MissionSystem.extractmissionNode") {
    for (const json& c : Ref54d()["extract"]) {
        ConfigNode::NodePtr root = Tree(c["tree"]);
        const ConfigNode* got = Sys::extractmissionNode(*root);
        if (c["expect"].is_null()) {
            CHECK(got == nullptr);
        } else {
            REQUIRE(got != nullptr);
            CHECK(got->GetValue("marker") == c["expect"].get<std::string>());
        }
    }
}

TEST_CASE("WP-54d MissionSystem.ValidateCrewAssignments without a mission craft") {
    System54d s;
    s.fx.game.Mode = Game::Modes::CAREER;
    for (const json& c : Ref54d()["crew"]) {
        for (auto it = c["initial"].begin(); it != c["initial"].end(); ++it)
            (*s.fx.roster)[it.key()]->set_rosterStatus(static_cast<ProtoCrewMember::RosterStatus>(it.value().get<int>()));
        std::unique_ptr<Mission> mission = EndNodeMission();
        if (!mission->situation) mission->situation = std::make_unique<MissionSituation>(mission.get());
        mission->situation->crewRoster = s.fx.roster;
        MENode* node = mission->GetNodeById(Guid::Parse(GuidOf(61)));
        REQUIRE(node != nullptr);
        for (size_t i = 0; i < c["vessels"].size(); ++i) node->AddAction("ActionCreateVessel", nullptr);
        std::vector<VesselSituation*> situations = mission->GetAllVesselSituations();
        REQUIRE(situations.size() == c["vessels"].size());
        for (size_t i = 0; i < situations.size(); ++i) {
            situations[i]->persistentId = static_cast<uint32_t>(900 + i);
            situations[i]->vesselCrew.clear();
            for (const json& part : c["vessels"][i]) {
                Crew crew;
                for (const json& name : part) crew.crewNames.push_back(name.get<std::string>());
                situations[i]->vesselCrew.push_back(crew);
            }
        }
        Sys sys;
        sys.ValidateCrewAssignments(*mission);
        for (auto it = c["expect"].begin(); it != c["expect"].end(); ++it)
            CHECK(static_cast<int>((*s.fx.roster)[it.key()]->rosterStatus()) == it.value().get<int>());
        for (VesselSituation* v : situations) CHECK(v->vesselCrew.empty());
    }
    s.fx.game.Mode = Game::Modes::MISSION;
}

TEST_CASE("WP-54d MissionSystem.onVesselLoaded: an EVA kerbal becomes owned") {
    System54d s;
    Sys sys;
    s.fx.game.missionToStart = nullptr;
    sys.OnAwake();
    for (const json& c : Ref54d()["discovery"]) {
        Vessel v;
        v.vesselType = c["eva"].get<bool>() ? VesselType::EVA : VesselType::Ship;
        v.loaded = c["loaded"].get<bool>();
        v.GetDiscoveryInfo().SetLevel(static_cast<DiscoveryLevels>(c["level"].get<int>()));
        json vj = {{"id", "00000000000000000000000000000001"},
                   {"pid", 77},
                   {"protoSit", "ORBITING"},
                   {"parts", json::array()},
                   {"orbit", {{"sma", 700000.0}, {"ecc", 0.0}, {"inc", 0.0}, {"argpe", 0.0}, {"lan", 0.0}, {"mna", 0.0}, {"epoch", 0.0}, {"ref", 0}}}};
        std::unique_ptr<ProtoVessel> proto = MakeProto54(vj);
        proto->discoveryInfo = ConfigNode::Create("DISCOVERY");
        if (!c["state"].is_null()) proto->discoveryInfo->AddValue("state", std::to_string(c["state"].get<int>()));
        v.protoVessel = proto.get();
        events::GameEvents::onVesselLoaded.Fire(&v);
        CAPTURE(c.dump());
        CHECK(static_cast<int>(v.GetDiscoveryInfo().Level()) == c["expectLevel"].get<int>());
        if (c["expectState"].is_null()) {
            CHECK_FALSE(proto->discoveryInfo->HasValue("state"));
        } else {
            CHECK(proto->discoveryInfo->GetValue("state") == std::to_string(c["expectState"].get<int>()));
        }
        v.protoVessel = nullptr;
    }
    sys.OnDestroy();
    Sys::Instance = nullptr;
}

TEST_CASE("WP-54d MissionSystem.UpdateMissions: DoEndMissionActions runs once (UpdateMission alone repeats it)") {
    System54d s;
    s.fx.game.Mode = Game::Modes::CAREER;
    Sys::SetTestMode(true);  // no score file is written
    MissionsEnvironment::missionSystemActive = [] { return true; };
    Finished finished;
    events::GameEvents::Mission::onFinished.Add(&finished, &Finished::On);
    {
        Sys sys;
        sys.OnAwake();
        std::unique_ptr<Mission> mission = EndNodeMission();
        mission->InitMission();
        mission->StartMission();
        Sys::missions.push_back(mission.get());
        REQUIRE(mission->isStarted());
        int dialogs = 0;
        SysEnv::missionEndDialog = [&dialogs](Mission&) { ++dialogs; };
        const int before = finished.count;
        for (int i = 0; i < 5; ++i) sys.UpdateMissions();
        CHECK(mission->isEnded());
        CHECK(finished.count - before == 1);
        CHECK(dialogs == 1);
        CHECK(Sys::HasFinishedMission());
        // the C# guard is MissionSystem's (MissionSystem.cs:1422), not Mission's
        for (int i = 0; i < 3; ++i) mission->UpdateMission();
        CHECK(finished.count - before == 4);
        Sys::missions.clear();
        sys.OnDestroy();
        Sys::Instance = nullptr;
    }
    events::GameEvents::Mission::onFinished.Remove(&finished, &Finished::On);
    Sys::SetTestMode(false);
    s.fx.game.Mode = Game::Modes::MISSION;
}

// ================================================================================================================================ PRELAUNCH

namespace {

PQSCityPrefab StockCity(const std::string& name) {
    for (const PQSCityPrefab& p : StockPQSCities())
        if (std::string(p.bodyName) == "Kerbin" && name == p.name) return p;
    FAIL("no stock PQSCity " << name);
    return StockPQSCities().front();
}

struct PadWorld {
    System54d s;
    CelestialBody body;
    PQS pqs;
    PSystemSetup setup;
    Upgradeables::UpgradeableFacility facility;
    Part part;
    ShipConstruct ship;
    PadWorld() {
        body.bodyName = "Kerbin";
        body.Radius = 600000.0;
        CelestialFrame::SetFrame(0.0, 0.0, 0.0, body.BodyFrame);
        pqs.radius = 600000.0;
        PSystemSetup::Instance = &setup;
        facility.UpgradeLevels().resize(3);
        ship.liveParts.push_back(&part);
        ship.shipName = "Synthetic";
        s.fx.game.Parameters = std::make_shared<GameParameters>();
    }
    ~PadWorld() {
        ship.liveParts.clear();
        PSystemSetup::Instance = nullptr;
        space_center::SceneGraph::Reset();
        s.fx.game.Parameters = nullptr;
    }
    void AddFacility(const std::string& name, const std::string& url, bool spawnPoint) {
        setup.facilities.clear();
        PSystemSetup::SpaceCenterFacility f;
        f.name = name;
        f.facilityName = name;
        f.pqsName = "Kerbin";
        f.facilityTransformName = "KSC/SpaceCenter/" + name;
        f.facilityDisplayName = name;
        f.hostBody = &body;
        if (spawnPoint) {
            PSystemSetup::SpaceCenterFacility::SpawnPoint p;
            p.name = name;
            p.spawnTransformURL = url;
            f.spawnPoints.push_back(p);
        }
        setup.facilities.push_back(f);
        for (auto& p : setup.facilities[0].spawnPoints) p.Setup(&setup.facilities[0]);
    }
};

LT::PreBuiltVesselSituation Prelaunch(const std::string& site) {
    LT::PreBuiltVesselSituation sit;
    sit.situation = LT::PreBuiltVesselSituation::StartSituation::PRELAUNCH;
    sit.launchSite = site;
    sit.vesselName = "Synthetic";
    return sit;
}

Vector3d V3(const json& a) { return {a[0].get<double>(), a[1].get<double>(), a[2].get<double>()}; }
Vector3f V3f(const json& a) { return {a[0].get<float>(), a[1].get<float>(), a[2].get<float>()}; }

}  // namespace

TEST_CASE("WP-54d ContractSystem.ConstructShip PRELAUNCH placement against the reference") {
    PadWorld w;
    PQSCity ksc(StockCity("KSC"), &w.body, &w.pqs);
    PQSCityPrefab craterPrefab = StockCity("Crater_Launch_Site");
    craterPrefab.snapToSurface = false;  // the pre-snap placement (test_space_center.cpp)
    craterPrefab.setOnWaterSurface = false;
    craterPrefab.baseRotFacesNorthPole = false;
    PQSCity2 crater(craterPrefab, &w.body, &w.pqs);
    int row = 0;
    for (const json& c : Ref54d()["placement"]) {
        const int index = row++;
        CAPTURE(index);
        CAPTURE(c.dump());
        const std::string kind = c["kind"].get<std::string>();
        const bool hasSpawnPoint = c["spawnPoint"].get<bool>(), hasTransform = c["transform"].get<bool>();
        w.body.position = V3(c["bodyPos"]);
        const Vector3d spawnWorld = V3(c["spawnWorld"]);
        space_center::SceneGraph::FindChild = [&](const std::string&, const std::string&, const std::string&) {
            return hasTransform ? std::optional<Vector3d>(spawnWorld) : std::nullopt;
        };
        LT::PreBuiltSpawnEnvironment::spawnTransform = [&](const std::string&) {
            LT::SpawnTransformPose pose;
            pose.position = V3f(c["pose"]["position"]);
            pose.rotation = Quaternionf::identity();
            pose.localPosition = V3f(c["pose"]["local"]);
            return std::optional<LT::SpawnTransformPose>(pose);
        };
        LT::PreBuiltSpawnEnvironment::facilityCity = [&](PSystemSetup::SpaceCenterFacility&) { return &ksc; };
        LT::PreBuiltSpawnEnvironment::facilityComponent = [&](PSystemSetup::SpaceCenterFacility&) { return &w.facility; };
        MissionParamsFacilities& params = w.s.fx.game.Parameters->CustomParams<MissionParamsFacilities>();
        params.facilityLevelLaunchpad = 3;
        const std::string site = "LaunchPad";
        w.setup.facilities.clear();
        w.setup.launchsites.clear();
        LaunchSite launchSite(site, "Kerbin", site, {}, "SpawnPoint", EditorFacility::VAB);
        if (kind == "facility") {
            w.AddFacility(site, "Facility/LaunchPad_spawn", hasSpawnPoint);
            if (!c["latlonaltSet"].get<bool>()) w.setup.facilities[0].hostBody = nullptr;
        } else if (kind != "none") {
            launchSite.BundleName.clear();
            if (kind == "city") launchSite.pqsCity = &ksc;
            if (kind == "city2") launchSite.pqsCity2 = &crater;
            if (hasSpawnPoint) {
                LaunchSite::SpawnPoint p;
                p.name = site;
                p.spawnTransformURL = "SpawnPoint";
                if (!c["sp"].is_null()) {
                    p.latlonaltSet = true;
                    p.latitude = c["sp"][0];
                    p.longitude = c["sp"][1];
                    p.altitude = c["sp"][2];
                }
                launchSite.spawnPoints.push_back(p);
                launchSite.spawnPoints[0].Setup(&launchSite);
            }
            w.setup.launchsites.push_back(&launchSite);
        }
        LT::SpawnPlacement placed;
        LT::PlacePrelaunch(w.ship, Prelaunch(site), placed);
        const json& e = c["expect"];
        if (!e["error"].is_null()) {
            const std::string want = e["error"].get<std::string>();
            const char* word = want == "site" ? "Unable to find LaunchSite" : (want == "city" ? "Unable to find PQSCity" : "spawn point");
            CHECK(placed.error.find(word) != std::string::npos);
            continue;
        }
        CHECK(placed.error.empty());
        CHECK(placed.landedAt == site);
        CHECK(placed.setPosition == e["set"].get<bool>());
        CHECK(placed.position.x == e["pos"][0].get<double>());
        CHECK(placed.position.y == e["pos"][1].get<double>());
        CHECK(placed.position.z == e["pos"][2].get<double>());
        CHECK(placed.latitude == e["lat"].get<float>());
        CHECK(placed.longitude == e["lon"].get<float>());
        CHECK_MESSAGE(placed.altitude == e["alt"].get<double>(), std::to_string(placed.altitude), " ", std::to_string(e["alt"].get<double>()));
    }
    CHECK(row == static_cast<int>(Ref54d()["placement"].size()));
}

TEST_CASE("WP-54d PRELAUNCH at the KSC launch pad and runway: the scenery spawn points, facility levels from the mission parameters") {
    PadWorld w;
    const SceneryColliders scenery = LoadSceneryColliders(std::string(KSPCORE_TESTDATA_DIR) + "/../data/scenery/scenery_colliders.json");
    const SceneryCity* city = nullptr;
    for (const SceneryCity& c : scenery.cities)
        if (c.name == "Kerbin/KSC") city = &c;
    REQUIRE(city != nullptr);
    const std::vector<SceneryObjectPose> poses = SceneryObjectPoses(*city);
    PQSCity ksc(StockCity("KSC"), &w.body, &w.pqs);
    LT::PreBuiltSpawnEnvironment::facilityCity = [&](PSystemSetup::SpaceCenterFacility&) { return &ksc; };
    LT::PreBuiltSpawnEnvironment::facilityComponent = [&](PSystemSetup::SpaceCenterFacility&) { return &w.facility; };
    for (const json& c : Ref54d()["ksc"]) {
        const std::string site = c["site"].get<std::string>();
        const size_t object = c["object"].get<size_t>();
        const int limit = c["limit"].get<int>();
        CAPTURE(site);
        CAPTURE(limit);
        MissionParamsFacilities& params = w.s.fx.game.Parameters->CustomParams<MissionParamsFacilities>();
        params.facilityLevelLaunchpad = limit;
        params.facilityLevelRunway = limit;
        w.AddFacility(site, "Facility/spawn", true);
        ksc.Orientate();
        const Vector3d cityLocal(ksc.localPosition);
        const auto worldOf = [&](size_t i) {
            return w.body.position + cityLocal + Vector3d(ksc.localRotation * poses[i].position);
        };
        space_center::SceneGraph::FindChild = [&](const std::string&, const std::string&, const std::string&) { return std::optional<Vector3d>(worldOf(object)); };
        LT::PreBuiltSpawnEnvironment::spawnTransform = [&](const std::string&) {
            LT::SpawnTransformPose pose;
            pose.position = worldOf(object).ToVector3f();
            pose.rotation = ksc.localRotation * poses[object].rotation;
            pose.localPosition = city->objects[object].position;
            return std::optional<LT::SpawnTransformPose>(pose);
        };
        LT::SpawnPlacement placed;
        LT::PlacePrelaunch(w.ship, Prelaunch(site), placed);
        REQUIRE(placed.error.empty());
        // ScenarioUpgradeableFacilities level: GetFacilityLimit(site, MaxLevel() + 1) - 1
        CHECK(w.facility.FacilityLevel() == limit - 1);
        CHECK(placed.setPosition);
        // float32 transform chain against the reference's double composition
        CHECK(std::fabs(placed.latitude - c["lat"].get<double>()) < 1e-5);
        CHECK(std::fabs(placed.longitude - c["lon"].get<double>()) < 1e-5);
        CHECK(std::fabs(placed.altitude - c["alt"].get<double>()) < 0.1);
    }
}
