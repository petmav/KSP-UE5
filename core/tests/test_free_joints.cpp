// WP-FIX-25: the free pivot of a claw on the reduced model (PhysicsWorld::CreateConeConstraint, VesselPhysicsOptions::freePivot) against closed forms: the
// limit angle, the anchor, the locked twist, and the forces the joint reports against what the bodies' motion needs. The claw's side of it
// (ActiveJointPivot) and the joints of a ship docked to itself are in test_docking.cpp, the hosted game in capi/capi_free_joints.c.
#include <algorithm>
#include <cmath>
#include <vector>

#include "doctest/doctest.h"
#include "ksp/physics/vessel_physics.hpp"
#include "vessel_physics_fixture.hpp"

using namespace ksp;
using namespace ksp::physics;
using namespace wp20b;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr float kDt = 0.02f;

double AngleDeg(const Vector3d& a, const Vector3d& b) {
    return std::atan2(Vector3d::Cross(a, b).magnitude(), Vector3d::Dot(a, b)) * 180.0 / kPi;
}

// a ball of 2 t standing upright on a static base: its centre of mass 1 m above the joint and 0.1 m beside it
struct Pendulum {
    PhysicsWorld world;
    BodyId base = kInvalidBody, body = kInvalidBody;
    ConstraintId joint = kInvalidConstraint;
    Vector3d anchor{0.0, 10.0, 0.0}, com0{0.1, 11.0, 0.0};
    double mass = 2.0, g = 9.81;
    explicit Pendulum(double halfAngleDeg) {
        BodyDesc b;
        b.shape = ShapeDesc::Box(Vector3f(0.5f, 0.5f, 0.5f));
        b.motion = MotionType::Static;
        base = world.CreateBody(b);
        CompoundBodyDesc d;
        CompoundChild ch;
        ch.shape = ShapeDesc::Box(Vector3f(0.2f, 0.2f, 0.2f));
        d.children.push_back(ch);
        d.position = com0;
        d.mass = mass;
        for (int r = 0; r < 3; ++r) d.inertia[r][r] = 0.5;
        d.maxAngularVelocity = 50.0f;
        body = world.CreateCompoundBody(d);
        PhysicsWorld::ConeJointDesc j;
        j.point = anchor;
        j.axisA = j.axisB = Vector3d(0, 1, 0);
        j.normalA = j.normalB = Vector3d(1, 0, 0);
        j.halfAngle = halfAngleDeg * kPi / 180.0;
        j.velocitySteps = 50;
        joint = world.CreateConeConstraint(base, body, j);
        REQUIRE(joint != kInvalidConstraint);
    }
    void Step(const Vector3d& torque = {}) {
        world.AddForce(body, Vector3d(0.0, -mass * g, 0.0));
        if (!torque.IsZero()) world.AddTorque(body, torque);
        world.Step(kDt);
    }
    Vector3d Axis() const { return world.GetRotation(body) * Vector3d(0, 1, 0); }
    double Lean() const { return AngleDeg(Vector3d(0, 1, 0), Axis()); }
    double AnchorError() const { return (world.GetCenterOfMassPosition(body) + world.GetRotation(body) * (anchor - com0) - anchor).magnitude(); }
};
}  // namespace

TEST_CASE("WP-FIX-25 cone joint: the body falls to the limit and lies there, the anchor holds, the joint carries the weight and its moment") {
    Pendulum p(30.0);
    double most = 0.0, slip = 0.0;
    for (int k = 0; k < 300; ++k) {
        p.Step();
        most = std::max(most, p.Lean());
        slip = std::max(slip, p.AnchorError());
    }
    MESSAGE("largest lean " << most << " deg, at rest " << p.Lean() << " deg, largest slip of the anchor " << slip << " m");
    CHECK(most < 30.5);
    CHECK(p.Lean() == doctest::Approx(30.0).epsilon(0.01));
    CHECK(slip < 5e-3);            // while it hits the limit with 3.4 kJ
    CHECK(p.AnchorError() < 1e-4);
    // the lean has stopped and nothing twists; round the rim of the cone, which is level, nothing holds the body: it wanders there by a degree or two
    const Vector3d w = p.world.GetAngularVelocity(p.body);
    CHECK(std::fabs(Vector3d::Dot(w, Vector3d::Cross(Vector3d(0, 1, 0), p.Axis()).normalized())) < 1e-3);
    CHECK(std::fabs(Vector3d::Dot(w, p.Axis())) < 1e-3);
    Vector3d lin, ang;
    p.world.GetConstraintImpulse(p.joint, lin, ang);
    const Vector3d f = lin * (1.0 / static_cast<double>(kDt)), t = ang * (1.0 / static_cast<double>(kDt));
    // at rest: f + W = 0, and about the centre of mass t + (anchor - com) x f = 0
    const Vector3d need = Vector3d::Cross(p.anchor - p.world.GetCenterOfMassPosition(p.body), f) * -1.0;
    CHECK((f - Vector3d(0.0, p.mass * p.g, 0.0)).magnitude() < 0.02 * p.mass * p.g);
    CHECK((t - need).magnitude() < 0.02 * need.magnitude());
    CHECK_FALSE(p.world.IsArticulated(p.joint));
}

TEST_CASE("WP-FIX-25 cone joint: 180 degrees are no limit, a torque about the axis does not twist it") {
    Pendulum p(180.0);
    double most = 0.0;
    for (int k = 0; k < 200; ++k) {
        p.Step();
        most = std::max(most, p.Lean());
    }
    CHECK(most > 150.0);
    CHECK(p.AnchorError() < 5e-3);
    Pendulum q(30.0);
    for (int k = 0; k < 100; ++k) q.Step(q.Axis() * 5.0);  // 5 kN m on 0.5 t m^2 for 2 s: 20 rad/s if it could turn
    const Vector3d x = q.world.GetRotation(q.body) * Vector3d(1, 0, 0);
    // without twist the body's rotation is the shortest arc of its axis: rotate its x axis back over it
    const Vector3d a = q.Axis(), n = Vector3d::Cross(a, Vector3d(0, 1, 0));
    const double s = n.magnitude(), c = Vector3d::Dot(a, Vector3d(0, 1, 0));
    const Vector3d u = n * (1.0 / s);
    const Vector3d back = x * c + Vector3d::Cross(u, x) * s + u * (Vector3d::Dot(u, x) * (1.0 - c));
    CHECK(AngleDeg(back, Vector3d(1, 0, 0)) < 1.0);
    CHECK(q.world.GetAngularVelocity(q.body).magnitude() < 0.05);
}

TEST_CASE("WP-FIX-25 a ship with one free joint: two bodies, the joint's load is what the outer part's motion needs, no support is seen, it breaks at its limit") {
    if (!GameAvailable()) return;
    World w;
    auto v = w.Craft("PhysProf-S");
    // the last part of the stack: a joint of one ConfigurableJoint or of three, the pivot takes the first anchor of either
    Part* outer = nullptr;
    VesselPhysicsOptions opt;
    opt.freePivot = [&outer](const PartJointSpec& j, PivotSpec& out) {
        if (j.child != outer) return false;
        out.halfAngle = kPi;
        out.rest = QuaternionD::Inverse(QuaternionD(j.target->fields.orgRot)) * QuaternionD(j.child->fields.orgRot);
        out.axis = j.axis;
        out.secAxis = j.secAxis;
        return true;
    };
    for (const PartJointSpec& j : BuildAttachJoints(*v))
        if (j.internalJoints == 1 && j.child->children.empty()) outer = j.child;
    REQUIRE(outer != nullptr);
    PhysicsWorld world;
    VesselPhysics vp(world, *v, VesselPose{}, opt);
    REQUIRE(vp.ClusterCount() == 2);
    CHECK(vp.PivotCount() == 1);
    CHECK(vp.ConstraintCount() == 1);
    size_t joint = 0;
    while (vp.Joints()[joint].child != outer) ++joint;
    const size_t c = static_cast<size_t>(vp.ClusterOf(*outer));
    for (Part* p : v->parts) vp.SetAngularDrag(*p, 0.0f);
    for (int k = 0; k < 10; ++k) {  // until the autostruts are set: the joints are read anew then, without a load in that step
        vp.Flush(kDt);
        world.Step(kDt);
        vp.AfterStep();
    }
    for (int k = 0; k < 20; ++k) {
        const Vector3d before = vp.ClusterVelocity(c);
        vp.AddForce(*v->rootPart, Vector3d(0.0, 0.0, 100.0));
        vp.Flush(kDt);
        world.Step(kDt);
        vp.AfterStep();
        const Vector3d need = (vp.ClusterVelocity(c) - before) * (vp.ClusterMass(c) / static_cast<double>(kDt));
        const VesselPhysics::JointLoad& load = vp.JointLoads()[joint];
        REQUIRE(load.valid);
        CHECK((load.force - need).magnitude() < 1e-3 * (1.0 + need.magnitude()));
        CHECK(vp.ClusterSupportForce(0).magnitude() < 0.1);
        CHECK(vp.ClusterSupportForce(1).magnitude() < 0.1);
    }
    CHECK(vp.Breaks().empty());
    const float limit = vp.Joints()[joint].breakForce;
    vp.AddForce(*outer, Vector3d(0.0, 1.5 * static_cast<double>(limit), 0.0));  // the ship is much heavier than its nose cone: nearly all of it goes through the joint
    vp.Flush(kDt);
    world.Step(kDt);
    vp.AfterStep();
    CHECK(std::count_if(vp.Breaks().begin(), vp.Breaks().end(), [&](const VesselPhysics::JointBreak& b) { return b.joint == joint; }) == 1);
    CHECK(vp.JointLoads()[joint].ratio > 1.0f);
}

TEST_CASE("WP-FIX-25 two ships that join are put together: the docker's ship alone, or with a claw both by their masses; momentum and the ships' shapes are kept") {
    if (!GameAvailable()) return;
    for (const bool pulled : {false, true}) {
        INFO("pulled " << pulled);
        World w;
        Vessel::SpawnedVessels().clear();
        auto v = w.Craft("PhysProf-S");
        PhysicsWorld world;
        VesselPhysicsHost host(world);
        VesselPhysics& whole = host.Create(*v, VesselPose{});
        whole.SetLinearVelocity(Vector3d(0.0, 0.0, 5.0));
        whole.AfterStep();
        Part* joint = nullptr;
        for (Part* p : v->parts)
            if (p->gameObjectName == "radialDecoupler1-2") joint = p;
        REQUIRE(joint != nullptr);
        Part* parent = joint->parent;
        std::vector<std::pair<Vector3f, Quaternionf>> shape;  // of the ship in one piece
        for (const Part* p : v->parts) shape.push_back({p->fields.orgPos, p->fields.orgRot});
        const std::vector<Part*> all = v->parts;
        Vessel* off = joint->decouple();
        REQUIRE(off != nullptr);
        VesselPhysics* a = host.OnVesselSplit(*v, *off);
        VesselPhysics* b = host.Find(*v);
        REQUIRE(a != nullptr);
        REQUIRE(b != nullptr);
        // 0.4 s apart: 4 cm and 2.3 degrees
        world.SetLinearVelocity(a->ClusterBody(0), world.GetLinearVelocity(a->ClusterBody(0)) + Vector3d(0.1, 0.0, 0.0));
        world.SetAngularVelocity(a->ClusterBody(0), Vector3d(0.0, 0.1, 0.0));
        for (int k = 0; k < 20; ++k) host.Step(kDt);
        const double ma = a->ClusterMass(0), mb = b->ClusterMass(0);
        const Vector3d com = (a->ClusterCenterOfMass(0) * ma + b->ClusterCenterOfMass(0) * mb) * (1.0 / (ma + mb));
        const Vector3d momentum = a->ClusterVelocity(0) * ma + b->ClusterVelocity(0) * mb;
        const Vector3d rootBefore = b->PartState(*v->rootPart).position;
        const QuaternionD rootTurn = b->PartState(*v->rootPart).rotation;
        // as ModuleDockingNode.cs:1442-1443 leave the transforms: the parts of the docker's ship where the ship in one piece had them
        const PartTransform root = v->rootPart->partTransform;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i]->vessel == off) {
                all[i]->partTransform.position = root.position + root.rotation * shape[i].first;
                all[i]->partTransform.rotation = root.rotation * shape[i].second;
            }
        joint->Couple(parent);
        auto made = VesselPhysics::Rebind(world, {a, b}, {v.get()}, VesselPhysicsOptions{}, {{a, b, joint, parent, pulled}});
        REQUIRE(made.size() == 1);
        VesselPhysics& m = *made.front();
        REQUIRE(m.ClusterCount() == 1);
        double worst = 0.0, worstTurn = 0.0;
        const PartPhysicsState r = m.PartState(*v->rootPart);
        for (const Part* p : v->parts) {
            const PartPhysicsState s = m.PartState(*p);
            worst = std::max(worst, (QuaternionD::Inverse(r.rotation) * (s.position - r.position) - Vector3d(p->fields.orgPos)).magnitude());
            const QuaternionD q = QuaternionD::Inverse(r.rotation) * s.rotation, o(p->fields.orgRot);
            worstTurn = std::max(worstTurn, 1.0 - std::fabs(q.x * o.x + q.y * o.y + q.z * o.z + q.w * o.w));
        }
        CHECK(worst < 1e-5);
        CHECK(worstTurn < 1e-9);
        CHECK((m.ClusterVelocity(0) * m.ClusterMass(0) - momentum).magnitude() < 1e-6 * momentum.magnitude());
        CHECK(std::fabs(r.rotation.x * rootTurn.x + r.rotation.y * rootTurn.y + r.rotation.z * rootTurn.z + r.rotation.w * rootTurn.w) > 1.0 - 1e-12);
        const double moved = (r.position - rootBefore).magnitude();
        MESSAGE("the other ship moved by " << moved << " m");
        if (pulled) CHECK(moved > 1e-3);
        else CHECK(moved < 1e-9);
        if (pulled) CHECK((m.ClusterCenterOfMass(0) - com).magnitude() < 1e-6);
        made.clear();
        host.DestroyAll();
        Vessel::SpawnedVessels().clear();
    }
}
