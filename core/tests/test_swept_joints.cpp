// WP-FIX-18: the loads of joints that lie in loops (struts, autostruts) are the ones KSP's PhysX can produce, not those of a perfectly rigid
// structure. The reference is a solver of its own (tools/wpfix18/single_body_solver.hpp: one body per part, PhysX 4.1's projected Gauss-Seidel
// scheme with a fixed number of sweeps from zero impulses), which shares no code with the load model. No capture holds joint forces.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../tools/wpfix18/single_body_solver.hpp"
#include "doctest/doctest.h"
#include "ksp/physics/structure_graph.hpp"
#include "vessel_physics_fixture.hpp"

using namespace ksp;
using namespace ksp::physics;
using namespace wp20b;

namespace {

constexpr float kStep = 0.02f;
constexpr double kPush = 9.81;  // m/s^2: the vessel is pushed upwards at its wheels as hard as it would weigh

struct Loads {
    std::vector<double> ratio;  // per attach joint: the larger of force / breakForce and torque / breakTorque
    double worst = 0.0;
};

// Forces along `up` at the parts named *Gear* / *Wheel* that push the vessel without turning it (least squares: minimum norm)
// A craft that names one part is pushed there (a rocket standing on its engine, the force through its axis).
std::map<Part*, double> WheelForces(const Vessel& v, const VesselPhysics& vp, const Vector3d& up, const Vector3d& ahead, const char* standsOn) {
    std::vector<Part*> wheels;
    if (standsOn != nullptr) {
        double all = 0.0;
        for (size_t c = 0; c < vp.ClusterCount(); ++c) all += vp.ClusterMass(c);
        for (Part* p : v.parts)
            if (p->partInfo != nullptr && p->partInfo->name == standsOn) return {{p, all * kPush}};
        FAIL("the craft has no such part");
    }
    for (Part* p : v.parts)
        if (p->partInfo != nullptr && (p->partInfo->name.find("Gear") != std::string::npos || p->partInfo->name.find("Wheel") != std::string::npos)) wheels.push_back(p);
    const Vector3d side = Vector3d::Cross(up, ahead);
    double mass = 0.0;
    for (size_t c = 0; c < vp.ClusterCount(); ++c) mass += vp.ClusterMass(c);
    const Vector3d com = vp.ClusterCenterOfMass(0);
    // rows: sum f = m a, sum f x = 0, sum f z = 0; f = A^T (A A^T)^-1 b
    double S[3][3] = {}, b[3] = {mass * kPush, 0.0, 0.0};
    auto column = [&](Part* p, double c[3]) {
        const Vector3d r = vp.PartState(*p).centerOfMass - com;
        c[0] = 1.0, c[1] = Vector3d::Dot(r, ahead), c[2] = Vector3d::Dot(r, side);
    };
    for (Part* p : wheels) {
        double c[3];
        column(p, c);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) S[i][j] += c[i] * c[j];
    }
    double inverse[3][3];
    REQUIRE(InvertTensor(S, inverse));
    double y[3] = {};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) y[i] += inverse[i][j] * b[j];
    std::map<Part*, double> out;
    for (Part* p : wheels) {
        double c[3];
        column(p, c);
        out[p] = c[0] * y[0] + c[1] * y[1] + c[2] * y[2];
    }
    return out;
}

// the load model: the vessel pushed at its wheels for four steps (the autostruts are secured after the first)
Loads Reduced(VesselPhysics& vp, PhysicsWorld& world, const std::map<Part*, double>& push, const Vector3d& up) {
    for (int k = 0; k < 4; ++k) {
        for (const auto& [p, f] : push) vp.AddForceAtPhysicsPoint(*p, up * f, vp.PartState(*p).centerOfMass);
        vp.Flush(kStep);
        world.Step(kStep);
        vp.AfterStep();
    }
    REQUIRE(vp.LastSolve() == LoadSolve::Graph);
    Loads out;
    for (size_t j = 0; j < vp.Joints().size(); ++j) {
        if (vp.Joints()[j].kind != JointKind::Attach || !vp.JointLoads()[j].valid) {
            out.ratio.push_back(-1.0);
            continue;
        }
        out.ratio.push_back(static_cast<double>(vp.JointLoads()[j].ratio));
        out.worst = std::max(out.worst, out.ratio.back());
    }
    return out;
}

// the same push on single bodies held against it by an equal weight, until they rest; the mean over the last 50 of 200 steps
Loads SingleBodies(const Vessel& v, const VesselPhysics& vp, const std::map<Part*, double>& push, const Vector3d& up, int sweeps, bool reversed) {
    wpfix18::Solver s;
    s.positionIterations = sweeps;
    s.order = reversed ? 1 : 0;
    std::map<const Part*, int> index;
    for (Part* p : v.parts) {
        const int i = vp.PartIndex(*p);
        if (i < 0 || !vp.PartHasRigidbody(static_cast<size_t>(i))) continue;
        const PartPhysicsState st = vp.PartState(*p);
        wpfix18::Body b;
        b.mass = static_cast<double>(vp.PartMass(*p));
        b.inertia = Vector3d(vp.PartInertia(*p));
        b.com = st.centerOfMass;
        b.q = b.q0 = st.rotation;
        b.force = up * (-kPush * b.mass);
        if (const auto f = push.find(p); f != push.end()) b.force = b.force + up * f->second;
        index[p] = static_cast<int>(s.bodies.size());
        s.bodies.push_back(b);
    }
    for (size_t j = 0; j < vp.Joints().size(); ++j) {
        const PartJointSpec& js = vp.Joints()[j];
        if (vp.JointCut(j) || index.count(js.hostBody) == 0 || index.count(js.targetBody) == 0) continue;
        const PartPhysicsState cs = vp.PartState(*js.child);
        for (int k = 0; k < js.internalJoints; ++k) {
            wpfix18::Joint J;
            J.a = index[js.hostBody], J.b = index[js.targetBody], J.source = j;
            J.stiffness = js.rigid || js.forceRigid ? 0.0 : static_cast<double>(js.stiffness);
            const Vector3d x = cs.position + cs.rotation * Vector3d(js.anchors[static_cast<size_t>(k)]);
            J.la = QuaternionD::Inverse(s.bodies[static_cast<size_t>(J.a)].q) * (x - s.bodies[static_cast<size_t>(J.a)].com);
            J.lb = QuaternionD::Inverse(s.bodies[static_cast<size_t>(J.b)].q) * (x - s.bodies[static_cast<size_t>(J.b)].com);
            s.joints.push_back(J);
        }
    }
    constexpr int kSteps = 200, kMean = 50;
    std::vector<double> f(vp.Joints().size(), 0.0), t(f.size(), 0.0);
    for (int k = 0; k < kSteps; ++k) {
        s.Step(static_cast<double>(kStep), {});
        for (wpfix18::Body& b : s.bodies) b.v = b.v * 0.98, b.w = b.w * 0.98;  // the way to the state of rest, no physics
        if (k < kSteps - kMean) continue;
        std::vector<double> fs(f.size(), 0.0), ts(f.size(), 0.0);
        for (const wpfix18::Joint& J : s.joints) fs[J.source] = std::max(fs[J.source], J.force), ts[J.source] = std::max(ts[J.source], J.torque);
        for (size_t j = 0; j < f.size(); ++j) f[j] += fs[j] / kMean, t[j] += ts[j] / kMean;
    }
    Loads out;
    for (size_t j = 0; j < f.size(); ++j) {
        const PartJointSpec& js = vp.Joints()[j];
        if (js.kind != JointKind::Attach) {
            out.ratio.push_back(-1.0);
            continue;
        }
        out.ratio.push_back(std::max(f[j] / static_cast<double>(js.breakForce), t[j] / static_cast<double>(js.breakTorque)));
        out.worst = std::max(out.worst, out.ratio.back());
    }
    return out;
}

struct Difference {
    double worst = 0.0, mean = 0.0;
};
Difference Compare(const Loads& a, const Loads& b) {
    REQUIRE(a.ratio.size() == b.ratio.size());
    Difference d;
    int n = 0;
    for (size_t j = 0; j < a.ratio.size(); ++j) {
        if (a.ratio[j] < 0.0 || b.ratio[j] < 0.0) continue;
        const double e = std::fabs(a.ratio[j] - b.ratio[j]);
        d.worst = std::max(d.worst, e);
        d.mean += e;
        ++n;
    }
    REQUIRE(n > 10);
    d.mean /= n;
    return d;
}

}  // namespace

TEST_CASE("WP-FIX-18 swept joints: strutted craft on their wheels or engine load their joints as a PhysX-like solver does, a rigid structure does not") {
    if (!GameAvailable()) return;
    World w;
    struct Case {
        const char* craft;
        const char* standsOn;  // nullptr: its wheels
    };
    for (const Case& cs : {Case{"Albatross 3", nullptr}, Case{"Stearwing A300", nullptr}, Case{"PhysProf-M2-AS", "liquidEngineMainsail.v2"}}) {
        for (const int sweeps : {10, 50, 200}) {
            INFO(std::string(cs.craft) << ", " << sweeps << " sweeps");
            // the solver in both row orders: PhysX's own order is not known, and the first of two parallel joints takes more
            Loads first, last;
            std::vector<std::string> names;
            auto run = [&](int iterations, bool solve) {
                // a vessel of its own: the Heaviest walk's cache is kept on the parts by step count (Part.cs:8342), two worlds count alike
                auto v = w.Craft(cs.standsOn != nullptr ? std::string(cs.craft) : std::string(KSPCORE_HARNESS_DIR) + "/inputs/Ships/SPH/" + cs.craft + ".craft");
                const QuaternionD r(v->vesselTransform.rotation);
                const Vector3d up = r * (cs.standsOn != nullptr ? Vector3d(0.0, 1.0, 0.0) : Vector3d(0.0, 0.0, -1.0));
                const Vector3d ahead = r * (cs.standsOn != nullptr ? Vector3d(0.0, 0.0, 1.0) : Vector3d(0.0, 1.0, 0.0));
                PhysicsWorld world;
                VesselPhysicsOptions opt;
                opt.solverIterations = iterations;
                opt.breakJoints = false;
                VesselPhysics vp(world, *v, VesselPose{}, opt);
                for (Part* p : v->parts) vp.SetAngularDrag(*p, 0.0f);
                const auto push = WheelForces(*v, vp, up, ahead, cs.standsOn);
                const Loads out = Reduced(vp, world, push, up);
                if (solve) {
                    first = SingleBodies(*v, vp, push, up, sweeps, false);
                    last = SingleBodies(*v, vp, push, up, sweeps, true);
                    for (const PartJointSpec& j : vp.Joints()) names.push_back(j.child->partInfo->name);
                }
                return out;
            };
            const Loads swept = run(sweeps, true), rigid = run(0, false);
            Loads mean = first;
            for (size_t j = 0; j < mean.ratio.size(); ++j) mean.ratio[j] = 0.5 * (first.ratio[j] + last.ratio[j]);
            const auto top = [&](const Loads& l) { return static_cast<size_t>(std::max_element(l.ratio.begin(), l.ratio.end()) - l.ratio.begin()); };
            mean.worst = mean.ratio[top(mean)];
            const Difference orders = Compare(first, last), d = Compare(swept, mean), r = Compare(rigid, mean);
            MESSAGE(std::string(cs.craft) << ", " << sweeps << " sweeps: most loaded joint: solver " << first.worst << " / " << last.worst << " (" << names[top(mean)] << "), swept "
                                          << swept.worst << " (" << names[top(swept)] << "), rigid " << rigid.worst << " (" << names[top(rigid)] << "); on the solver's joint: swept "
                                          << swept.ratio[top(mean)] << ", rigid " << rigid.ratio[top(mean)]);
            MESSAGE("  difference to the solver's mean: swept worst " << d.worst << " mean " << d.mean << ", rigid worst " << r.worst << " mean " << r.mean
                                                                     << "; between the solver's two orders: worst " << orders.worst << " mean " << orders.mean);
            CHECK(d.worst < 0.05);
            CHECK(d.mean < 0.01);
            CHECK(d.mean < r.mean);
            CHECK(d.worst < r.worst);
            if (cs.standsOn != nullptr) CHECK(names[top(swept)] == names[top(mean)]);
            if (std::string(cs.craft) == "Albatross 3") CHECK(r.worst > 0.5);  // the ship that broke apart on the runway
        }
    }
}

TEST_CASE("WP-FIX-18 swept joints: a rocket whose tanks ran empty loads its joints as one that was built empty") {
    if (!GameAvailable()) return;
    World w;
    Loads loads[2];
    size_t factors = 0;
    for (int emptyFirst = 0; emptyFirst < 2; ++emptyFirst) {
        auto v = w.Craft("PhysProf-M2-AS");
        const auto drain = [&] {
            for (Part* p : v->parts)
                for (size_t k = 0; k < p->Resources.size(); ++k) p->Resources[k].amount = 0.0;
            v->UpdateMassStats();  // the amounts reach the parts' masses here, as in every FlightIntegrator::UpdateMassStats
        };
        if (emptyFirst == 1) drain();
        const QuaternionD r(v->vesselTransform.rotation);
        const Vector3d up = r * Vector3d(0.0, 1.0, 0.0), ahead = r * Vector3d(0.0, 0.0, 1.0);
        PhysicsWorld world;
        VesselPhysicsOptions opt;
        opt.breakJoints = false;
        VesselPhysics vp(world, *v, VesselPose{}, opt);
        for (Part* p : v->parts) vp.SetAngularDrag(*p, 0.0f);
        if (emptyFirst == 0) {
            Reduced(vp, world, WheelForces(*v, vp, up, ahead, "liquidEngineMainsail.v2"), up);
            factors = vp.FactorCount();
            drain();
            REQUIRE(vp.UpdateMassProperties() > 0);
        }
        loads[emptyFirst] = Reduced(vp, world, WheelForces(*v, vp, up, ahead, "liquidEngineMainsail.v2"), up);
        if (emptyFirst == 0) CHECK(vp.FactorCount() == factors + 1);
    }
    const Difference d = Compare(loads[0], loads[1]);
    MESSAGE("drained in place / built empty: largest load / limit " << loads[0].worst << " / " << loads[1].worst << ", worst difference " << d.worst);
    CHECK(d.worst < 1e-4);
}

TEST_CASE("WP-FIX-18 swept joints: the stiffness of two bodies, and a longer step (physics warp) makes the same joint softer") {
    // two bodies of 2 t and 6 t joined at their centres of mass, spheres of 0.4 and 1.2 t m^2: 2 N m_eff / h^2 with m_eff 1.5, I_eff 0.3
    const double a[3][3] = {{2.5, 0, 0}, {0, 2.5, 0}, {0, 0, 2.5}}, b[3][3] = {{1 / 1.2, 0, 0}, {0, 1 / 1.2, 0}, {0, 0, 1 / 1.2}};
    const SweptStiffness k = ComputeSweptStiffness(50, 0.02, 2.0, a, Vector3d(), 6.0, b, Vector3d());
    CHECK(k.linear == doctest::Approx(2.0 * 50 * 1.5 / 4e-4).epsilon(1e-12));
    CHECK(k.angular == doctest::Approx(2.0 * 50 * 0.3 / 4e-4).epsilon(1e-12));
    const SweptStiffness warp = ComputeSweptStiffness(50, 0.08, 2.0, a, Vector3d(), 6.0, b, Vector3d());
    CHECK(warp.linear == doctest::Approx(k.linear / 16.0).epsilon(1e-12));
    // an anchor 1 m off both centres along x: the two rows across it feel the rotation (1/2 + 1/6 + 2.5 + 1/1.2 = 4), the row along it does not
    const SweptStiffness off = ComputeSweptStiffness(50, 0.02, 2.0, a, Vector3d(1, 0, 0), 6.0, b, Vector3d(-1, 0, 0));
    CHECK(off.linear == doctest::Approx(2.0 * 50 / 4e-4 * (1.5 + 0.25 + 0.25) / 3.0).epsilon(1e-12));
    double inverse[3][3];
    const double t[3][3] = {{4, 1, 0}, {1, 3, 1}, {0, 1, 2}};
    REQUIRE(InvertTensor(t, inverse));
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            double s = 0.0;
            for (int q = 0; q < 3; ++q) s += t[i][q] * inverse[q][j];
            CHECK(s == doctest::Approx(i == j ? 1.0 : 0.0).epsilon(1e-12));
        }
    const double flat[3][3] = {{1, 1, 0}, {1, 1, 0}, {0, 0, 1}};
    CHECK_FALSE(InvertTensor(flat, inverse));
}
