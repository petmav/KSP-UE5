// WP-UE-02: the crew's mass in flight (Part.FixedUpdate, Part.cs:4091) against tests/data/wpue02_crew_mass.json, which
// tools/wpue02/crew_mass_reference.py works out from the game's config files and the C# rules, and what it reaches: rb.mass, the centre of
// mass, the inertia and the thermal mass of the vessel. The whole hosted flight against the in-game C5 capture: tests/capi/capi_host.c.
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "contact_fixture.hpp"
#include "doctest/doctest.h"
#include "inventory_fixture.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/scene_drivers.hpp"

using namespace ksp;
using inv33::Bits;

namespace {

nlohmann::json Reference() {
    std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue02_crew_mass.json", std::ios::binary);
    REQUIRE(f.good());
    return nlohmann::json::parse(f);
}

uint32_t Hex(const nlohmann::json& v) { return static_cast<uint32_t>(std::stoul(v.get<std::string>(), nullptr, 16)); }

// the current game (ProtoCrewMember.ActiveFixedUpdate reads its difficulty) and the kerbals' inventories
struct CrewedGame {
    Game game;
    CrewedGame() {
        game.Parameters = GameParameters::GetDefaultParameters(Game_Modes::SANDBOX, GameParameters::Preset::Normal);
        SaveEnvironment::Current().currentGame = &game;
        SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;
        FlightDriver::pause = false;
        KerbalInventory::Install();
    }
    ~CrewedGame() {
        KerbalInventory::ClearAll();
        KerbalInventory::Uninstall();
        FlightDriver::ResetStatics();
        SaveEnvironment::Current().currentGame = nullptr;
    }
    // 'c' a crew member, 't' a tourist. Made in the main menu, where a new game makes its kerbals: ModuleInventoryPart.cs:750 puts the
    // default parts into an inventory there and in the editors only, so a kerbal made in the flight scene carries nothing.
    static std::shared_ptr<ProtoCrewMember> Kerbal(char kind, int n) {
        const GameScenes scene = SaveEnvironment::Current().loadedScene;
        SaveEnvironment::Current().loadedScene = GameScenes::MAINMENU;
        auto k = std::make_shared<ProtoCrewMember>(kind == 't' ? ProtoCrewMember::KerbalType::Tourist : ProtoCrewMember::KerbalType::Crew, "Kerbal " + std::to_string(n));
        KerbalRoster::SetExperienceTrait(*k);
        k->SetDefaultInventory();
        SaveEnvironment::Current().loadedScene = scene;
        return k;
    }
};

}  // namespace

TEST_CASE("WP-UE-02 crew mass: every crewable stock part after Part.FixedUpdate, bit for bit against the config files' reference") {
    if (!rtest::GameAvailable()) return;
    inv33::Reset33 reset;
    rtest::Game15 g;
    inv33::PhysicsWorld physics;
    const nlohmann::json ref = Reference();
    CrewedGame crewed;
    CHECK(Bits(PhysicsGlobals::KerbalCrewMass()) == Hex(ref["kerbal"]["crewMass"]));
    auto vessel = std::make_unique<Vessel>();
    size_t rows = 0, kerbals = 0;
    for (const auto& row : ref["parts"]) {
        CAPTURE(row["part"].get<std::string>());
        CAPTURE(row["kerbals"].get<std::string>());
        auto p = g.New(row["part"].get<std::string>().c_str());
        p->vessel = vessel.get();
        p->fields.started = true;
        p->set_State(PartStates::IDLE);
        for (char kind : row["kerbals"].get<std::string>()) p->protoModuleCrew.push_back(CrewedGame::Kerbal(kind, static_cast<int>(++kerbals)));
        const auto check = [&](uint32_t inventoryMass) {
            CHECK(Bits(p->fields.mass) == Hex(row["mass"]));
            CHECK(Bits(p->kerbalMass) == Hex(row["kerbalMass"]));
            CHECK(Bits(p->kerbalResourceMass) == Hex(row["kerbalResourceMass"]));
            CHECK(Bits(p->inventoryMass) == inventoryMass);
            CHECK(p->kerbalInventoryMass == 0.0f);  // Part.cs:4189 adds to inventoryMass instead
        };
        // the mass is set anew every tick, not summed up
        for (int tick = 0; tick < 3; ++tick) {
            p->FixedUpdate();
            check(Hex(row["inventoryMass"]));
        }
        CHECK(Bits(p->fields.prefabMass) == Hex(row["prefabMass"]));
        // an ACTIVE part has the same mass; only its inventoryMass is never cleared (Part.cs:5712 against :4026)
        p->set_State(PartStates::ACTIVE);
        for (int tick = 0; tick < 3; ++tick) {
            const float before = p->inventoryMass;
            float expected = before;
            for (const auto& c : p->protoModuleCrew) expected = f32store(fx(expected) + fx(c->InventoryMass()));
            p->FixedUpdate();
            check(Bits(expected));
        }
        // the crew leaves: the mass of the empty part
        p->set_State(PartStates::IDLE);
        p->protoModuleCrew.clear();
        p->FixedUpdate();
        CHECK(Bits(p->fields.mass) == Hex(row["prefabMass"]));
        CHECK(p->kerbalMass == 0.0f);
        CHECK(p->inventoryMass == 0.0f);
        p->vessel = nullptr;
        ++rows;
    }
    CHECK(rows == ref["parts"].size());
    CHECK(rows > 50);
}

TEST_CASE("WP-UE-02 Part.FixedUpdate: the states that return before the mass, and a kerbal's own part") {
    if (!rtest::GameAvailable()) return;
    inv33::Reset33 reset;
    rtest::Game15 g;
    inv33::PhysicsWorld physics;
    CrewedGame crewed;
    auto vessel = std::make_unique<Vessel>();
    auto pod = g.New("mk1pod.v2");
    pod->vessel = vessel.get();
    pod->protoModuleCrew.push_back(CrewedGame::Kerbal('c', 1));
    pod->fields.started = true;
    pod->FixedUpdate();
    const float mass = pod->fields.mass;
    CHECK(mass > pod->fields.prefabMass);
    // Part.cs:4093-4095 clears the three kerbal fields first; :4153 returns with the mass of the last tick
    const auto returnsEarly = [&] {
        pod->FixedUpdate();
        const bool early = pod->kerbalMass == 0.0f && Bits(pod->fields.mass) == Bits(mass);
        return early;
    };
    CHECK_FALSE(returnsEarly());
    FlightDriver::pause = true;
    CHECK(returnsEarly());
    FlightDriver::pause = false;
    for (PartStates s : {PartStates::DEAD, PartStates::PLACEMENT, PartStates::CARGO}) {
        pod->set_State(s);
        CHECK(returnsEarly());
    }
    pod->set_State(PartStates::IDLE);
    pod->fields.started = false;
    CHECK(returnsEarly());
    pod->fields.started = true;
    SaveEnvironment::Current().loadedScene = GameScenes::EDITOR;
    CHECK(returnsEarly());
    SaveEnvironment::Current().loadedScene = GameScenes::FLIGHT;
    CHECK_FALSE(returnsEarly());
    pod->vessel = nullptr;
    // Part.cs:4169: the EVA part holds its kerbal as crew and does not count him again
    auto eva = g.New("kerbalEVA");
    eva->vessel = vessel.get();
    eva->fields.started = true;
    REQUIRE(eva->isKerbalEVA());
    eva->FixedUpdate();
    const float alone = eva->fields.mass;
    eva->protoModuleCrew.push_back(CrewedGame::Kerbal('c', 2));
    eva->FixedUpdate();
    CHECK(Bits(eva->fields.mass) == Bits(alone));
    CHECK(eva->kerbalMass == 0.0f);
    eva->vessel = nullptr;
}

TEST_CASE("WP-UE-02 crew mass in a flight: rb.mass, centre of mass, inertia and thermal mass of the crewed Jumping Flea") {
    if (!wp20b::GameAvailable()) return;
    const nlohmann::json ref = Reference();
    wp20b::World w(true);
    struct Run {
        double mass = 0.0;
        double inertiaTrace = 0.0, inertiaLong = 0.0;  // the vessel's tensor: the sum of its three moments, the moment about the pod's long axis
        Vector3d com;
        std::vector<float> partMass, rbMass;
        double podThermalMass = 0.0;
        float podSkinShare = 0.0f;
    };
    const auto fly = [&](const std::string& kerbals) {
        wp20d::PadScene pad(w);
        CrewedGame crewed;
        auto v = w.Craft(std::string(KSPCORE_HARNESS_DIR) + "/inputs/Ships/VAB/Jumping Flea.craft");
        for (char kind : kerbals) v->parts[0]->protoModuleCrew.push_back(CrewedGame::Kerbal(kind, 1));
        pad.Place(*v);
        pad.s.Start(*v);
        REQUIRE(wp20e::TickUntilUnpacked(pad, *v));
        for (int k = 0; k < 3; ++k) pad.s.Tick();
        physics::VesselPhysics* vp = pad.s.bubble.Host().Find(*v);
        REQUIRE(vp != nullptr);
        REQUIRE(vp->ClusterCount() == 1);
        Run r;
        r.mass = vp->ClusterMass(0);
        const physics::PartPhysicsState root = vp->PartState(*v->parts[0]);
        r.com = QuaternionD::Inverse(root.rotation) * (vp->ClusterCenterOfMass(0) - root.position);
        double inertia[3][3];
        vp->ClusterInertia(0, inertia);
        const Vector3d axis = root.rotation * Vector3d(0.0, 1.0, 0.0);
        const double u[3] = {axis.x, axis.y, axis.z};
        for (int a = 0; a < 3; ++a) {
            r.inertiaTrace += inertia[a][a];
            for (int b = 0; b < 3; ++b) r.inertiaLong += u[a] * inertia[a][b] * u[b];
        }
        for (Part* p : v->parts) {
            r.partMass.push_back(p->fields.mass);
            r.rbMass.push_back(vp->PartMass(*p));
        }
        r.podThermalMass = v->parts[0]->fields.thermalMass + v->parts[0]->fields.skinThermalMass;
        return r;
    };
    std::vector<Run> runs;
    for (const auto& c : ref["jumpingFlea"]) {
        const Run r = fly(c["kerbals"].get<std::string>());
        CAPTURE(c["kerbals"].get<std::string>());
        REQUIRE(r.partMass.size() == c["parts"].size());
        for (size_t i = 0; i < r.partMass.size(); ++i) {
            CAPTURE(i);
            CHECK(Bits(r.partMass[i]) == Hex(c["parts"][i]["mass"]));
            CHECK(Bits(r.rbMass[i]) == Hex(c["parts"][i]["rbMass"]));
        }
        CHECK(r.mass == doctest::Approx(c["totalMass"].get<double>()).epsilon(1e-12));
        for (int k = 0; k < 3; ++k) {
            const double expected = c["centerOfMass"][static_cast<size_t>(k)].get<double>();
            CHECK(std::fabs((k == 0 ? r.com.x : k == 1 ? r.com.y : r.com.z) - expected) < 2e-6);  // float32 part poses at 15 m
        }
        runs.push_back(r);
    }
    REQUIRE(runs.size() == 2);
    MESSAGE("Jumping Flea: " << runs[0].mass << " t empty, " << runs[1].mass << " t with its pilot, centre of mass " << runs[0].com.y << " -> " << runs[1].com.y << " m below the pod");
    // the inertia about the centre of mass follows from the pilot's mass m at the pod's rigid body (it stays under 1 t, so its own tensor
    // does not change, Part.cs:4265): the parallel axis term of m against the empty vessel's centre of mass, M m / (M + m) d^2, about the
    // two axes across the vessel and nothing about its long axis. The part poses are float32: 1e-6 of the whole tensor.
    const double m = runs[1].mass - runs[0].mass, M = runs[0].mass, d = runs[0].com.y;
    const double expected = M * m / (M + m) * d * d;
    CHECK(runs[1].rbMass[0] < 1.0f);
    const double tolerance = 1e-6 * runs[0].inertiaTrace;
    CHECK(expected > 100.0 * tolerance);
    CHECK(std::fabs(runs[1].inertiaTrace - runs[0].inertiaTrace - 2.0 * expected) < tolerance);
    CHECK(std::fabs(runs[1].inertiaLong - runs[0].inertiaLong) < tolerance);
    // FlightIntegrator.cs:458-462: mass * the standard specific heat (Physics.cfg: 800) * thermalMassModifier (1 for the pod)
    CHECK(runs[1].podThermalMass - runs[0].podThermalMass ==
          doctest::Approx((static_cast<double>(runs[1].partMass[0]) - static_cast<double>(runs[0].partMass[0])) * PhysicsGlobals::StandardSpecificHeatCapacity()).epsilon(1e-9));
}
