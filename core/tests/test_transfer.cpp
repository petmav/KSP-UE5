// WP-07b: the maneuver tool (ksp/ui/maneuver_tool.hpp) on the spawned Kerbol system: the planned transfers flown as ideal
// impulses through PatchedConics, what the window refuses, stopping a search, and the cost of a tick. The numbers are compared
// with an independent reference written from the C# by tools/wp07b/transfer_reference.py (ctest transfer.reference), which
// reads the file the last test case writes to KSPCORE_TRANSFER_DUMP.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "ksp/celestial/celestial_body_orbit.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conics.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/ui/maneuver_tool.hpp"
#include "ksp/vessel/vessel.hpp"

using namespace ksp;
using ui::ManeuverTool;
using transfer::CalculationState;

namespace {

const std::string kHarness = KSPCORE_HARNESS_DIR;

struct Env {
    PhysicsGlobals pg;
    Planetarium planetarium;
    std::unique_ptr<CelestialSystem> sys;
    Env() {
        GameSettings::CONIC_PATCH_LIMIT = 3;
        GameSettings::ALWAYS_SHOW_TARGET_APPROACH_MARKERS = false;
        Time::timeScale = 1.0f;
        Time::fixedDeltaTime = 0.02f;
        Time::time = 0.0f;
        TimeWarp::fetch = nullptr;
        KSP::Localization::Localizer::InitWithBuiltInEnglish();
        pg.physicsDatabaseFilename = kHarness + "/inputs/Physics.cfg";
        pg.Awake("");
        REQUIRE(pg.LoadDatabase());
        planetarium.Awake();
        sys = CelestialSystem::Spawn(KerbolSystemPrefab(), planetarium);
        pg.CalculateValues(sys->Bodies(), planetarium.Sun);
        for (CelestialBody* b : sys->Bodies()) b->inverseRotation = false;
        for (CelestialBody* b : sys->Bodies()) b->CBUpdate();  // the body frames GetLatLonAltOrbital reads
    }
    ~Env() {
        sys.reset();
        KSP::Localization::Localizer::Shutdown();  // other test files assume no instance
        TimeWarp::fetch = nullptr;
        Time::timeScale = 1.0f;
        Time::fixedDeltaTime = 0.02f;
        Time::time = 0.0f;
    }
    CelestialBody* Body(const std::string& n) const { return sys->GetBodyByName(n); }
};

struct TestVessel final : IOrbitDriverVessel {
    Vector3d position;
    Vessel* AsVessel() override { return nullptr; }
    std::string GetDisplayName() const override { return "test vessel"; }
    Vector3d RotatedLocalCoM() const override { return Vector3d::zero(); }
    void SetPosition(const Vector3d& p) override { position = p; }
    void UnloadAndDestroy() override {}
    Vector3f TransformPosition() const override { return position.ToVector3f(); }
    bool HasRootPartRigidbody() const override { return false; }
    bool RootPartRigidbodyIsKinematic() const override { return true; }
    Vector3d CoMD() const override { return position; }
    Vector3d velocityD() const override { return Vector3d::zero(); }
    void ForceVesselLogFlyby(CelestialBody*) override {}
};

struct Park {
    double inc = 0.0, ecc = 0.0, sma = 0.0, lan = 0.0, argPe = 0.0, mna = 0.0, epoch = 0.0;
};

// a vessel in a parking orbit with the maneuver tool looking at it
struct Flight {
    CelestialBody* body;
    Orbit parking;
    std::unique_ptr<OrbitDriver> driver;
    std::unique_ptr<PatchedConicSolver> solver;
    ui::ToolVessel vessel;
    ManeuverTool tool;

    Flight(CelestialBody* b, const Park& p) : body(b), parking(p.inc, p.ecc, p.sma, p.lan, p.argPe, p.mna, p.epoch, b) {
        driver = std::make_unique<OrbitDriver>();
        driver->orbit = std::make_shared<Orbit>(parking);
        driver->updateMode = OrbitDriver::UpdateMode::UPDATE;
        driver->Start();
        solver = std::make_unique<PatchedConicSolver>(*driver);
        solver->Update();
        vessel.exists = true;
        vessel.id = 7;
        vessel.situation = static_cast<int>(Vessel::Situations::ORBITING);
        vessel.orbit = driver->orbit.get();
        vessel.solver = solver.get();
        tool.activeVessel = [this] { return vessel; };
    }
    // 90 km (or a tenth of the radius) above the atmosphere-free surface, circular, equatorial
    static Park Low(const CelestialBody& b) {
        Park p;
        p.sma = b.Radius + (b.atmosphere ? b.atmosphereDepth + 20000.0 : std::max(20000.0, b.Radius * 0.1));
        return p;
    }
    void Frames(int n) {
        for (int i = 0; i < n; ++i) tool.Update(0.02);
    }
    int Run(int limit = 100000) {
        int n = 0;
        do {
            tool.Update(0.02);
            ++n;
        } while (tool.Running() && n < limit);
        return n;
    }
    void Plan(CelestialBody& target) {
        tool.Open();
        Frames(1);
        tool.SelectTarget(target);
        Frames(1);
        Run();
    }
};

// The flight plan of the tool flown as ideal impulses: each node's velocity change is added to the state at its time, in the
// frame (radial, -normal, prograde) the game's own search writes it in, and the patches are computed again from that moment with
// PatchedConics (no maneuver node, no solver).
struct Flown {
    bool encounter = false;
    double periapsis = 0.0;  // of the patch around the target (radius from its centre)
    double arrival = 0.0;    // StartUT of that patch
};

// the patches of an orbit from `ut` on (as tests/test_patched_conics.cpp Solve)
std::vector<std::shared_ptr<Orbit>> Patches(const Orbit& first, double ut) {
    PatchedConics::SolverParameters pars;
    constexpr int kLimit = 6;  // a Mun flyby on the way out adds two patches
    std::vector<std::shared_ptr<Orbit>> p{std::make_shared<Orbit>(first)};
    for (int i = 0; i < kLimit + 1; ++i) p.push_back(std::make_shared<Orbit>());
    p[0]->patchStartTransition = Orbit::PatchTransitionType::INITIAL;
    p[0]->StartUT = ut;
    p[0]->EndUT = p[0]->eccentricity < 1.0 ? ut + p[0]->period : p[0]->period;
    int num = 0;
    bool more;
    do {
        more = PatchedConics::CalculatePatch(*p[num], *p[num + 1], num != 0 ? p[num]->epoch : ut, pars, nullptr);
        ++num;
    } while (more && num < kLimit);
    p.resize(static_cast<size_t>(num));
    return p;
}

Flown Fly(const Orbit& start, const std::vector<std::shared_ptr<ManeuverNode>>& nodes, CelestialBody* target) {
    Flown out;
    std::vector<std::shared_ptr<Orbit>> plan = Patches(start, 0.0);
    for (const auto& node : nodes) {
        const double UT = node->UT;
        std::shared_ptr<Orbit> patch = plan.front();
        for (const auto& p : plan)
            if (p->StartUT <= UT) patch = p;
        const Vector3d dv = node->DeltaV;
        const Vector3d add = patch->Radial(UT) * dv.x - patch->Normal(UT) * dv.y + patch->Prograde(UT) * dv.z;
        CelestialBody* b = patch->referenceBody;
        const Orbit after = Orbit::OrbitFromStateVectors(b->position + patch->getRelativePositionAtUT(UT).xzy(),
                                                         patch->getOrbitalVelocityAtUT(UT).xzy() + add, b, UT);
        plan = Patches(after, UT);
    }
    for (const auto& p : plan)
        if (p->referenceBody == target) {
            out.encounter = true;
            out.periapsis = p->PeR();
            out.arrival = p->StartUT;
            break;
        }
    return out;
}

void Report(const char* what, const Flight& f, const Flown& r) {
    const transfer::Data& d = *f.tool.Data();
    std::printf("[WP-07b] %s: dv %.1f m/s, departure UT %.0f, transfer %.0f s, correction %d (%.2f m/s), found %d, flown: "
                "encounter %d periapsis %.0f m; %d ticks, %lld units\n",
                what, f.tool.DepartureDeltaV(), d.startBurnTime, d.transferTime, static_cast<int>(d.correctionBurnRequired),
                d.correctiondV.magnitude(), static_cast<int>(f.tool.FoundIntercept()), static_cast<int>(r.encounter), r.periapsis,
                f.tool.LastSearchTicks(), static_cast<long long>(f.tool.LastSearchUnits()));
}

void PlanAndFly(Env& env, const char* from, const char* to) {
    CelestialBody* source = env.Body(from);
    CelestialBody* target = env.Body(to);
    Flight f(source, Flight::Low(*source));
    f.Plan(*target);
    REQUIRE(f.tool.Data()->calculationState == CalculationState::complete);
    CHECK(f.tool.Data()->targetBody == target);
    CHECK(f.tool.CreateEnabled());
    CHECK_FALSE(f.tool.ErrorState());
    CHECK(f.solver->maneuverNodes.empty());
    f.tool.CreateManeuver();
    CHECK(f.tool.Question() == ui::ToolQuestion::none);
    const size_t expected = f.tool.Data()->correctionBurnRequired ? 2u : 1u;
    REQUIRE(f.solver->maneuverNodes.size() == expected);
    CHECK(f.tool.NodeCreated());
    CHECK(f.solver->maneuverNodes[0]->UT == f.tool.Data()->startBurnTime);
    CHECK(f.solver->maneuverNodes[0]->DeltaV.magnitude() == doctest::Approx(f.tool.Data()->transferdV.magnitude()).epsilon(1e-12));
    const Flown r = Fly(f.parking, f.solver->maneuverNodes, target);
    Report((std::string(from) + " -> " + to).c_str(), f, r);
    CHECK(f.tool.FoundIntercept());
    CHECK(r.encounter);
    CHECK(r.periapsis < target->sphereOfInfluence);
    // the game's own flight plan shows the same encounter
    bool shown = false;
    f.solver->Update();
    const auto kept = [&](const Orbit* p) {  // by the solver: the plan's last patch points to one that is not in the list
        const auto& plan = f.solver->flightPlan;
        return p == f.solver->flightPlanNext.get() || std::any_of(plan.begin(), plan.end(), [p](const auto& o) { return o.get() == p; });
    };
    for (const auto& node : f.solver->maneuverNodes)
        for (const Orbit* p = node->nextPatch.get(); p != nullptr; p = p->nextPatch) {
            REQUIRE(kept(p));
            if (!p->activePatch) break;
            shown = shown || p->referenceBody == target;
        }
    CHECK(shown);
}

}  // namespace

TEST_CASE("WP-07b transfer: Kerbin to Mun, planned and flown") {
    Env env;
    PlanAndFly(env, "Kerbin", "Mun");
}

TEST_CASE("WP-07b transfer: Kerbin to Duna, planned and flown") {
    Env env;
    PlanAndFly(env, "Kerbin", "Duna");
}

TEST_CASE("WP-07b transfer: Mun to Kerbin, planned and flown") {
    Env env;
    PlanAndFly(env, "Mun", "Kerbin");
}

TEST_CASE("WP-07b transfer: Kerbin to Eve, planned and flown") {
    Env env;
    PlanAndFly(env, "Kerbin", "Eve");
}

// Targets inclined more than a degree to the start body's orbit: TransferMath.cs:214 may answer with a second, correcting node.
TEST_CASE("WP-07b transfer: inclined targets, with KSP's correction burn") {
    Env env;
    // What KSP's search finds from an equatorial parking orbit of Kerbin: a single ejection burn misses a target that is far from the
    // parking plane on arrival, and the correction branch then has no arrival time to work with (the walk over ten patches ends on an
    // empty one), so no second node is made.
    struct Case {
        const char* to;
        bool met;
    };
    for (const Case& c : {Case{"Minmus", false}, Case{"Moho", true}, Case{"Dres", false}, Case{"Eeloo", false}, Case{"Jool", true}}) {
        const char* to = c.to;
        CAPTURE(to);
        CelestialBody* source = env.Body("Kerbin");
        CelestialBody* target = env.Body(to);
        Flight f(source, Flight::Low(*source));
        f.Plan(*target);
        const bool found = f.tool.FoundIntercept();
        const bool corrected = f.tool.Data()->correctionBurnRequired;
        f.tool.CreateManeuver();
        const size_t expected = corrected ? 2u : 1u;
        REQUIRE(f.solver->maneuverNodes.size() == expected);
        const Flown r = Fly(f.parking, f.solver->maneuverNodes, target);
        Report((std::string("Kerbin -> ") + to).c_str(), f, r);
        CHECK(found == c.met);
        CHECK(r.encounter == c.met);
        CHECK_FALSE(corrected);
    }
}

TEST_CASE("WP-07b transfer: the targets the window offers") {
    Env env;
    const auto offered = [&](const char* around) {
        CelestialBody* b = env.Body(around);
        Flight f(b, Flight::Low(*b));
        f.tool.Open();
        std::string s;
        for (const ui::ToolTarget& t : f.tool.Targets()) s += std::string(t.label.rfind("* ", 0) == 0 ? "* " : "") + t.body->name() + ";";
        return s;
    };
    CHECK(offered("Kerbin") == "* Mun;* Minmus;Moho;Eve;Duna;Dres;Jool;Eeloo;");
    CHECK(offered("Mun") == "Kerbin;Minmus;");
    CHECK(offered("Ike") == "Duna;");
    // the Sun is its own parent in KSP, so from a solar orbit every planet is listed twice
    CHECK(offered("Sun") == "* Moho;* Eve;* Kerbin;* Duna;* Dres;* Jool;* Eeloo;* Moho;* Eve;* Kerbin;* Duna;* Dres;* Jool;* Eeloo;");
}

TEST_CASE("WP-07b transfer: orbits the window refuses") {
    Env env;
    CelestialBody* kerbin = env.Body("Kerbin");
    const auto refused = [&](const Park& p, Vessel::Situations situation) {
        Flight f(kerbin, p);
        f.vessel.situation = static_cast<int>(situation);
        f.tool.Open();
        f.Frames(3);
        CHECK(f.tool.ErrorState());
        CHECK_FALSE(f.tool.CreateEnabled());
        CHECK_FALSE(f.tool.Running());
        CHECK(f.tool.Searches() == 0);
        f.tool.CreateManeuver();
        CHECK(f.solver->maneuverNodes.empty());
        return f.tool.ErrorTag();
    };
    Park low = Flight::Low(*kerbin);
    Park hyper = low;
    hyper.ecc = 1.5;
    hyper.sma = -low.sma * 2.0;
    Park eccentric = low;
    eccentric.ecc = 0.3;
    eccentric.sma = low.sma * 2.0;
    Park tilted = low;
    tilted.inc = 30.0;
    const std::string landed = refused(low, Vessel::Situations::LANDED);
    const std::string hyperbolic = refused(hyper, Vessel::Situations::ESCAPING);
    const std::string elliptic = refused(eccentric, Vessel::Situations::ORBITING);
    const std::string inclined = refused(tilted, Vessel::Situations::ORBITING);
    CHECK(landed == "#autoLOC_6002663");  // TransferTypeSimple.cs:998
    CHECK(hyperbolic == "#autoLOC_6002664");
    CHECK(elliptic == "#autoLOC_6002685");
    CHECK(inclined == "#autoLOC_6002684");
    std::printf("[WP-07b] refusals: %s | %s | %s | %s\n", landed.c_str(), hyperbolic.c_str(), elliptic.c_str(), inclined.c_str());
}

TEST_CASE("WP-07b transfer: cancel, target, vessel change and a destroyed vessel during the search") {
    Env env;
    CelestialBody* kerbin = env.Body("Kerbin");
    Flight f(kerbin, Flight::Low(*kerbin));
    f.tool.unitsPerTick = 5000;
    f.tool.Open();
    f.Frames(1);
    f.tool.SelectTarget(*env.Body("Duna"));
    f.Frames(20);
    REQUIRE(f.tool.Running());
    CHECK(f.tool.Data()->calculationState == CalculationState::calculating);
    CHECK(f.tool.ProgressPercent() > 0);
    CHECK_FALSE(f.tool.CreateEnabled());
    CHECK(f.tool.StateText().find("6002695") != std::string::npos);

    // the body the vessel orbits is not a target
    f.tool.SelectTarget(*kerbin);
    CHECK(f.tool.Data()->targetBody == env.Body("Duna"));

    f.tool.Cancel();
    CHECK_FALSE(f.tool.Running());
    CHECK(f.tool.Data()->calculationState == CalculationState::failed);
    CHECK(f.tool.HelpTag() == "#autoLOC_6002697");
    f.tool.CreateManeuver();
    CHECK(f.solver->maneuverNodes.empty());
    f.Frames(5);
    CHECK_FALSE(f.tool.Running());  // a cancelled search stays stopped

    // Recalculate starts it again; another target while it runs starts over
    f.tool.Recalculate();
    f.Frames(3);
    REQUIRE(f.tool.Running());
    const int searches = f.tool.Searches();
    f.tool.SelectTarget(*env.Body("Eve"));
    f.Frames(1);
    CHECK(f.tool.Searches() == searches + 1);
    CHECK(f.tool.Data()->targetBody == env.Body("Eve"));

    // another vessel
    Flight other(env.Body("Mun"), Flight::Low(*env.Body("Mun")));
    other.vessel.id = 8;
    f.vessel = other.vessel;
    f.Frames(1);
    CHECK(f.tool.Data()->sourceBody != kerbin);
    f.Frames(3);
    f.Run();
    CHECK(f.tool.Data()->sourceBody == env.Body("Mun"));

    // destroyed during the calculation: the vessel and its solver are gone on the next frame
    f.vessel.exists = true;
    Flight third(kerbin, Flight::Low(*kerbin));
    third.vessel.id = 9;
    f.vessel = third.vessel;
    f.Frames(3);
    f.tool.SelectTarget(*env.Body("Duna"));
    f.Frames(3);
    REQUIRE(f.tool.Running());
    f.vessel = ui::ToolVessel{};
    third.solver.reset();
    third.driver.reset();
    f.Frames(5);
    CHECK_FALSE(f.tool.Running());
    CHECK(f.tool.ErrorState());
    CHECK_FALSE(f.tool.CreateEnabled());
    f.tool.CreateManeuver();
    CHECK_FALSE(f.tool.WarpToDeparture());

    f.tool.Close();
    CHECK_FALSE(f.tool.IsOpen());
}

TEST_CASE("WP-07b transfer: maneuvers already on the flight plan are asked about") {
    Env env;
    CelestialBody* kerbin = env.Body("Kerbin");
    Flight f(kerbin, Flight::Low(*kerbin));
    f.Plan(*env.Body("Mun"));
    REQUIRE(f.tool.Data()->calculationState == CalculationState::complete);
    const double departure = f.tool.Data()->startBurnTime;
    f.solver->AddManeuverNode(departure + 100000.0);
    f.solver->UpdateFlightPlan();
    f.Frames(1);
    f.Run();
    REQUIRE(f.tool.Data()->calculationState == CalculationState::complete);
    f.tool.CreateManeuver();
    CHECK(f.tool.Question() == ui::ToolQuestion::followingManeuvers);
    CHECK(f.tool.QuestionTexts()[3].find("6002676") != std::string::npos);
    CHECK(f.solver->maneuverNodes.size() == 1);
    f.tool.Answer(ui::ToolAnswer::cancel);
    CHECK(f.solver->maneuverNodes.size() == 1);
    CHECK(f.tool.CreateEnabled());
    f.tool.CreateManeuver();
    f.tool.Answer(ui::ToolAnswer::ok);
    REQUIRE(f.solver->maneuverNodes.size() == 1);
    CHECK(f.solver->maneuverNodes[0]->UT == f.tool.Data()->startBurnTime);
}

// (d) KSP's limit is MANEUVER_TOOL_CALC_TIMEOUT = 10 s for one search; the work of a tick is bounded by units_per_tick.
TEST_CASE("WP-07b transfer: cost of a search per tick") {
    Env env;
    CelestialBody* kerbin = env.Body("Kerbin");
    Flight f(kerbin, Flight::Low(*kerbin));
    f.tool.Open();
    f.Frames(1);
    f.tool.SelectTarget(*env.Body("Duna"));
    double worst = 0.0, total = 0.0;
    int ticks = 0;
    while (f.tool.Running() || ticks == 0) {
        const auto t0 = std::chrono::steady_clock::now();
        f.tool.Update(0.02);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        worst = std::max(worst, ms);
        total += ms;
        ++ticks;
        REQUIRE(ticks < 100000);
    }
    std::printf("[WP-07b] Kerbin -> Duna: %d ticks, %.0f ms in all, mean %.2f ms, worst %.2f ms, %lld units\n", ticks, total,
                total / ticks, worst, static_cast<long long>(f.tool.LastSearchUnits()));
    CHECK(f.tool.Data()->calculationState == CalculationState::complete);
    CHECK(total < 1000.0 * static_cast<double>(GameSettings::MANEUVER_TOOL_CALC_TIMEOUT));
    CHECK(f.tool.LastSearchUnits() < static_cast<std::int64_t>(ticks) * (transfer::kUnitsPerTick + 2000));
}

// ---- the file for tools/wp07b/transfer_reference.py ---------------------------------------------------------------------------

namespace {

struct Json {
    std::FILE* f;
    static std::string Num(double v) {
        if (std::isnan(v)) return "\"nan\"";
        if (std::isinf(v)) return v > 0 ? "\"inf\"" : "\"-inf\"";
        char b[40];
        std::snprintf(b, sizeof b, "%.17g", v);
        return b;
    }
    static std::string Vec(const Vector3d& v) { return "[" + Num(v.x) + "," + Num(v.y) + "," + Num(v.z) + "]"; }
};

std::string DataRow(const transfer::Data& d) {
    return "\"startBurnTime\":" + Json::Num(d.startBurnTime) + ",\"transferTime\":" + Json::Num(d.transferTime) +
           ",\"transferdV\":" + Json::Vec(d.transferdV) + ",\"ejectionVelocity\":" + Json::Vec(d.ejectionVelocity) +
           ",\"captureVelocity\":" + Json::Vec(d.captureVelocity) + ",\"vesselSpeed\":" + Json::Num(d.vesselOriginOrbitalSpeed) +
           ",\"ejectionInclination\":" + Json::Num(d.ejectionInclination) + ",\"ejectAngle\":" + Json::Num(d.ejectAngle) +
           ",\"retrograde\":" + (d.ejectAngleRetrograde ? "true" : "false") +
           ",\"phaseAngleTarget\":" + Json::Num(d.phaseAngleTarget) + ",\"phaseAngleCurrent\":" + Json::Num(d.phaseAngleCurrent) +
           ",\"correction\":" + (d.correctionBurnRequired ? "true" : "false");
}

std::string ParkRow(const Park& p) {
    return "{\"inc\":" + Json::Num(p.inc) + ",\"ecc\":" + Json::Num(p.ecc) + ",\"sma\":" + Json::Num(p.sma) + ",\"lan\":" +
           Json::Num(p.lan) + ",\"argPe\":" + Json::Num(p.argPe) + ",\"mna\":" + Json::Num(p.mna) + ",\"epoch\":" + Json::Num(p.epoch) + "}";
}

}  // namespace

TEST_CASE("WP-07b transfer: numbers for the independent reference") {
    const char* path = std::getenv("KSPCORE_TRANSFER_DUMP");
    Env env;
    const CelestialFrame& zup = Planetarium::Zup;  // world positions of an orbit are turned by it
    std::string missed;
    for (const char* to : {"Minmus", "Dres", "Eeloo"}) {
        Flight f(env.Body("Kerbin"), Flight::Low(*env.Body("Kerbin")));
        f.Plan(*env.Body(to));
        CHECK_FALSE(f.tool.FoundIntercept());
        missed += std::string(missed.empty() ? "" : ",") + "{\"target\":\"" + to +
                  "\",\"startBurnTime\":" + Json::Num(f.tool.Data()->startBurnTime) + "}";
    }
    std::string out = "{\n\"zup\":{\"x\":" + Json::Vec(zup.X) + ",\"y\":" + Json::Vec(zup.Y) + ",\"z\":" + Json::Vec(zup.Z) + "},\n\"world\":[";
    out.insert(1, "\n\"missed\":[" + missed + "],");
    bool first = true;
    for (CelestialBody* b : env.sys->Bodies()) {
        out += std::string(first ? "" : ",") + "\n{\"name\":\"" + b->name() + "\",\"position\":" + Json::Vec(b->position) +
               ",\"x\":" + Json::Vec(b->BodyFrame.X) + ",\"y\":" + Json::Vec(b->BodyFrame.Y) + ",\"z\":" + Json::Vec(b->BodyFrame.Z) +
               ",\"safeOrbit\":" + Json::Num(b->isStar ? 0.0 : transfer::SafeOrbitRadius(*b)) + "}";
        first = false;
    }
    // every offered pair, several dates: the launch windows of the top panel
    out += "\n],\n\"windows\":[";
    first = true;
    const double dates[] = {0.0, 1.0e6, 4.7e7, 3.2e8};
    for (CelestialBody* source : env.sys->Bodies()) {
        Flight f(source, Flight::Low(*source));
        f.tool.Open();
        std::vector<CelestialBody*> targets;
        for (const ui::ToolTarget& t : f.tool.Targets()) targets.push_back(t.body);
        for (CelestialBody* target : targets) {
            if (source->isStar) continue;  // the Sun has no orbit: KSP's AlignmentTime returns -1
            for (double ut : dates) {
                double start = 0.0, end = 0.0;
                transfer::CalculateStartEndXferTimes(*source, *target, ut, 10.0, start, end);
                out += std::string(first ? "" : ",") + "\n{\"source\":\"" + source->name() + "\",\"target\":\"" + target->name() +
                       "\",\"ut\":" + Json::Num(ut) + ",\"start\":" + Json::Num(start) + ",\"end\":" + Json::Num(end) + "}";
                first = false;
            }
        }
    }
    // Lambert transfers between bodies around the same parent, from a parking orbit, at several departures and flight times
    out += "\n],\n\"lambert\":[";
    first = true;
    for (CelestialBody* source : env.sys->Bodies()) {
        if (source->isStar) continue;
        for (CelestialBody* target : env.sys->Bodies()) {
            if (target == source || target->isStar || target->referenceBody() != source->referenceBody()) continue;
            const Park park = Flight::Low(*source);
            auto parking = std::make_shared<Orbit>(park.inc, park.ecc, park.sma, park.lan, park.argPe, park.mna, park.epoch, source);
            const double hohmann = transfer::HohmannTimeOfFlight(*BodyOrbit(source), *BodyOrbit(target));
            for (double ut : dates) {
                for (double scale : {0.6, 1.0, 1.7}) {
                    transfer::Data d;
                    d.hasVessel = true;
                    d.startingOrbit = parking;
                    d.SetSourceBody(source);
                    d.SetTargetBody(target);
                    d.transferTime = hohmann * scale;
                    const double dv = transfer::TransferDV(d, ut);
                    std::string row = "\n{\"source\":\"" + source->name() + "\",\"target\":\"" + target->name() + "\",\"park\":" +
                                      ParkRow(park) + ",\"ut\":" + Json::Num(ut) + ",\"flight\":" + Json::Num(d.transferTime) +
                                      ",\"dv\":" + Json::Num(dv) + "," + DataRow(d);
                    const double fin = transfer::FinalizeLambert(d, ut, *parking, *BodyOrbit(target));
                    row += ",\"final\":{\"result\":" + Json::Num(fin) + "," + DataRow(d) + "}}";
                    out += std::string(first ? "" : ",") + row;
                    first = false;
                }
            }
        }
    }
    // whole searches, from the tool
    out += "\n],\n\"search\":[";
    first = true;
    const char* searches[][2] = {{"Kerbin", "Duna"}, {"Kerbin", "Eve"}, {"Laythe", "Tylo"}, {"Kerbin", "Mun"},
                                 {"Kerbin", "Minmus"}, {"Mun", "Kerbin"}, {"Ike", "Duna"}};
    for (const auto& s : searches) {
        CelestialBody* source = env.Body(s[0]);
        CelestialBody* target = env.Body(s[1]);
        const Park park = Flight::Low(*source);
        Flight f(source, park);
        f.Plan(*target);
        REQUIRE(f.tool.Data()->calculationState == CalculationState::complete);
        const transfer::Data& d = *f.tool.Data();
        f.tool.CreateManeuver();
        const double flownPe = Fly(f.parking, f.solver->maneuverNodes, target).periapsis;
        out += std::string(first ? "" : ",") + "\n{\"source\":\"" + source->name() + "\",\"target\":\"" + target->name() +
               "\",\"park\":" + ParkRow(park) + ",\"ut\":0,\"found\":" + (f.tool.FoundIntercept() ? "true" : "false") + "," + DataRow(d) +
               ",\"transferPe\":" + Json::Num(d.transferPe) + ",\"flownPe\":" + Json::Num(flownPe) + ",\"arrivalTime\":" + Json::Num(d.arrivalTime) +
               ",\"low\":" + Json::Num(f.tool.LowCircularizationDv()) + ",\"high\":" + Json::Num(f.tool.HighCircularizationDv()) + "}";
        first = false;
    }
    out += "\n]\n}\n";
    if (path == nullptr) return;
    std::FILE* f = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
}
