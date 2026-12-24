// WP-FIX-18: what happens to a craft in its first seconds on the runway or the pad: per physics step the vertical motion, the wheels (travel,
// spring, force), the parts that touch static geometry, the most loaded joints, and every joint that breaks with its load against its limits.
// Through the C ABI like capi_pad_reload, plus the diagnostic seam VesselPhysicsHost::stepObserver.
//
// WPFIX18_SINGLE=<step>[,spring,damper,spring2,damper2] (environment): from the state after that step the vessel is solved again as single bodies
// (single_body_solver.hpp) at several iteration counts; the numbers are the springs a wheel gets in its 4th step on the ground and from the 5th on.
//
//   wpfix18_spawn_probe <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <LaunchPad|Runway> [frames [verbose_from verbose_to]]
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../tests/capi/capi_followups_common.h"
#include "ksp/core/cheat_options.hpp"
#include "ksp/core/log.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_world.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/space_center/scenery_colliders.hpp"
#include "ksp/wheels/wheel_modules.hpp"

#include "ksp/wheels/native_wheel_collider.hpp"
#include "single_body_solver.hpp"

using namespace ksp;
using namespace ksp::physics;

namespace {

int gStep = 0, gFrom = 0, gTo = -1, gBreaks = 0;
std::set<std::string> gTouching;
SceneryColliders gScenery;

// the static collider keys of the KSC are 0x5343... + object << 16 + collider (game_host.cpp, CityColliderSet::KeyOf)
std::string StaticName(uint64_t key) {
    if ((key >> 48) != 0x5343) return "terrain";
    const SceneryCity* ksc = gScenery.Find("Kerbin/KSC");
    const size_t i = static_cast<size_t>((key & 0xffffffffffffull) >> 16);
    if (ksc == nullptr || i >= ksc->objects.size()) return "?";
    std::string path = ksc->objects[i].path;
    return path.size() > 60 ? "..." + path.substr(path.size() - 60) : path;
}

std::string Name(const Part* p) {
    if (p == nullptr) return "-";
    return (p->partInfo != nullptr ? p->partInfo->name : std::string("?")) + "#" + std::to_string(p->fields.craftID % 100000u);
}

ModuleWheelBase* WheelOf(Part& p) {
    for (size_t i = 0; i < p.Modules().Count(); ++i)
        if (auto* w = p.Modules()[i]->AsWheelBase()) return w;
    return nullptr;
}

void Wheels(Vessel& v, VesselPhysics& vp) {
    for (Part* p : v.parts) {
        ModuleWheelBase* w = WheelOf(*p);
        if (w == nullptr || w->Wheel() == nullptr || w->Wheel()->wheelCollider == nullptr) continue;
        const auto& wc = w->Wheel()->wheelCollider->wheelColliderData;
        const float D = wc.suspensionDistance, t = wc.suspensionSpring.targetPosition;
        const float c = wc.physx.jounce > -1e30f && wc.physx.jounce < 1e30f ? wc.physx.jounce + D * t : -1.0f;
        std::printf("      wheel %-28s set %d on %d travel %.4f of %.4f spring %.1f damper %.1f force %.1f sprung %.3f v %.3f\n", Name(p).c_str(), w->IsWheelSetUp(),
                    wc.isGrounded, c, D, wc.suspensionSpring.spring, wc.suspensionSpring.damper, wc.groundHitValid ? wc.groundHit.force : 0.0f, wc.sprungMass,
                    Vector3d::Dot(vp.PartState(*p).velocity, v.upAxis));
    }
}

std::map<Part*, int> gGrounded;  // the step a wheel first touched the ground in
std::map<Part*, PartPhysicsState> gPrevious;  // the states after the step before: the wheel transforms are synchronised at the start of a step

// the travel-limit rows of the step on the whole cluster, solved as WheelPhysicsHost::NativeStepVessel does (4 sweeps, 0.2 of the error), then with more
// sweeps: what each wheel's row gets
void ClusterRows(VesselPhysics& vp, const std::vector<wpfix18::StopRow>& stops, const Vector3d& g) {
    using namespace wpfix18;
    double I[3][3];
    vp.ClusterInertia(0, I);
    const double det = I[0][0] * (I[1][1] * I[2][2] - I[1][2] * I[2][1]) - I[0][1] * (I[1][0] * I[2][2] - I[1][2] * I[2][0]) + I[0][2] * (I[1][0] * I[2][1] - I[1][1] * I[2][0]);
    Mat3 ii;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            const int a = (c + 1) % 3, b = (c + 2) % 3, d = (r + 1) % 3, e = (r + 2) % 3;
            ii.m[r][c] = (I[a][d] * I[b][e] - I[a][e] * I[b][d]) / det;
        }
    const double m = vp.ClusterMass(0), h = 0.02;
    const Vector3d up = g.normalized() * -1.0;
    std::printf("  cluster %.2f t, inertia diagonal %.1f %.1f %.1f\n", m, I[0][0], I[1][1], I[2][2]);
    for (int sweeps : {1, 4, 50, 10000}) {
        Vector3d v = vp.ClusterVelocity(0) + g * h, w = vp.ClusterAngularVelocity(0);
        std::vector<double> l(stops.size(), 0.0);
        for (int it = 0; it < sweeps; ++it)
            for (size_t i = 0; i < stops.size(); ++i) {
                const Vector3d arm = stops[i].point - vp.ClusterCenterOfMass(0), rn = Vector3d::Cross(arm, stops[i].u);
                const double me = 1.0 / (1.0 / m + Vector3d::Dot(rn, ii * rn)), vn = Vector3d::Dot(stops[i].u, v + Vector3d::Cross(w, arm));
                const double nl = std::max(0.0, l[i] + (0.2 * stops[i].error / h - vn) * me), d = nl - l[i];
                if (it == 0) std::printf("    row %zu: up %.4f side %.4f effective mass %.2f t speed %.3f error %.4f\n", i, Vector3d::Dot(stops[i].u, up), (stops[i].u - up * Vector3d::Dot(stops[i].u, up)).magnitude(), me, vn, stops[i].error);
                l[i] = nl;
                v = v + stops[i].u * (d / m), w = w + ii * rn * d;
            }
        std::printf("    %d sweeps:", sweeps);
        for (double x : l) std::printf(" %.0f kN", x / h);
        std::printf(", vy %.3f w %.3f\n", Vector3d::Dot(v, up), w.magnitude());
    }
}

void SingleBodies(VesselPhysicsHost& host, VesselPhysics& vp, Vessel& v, const float springs[4]) {
    using namespace wpfix18;
    namespace VPX = ksp::VehiclePhysics;
    struct Wheel {
        Part* part;
        VPX::NativeWheelCollider wc;
        int body, since;
        Vector3d local;
        QuaternionD rot;
    };
    Solver base;
    std::map<const Part*, int> index;
    std::vector<Part*> owner;
    for (Part* p : v.parts) {
        const int i = vp.PartIndex(*p);
        if (i < 0 || !vp.PartHasRigidbody(static_cast<size_t>(i))) continue;
        const PartPhysicsState st = vp.PartState(*p);
        Body b;
        b.mass = static_cast<double>(vp.PartMass(*p));
        b.inertia = Vector3d(vp.PartInertia(*p));
        b.com = st.centerOfMass, b.v = st.velocity, b.w = st.angularVelocity, b.q = b.q0 = st.rotation;
        index[p] = static_cast<int>(base.bodies.size());
        base.bodies.push_back(b);
        owner.push_back(p);
    }
    for (size_t j = 0; j < vp.Joints().size(); ++j) {
        const PartJointSpec& js = vp.Joints()[j];
        if (vp.JointCut(j) || index.count(js.hostBody) == 0 || index.count(js.targetBody) == 0) continue;
        const PartPhysicsState cs = vp.PartState(*js.child);
        for (int k = 0; k < js.internalJoints; ++k) {
            Joint J;
            J.a = index[js.hostBody], J.b = index[js.targetBody], J.source = j;
            J.stiffness = js.rigid || js.forceRigid ? 0.0 : static_cast<double>(js.stiffness);
            const Vector3d x = cs.position + cs.rotation * Vector3d(js.anchors[static_cast<size_t>(k)]);
            J.la = QuaternionD::Inverse(base.bodies[J.a].q) * (x - base.bodies[J.a].com);
            J.lb = QuaternionD::Inverse(base.bodies[J.b].q) * (x - base.bodies[J.b].com);
            base.joints.push_back(J);
        }
    }
    std::vector<Wheel> wheels;
    for (Part* p : v.parts) {
        ModuleWheelBase* w = WheelOf(*p);
        if (w == nullptr || !w->IsWheelSetUp() || w->Wheel() == nullptr || w->Wheel()->wheelCollider == nullptr || index.count(p) == 0) continue;
        auto* c = w->Wheel()->wheelCollider;
        Wheel x{p, c->wheelColliderData, index[p], gGrounded.count(p) ? gStep - gGrounded[p] + 1 : 0, {}, {}};
        const PartPhysicsState& old = gPrevious.at(p);
        x.local = QuaternionD::Inverse(old.rotation) * (vp.PhysicsFromTransform(Vector3d(c->cachedTransform->position)) - old.centerOfMass);
        x.rot = QuaternionD::Inverse(old.rotation) * QuaternionD(c->cachedTransform->rotation);
        wheels.push_back(x);
    }
    std::vector<BodyId> own;
    for (size_t c = 0; c < vp.ClusterCount(); ++c) own.push_back(vp.ClusterBody(c));
    // what touches static geometry after this step: a plane at the contact, against the part's own body, without friction
    struct Wall {
        int body;
        Vector3d local, surface, normal;
    };
    std::vector<Wall> walls;
    for (const auto& e : host.World().ContactEvents()) {
        if (e.kind == PhysicsWorld::ContactEvent::Kind::Exit || !e.otherStatic || vp.ClusterOfBody(e.body1) < 0) continue;
        Part* p = vp.PartAt(e.sub1);
        if (index.count(p) == 0) continue;
        const Body& b = base.bodies[static_cast<size_t>(index[p])];
        walls.push_back({index[p], QuaternionD::Inverse(b.q) * (e.point - b.com), e.point + e.normal * static_cast<double>(e.depth), e.normal});
        std::printf("  contact of %s: depth %.4f normal.up %.2f v.n %.2f\n", Name(p).c_str(), e.depth, Vector3d::Dot(e.normal, v.upAxis), Vector3d::Dot(e.v1, e.normal));
    }
    const Vector3d g = v.upAxis * -9.7649;  // the step-to-step change of vy in free fall in this probe's own output
    std::printf("SINGLE BODIES after step %d: %zu bodies, %zu joints, %zu wheels\n", gStep, base.bodies.size(), base.joints.size(), wheels.size());
    // one step of the single bodies: gravity, the wheels' native law against the real ground, the solver; returns the number of active stops
    auto advance = [&](Solver& s, std::vector<Wheel>& ws, bool rows) {
        for (Body& b : s.bodies) b.force = g * b.mass, b.moment = Vector3d();
        std::vector<StopRow> stops;
        for (Wheel& w : ws) {
            if (w.since >= 3 && springs[0] > 0.0f && w.wc.suspensionSpring.spring < 10.0f) w.wc.suspensionSpring.spring = springs[0], w.wc.suspensionSpring.damper = springs[1];
            else if (w.since >= 4 && springs[2] > 0.0f && w.wc.suspensionSpring.spring == springs[0]) w.wc.suspensionSpring.spring = springs[2], w.wc.suspensionSpring.damper = springs[3];
            Body& b = s.bodies[w.body];
            VPX::NativeTransform t;
            t.position = vp.TransformFromPhysics(b.com + b.q * w.local);
            t.rotation = (b.q * w.rot).ToQuaternionf();
            const auto geo = VPX::ComputeNativeWheelGeometry(w.wc, t);
            const auto hit = host.World().RayCastIgnoring(vp.PhysicsFromTransform(Vector3d(geo.rayOrigin)), Vector3d(geo.rayDir), geo.rayLength, PhysicsWorld::kLayerAll, own);
            static VPX::Collider ground;
            VPX::NativeGroundQuery q;
            if (hit.hit) q.hit = true, q.distance = static_cast<float>(hit.distance), q.point = vp.TransformFromPhysics(hit.point), q.normal = hit.normal.ToVector3f(), q.collider = &ground;
            VPX::NativeChassis ch;
            ch.centerOfMass = vp.TransformFromPhysics(b.com), ch.velocity = b.v.ToVector3f(), ch.angularVelocity = b.w.ToVector3f();
            const auto st = VPX::SimulateNativeWheel(w.wc, geo, q, ch, w.wc.physx, 0.02f);
            VPX::CommitNativeWheel(w.wc, st);
            if (!st.grounded) continue;
            ++w.since;
            const Vector3d fp = vp.PhysicsFromTransform(Vector3d(st.forcePoint));
            b.force = b.force + Vector3d(st.force);
            b.moment = b.moment + Vector3d::Cross(fp - b.com, Vector3d(st.force));
            if (st.limitActive) stops.push_back({w.body, Vector3d(st.limitDir).normalized() * -1.0, vp.PhysicsFromTransform(Vector3d(st.limitPoint)), st.limitError});
        }
        for (const Wall& w : walls) {
            const Body& b = s.bodies[static_cast<size_t>(w.body)];
            const Vector3d x = b.com + b.q * w.local;
            stops.push_back({w.body, w.normal, x, Vector3d::Dot(w.surface - x, w.normal)});
        }
        if (rows) ClusterRows(vp, stops, g);
        s.Step(0.02, stops);
    };
    // WPFIX18_DUMP=<file>: bodies, forces of the last step, joints and the loads kspcore gave them (for loads_statics.py; keep it out of the repository)
    if (const char* dump = std::getenv("WPFIX18_DUMP")) {
        if (std::FILE* f = std::fopen(dump, "w")) {
            const Vector3d gs = v.upAxis * -9.7649;
            std::fprintf(f, "G %.17g %.17g %.17g\n", gs.x, gs.y, gs.z);
            for (size_t i = 0; i < base.bodies.size(); ++i) {
                base.bodies[i].Prepare();
                const Body& b = base.bodies[i];
                const size_t pi = static_cast<size_t>(vp.PartIndex(*owner[i]));
                const Vector3d F = vp.StepExternalForces()[pi], M = vp.StepExternalMoments()[pi];
                std::fprintf(f, "B %zu %s %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n", i, Name(owner[i]).c_str(), b.mass, b.com.x, b.com.y, b.com.z, F.x, F.y, F.z, M.x,
                             M.y, M.z);
                std::fprintf(f, "I %zu", i);
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c) std::fprintf(f, " %.17g", b.ii.m[r][c]);
                std::fprintf(f, "\n");
            }
            for (size_t k = 0; k < base.joints.size(); ++k) {
                const Joint& J = base.joints[k];
                const PartJointSpec& js = vp.Joints()[J.source];
                const Vector3d x = base.bodies[J.a].com + base.bodies[J.a].q * J.la;
                const auto& L = vp.JointLoads()[J.source];
                std::fprintf(f, "J %zu %s %d %d %.17g %.17g %.17g %.17g %.9g %.9g %.9g %.9g\n", J.source, js.kind == JointKind::Attach ? "attach" : "strut", J.a, J.b, x.x, x.y, x.z,
                             J.stiffness, js.breakForce, js.breakTorque, L.maxForce, L.maxTorque);
            }
            std::fclose(f);
        }
    }
    // WPFIX18_LONG=<steps>: a vessel at rest: every attach joint's load averaged over the last 50 steps, beside the graph solve's of this step
    if (const char* longRun = std::getenv("WPFIX18_LONG")) {
        const char* dampText = std::getenv("WPFIX18_DAMP");
        const double damp = dampText != nullptr ? std::atof(dampText) : 1.0;
        for (int variant = 0; variant < 2; ++variant)
            for (int n : {10, 50, 200, 1000, 5000}) {
                if (n > 200 && variant == 1) continue;
                Solver s = base;
                s.positionIterations = n, s.order = variant;
                std::vector<Wheel> ws = wheels;
                std::vector<double> f(vp.Joints().size(), 0.0), t(f.size(), 0.0);
                const int steps = std::atoi(longRun);
                for (int k = 0; k < steps; ++k) {
                    advance(s, ws, false);
                    // WPFIX18_DAMP=<factor>: the velocities of all bodies times this factor every step (a way to the state of rest, no physics)
                    if (damp < 1.0)
                        for (Body& b : s.bodies) b.v = b.v * damp, b.w = b.w * damp;
                    if (k < steps - 50) continue;
                    std::vector<double> fs(f.size(), 0.0), ts(f.size(), 0.0);
                    for (const Joint& J : s.joints) fs[J.source] = std::max(fs[J.source], J.force), ts[J.source] = std::max(ts[J.source], J.torque);
                    for (size_t j = 0; j < f.size(); ++j) f[j] += fs[j] / 50.0, t[j] += ts[j] / 50.0;
                }
                double drift = 0.0, speed = 0.0;
                for (size_t i = 0; i < s.bodies.size(); ++i) drift = std::max(drift, (s.bodies[i].com - base.bodies[i].com).magnitude()), speed = std::max(speed, s.bodies[i].v.magnitude());
                std::printf("LONG %d iterations, order %d: largest displacement %.3f m, speed %.3f m/s\n", n, variant, drift, speed);
                for (size_t j = 0; j < f.size(); ++j) {
                    const PartJointSpec& js = vp.Joints()[j];
                    if (vp.JointCut(j) || !vp.JointLoads()[j].valid) continue;
                    std::printf("J%d.%d %zu %s %.4f kN %.1f / %.1f, graph %.1f; kNm %.1f / %.1f, graph %.1f; %s -> %s\n", n, variant, j, js.kind == JointKind::Attach ? "attach" : "strut",
                                std::max(f[j] / js.breakForce, t[j] / js.breakTorque), f[j], js.breakForce, vp.JointLoads()[j].maxForce, t[j], js.breakTorque, vp.JointLoads()[j].maxTorque,
                                Name(js.child).c_str(), Name(js.parent).c_str());
                }
            }
        return;
    }
    // variants: the two row orders with KSP's joints, then the joints' angles locked (the rigid cluster's assumption)
    for (int variant = 0; variant < 3; ++variant)
        for (int n : {4, 10, 50, 200, 1000, 5000}) {
            Solver s = base;
            s.positionIterations = n, s.order = variant == 1 ? 1 : 0;
            if (variant == 2)
                for (Joint& J : s.joints) J.stiffness = 0.0;
            std::vector<Wheel> ws = wheels;
            std::printf("  %s, %d iterations:", variant == 0 ? "KSP joints" : variant == 1 ? "KSP joints, rows reversed" : "angles locked", n);
            double worst = 0.0;
            std::string worstName;
            std::map<Part*, std::vector<std::pair<size_t, std::pair<double, double>>>> wheelLoads;
            for (int k = 1; k <= 12; ++k) {
                advance(s, ws, variant == 0 && n == 4 && k == 1);
                double top = 0.0;
                size_t at = 0;
                for (size_t j = 0; j < s.joints.size(); ++j) {
                    const PartJointSpec& js = vp.Joints()[s.joints[j].source];
                    if (js.kind != JointKind::Attach) continue;
                    wheelLoads[js.child].push_back({j, {s.joints[j].force, s.joints[j].torque}});
                    const double r = std::max(s.joints[j].force / js.breakForce, s.joints[j].torque / js.breakTorque);
                    if (r > top) top = r, at = j;
                }
                double stretch = 0.0;
                for (const Joint& J : s.joints)
                    stretch = std::max(stretch, ((s.bodies[J.a].com + s.bodies[J.a].q * J.la) - (s.bodies[J.b].com + s.bodies[J.b].q * J.lb)).magnitude());
                std::printf(" %.2f(%.0f,%.3f)", top, s.stopForce, stretch);
                if (top > worst) {
                    const PartJointSpec& js = vp.Joints()[s.joints[at].source];
                    worst = top;
                    worstName = "step +" + std::to_string(k) + " " + Name(js.child) + " -> " + Name(js.parent) + " force " + std::to_string(s.joints[at].force) + " of " +
                                std::to_string(js.breakForce) + " torque " + std::to_string(s.joints[at].torque) + " of " + std::to_string(js.breakTorque);
                }
            }
            std::printf("\n      most loaded: %.3f %s\n", worst, worstName.c_str());
            for (const Wheel& w : ws) {
                double f = 0.0, t = 0.0;
                for (const auto& [j, load] : wheelLoads[w.part]) f = std::max(f, load.first), t = std::max(t, load.second), (void)j;
                std::printf("      %s: largest attach joint force %.1f torque %.1f\n", Name(w.part).c_str(), f, t);
            }
        }
}

// how the craft was set down: every part's origin in the root's axes, and its height over the static surface found from 60 m above it
void Placement(VesselPhysicsHost& host) {
    for (const auto& b : host.Bindings()) {
        Vessel* v = b->VesselPtr();
        if (v == nullptr || v->rootPart == nullptr) continue;
        std::vector<BodyId> own;
        for (size_t c = 0; c < b->ClusterCount(); ++c) own.push_back(b->ClusterBody(c));
        const Vector3d up = v->upAxis, root(v->rootPart->partTransform.position);
        const Vector3d f = QuaternionD(v->vesselTransform.rotation) * Vector3d(0.0, 1.0, 0.0), r = QuaternionD(v->vesselTransform.rotation) * Vector3d(1.0, 0.0, 0.0);
        for (Part* p : v->parts) {
            const Vector3d x(p->partTransform.position);
            const Vector3d o = b->PhysicsFromTransform(x);
            const auto hit = host.World().RayCastIgnoring(o + up * 60.0, up * -1.0, 200.0, PhysicsWorld::kLayerAll, own);
            std::printf("place %-30s ahead %7.2f right %7.2f above-root %6.2f over-ground %6.2f of %s%s\n", Name(p).c_str(), Vector3d::Dot(x - root, f),
                        Vector3d::Dot(x - root, r), Vector3d::Dot(x - root, up), hit.hit ? hit.distance - 60.0 : -1.0, hit.hit ? StaticName(hit.userData).c_str() : "-",
                        p == v->rootPart ? "  ROOT" : "");
        }
    }
}

void Observe(VesselPhysicsHost& host) {
    ++gStep;
    // WPFIX18_PLACE=<m>: the landed placement leaves the vessel at the height ShipConstruction.PutShipToGround gave it, this much higher
    static bool wrapped = false;
    if (const char* lift = std::getenv("WPFIX18_PLACE"); lift != nullptr && !wrapped) {
        wrapped = true;
        const double up = std::atof(lift);
        const auto original = Vessel::env.checkGroundCollision;
        Vessel::env.checkGroundCollision = [original, up](Vessel& v) {
            const Vector3d before(v.vesselTransform.position), com = v.CoMD;
            const bool ok = original ? original(v) : true;
            v.SetPosition(before + v.upAxis * up);
            v.CoMD = com + v.upAxis * up;
            std::printf("PLACED %s %.3f m above its editor height\n", v.vesselName.c_str(), up);
            return ok;
        };
    }
    static bool placed = false;
    if (!placed && !host.Bindings().empty()) placed = true, Placement(host);
    const auto contacts = host.World().StaticContacts();
    std::set<std::string> now;
    for (const auto& b : host.Bindings()) {
        Vessel* v = b->VesselPtr();
        if (v == nullptr) continue;
        const Vector3d up = v->upAxis;
        for (Part* p : v->parts)
            if (ModuleWheelBase* w = WheelOf(*p); w != nullptr && w->Wheel() != nullptr && w->Wheel()->wheelCollider != nullptr) {
                if (w->Wheel()->wheelCollider->wheelColliderData.isGrounded) gGrounded.emplace(p, gStep);
                else gGrounded.erase(p);
            }
        static const char* single = std::getenv("WPFIX18_SINGLE");
        if (single != nullptr && gStep == std::atoi(single)) {
            float sp[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            int at = 0;
            std::sscanf(single, "%d,%f,%f,%f,%f", &at, &sp[0], &sp[1], &sp[2], &sp[3]);
            SingleBodies(host, *b, *v, sp);
        }
        for (const auto& c : contacts)
            if (b->ClusterOfBody(c.body) >= 0) now.insert(Name(b->PartAt(c.subShapeUserData)));
        for (const auto& e : host.World().ContactEvents())
            if (e.kind == PhysicsWorld::ContactEvent::Kind::Enter && gStep <= 200 && b->ClusterOfBody(e.body1) >= 0)
                std::printf("step %d contact %s with %s depth %.3f normal.up %.2f v.n %.2f\n", gStep, Name(b->PartAt(e.sub1)).c_str(),
                            e.otherStatic ? StaticName(e.other).c_str() : "a part", e.depth, Vector3d::Dot(e.normal, up), Vector3d::Dot(e.v1, e.normal));
        const bool verbose = gStep >= gFrom && gStep <= gTo;
        if (verbose || !b->Breaks().empty()) {
            std::printf("step %d vessel %s: ignore %d gravity %.4f clusters %zu", gStep, v->vesselName.c_str(), v->IgnoreCollisionsFrames(), v->gravityMultiplier,
                        b->ClusterCount());
            for (size_t c = 0; c < b->ClusterCount() && c < 4; ++c)
                std::printf(" [%.2f t vy %.4f w %.4f]", b->ClusterMass(c), Vector3d::Dot(b->ClusterVelocity(c), up), b->ClusterAngularVelocity(c).magnitude());
            std::printf("\n");
            std::vector<std::pair<float, size_t>> top;
            for (size_t j = 0; j < b->JointLoads().size(); ++j)
                if (b->JointLoads()[j].valid && b->Joints()[j].kind == JointKind::Attach) top.emplace_back(b->JointLoads()[j].ratio, j);
            std::sort(top.rbegin(), top.rend());
            for (size_t k = 0; k < top.size() && k < 4; ++k) {
                const PartJointSpec& js = b->Joints()[top[k].second];
                const auto& L = b->JointLoads()[top[k].second];
                std::printf("      load %.3f %s -> %s force %.1f of %.1f torque %.1f of %.1f\n", L.ratio, Name(js.child).c_str(), Name(js.parent).c_str(), L.maxForce,
                            js.breakForce, L.maxTorque, js.breakTorque);
            }
            Wheels(*v, *b);
            std::vector<std::pair<double, size_t>> ext;
            for (size_t i = 0; i < b->StepExternalForces().size(); ++i) ext.emplace_back(b->StepExternalForces()[i].magnitude(), i);
            std::sort(ext.rbegin(), ext.rend());
            const Vector3d fwd = QuaternionD(v->vesselTransform.rotation) * Vector3d(0.0, 1.0, 0.0), rt = Vector3d::Cross(up, fwd);
            for (size_t k = 0; k < ext.size() && k < 4 && ext[k].first > 1.0; ++k) {
                const Vector3d f = b->StepExternalForces()[ext[k].second];
                std::printf("      external force on %-28s up %.1f forward %.1f side %.1f moment %.1f\n", Name(b->PartAt(ext[k].second)).c_str(), Vector3d::Dot(f, up),
                            Vector3d::Dot(f, fwd), Vector3d::Dot(f, rt), b->StepExternalMoments()[ext[k].second].magnitude());
            }
            const Vector3d sf = b->ClusterSupportForce(0), st = b->ClusterSupportTorque(0);
            std::printf("      not explained by the part forces: up %.1f forward %.1f side %.1f torque %.1f; solve %s, supports %zu\n", Vector3d::Dot(sf, up), Vector3d::Dot(sf, fwd),
                        Vector3d::Dot(sf, rt), st.magnitude(), b->LastSolve() == LoadSolve::Graph ? "graph" : "tree", b->SupportParts().size());
        }
        for (const auto& br : b->Breaks()) {
            ++gBreaks;
            const PartJointSpec& js = b->Joints()[br.joint];
            std::printf("  BREAK %d step %d: %s -> %s mode %d size %d x%d mask %u force %.1f of %.1f torque %.1f of %.1f, ignore %d\n", gBreaks, gStep, Name(js.child).c_str(),
                        Name(js.parent).c_str(), js.mode, js.nodeSize, js.internalJoints, br.mask, br.force, js.breakForce, br.torque, js.breakTorque,
                        v->IgnoreCollisionsFrames());
        }
    }
    gPrevious.clear();
    for (const auto& b : host.Bindings())
        if (Vessel* v = b->VesselPtr())
            for (Part* p : v->parts)
                if (b->PartIndex(*p) >= 0) gPrevious[p] = b->PartState(*p);
    if (now != gTouching) {
        std::printf("step %d touching static:", gStep);
        for (const std::string& s : now) std::printf(" %s", s.c_str());
        std::printf("\n");
        gTouching = now;
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft site [frames [from to]]\n", argv[0]);
        return 2;
    }
    const int n = argc > 7 ? std::atoi(argv[7]) : 150;
    if (argc > 9) {
        gFrom = std::atoi(argv[8]);
        gTo = std::atoi(argv[9]);
    }
    start_game(argc, argv, "spawn");
    gScenery = LoadSceneryColliders(std::string(argv[2]) + "/scenery/scenery_colliders.json");
    VesselPhysicsHost::stepObserver = Observe;
    if (std::getenv("WPFIX18_UNBREAKABLE") != nullptr) CheatOptions::UnbreakableJoints = true;
    log::SetSink([](log::Level, std::string_view m) {
        if (m.find("ground") != std::string_view::npos) std::printf("log (step %d): %.*s\n", gStep, static_cast<int>(m.size()), m.data());
    });
    CHECK(kspcore_game_launch_craft(sim, argv[5], argv[6]) == 1);
    frames(1);
    if (kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) != 1) {
        std::printf("launch failed: %s\n", kspcore_last_error());
        kspcore_game_shutdown();
        return 1;
    }
    frames(1);
    const uint32_t launched = snap()->vessels[0].part_count;
    frames(n);
    if (std::getenv("WPFIX18_RELOAD") != nullptr) {  // saved, loaded, as many frames again; the steps count on
        std::printf("RELOAD after step %d: %u parts, save %s\n", gStep, snap()->vessels[0].part_count, kspcore_game_quicksave(sim) == 1 ? "taken" : "refused");
        frames(1);
        CHECK(kspcore_game_quickload(sim) == 1);
        gGrounded.clear(), gPrevious.clear(), gTouching.clear();
        enter_flight();
        frames(n);
    }
    std::printf("RESULT %s %s: steps %d, breaks %d, parts %u of %u, vessels %u\n", argv[5], argv[6], gStep, gBreaks, snap()->vessels[0].part_count, launched,
                snap()->vessel_count);
    VesselPhysicsHost::stepObserver = nullptr;
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    return 0;
}
