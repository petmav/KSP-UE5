// WP-UE-04: the flight HUD and map view-models (include/ksp/ui/flight_hud.hpp) against the independent Python reference
// tools/wpue04/hud_reference.py -> tests/data/wpue04_reference.json (inputs built from in-game captures, see that file), at 0 ULP:
//   * NavBall: navball rotation, attitude / offset gymbals, the 8 marker vectors (active, localPosition, opacity), the heading text;
//     the maneuver marker of NavBallBurnVector (vector, off-ball arrow position and rotation, dV readout); SpeedDisplay texts;
//   * Tumbler / uGUITumblerObject drums driven through AltitudeTumbler's ASL / AGL switch; VerticalSpeedGauge's sink-rate LED;
//   * OrbitRendererBase: sample anomalies, hyperbola range, captions, icon flags; every orbit sample, node position and scaled
//     point equal to the Orbit evaluation they come from (bit for bit);
//   * Unity's native Euler / AngleAxis / Inverse / LookRotation / eulerAngles in core against the in-game C3 capture (the same
//     row outcomes as the Python reference's own natives);
//   * the live path: the game host flies PhysProf-M2 and UpdateFlightHud reads FlightGlobals each frame.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "nlohmann/json.hpp"
#include "test_hygiene.hpp"
#include "test_scratch.hpp"

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/celestial_system.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/ui/hud_host.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_c.h"

using json = nlohmann::json;
using namespace ksp;
using namespace ksp::KSP::UI::Screens::Flight;
using ksp::KSP::UI::Screens::Tumbler;

namespace {

const std::string kData = std::string(KSPCORE_TEST_DATA_DIR) + "/";

const json& Reference() {
    static const json ref = [] {
        std::ifstream f(kData + "wpue04_reference.json", std::ios::binary);
        REQUIRE(f.good());
        return json::parse(f);
    }();
    return ref;
}

float F(const json& h) {
    const uint32_t u = static_cast<uint32_t>(std::stoul(h.get<std::string>(), nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
double D(const json& h) {
    const uint64_t u = std::stoull(h.get<std::string>(), nullptr, 16);
    double d;
    std::memcpy(&d, &u, 8);
    return d;
}
std::string Hf(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    char b[16];
    std::snprintf(b, sizeof b, "%08x", u);
    return b;
}
std::string Hd(double d) {
    uint64_t u;
    std::memcpy(&u, &d, 8);
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(u));
    return b;
}
Vector3f V3f(const json& a) { return {F(a[0]), F(a[1]), F(a[2])}; }
Vector3d V3d(const json& a) { return {D(a[0]), D(a[1]), D(a[2])}; }
Quaternionf Q(const json& a) { return {F(a[0]), F(a[1]), F(a[2]), F(a[3])}; }
json JV(const Vector3f& v) { return json::array({Hf(v.x), Hf(v.y), Hf(v.z)}); }
json JQ(const Quaternionf& q) { return json::array({Hf(q.x), Hf(q.y), Hf(q.z), Hf(q.w)}); }

// compares one published object with the reference row; counts compared leaves, records the first difference
struct Cmp {
    size_t values = 0, mismatches = 0;
    std::string first;
    // leaves that go through a runtime maths function the Python reference cannot call bit-exactly on Linux (Unity's native sinf /
    // cosf of ucrtbase inside Quaternion.Euler, the VS2013 CRT's Math.Acos): compared within a bound when the reference ran on the
    // host libm (reference "libm" == "host"), exactly when it ran with the CRTs (Windows, ctypes)
    size_t tolValues = 0, tolExact = 0;
    double tolMaxAbs = 0.0;
    int64_t tolMaxUlp = 0;
    void EqQuatTol(const json& got, const json& want, const std::string& where) {  // a unit quaternion's components: absolute bound 2^-22
        for (size_t i = 0; i < 4; ++i) {
            ++tolValues;
            const double d = std::fabs(static_cast<double>(F(got[i])) - static_cast<double>(F(want[i])));
            if (got[i] == want[i]) ++tolExact;
            tolMaxAbs = std::max(tolMaxAbs, d);
            if (d > (Exact() ? 0.0 : 2.384185791015625e-07)) Fail(where + "[" + std::to_string(i) + "]", got[i], want[i]);
        }
    }
    void EqDoubleTol(const json& got, const json& want, const std::string& where, double scale) {  // doubles: 4 ULP of `scale`
        ++tolValues;
        const double g = D(got), w = D(want);
        if (got == want) ++tolExact;
        const double ulp = std::nextafter(std::fabs(scale), INFINITY) - std::fabs(scale);
        const int64_t u = static_cast<int64_t>(std::ceil(std::fabs(g - w) / ulp));
        tolMaxUlp = std::max(tolMaxUlp, u);
        if (u > (Exact() ? 0 : 4)) Fail(where, got, want);
    }
    static bool Exact() { return Reference()["libm"].get<std::string>() != "host"; }
    void Fail(const std::string& where, const json& got, const json& want) {
        if (mismatches++ < 40) first += where + ": got " + got.dump() + ", want " + want.dump() + "\n";
    }
    void Eq(const json& got, const json& want, const std::string& where) {
        if (want.is_object()) {
            for (auto it = want.begin(); it != want.end(); ++it) Eq(got.contains(it.key()) ? got[it.key()] : json(), it.value(), where + "." + it.key());
            return;
        }
        if (want.is_array() && got.is_array() && got.size() == want.size()) {
            for (size_t i = 0; i < want.size(); ++i) Eq(got[i], want[i], where + "[" + std::to_string(i) + "]");
            return;
        }
        ++values;
        if (got != want) {
            Fail(where, got, want);
        }
    }
};

json MarkerJson(const NavBallMarker& m) { return {{"active", m.active}, {"pos", JV(m.localPosition)}, {"opacity", Hf(m.opacity)}}; }

NavBallInput ReadInput(const json& j) {
    NavBallInput in;
    in.ready = j["ready"].get<bool>();
    in.targetRotation = Q(j["targetRotation"]);
    in.targetPosition = V3f(j["targetPosition"]);
    in.bodyPosition = V3d(j["bodyPosition"]);
    in.bodyUp = V3f(j["bodyUp"]);
    in.bodyRadius = D(j["bodyRadius"]);
    in.isEVA = j["isEVA"].get<bool>();
    in.mapIsEnabled = j["mapIsEnabled"].get<bool>();
    in.hasFlightCamera = j["hasFlightCamera"].get<bool>();
    in.cameraReferenceFrame = Q(j["cameraReferenceFrame"]);
    in.camHdg = F(j["camHdg"]);
    in.camPitch = F(j["camPitch"]);
    in.speedMode = static_cast<FlightGlobals_SpeedDisplayModes>(j["speedMode"].get<int>());
    in.obtVelocity = V3d(j["obtVelocity"]);
    in.srfVelocity = V3d(j["srfVelocity"]);
    in.tgtVelocity = V3d(j["tgtVelocity"]);
    in.landedOrSplashed = j["landedOrSplashed"].get<bool>();
    in.heightFromTerrain = F(j["heightFromTerrain"]);
    in.hasOrbit = j["hasOrbit"].get<bool>();
    in.CoM = V3f(j["CoM"]);
    in.orbitVel = V3d(j["orbitVel"]);
    in.mainBodyPosition = V3d(j["mainBodyPosition"]);
    in.hasVesselTargetTransform = j["hasVesselTargetTransform"].get<bool>();
    in.vesselTargetDirection = V3f(j["vesselTargetDirection"]);
    in.prelaunch = j["prelaunch"].get<bool>();
    in.ctrlPitch = F(j["ctrlPitch"]);
    in.ctrlYaw = F(j["ctrlYaw"]);
    in.ctrlRoll = F(j["ctrlRoll"]);
    return in;
}

const char* kAlign[] = {"MidlineLeft", "Midline", "MidlineRight"};

}  // namespace

TEST_CASE("WP-UE-04 natives: core's Unity Quaternion natives against the in-game C3 capture, same row outcomes as the Python reference") {
    std::ifstream f(std::string(KSPCORE_HARNESS_DIR) + "/captures/out/math_shim_native.json", std::ios::binary);
    REQUIRE(f.good());
    const json cap = json::parse(f);
    const json& t = cap["tables"][0];
    std::vector<std::string> cols;
    for (const auto& c : t["columns"]) cols.push_back(c["name"].get<std::string>());
    auto col = [&](const std::string& n) { return static_cast<size_t>(std::find(cols.begin(), cols.end(), n) - cols.begin()); };
    std::map<std::string, std::pair<int, int>> res;
    for (const auto& row : t["rows"]) {
        const std::string fn = row[col("fn")].get<std::string>();
        auto a = [&](int i) { return F(row[col("a" + std::to_string(i) + "_hex")]); };
        std::vector<float> got;
        if (fn == "Quaternion.Euler") {
            const Quaternionf q = UnityNative::Euler({a(0), a(1), a(2)});
            got = {q.x, q.y, q.z, q.w};
        } else if (fn == "Quaternion.LookRotation(fwd,up)") {
            const Quaternionf q = UnityNative::LookRotation({a(0), a(1), a(2)}, {a(3), a(4), a(5)});
            got = {q.x, q.y, q.z, q.w};
        } else if (fn == "Quaternion.LookRotation(fwd)") {
            const Quaternionf q = UnityNative::LookRotation({a(0), a(1), a(2)}, Vector3f::up());
            got = {q.x, q.y, q.z, q.w};
        } else if (fn == "Quaternion.eulerAngles" || fn == "Quaternion.Euler.eulerAngles") {
            const Vector3f e = UnityNative::EulerAngles({a(0), a(1), a(2), a(3)});
            got = {e.x, e.y, e.z};
        } else if (fn == "Quaternion.Inverse") {
            const Quaternionf q = UnityNative::Inverse({a(0), a(1), a(2), a(3)});
            got = {q.x, q.y, q.z, q.w};
        } else if (fn == "Quaternion.AngleAxis") {
            const Quaternionf q = UnityNative::AngleAxis(a(0), {a(1), a(2), a(3)});
            got = {q.x, q.y, q.z, q.w};
        } else {
            continue;
        }
        bool ok = true;
        for (size_t i = 0; i < got.size(); ++i) {
            std::string w = row[col("r" + std::to_string(i) + "_hex")].get<std::string>();
            for (char& ch : w) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (Hf(got[i]) != w) ok = false;
        }
        auto& r = res[fn];
        r.first++;
        r.second += ok ? 0 : 1;
    }
    const json& py = Reference()["natives_vs_c3"];
    for (auto it = py.begin(); it != py.end(); ++it) {
        INFO(it.key());
        REQUIRE(res.count(it.key()) == 1);
        CHECK(res[it.key()].first == it.value()[0].get<int>());
        CHECK(res[it.key()].second == it.value()[1].get<int>());
        MESSAGE(it.key() << ": " << res[it.key()].first << " rows, " << res[it.key()].second << " differ from the game");
    }
    // the functions the navball depends on with non-degenerate arguments are exact
    CHECK(res["Quaternion.Euler"].second == 0);
    CHECK(res["Quaternion.AngleAxis"].second == 0);
    CHECK(res["Quaternion.Inverse"].second == 0);
}

TEST_CASE("WP-UE-04 navball, maneuver marker and speed display against the Python reference (0 ULP)") {
    kspcore_tests::LocalizerScope loc;
    Cmp cmp;
    size_t states = 0;
    for (const auto& run : Reference()["navball"]) {
        NavBall nb;
        NavBallBurnVector bv;
        SpeedDisplay sd;
        sd.Awake();
        int lastMode = -1;
        size_t idx = 0;
        for (const auto& st : run["states"]) {
            const json& ij = st["in"];
            const NavBallInput in = ReadInput(ij);
            nb.Update(in);
            NavBallBurnVectorInput bi;
            bi.ready = in.ready;
            bi.hasManeuverNode = ij["hasManeuverNode"].get<bool>();
            bi.navBallExpanded = ij["navBallExpanded"].get<bool>();
            bi.burnVector = V3d(ij["burnVector"]);
            bv.LateUpdate(bi, nb);
            if (lastMode != static_cast<int>(in.speedMode)) {
                sd.OnSetSpeedMode(in.speedMode);
                lastMode = static_cast<int>(in.speedMode);
            }
            sd.LateUpdate(true, D(ij["displaySpeed"]));
            json got = {{"rotation", JQ(nb.navBallRotation)},
                        {"attitude", JQ(nb.attitudeGymbal)},
                        {"offset", JQ(nb.offsetGymbal)},
                        {"heading", nb.headingText},
                        {"prograde", MarkerJson(nb.progradeVector)},
                        {"retrograde", MarkerJson(nb.retrogradeVector)},
                        {"normal", MarkerJson(nb.normalVector)},
                        {"antiNormal", MarkerJson(nb.antiNormalVector)},
                        {"radialIn", MarkerJson(nb.radialInVector)},
                        {"radialOut", MarkerJson(nb.radialOutVector)},
                        {"progradeWaypoint", MarkerJson(nb.progradeWaypoint)},
                        {"retrogradeWaypoint", MarkerJson(nb.retrogradeWaypoint)},
                        {"burn",
                         {{"gauge", bv.gaugeActive},
                          {"vec", {{"active", bv.vectorProgr.active}, {"pos", JV(bv.vectorProgr.localPosition)}}},
                          {"arrowActive", bv.indicationArrowActive},
                          {"arrowPos", JV(bv.indicationArrowLocalPosition)},
                          {"arrowRot", JQ(bv.indicationArrowLocalRotation)},
                          {"dv", Hd(bv.dVremaining)},
                          {"readout", bv.readoutText}}},
                        {"speedTitle", sd.textTitle},
                        {"speedAlign", kAlign[static_cast<int>(sd.titleAlignment)]},
                        {"speedText", sd.textSpeed}};
            const std::string where = run["run"].get<std::string>() + "#" + std::to_string(idx);
            json want = st["out"];
            cmp.EqQuatTol(got["burn"]["arrowRot"], want["burn"]["arrowRot"], where + ".burn.arrowRot");  // Quaternion.Euler: sinf / cosf
            got["burn"].erase("arrowRot");
            want["burn"].erase("arrowRot");
            cmp.Eq(got, want, where);
            ++idx;
            ++states;
        }
    }
    MESSAGE("navball states " << states << ", values compared " << cmp.values << ", mismatches " << cmp.mismatches << "; arrow rotation components "
                               << cmp.tolValues << " (" << cmp.tolExact << " bit-exact, max abs difference " << cmp.tolMaxAbs << ", libm " << Reference()["libm"].get<std::string>() << ")");
    INFO(cmp.first);
    CHECK(states == 513);
    CHECK(cmp.mismatches == 0);
}

TEST_CASE("WP-UE-04 altimeter drums (Tumbler, uGUITumblerObject, AltitudeTumbler) and the vertical speed gauge against the Python reference") {
    Cmp cmp;
    size_t steps = 0;
    for (const auto& run : Reference()["tumblers"]) {
        Tumbler t(run["digits"].get<int>(), run["unit"].get<bool>());
        AltitudeTumbler at;
        AltimeterDisplayState vesselMode = AltimeterDisplayState::DEFAULT;
        at.vesselState = &vesselMode;
        at.Start(vesselMode);
        CHECK(vesselMode == AltimeterDisplayState::ASL);  // SetModeTumbler: DEFAULT shows as ASL and is written back
        size_t idx = 0;
        for (const auto& st : run["steps"]) {
            double value;
            if (st.contains("mode")) {
                const bool agl = st["mode"].get<std::string>() == "AGL";
                if (agl != (at.aglMode == AltimeterDisplayState::AGL)) at.ChangeAltimeterMode();
                const auto v = at.TumblerValue(true, D(st["agl"]), D(st["asl"]));
                REQUIRE(v.has_value());
                value = *v;
                cmp.Eq(Hd(value), st["fed"], "fed#" + std::to_string(idx));
            } else {
                value = D(st["fed"]);
            }
            t.LateUpdate(F(st["dt"]));
            t.SetValue(value);
            json digits = json::array();
            for (const auto& d : t.tumblers) digits.push_back({Hd(d.tgtRot), Hd(d.currRot), Hd(d.N), JQ(d.localRotation)});
            json got = {{"digits", digits}, {"value", Hd(t.Value())}, {"negative", t.negative}};
            if (t.unitTumbler)
                got["unit"] = {Hd(t.unitTumbler->tgtRot), Hd(t.unitTumbler->currRot), Hd(t.unitTumbler->N), t.unitTumbler->labelIndex,
                               Hd(t.unitTumbler->labelOffset)};
            const std::string where = std::to_string(run["digits"].get<int>()) + "#" + std::to_string(idx);
            json want = st["out"];
            for (size_t i = 0; i < want["digits"].size(); ++i) {  // the drum rotation Quaternion.Euler(-currRot, 0, 0): sinf / cosf
                cmp.EqQuatTol(got["digits"][i][3], want["digits"][i][3], where + ".digits[" + std::to_string(i) + "].rot");
                got["digits"][i].erase(3);
                want["digits"][i].erase(3);
            }
            cmp.Eq(got, want, where);
            ++idx;
            ++steps;
        }
        if (run["steps"][0].contains("mode")) CHECK(at.aslSelected + at.aglSelected > 0);
    }
    VerticalSpeedGauge g;
    size_t vs = 0;
    for (const auto& st : Reference()["vspeed"]) {
        g.LateUpdate(true, D(st[0]));
        cmp.Eq(json::array({Hd(g.gaugeValue), g.sinkRateLEDOn}), st, "vspeed#" + std::to_string(vs++));
    }
    MESSAGE("tumbler steps " << steps << ", vertical speed steps " << vs << ", values compared " << cmp.values << ", mismatches " << cmp.mismatches
                              << "; drum rotation components " << cmp.tolValues << " (" << cmp.tolExact << " bit-exact, max abs difference " << cmp.tolMaxAbs << ")");
    INFO(cmp.first);
    CHECK(cmp.mismatches == 0);
}

namespace {

struct MapEnv {
    PhysicsGlobals pg;
    Planetarium planetarium;
    std::unique_ptr<CelestialSystem> sys;
    MapEnv() {
        pg.physicsDatabaseFilename = std::string(KSPCORE_HARNESS_DIR) + "/inputs/Physics.cfg";
        pg.Awake("");
        REQUIRE(pg.LoadDatabase());
        planetarium.Awake();
        sys = CelestialSystem::Spawn(KerbolSystemPrefab(), planetarium);
        pg.CalculateValues(sys->Bodies(), planetarium.Sun);
    }
    ~MapEnv() { sys.reset(); }
};

bool SameV(const Vector3d& a, const Vector3d& b) { return std::memcmp(&a.x, &b.x, 8) == 0 && std::memcmp(&a.y, &b.y, 8) == 0 && std::memcmp(&a.z, &b.z, 8) == 0; }
bool SameF(const Vector3f& a, const Vector3f& b) { return Hf(a.x) == Hf(b.x) && Hf(a.y) == Hf(b.y) && Hf(a.z) == Hf(b.z); }

}  // namespace

TEST_CASE("WP-UE-04 map view: OrbitRendererBase samples equal the Orbit evaluations; captions, anomalies, flags against the Python reference") {
    kspcore_tests::LocalizerScope loc;
    MapEnv env;
    Cmp cmp;
    size_t cases = 0, samples = 0, sampleMismatches = 0;
    std::string firstSample;
    ui::NodeCaptions captions;  // one object over all cases: a text it wrongly kept would differ from the reference
    for (const auto& c : Reference()["map"]) {
        CelestialBody* body = env.sys->GetBodyByName(c["body"].get<std::string>());
        REQUIRE(body != nullptr);
        Orbit o(D(c["inc"]), D(c["e"]), D(c["sma"]), D(c["LAN"]), D(c["argPe"]), D(c["mEp"]), D(c["epoch"]), body);
        o.vel = V3d(c["vel"]);
        o.altitude = D(c["altitude"]);
        OrbitRendererBase r;
        r.totalOffset = Vector3d(12.5, -3.25, 1000.0);  // ScaledSpace.totalOffset: any value (the conversion is checked exactly below)
        r.UpdateSpline(o);
        const std::string where = c["id"].get<std::string>() + "@" + std::to_string(c["frame"].get<int>());
        json got = {{"ap", OrbitRendererBase::apNodeCaption(o)},
                    {"pe", OrbitRendererBase::peNodeCaption(o)},
                    {"an", OrbitRendererBase::ascNodeCaption(o)},
                    {"dn", OrbitRendererBase::descNodeCaption(o)},
                    {"line1", OrbitRendererBase::vesselCaptionLine1(o)},
                    {"line2", OrbitRendererBase::vesselCaptionLine2(o)},
                    {"apIcon", OrbitRendererBase::apIconVisible(o, true, true, 3)},
                    {"peIcon", OrbitRendererBase::peIconVisible(o, *body, true, true, 3)},
                    {"isf", Hf(r.InverseScaleFactor())},
                    {"drawEnd", r.drawEnd}};
        const bool hyperbolic = c.contains("st");
        if (hyperbolic) {  // st = -Math.Acos(-1 / e): the CRT's acos
            cmp.EqDoubleTol(Hd(r.st), c["st"], where + ".st", r.st);
            cmp.EqDoubleTol(Hd(r.end), c["end"], where + ".end", r.end);
            cmp.EqDoubleTol(Hd(r.itv), c["itv"], where + ".itv", r.itv);
        }
        for (int again = 0; again < 2; ++again) {
            captions.Update(o);
            CHECK(json({captions.ap, captions.pe, captions.an, captions.dn}) == json({c["ap"], c["pe"], c["an"], c["dn"]}));
        }
        json want = c;
        for (const char* k : {"id", "frame", "body", "inc", "e", "sma", "LAN", "argPe", "mEp", "epoch", "vel", "altitude", "Ei", "st", "end", "itv"}) want.erase(k);
        cmp.Eq(got, want, where);
        for (const auto& e : c["Ei"]) {
            const json g = Hd(r.sampleE[static_cast<size_t>(e[0].get<int>())]);
            if (hyperbolic) cmp.EqDoubleTol(g, e[1], where + ".E" + e[0].dump(), r.st);  // st + itv * i: the error scale is |st|
            else cmp.Eq(g, e[1], where + ".E" + e[0].dump());
        }
        // every sample is the Orbit evaluation at its anomaly; every scaled point the ScaledSpace conversion of it
        const double b = o.semiMinorAxis();
        const double isf = static_cast<double>(r.InverseScaleFactor());
        for (size_t i = 0; i < r.orbitPoints.size(); ++i) {
            ++samples;
            const Vector3d want_ = o.getPositionFromEccAnomalyWithSemiMinorAxis(r.sampleE[i], b);
            const bool ok = SameV(r.orbitPoints[i], want_) && SameF(r.points3[i], (want_ * isf - r.totalOffset).ToVector3f());
            if (!ok && sampleMismatches++ == 0) firstSample = where + " sample " + std::to_string(i);
        }
        if (o.eccentricity < 1.0) CHECK(SameF(r.points3.back(), r.points3.front()));
        CHECK(SameV(r.apNodePosition(o), r.LocalToScaledSpace(o.getPositionAtT(o.period * 0.5))));
        CHECK(SameV(r.ascNodePosition(o), r.LocalToScaledSpace(o.getPositionFromTrueAnomaly((360.0 - o.argumentOfPeriapsis) * 0.01745329238474369))));
        const Vector3d pe = r.peNodePosition(o, *body);
        CHECK(std::isfinite(pe.x));
        ++cases;
    }
    MESSAGE("map cases " << cases << ", samples " << samples << " (" << sampleMismatches << " differ), values compared " << cmp.values
                         << ", mismatches " << cmp.mismatches << "; hyperbola range values " << cmp.tolValues << " (" << cmp.tolExact
                         << " bit-exact, max " << cmp.tolMaxUlp << " ULP of the range end)");
    INFO(firstSample);
    INFO(cmp.first);
    CHECK(cases == 116);
    CHECK(sampleMismatches == 0);
    CHECK(cmp.mismatches == 0);
}

TEST_CASE("WP-UE-04 live HUD: the game host flies PhysProf-M2 and UpdateFlightHud reads it every frame") {
    namespace fs = std::filesystem;
    if (!fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad")) return;
    const fs::path saves = kspcore_tests::ProcessScratch() / "wpue04" / "saves";
    fs::create_directories(saves);
    const std::string gameRoot = ksp::testing::GameRoot(), dataDir = KSPCORE_DATA_DIR, reduced = KSPCORE_TEST_DATA_DIR,
                      savesDir = saves.generic_string();
    const std::string craft = std::string(KSPCORE_PROJECT_ROOT) + "/analysis/physics/craft/PhysProf-M2.craft";
    kspcore_game_config cfg{};
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  // repeatable ids (WP-FIX-11)
    cfg.game_root = gameRoot.c_str();
    cfg.data_dir = dataDir.c_str();
    cfg.reduced_model_dir = reduced.c_str();
    cfg.saves_dir = savesDir.c_str();
    REQUIRE(kspcore_game_init(&cfg) == 1);
    REQUIRE(kspcore_game_load_database(nullptr, nullptr) == 1);
    {
        ksp::host::GameHost host;
        REQUIRE(host.NewGame(KSPCORE_MODE_SANDBOX, "wpue04_hud"));
        REQUIRE(host.LaunchCraft(craft, "LaunchPad"));
        REQUIRE(host.Frame(0.02));
        REQUIRE(host.SceneLoaded(KSPCORE_SCENE_FLIGHT));
        ksp::ui::FlightHudView view;
        int32_t down[3] = {122, 116, 32}, held[1] = {122};  // Z, T, Space (KeyCode)
        std::string padHeading;
        size_t samplesChecked = 0;
        for (int k = 0; k < 400; ++k) {
            kspcore_input_frame in{};
            in.struct_size = sizeof in;
            in.screen_width = 1280;
            in.screen_height = 720;
            in.has_focus = 1;
            in.real_time_since_startup = static_cast<float>(k) * 0.02f;
            if (k == 60) {
                in.keys_down = down;
                in.keys_down_count = 3;
                in.keys_held = held;
                in.keys_held_count = 1;
            }
            host.SetInput(in);
            REQUIRE(host.Frame(0.02));
            ksp::ui::UpdateFlightHud(view, 0.02f);
            Vessel* v = FlightGlobals::ActiveVessel;
            REQUIRE(v != nullptr);
            if (k == 50) padHeading = view.navBall.headingText;
            // SpeedDisplay: GetDisplaySpeed rounded to 0.1 with the "0.0" format and the units
            const double sp = dotnet::Math::Round(FlightGlobals::GetDisplaySpeed(), 1, dotnet::MidpointRounding::ToEven);
            CHECK(view.speedDisplay.textSpeed == career::LocalizeNumber(sp, "0.0") + "m/s");
            REQUIRE(view.altitudeValue.has_value());
            CHECK(*view.altitudeValue == v->altitude);  // ASL by default
            // the map samples of the active vessel's orbit are the Orbit evaluations at the sampled anomalies, bit for bit
            if (k % 50 == 0) {
                const Orbit& o = v->orbit();
                const double b = o.semiMinorAxis();
                for (size_t i = 0; i < view.activeOrbit.orbitPoints.size(); ++i, ++samplesChecked)
                    REQUIRE(SameV(view.activeOrbit.orbitPoints[i], o.getPositionFromEccAnomalyWithSemiMinorAxis(view.activeOrbit.sampleE[i], b)));
            }
        }
        Vessel* v = FlightGlobals::ActiveVessel;
        MESSAGE("pad heading " << padHeading << ", after 400 frames: " << view.speedDisplay.textTitle << " " << view.speedDisplay.textSpeed << ", altitude "
                               << v->altitude << " m, heading " << view.navBall.headingText << ", prograde active " << view.navBall.progradeVector.active
                               << ", map samples checked " << samplesChecked);
        // the heading text is Quaternion.Inverse(relativeGymbal).eulerAngles.y as "000": near +-90 degrees of pitch (a rocket on the pad) the
        // y / z split of core's eulerAngles is UNVERIFIED against Unity (core/STATUS.md "WP-UE-04"), so only the wiring is checked here
        CHECK(view.navBall.headingText ==
              career::LocalizeNumber(UnityNative::EulerAngles(UnityNative::Inverse(view.navBall.relativeGymbal)).y, "000") + "\xC2\xB0");
        CHECK(v->altitude > 200.0);
        CHECK(view.navBall.progradeVector.active);  // climbing: the prograde marker is on the visible half of the ball
        CHECK(samplesChecked == 8u * 180u);
    }
    kspcore_game_shutdown();
}
