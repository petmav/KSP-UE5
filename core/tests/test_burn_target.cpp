// WP-UE-04c: the burn read-outs (ksp/ui/burn_vector.hpp), the target markers and patch selection (ksp/ui/orbit_targeter.hpp) and
// the map filter / line opacity (ksp/ui/map_view_filter.hpp) against the independent Python reference
// tools/wpue04/burn_target_reference.py -> tests/data/wpue04c_reference.json (scripted inputs, see that file), at 0 ULP.
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"
#include "test_hygiene.hpp"

#include "ksp/input/game_settings.hpp"
#include "ksp/ui/burn_vector.hpp"
#include "ksp/ui/map_view_filter.hpp"
#include "ksp/ui/orbit_targeter.hpp"

using json = nlohmann::json;
using ksp::Vector3d;
using namespace ksp::ui;

namespace {

const json& Reference() {
    static const json ref = [] {
        std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue04c_reference.json", std::ios::binary);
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
Vector3d V(const json& h) { return Vector3d(D(h[0]), D(h[1]), D(h[2])); }

struct Counter {
    long long compared = 0, mismatches = 0;
    std::string first;
    template <class T>
    void Bits(T got, T want, const char* what) {
        ++compared;
        if (std::memcmp(&got, &want, sizeof(T)) != 0) Fail(what);
    }
    template <class T>
    void Eq(const T& got, const T& want, const char* what) {
        ++compared;
        if (!(got == want)) Fail(what);
    }
    void Vec(const Vector3d& got, const json& want, const char* what) {
        const Vector3d w = V(want);
        Bits(got.x, w.x, what);
        Bits(got.y, w.y, what);
        Bits(got.z, w.z, what);
    }
    void Fail(const char* what) {
        if (mismatches++ == 0) first = what;
    }
};

// the closed forms of the reference's class Patch
class ScriptedPatch final : public TargetPatch {
public:
    const json& p;
    explicit ScriptedPatch(const json& j) : p(j) {}
    int ReferenceBodyId() const override { return p.at("bodyId").get<int>(); }
    Vector3d BodyPosition() const override { return V(p.at("body")); }
    double StartUT() const override { return D(p.at("startUT")); }
    double ClosestTgtApprUT() const override { return D(p.at("closestUT")); }
    Vector3d OrbitNormal() const override { return V(p.at("normal")); }
    double TrueAnomalyOfZupVector(const Vector3d& v) const override { return Vector3d::Dot(v, V(p.at("taAxis"))); }
    bool TAWithinBounds(double tA) const override { return D(p.at("lo")) <= tA && tA <= D(p.at("hi")); }
    double DTForTrueAnomaly(double tA) const override { return tA * D(p.at("dtPerRad")); }
    double RadiusAtTrueAnomaly(double tA) const override { return D(p.at("radius")) + tA * D(p.at("radiusPerRad")); }
    double TrueAnomalyAtUT(double ut) const override { return ut * D(p.at("taRate")); }
    Vector3d RelativePositionAtUT(double ut) const override { return V(p.at("r0")) + V(p.at("v0")) * ut; }
    Vector3d OrbitalVelocityAtUT(double ut) const override { return V(p.at("v0")) + V(p.at("a0")) * ut; }
    Vector3d PositionAtUT(double ut) const override { return BodyPosition() + RelativePositionAtUT(ut); }
    bool PeApIntersects(const TargetPatch&, double) const override { return p.at("peap").get<bool>(); }
    int FindClosestPoints(const TargetPatch&, double& ffp, double& ffs, double& sfp, double& sfs) const override {
        ffp = D(p.at("ffp"));
        ffs = D(p.at("ffs"));
        sfp = D(p.at("sfp"));
        sfs = D(p.at("sfs"));
        return p.at("count").get<int>();
    }
};

class ScriptedRender final : public TargetRender {
public:
    const json& r;
    explicit ScriptedRender(const json& j) : r(j) {}
    Vector3d LocalPointFromTA(double tA, double ut) const override { return V(r.at("p")) + V(r.at("a")) * tA + V(r.at("b")) * ut; }
    Vector3d RefBodyPosition() const override { return V(r.at("cb")); }
};

struct KerbinTime {
    bool old = ksp::GameSettings::KERBIN_TIME;
    KerbinTime() { ksp::GameSettings::KERBIN_TIME = true; }
    ~KerbinTime() { ksp::GameSettings::KERBIN_TIME = old; }
};

}  // namespace

TEST_CASE("WP-UE-04c maneuver burn read-outs against the Python reference (0 ULP)") {
    kspcore_tests::LocalizerScope loc;
    const KerbinTime time;
    Counter c;
    long long frames = 0;
    for (const json& run : Reference().at("burn")) {
        std::vector<BurnStage> stages;
        for (const json& s : run.at("stages"))
            stages.push_back({s.at("stage").get<int>(), F(s.at("dvVac")), F(s.at("dvAsl")), F(s.at("dvActual")), D(s.at("burnTime"))});
        float percentage = F(run.at("percentage"));
        BurnReadouts burn;
        burn.Awake(percentage);
        for (const json& frame : run.at("frames")) {
            ++frames;
            const json& i = frame.at("in");
            const json& want = frame.at("out");
            if (!i.at("press").is_null()) i.at("press").get<bool>() ? burn.PercentPlus(percentage) : burn.PercentMinus(percentage);
            BurnInput in;
            in.ready = true;  // FlightGlobals.ready (the script's "ready" is VesselDeltaV.IsReady)
            in.hasNode = i.at("hasNode").get<bool>();
            in.navBallExpanded = i.at("expanded").get<bool>();
            in.burnVector = V(i.at("burnVector"));
            in.nodeDeltaV = D(i.at("nodeDeltaV"));
            in.nodeUT = D(i.at("nodeUT"));
            in.now = D(i.at("now"));
            in.hasSecondNode = i.at("hasSecond").get<bool>();
            in.secondNodeUT = D(i.at("secondUT"));
            in.hasDeltaV = i.at("hasDeltaV").get<bool>();
            in.deltaVReady = i.at("ready").get<bool>();
            in.simulationRunning = i.at("running").get<bool>();
            in.totalDvActual = D(i.at("totalActual"));
            in.totalDvAsl = D(i.at("totalAsl"));
            in.totalDvVac = D(i.at("totalVac"));
            in.lowestStageWithDeltaV = i.at("lowest").get<int>();
            in.stages = stages;
            std::vector<std::pair<std::pair<size_t, bool>, float>> calls;
            in.timeRequired = [&](size_t index, bool active, float dv) {
                calls.push_back({{index, active}, dv});
                return static_cast<double>(dv) / (stages[index].stage + 3) * (active ? 2.0 : 1.0);
            };
            in.mainThrottle = F(i.at("throttle"));
            in.currentStage = i.at("currentStage").get<int>();
            in.lastStage = i.at("lastStage").get<int>();
            in.atmDensity = D(i.at("atmDensity"));
            in.extendedBurnTime = i.at("extended").get<bool>();
            in.estimateColors = i.at("estimateColors").get<bool>();
            in.timeColors = i.at("timeColors").get<bool>();
            in.warpToMargin = static_cast<float>(D(i.at("margin")));
            in.warpToUnlocked = i.at("warpUnlocked").get<bool>();

            const bool step = burn.LateUpdate(in);
            c.Eq(step, want.at("step").get<bool>(), "step");
            c.Eq(burn.shown, want.at("shown").get<bool>(), "shown");
            c.Eq(burn.burnBeforePercent, want.at("percent").get<int>(), "percent");
            c.Eq(burn.percentText, want.at("percentText").get<std::string>(), "percentText");
            if (!burn.shown) continue;
            c.Bits(burn.gaugeValue, F(want.at("gauge")), "gauge");
            c.Bits(burn.gaugeMax, F(want.at("gaugeMax")), "gaugeMax");
            c.Eq(burn.redGaugeActive, want.at("red").get<bool>(), "red");
            c.Bits(burn.redGaugeValue, F(want.at("redValue")), "redValue");
            c.Bits(burn.redGaugeMax, F(want.at("redMax")), "redMax");
            c.Bits(burn.estimatedBurnTime, D(want.at("estimated")), "estimated");
            c.Bits(burn.startBurnTime, D(want.at("startTime")), "startTime");
            c.Bits(burn.startBurnIn, D(want.at("startIn")), "startIn");
            c.Bits(burn.accuracy, F(want.at("accuracy")), "accuracy");
            c.Eq(burn.enoughDeltaV, want.at("enough").get<bool>(), "enough");
            c.Eq(burn.ebtText, want.at("ebt").get<std::string>(), "ebt");
            c.Eq(burn.tdnText, want.at("tdn").get<std::string>(), "tdn");
            c.Eq(burn.sbtText, want.at("sbt").get<std::string>(), "sbt");
            c.Eq(burn.sbtShown, want.at("sbtShown").get<bool>(), "sbtShown");
            c.Eq(burn.burnBeforeShown, want.at("beforeShown").get<bool>(), "beforeShown");
            c.Eq(burn.percentButtonsInteractable, want.at("buttons").get<bool>(), "buttons");
            c.Eq(burn.acceptShown, want.at("accept").get<bool>(), "accept");
            c.Eq(burn.dismissShown, want.at("dismiss").get<bool>(), "dismiss");
            c.Eq(burn.warpToInteractable, want.at("warp").get<bool>(), "warp");
            const json& wantCalls = want.at("calls");
            c.Eq(calls.size(), static_cast<size_t>(wantCalls.size()), "calls");
            for (size_t k = 0; k < calls.size() && k < wantCalls.size(); ++k) {
                c.Eq(calls[k].first.first, wantCalls[k][0].get<size_t>(), "call stage");
                c.Eq(calls[k].first.second, wantCalls[k][1].get<bool>(), "call active");
                c.Bits(calls[k].second, F(wantCalls[k][2]), "call dv");
            }
            const json& markers = want.at("markers");
            c.Eq(burn.markers.size(), static_cast<size_t>(markers.size()), "markers");
            for (size_t k = 0; k < burn.markers.size() && k < markers.size(); ++k) {
                const BurnStageMarker& m = burn.markers[k];
                c.Eq(m.stage, markers[k][0].get<int>(), "marker stage");
                c.Bits(m.stageDV, D(markers[k][1]), "marker dv");
                c.Bits(m.value, D(markers[k][2]), "marker value");
                c.Bits(m.maxValue, F(markers[k][3]), "marker max");
                c.Eq(m.label, markers[k][4].get<std::string>(), "marker label");
                c.Eq(m.offsetMarker, markers[k][5].get<bool>(), "marker offset");
            }
        }
    }
    INFO("frames " << frames << " values " << c.compared << " first mismatch " << c.first);
    CHECK(c.mismatches == 0);
    CHECK(frames == 960);
}

TEST_CASE("WP-UE-04c target markers against the Python reference (0 ULP)") {
    kspcore_tests::LocalizerScope loc;
    const KerbinTime time;
    Counter c;
    long long markers = 0;
    const bool crt = Reference().at("libm").get<std::string>() == "crt";
    for (const json& cs : Reference().at("targets")) {
        const json& i = cs.at("in");
        const ScriptedPatch ref(i.at("ref")), target(i.at("target"));
        const ScriptedRender render(i.at("render"));
        TargetMarkerInput in;
        in.ref = &ref;
        in.target = &target;
        in.render = &render;
        in.targetIsVessel = i.at("vessel").get<bool>();
        in.targetIsBody = i.at("isBody").get<bool>();
        in.encountersTarget = i.at("encounters").get<bool>();
        in.now = D(i.at("now"));
        in.scaled.totalOffset = V(i.at("offset"));
        in.targetSolverContext = &i.at("solver");
        in.targetPatchIndexAtUT = [](const void* context, double ut) {
            const json& s = *static_cast<const json*>(context);
            return ut < D(s.at("cut")) ? -1 : ut < D(s.at("cut2")) ? 0 : 1;
        };
        in.targetRenderBody = [](const void* context, int index) {
            return V(static_cast<const json*>(context)->at("cbs")[static_cast<size_t>(index)]);
        };
        std::vector<TargetMarker> out;
        UpdateTargetMarkers(in, out);
        const json& want = cs.at("out");
        c.Eq(out.size(), static_cast<size_t>(want.size()), "count");
        for (size_t k = 0; k < out.size() && k < want.size(); ++k) {
            ++markers;
            const TargetMarker& m = out[k];
            const json& w = want[k];
            c.Eq(static_cast<int>(m.kind), w.at("kind").get<int>(), "kind");
            c.Vec(m.pos, w.at("pos"), "pos");
            c.Vec(m.pos2, w.at("pos2"), "pos2");
            c.Eq(m.line, w.at("line").get<bool>(), "line");
            c.Bits(m.separation, D(w.at("separation")), "separation");
            c.Bits(m.relSpeed, D(w.at("relSpeed")), "relSpeed");
            // Math.Acos is the VS2013 CRT's: exact where the reference called it, else bounded
            if (crt) {
                c.Bits(m.angle, D(w.at("angle")), "angle");
                c.Bits(m.relativeInclination, D(w.at("inclination")), "inclination");
            } else {
                CHECK(m.angle == doctest::Approx(D(w.at("angle"))).epsilon(1e-12));
                CHECK(m.relativeInclination == doctest::Approx(D(w.at("inclination"))).epsilon(1e-12));
            }
            c.Bits(m.ut, D(w.at("ut")), "ut");
            c.Eq(m.header, w.at("header").get<std::string>(), "header");
            c.Eq(m.line1, w.at("line1").get<std::string>(), "line1");
            c.Eq(m.line2, w.at("line2").get<std::string>(), "line2");
            c.Eq(m.line3, w.at("line3").get<std::string>(), "line3");
        }
    }
    INFO("markers " << markers << " values " << c.compared << " first mismatch " << c.first);
    CHECK(c.mismatches == 0);
    CHECK(markers > 0);
}

TEST_CASE("WP-UE-04c reference patch, vessel type filter and line opacity against the Python reference (0 ULP)") {
    Counter c;
    for (const json& s : Reference().at("select")) {
        PatchSelectInput in;
        for (const json& b : s.at("bodies")) in.renderBodies.push_back(b.get<int>());
        in.flightPlan = s.at("flightPlan").get<bool>();
        in.patchesAhead = s.at("ahead").get<int>();
        in.lastNodePatchIndex = s.at("last").get<int>();
        in.hasTarget = s.at("hasTarget").get<bool>();
        in.targetBodyId = s.at("targetBody").get<int>();
        in.targetOrbitBodyId = s.at("orbitBody").get<int>();
        const PatchSelect out = ReferencePatchSelect(in);
        c.Eq(out.index, s.at("index").get<int>(), "index");
        c.Eq(out.encountersTarget, s.at("encounters").get<bool>(), "encounters");
    }
    const json& filter = Reference().at("filter");
    for (const json& r : filter.at("checks"))
        c.Eq(CheckAgainstFilter(r[0].get<int>(), r[1].get<int>(), r[2].get<bool>(), r[3].get<bool>(), r[4].get<bool>()),
             r[5].get<bool>(), "check");
    for (const json& r : filter.at("solos")) {
        c.Eq(SoloFilter(r[0].get<int>(), r[1].get<int>(), r[2].get<bool>()), r[3].get<int>(), "solo");
        c.Eq(SetFilter(r[0].get<int>() ^ r[1].get<int>(), r[2].get<bool>()), r[4].get<int>(), "toggle");
    }
    for (const json& r : filter.at("start")) c.Eq(FilterStateAtStart(r[0].get<int>()), r[1].get<int>(), "start");
    for (const json& run : Reference().at("opacity")) {
        float opacity = 1.0f;
        for (const json& f : run.at("frames")) {
            OpacityInput in;
            in.isActiveVessel = f[0].get<bool>();
            in.isFocused = f[1].get<bool>();
            in.renderable = f[2].get<bool>();
            in.landed = f[3].get<bool>();
            in.cameraDistance = F(f[4]);
            in.deltaTime = F(f[5]);
            in.semiMajorAxis = D(run.at("sma"));
            in.bodyRadius = D(run.at("radius"));
            in.lower = F(run.at("lower"));
            in.upper = F(run.at("upper"));
            opacity = SplineOpacityUpdate(opacity, in);
            c.Bits(opacity, F(f[6]), "opacity");
        }
    }
    INFO("values " << c.compared << " first mismatch " << c.first);
    CHECK(c.mismatches == 0);
}
