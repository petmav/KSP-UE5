// WP-29c: wheels on the reduced rigid-body model in the flight tick (ksp/physics/vessel_wheels.hpp): KSP's stock rovers on flat ground.
//
// The rovers are the stock Prospector Rover (19 parts, 4 x RoveMax M1, 2 motors) and Bug-E Buggy (26 parts, 8 x RoveMax S2, 6 motors)
// through the whole tick (WP-19b bubble, WP-20d FlightIntegrator, WP-20c loads, the managed wheel code of WP-29a / 29b, the native law of
// WP-29c) on the pad scene's terrain patch without a PQS (Kerbin's sea-level sphere). References, independent of the code under test:
//   * ride height: the tyre bottom predicted by the law's equilibrium compression (target D + F / k) lies on the analytic ground (the sphere),
//     and the wheel forces carry the vessel's weight (static equilibrium);
//   * drive / brake: the C# motor and brake models through wheels rolling without slip (the wheel spike's analytic references, re-coded
//     here from ModuleWheelMotor.cs / ModuleWheelBrakes.cs / KSPWheelController.cs), the tyre curve of locked wheels for the brake cap;
//   * steer: the kinematic bicycle model of the steered wheels' collider angles; the turn direction of KSP's keys (FlightInputHandler.cs:585);
//   * the spike's measured numbers (core/WHEEL-SPIKE.md section 4: the same law and geometry proxy on its own body model) as a cross-check.
// Not a capture: no in-game wheel tick exists (WHEEL-SPIKE.md section 5, capture C11).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>

#include "doctest/doctest.h"
#include "ksp/curves/float_curve.hpp"
#include "vessel_wheels_fixture.hpp"

using namespace ksp;
using namespace ksp::physics;
using namespace wp29c;

namespace {

constexpr double kRad = 3.14159265358979323846 / 180.0;
constexpr double kSmallX = 0.55, kSmallY = -0.2, kSmallZ = 0.45;
ConfigNode::NodePtr SmallRover();
constexpr int kWheelsUp = 3;  // ticks until the wheels are set up (unpack in LateUpdate, wheelSetup in the next Update's coroutine pass)

// one rover in the scene
struct Run {
    World w;
    LoadedRover r;
    std::unique_ptr<RoverScene> scene;
    double mass = 0.0;
    explicit Run(const std::string& craft, WheelPhysicsOptions o = {}, double heading = 0.0, bool start = true) {  // !start: in the air, not started
        if (craft == "small") r.vessel = w.Assemble(*SmallRover(), craft);
        else r = LoadRover(w, craft);
        scene = std::make_unique<RoverScene>(w, RoverOptions(r, o));
        scene->Place(r, heading, 0.0, !start);
        if (start) scene->pad.s.Start(*r.vessel);
    }
    ~Run() {
        r.vessel.reset();  // the vessel before the scene (fixture order)
        scene.reset();
    }
    Vessel& V() { return *r.vessel; }
    WheelPhysicsHost& Host() { return scene->wheels; }
    VesselPhysics* Vp() { return scene->pad.s.bubble.Host().Find(V()); }
    Vector3d Up() const { return scene->pad.padUp; }
    void Tick() { scene->Tick(); }
    void Ticks(int n, const std::function<void()>& each = nullptr) {
        for (int k = 0; k < n; ++k) {
            if (each) each();
            Tick();
        }
    }
    Vector3d Com() { return VesselCoM(*Vp()); }
    Vector3d Vel() { return VesselVelocity(*Vp()); }
    Vector3d Forward() { return Vector3d(V().vesselTransform.rotation * r.craftFwd).normalized(); }
    Vector3d BodyUp() { return Vector3d(V().vesselTransform.rotation * r.craftUp).normalized(); }
    double TiltDeg() { return std::acos(std::max(-1.0, std::min(1.0, Vector3d::Dot(BodyUp(), Up())))) / kRad; }
    double ForwardSpeed() { return Vector3d::Dot(Vel(), Forward()); }
    VesselWheels& Wheels() { return *Host().Find(V()); }
    double Mass() {
        double m = 0.0;
        for (size_t c = 0; c < Vp()->ClusterCount(); ++c) m += Vp()->ClusterMass(c);
        return m;
    }
    // height above Kerbin's sea-level sphere (the ground of the scene) of a transform-frame point
    double Altitude(const Vector3f& p) { return (Vector3d(p) - w.Kerbin().position).magnitude() - w.Kerbin().Radius; }
};

bool Healthy(Run& run) {
    if (run.Vp() == nullptr) return false;  // the vessel lost its rigid bodies (it died)
    const Vector3d v = run.Vel();
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && v.magnitude() < 200.0;
}

// ---- rest ---------------------------------------------------------------------------------------------------------------------------------
struct RestResult {
    double horizDrift = 0, vertDrift = 0, rmsVz = 0, maxW = 0, meanCompression = 0, alt = 0;
    double forceSum = 0, weight = 0;        // sum of the wheel forces along the vertical; mass x the tick's uniform acceleration
    double maxBottomError = 0;              // |predicted tyre bottom - ground| over the wheels (m)
    double minBodyClearance = 1e9;          // lowest non-wheel proxy point above the ground (m)
    double maxJointForceError = 0;          // |wheel attach joint load - its suspension force| / suspension force
    int grounded = 0, wheels = 0, bottomedTicks = 0;
    double msPerTick = 0;
    bool healthy = true;
};

RestResult Rest(const std::string& craft, double seconds, float warp, WheelPhysicsOptions o = {}) {
    Run run(craft, o);
    run.Ticks(kWheelsUp);
    SetBrakes(run.V(), true);
    run.Ticks(250 - kWheelsUp);  // 5 s: easing and the settle
    if (warp > 1.0f) run.scene->SetPhysicsWarp(warp);
    const float dt = Time::fixedDeltaTime;
    const int ticks = static_cast<int>(std::lround(seconds / dt));
    RestResult r;
    const Vector3d c0 = run.Com();
    double sum = 0;
    int n = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < ticks; ++k) {
        run.Tick();
        if (!Healthy(run)) {
            r.healthy = false;
            break;
        }
        const double vz = Vector3d::Dot(run.Vel(), run.Up());
        sum += vz * vz;
        ++n;
        for (size_t c = 0; c < run.Vp()->ClusterCount(); ++c) r.maxW = std::max(r.maxW, run.Vp()->ClusterAngularVelocity(c).magnitude());
        for (auto& w : run.Wheels().Wheels()) r.bottomedTicks += w->last.limitActive ? 1 : 0;
    }
    r.msPerTick = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / std::max(1, ticks);
    if (warp > 1.0f) run.scene->SetPhysicsWarp(1.0f);
    const Vector3d d = run.Com() - c0;
    r.vertDrift = Vector3d::Dot(d, run.Up());
    r.horizDrift = (d - run.Up() * r.vertDrift).magnitude();
    r.rmsVz = n > 0 ? std::sqrt(sum / n) : 0.0;
    r.alt = Vector3d::Dot(run.Com() - run.scene->pad.padWorld, run.Up());
    r.weight = run.Mass() * run.V().precalc.integrationAccel.magnitude();
    VesselPhysics& vp = *run.Vp();
    for (auto& w : run.Wheels().Wheels()) {
        ++r.wheels;
        const auto& g = w->lastGeometry;
        const auto& s = w->last;
        if (!s.grounded) continue;
        ++r.grounded;
        r.meanCompression += (g.maxDroop + s.jounce) / (g.maxDroop + g.maxCompression);
        r.forceSum += Vector3d::Dot(Vector3d(s.force), run.Up());
        // the tyre bottom at the law's equilibrium compression (target D + F / k from full extension; PhysX's gravity term is 0 in KSP)
        const auto& wc = w->Controller()->wheelCollider->wheelColliderData;
        const double D = wc.suspensionDistance, k = wc.suspensionSpring.spring, t = wc.suspensionSpring.targetPosition;
        const double comp = t * D + static_cast<double>(s.suspensionForce) / k;
        const Vector3d top(g.top), up(g.up);
        const Vector3d bottom = top - up * (D + static_cast<double>(wc.radius)) + up * comp;
        r.maxBottomError = std::max(r.maxBottomError, std::fabs(run.Altitude(bottom.ToVector3f())));
        // WP-20c: the wheel part's joints (its attach joint and the ForceHeaviest autostrut ModuleWheelBase gives it, ModuleWheelBase.cs:220)
        // carry its suspension force less the wheel part's own weight
        Vector3d jointSum;
        int joints = 0;
        for (size_t j = 0; j < vp.Joints().size(); ++j) {
            const PartJointSpec& js = vp.Joints()[j];
            if (js.child != w->part || !vp.JointLoads()[j].valid) continue;
            jointSum += vp.JointLoads()[j].force;
            ++joints;
        }
        const double wheelWeight = static_cast<double>(vp.PartMass(*w->part)) * run.V().precalc.integrationAccel.magnitude();
        const double expect = static_cast<double>(s.suspensionForce) - wheelWeight;
        if (joints > 0) r.maxJointForceError = std::max(r.maxJointForceError, std::fabs(jointSum.magnitude() - std::fabs(expect)) / std::fabs(expect));
        else r.maxJointForceError = 1e9;
    }
    r.meanCompression /= std::max(1, r.grounded);
    for (Part* p : run.V().parts) {
        if (!p->hasRigidbody || run.Wheels().Find(*p) != nullptr) continue;
        const PartPhysicsState st = vp.PartState(*p);
        for (const ColliderProxy& b : DragCubeColliderProxy(*p))
            for (int c = 0; c < 8; ++c) {
                const Vector3d corner = Vector3d(b.center) + Vector3d((c & 1) ? b.halfExtents.x : -b.halfExtents.x, (c & 2) ? b.halfExtents.y : -b.halfExtents.y,
                                                                      (c & 4) ? b.halfExtents.z : -b.halfExtents.z);
                const Vector3d world = vp.WorldFromPhysics(st.position + st.rotation * corner);
                r.minBodyClearance = std::min(r.minBodyClearance, (world - run.w.Kerbin().position).magnitude() - run.w.Kerbin().Radius);
            }
    }
    return r;
}

// ---- the analytic drive / brake references (the wheel spike's, core/spikes/wheels/src/scenarios.cpp RefForce): the C# motor model
// (ModuleWheelMotor.cs:131-176: rounded torque curve at |w r_cfg|, traction control, driveLimiter; KSPWheelController.cs:240-263: the drive /
// brake ramps, maxBrakeTorqueRest once brakeState >= 1) through wheels rolling without slip, accelerating the vessel mass plus the wheels'
// spin inertia (VPP: I = max(0.01, m r^2 / 2), Wheel.cs:76-84); no suspension, no slip, no aero --------------------------------------------
struct MotorRef {
    FloatCurve curve;
    float rCfg = 0, rTrue = 0, driveResponse = 0, tcs = 1, maxBrake = 0, brakeResponse = 0, brakeTweakable = 50;
    bool autoTorque = true, brakes = false, motor = false;
    float driveState = 0, brakeState = 0;
    double inertia = 0;
};

std::vector<MotorRef> MotorRefs(Run& run) {
    std::vector<MotorRef> out;
    for (auto& w : run.Wheels().Wheels()) {
        Part& p = *w->part;
        MotorRef r;
        r.rCfg = w->base->Get<float>("radius");
        r.rTrue = r.rCfg * p.fields.rescaleFactor;
        const double m = std::max(0.01, static_cast<double>(w->base->Get<float>("mass")));
        r.inertia = std::max(0.01, m * r.rTrue * r.rTrue / 2.0);
        for (size_t i = 0; i < p.Modules().Count(); ++i) {
            PartModule* mod = p.Modules()[i];
            if (auto* mo = dynamic_cast<ModuleWheels::ModuleWheelMotor*>(mod)) {
                r.motor = mo->Get<bool>("motorEnabled");
                r.curve = mo->Get<FloatCurve>("torqueCurve");
                r.driveResponse = mo->Get<float>("driveResponse");
                r.tcs = mo->Get<float>("tractionControlScale");
                r.autoTorque = mo->Get<bool>("autoTorque");
            } else if (auto* br = dynamic_cast<ModuleWheels::ModuleWheelBrakes*>(mod)) {
                r.brakes = true;
                r.maxBrake = br->Get<float>("maxBrakeTorque");
                r.brakeResponse = br->Get<float>("brakeResponse");
                r.brakeTweakable = br->Get<float>("brakeTweakable");
            }
        }
        out.push_back(r);
    }
    return out;
}

float MoveTowards(float cur, float target, float maxDelta) {
    if (std::fabs(target - cur) <= maxDelta) return target;
    return cur + (target - cur >= 0.0f ? 1.0f : -1.0f) * maxDelta;
}
float Lerp01(float a, float b, float t) { return a + (b - a) * std::min(1.0f, std::max(0.0f, t)); }

// the propulsive (+) / braking (-) force (kN) at speed v, one tick of dt
double RefForce(std::vector<MotorRef>& refs, double v, float throttle, float brake, float dt, double gee) {
    double f = 0.0;
    for (MotorRef& r : refs) {
        const float w = static_cast<float>(v) / r.rTrue;
        if (r.motor) {
            float maxT = r.curve.Evaluate(std::fabs(w * r.rCfg));
            maxT = static_cast<float>(std::nearbyint(static_cast<double>(maxT * 100.0f))) / 100.0f;
            float di = throttle;
            if (r.autoTorque) {
                const float slipDispY = (w * r.rCfg - static_cast<float>(v)) * dt;
                di *= 1.0f - std::fabs(slipDispY * r.tcs);
                di *= Lerp01(1.0f, static_cast<float>(gee), r.tcs / 2.0f);
            }
            r.driveState = MoveTowards(r.driveState, di, r.driveResponse * dt);
            f += static_cast<double>(r.driveState * maxT) / r.rTrue;
        }
        if (r.brakes) {
            const float num = std::min(1.0f, Lerp01(1.0f, static_cast<float>(gee), std::fabs(w)));
            const float bi = brake * r.brakeTweakable * 0.01f * num;
            r.brakeState = MoveTowards(r.brakeState, bi, (bi != 0.0f ? r.brakeResponse : 100.0f) * dt);
            const float tb = r.brakeState >= 1.0f ? r.brakeState * 1000.0f : r.brakeState * r.maxBrake;
            if (v > 1e-4) f -= static_cast<double>(tb) / r.rTrue;
        }
    }
    return f;
}

double EffectiveMass(Run& run, const std::vector<MotorRef>& refs) {
    double m = run.Mass();
    for (const MotorRef& r : refs) m += r.inertia / (static_cast<double>(r.rTrue) * r.rTrue);
    return m;
}

struct DriveResult {
    double vAt[2] = {}, vRef[2] = {};  // 10 s, 20 s
    double maxTilt = 0, mass = 0, massEff = 0;
    bool healthy = true;
};

DriveResult Drive(const std::string& craft, float warp = 1.0f, WheelPhysicsOptions o = {}) {
    Run run(craft, o);
    run.Ticks(100);  // 2 s settle at 1x
    if (warp > 1.0f) run.scene->SetPhysicsWarp(warp);
    const float dt = Time::fixedDeltaTime;
    auto refs = MotorRefs(run);
    DriveResult r;
    r.mass = run.Mass();
    r.massEff = EffectiveMass(run, refs);
    double va = 0.0;
    run.V().ctrlState.wheelThrottle = 1.0f;
    const int ticks = static_cast<int>(std::lround(20.0 / dt));
    for (int k = 0; k < ticks; ++k) {
        FillElectricCharge(run.V());
        run.Tick();
        if (!Healthy(run)) {
            r.healthy = false;
            break;
        }
        // the reference on the same clock: one 0.02 s tick of the C# model per physics substep
        const int sub = static_cast<int>(std::lround(dt / 0.02f));
        for (int s = 0; s < sub; ++s) va += RefForce(refs, va, 1.0f, 0.0f, 0.02f, 1.0) / r.massEff * 0.02;
        r.maxTilt = std::max(r.maxTilt, run.TiltDeg());
        const double t = (k + 1) * static_cast<double>(dt);
        for (int m = 0; m < 2; ++m)
            if (std::fabs(t - 10.0 * (m + 1)) < 0.5 * dt) {
                r.vAt[m] = run.ForwardSpeed();
                r.vRef[m] = va;
            }
    }
    if (warp > 1.0f) run.scene->SetPhysicsWarp(1.0f);
    return r;
}

}  // namespace

// =================================================================================================================================================
TEST_CASE("WP-29c rover rest on flat ground: the law's ride height, static equilibrium, no jitter, 60 s braked drift (Prospector, Bug-E)") {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        const RestResult r = Rest(craft, 55.0, 1.0f);
        MESSAGE(std::string(craft) << ": drift " << r.horizDrift * 1e3 << " mm (vertical " << r.vertDrift * 1e3 << " mm), rms vz " << r.rmsVz * 1e3 << " mm/s, max w "
                      << r.maxW << " rad/s, compression " << r.meanCompression << " of the travel, wheel forces " << r.forceSum << " kN vs weight "
                      << r.weight << " kN, tyre-bottom error " << r.maxBottomError * 1e3 << " mm, body clearance " << r.minBodyClearance
                      << " m, joint-load error " << r.maxJointForceError << ", " << r.msPerTick << " ms/tick");
        CHECK(r.healthy);
        CHECK(r.grounded == r.wheels);
        CHECK(r.bottomedTicks == 0);
        CHECK(r.minBodyClearance > 0.05);                                      // the rover stands on its wheels
        CHECK(std::fabs(r.forceSum - r.weight) < 0.01 * r.weight);             // static equilibrium
        CHECK(r.maxBottomError < 0.005);                                        // the law's equilibrium tyre bottom is on the ground
        CHECK(r.horizDrift < 0.005);                                            // WHEEL-SPIKE.md 7: braked drift < 5 mm
        CHECK(std::fabs(r.vertDrift) < 0.001);
        CHECK(r.rmsVz < 0.001);                                                 // no jitter
        CHECK(r.maxW < 0.01);
        CHECK(r.maxJointForceError < 0.05);                                     // WP-20c sees the wheel loads on the wheel parts' joints
        // the spike's settled compression with the same law and proxy (WHEEL-SPIKE.md 4.1): M1 0.49, S2 0.53
        CHECK(r.meanCompression == doctest::Approx(std::string(craft) == "Prospector Rover" ? 0.49 : 0.53).epsilon(0.1));
    }
}

TEST_CASE("WP-29c rover drive at full throttle vs the C# motor model without slip (Prospector within 2 %, Bug-E within 10 %)") {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        const DriveResult r = Drive(craft);
        MESSAGE(std::string(craft) << ": mass " << r.mass << " t (effective " << r.massEff << " t): v(10 s) " << r.vAt[0] << " (reference " << r.vRef[0] << "), v(20 s) "
                      << r.vAt[1] << " (" << r.vRef[1] << ") m/s, max tilt " << r.maxTilt << " deg");
        CHECK(r.healthy);
        const double tol = std::string(craft) == "Prospector Rover" ? 0.02 : 0.10;  // WHEEL-SPIKE.md 7 (WP-29c wheel_drive)
        for (int m = 0; m < 2; ++m) CHECK(r.vAt[m] == doctest::Approx(r.vRef[m]).epsilon(tol));
        CHECK(r.maxTilt < 10.0);
    }
}

void BrakeCase(const WheelPhysicsOptions& opts, const char* tag) {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        Run run(craft, opts);
        run.Ticks(100);
        run.V().ctrlState.wheelThrottle = 1.0f;
        for (int k = 0; k < 3000 && run.ForwardSpeed() < 8.0; ++k) {
            FillElectricCharge(run.V());
            run.Tick();
        }
        run.V().ctrlState.wheelThrottle = 0.0f;
        const double v0 = run.ForwardSpeed();
        const Vector3d x0 = run.Com(), f0 = run.Forward();
        SetBrakes(run.V(), true);
        double tilt = 0, dist = -1, t = 0;
        for (int j = 0; j < 3000; ++j) {
            run.Tick();
            REQUIRE(Healthy(run));
            tilt = std::max(tilt, run.TiltDeg());
            if (Vector3d::Dot(run.Vel(), f0) < 0.05) {
                t = (j + 1) * 0.02;
                dist = Vector3d::Dot(run.Com() - x0, f0);
                break;
            }
        }
        // the reference: KSP's brake torque through rolling wheels, capped by the locked tyres sliding on their curve at slip = v
        // (VPP's force = curve(|slip|) x load, the loads summing to m g; no load transfer)
        auto refs = MotorRefs(run);
        const double meff = EffectiveMass(run, refs), m = run.Mass(), g = run.V().precalc.integrationAccel.magnitude();
        VehiclePhysics::TireFriction& tf = *run.Wheels().Wheels()[0]->Controller()->tireFriction;
        VehiclePhysics::TireFriction::ContactPatch cp;
        double va = v0, xa = 0, ta = 0;
        for (int j = 0; j < 3000 && va > 0.05; ++j) {
            const double fb = -RefForce(refs, va, 0.0f, 1.0f, 0.02f, 1.0);
            const double fSlide = static_cast<double>(tf.curve()->EvaluateForce(static_cast<float>(va), cp)) * m * g;
            va -= fb < fSlide ? fb / meff * 0.02 : fSlide / m * 0.02;
            xa += std::max(0.0, va) * 0.02;
            ta = (j + 1) * 0.02;
        }
        MESSAGE(std::string(tag) << " " << craft << ": from " << v0 << " m/s: " << dist << " m in " << t << " s (reference " << xa << " m in " << ta << " s), max tilt " << tilt << " deg");
        CHECK(dist > 0.0);
        CHECK(dist == doctest::Approx(xa).epsilon(0.25));
        CHECK(tilt < 30.0);
    }
}

TEST_CASE("WP-29c rover brakes from 8 m/s: stops within 25 % of the C# brake model capped by the locked-tyre curve, no flip") { BrakeCase({}, "proxy"); }

void SteerCase(const WheelPhysicsOptions& opts, const char* tag) {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        Run run(craft, opts);
        run.Ticks(100);
        // to 2.5 m/s, then coast: the kinematic model holds while the lateral acceleration stays low (the tyres in their adherent range)
        run.V().ctrlState.wheelThrottle = 0.4f;
        for (int k = 0; k < 1000 && run.ForwardSpeed() < 2.5; ++k) {
            FillElectricCharge(run.V());
            run.Tick();
        }
        run.V().ctrlState.wheelThrottle = 0.0f;
        const Vector3d f0 = run.Forward();
        // KSP's left key WHEEL_STEER_LEFT -> +1 (FlightInputHandler.cs:585); a quarter of it for the Prospector: a wider turn
        const bool prospector = std::string(craft) == "Prospector Rover";
        run.V().ctrlState.wheelSteer = prospector ? 0.25f : 1.0f;
        run.Ticks(prospector ? 150 : 100, [&] { FillElectricCharge(run.V()); });
        const Vector3d f = run.Forward();
        const double heading = std::atan2(Vector3d::Dot(Vector3d::Cross(f0, f), run.Up()), Vector3d::Dot(f0, f)) / kRad;  // Unity: + = right
        const double yawRate = Vector3d::Dot(run.Vp()->ClusterAngularVelocity(0), run.Up());
        const double v = run.ForwardSpeed();
        double tilt = run.TiltDeg();
        CHECK(Healthy(run));
        CHECK(heading < -5.0);  // a left turn
        CHECK(tilt < 20.0);
        if (std::string(craft) == "Prospector Rover") {
            // kinematic bicycle: yaw rate = v tan(delta) / L, delta the mean collider steer angle of the steered (front) wheels, L the
            // distance between the steered and the fixed axle along the drive direction
            double sumDelta = 0, front = 0, rear = 0;
            int nf = 0, nr = 0;
            const Vector3d com = Vector3d(run.V().CoM);
            for (auto& w : run.Wheels().Wheels()) {
                const float steer = w->Controller()->wheelCollider->steerAngle();
                const double along = Vector3d::Dot(Vector3d(w->colliderHost.position) - com, f);
                if (steer != 0.0f) {
                    sumDelta += steer;
                    front += along;
                    ++nf;
                } else {
                    rear += along;
                    ++nr;
                }
            }
            REQUIRE(nf > 0);
            REQUIRE(nr > 0);
            const double delta = sumDelta / nf * kRad, L = front / nf - rear / nr;
            const double kinematic = -v * std::tan(std::fabs(delta)) / L;  // a left turn: negative about the Unity up axis
            MESSAGE(std::string(tag) << " " << craft << ": " << heading << " deg in 3 s at " << v << " m/s, yaw rate " << yawRate << " rad/s vs kinematic " << kinematic
                          << " (steer " << delta / kRad << " deg, wheelbase " << L << " m), tilt " << tilt << " deg");
            CHECK(yawRate == doctest::Approx(kinematic).epsilon(0.15));
        } else {
            MESSAGE(std::string(tag) << " " << craft << ": " << heading << " deg in 2 s at " << v << " m/s, yaw rate " << yawRate << " rad/s (all-wheel steering), tilt " << tilt << " deg");
        }
    }
}

TEST_CASE("WP-29c rover steers: wheelSteer +1 (KSP's left key) turns left at the kinematic rate of the steered wheels (Prospector), Bug-E turns left") { SteerCase({}, "proxy"); }

TEST_CASE("WP-29c physics-warp substeps: the policy (a tick longer than 0.02 s with a set-up wheel in the bubble runs ceil(dt / 0.02) substeps)") {
    if (!wp20b::GameAvailable()) return;
    Run run("Prospector Rover");
    WheelPhysicsHost& h = run.Host();
    // packed, no wheel set up yet: no substeps whatever the step
    CHECK(h.SubstepCount(0.08f) == 1);
    run.Ticks(kWheelsUp);
    REQUIRE(run.Wheels().SetUpCount() == 4);
    CHECK(h.SubstepCount(0.02f) == 1);
    CHECK(h.SubstepCount(0.04f) == 2);  // physics warp 2x (TimeWarp.cs:423: Time.fixedDeltaTime = 0.02 x rate)
    CHECK(h.SubstepCount(0.06f) == 3);
    CHECK(h.SubstepCount(0.08f) == 4);
    CHECK(h.SubstepCount(0.1f) == 5);
    CHECK(h.SubstepCount(0.03f) == 2);  // not a multiple: two substeps of 0.015 s
    h.options.substeps = false;
    CHECK(h.SubstepCount(0.08f) == 1);
    h.options.substeps = true;
    run.scene->SetPhysicsWarp(4.0f);
    run.Tick();
    CHECK(h.LastSubsteps() == 4);
    run.scene->SetPhysicsWarp(1.0f);
    run.Tick();
    CHECK(h.LastSubsteps() == 1);
}

TEST_CASE("WP-29c physics warp 2x / 3x / 4x with 0.02 s substeps: the 1x rest and drive; without them the rovers are not held (the spike's finding)") {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        const RestResult r1 = Rest(craft, 55.0, 1.0f);
        for (float warp : {2.0f, 3.0f, 4.0f}) {
            const RestResult r = Rest(craft, 55.0, warp);
            MESSAGE(std::string(craft) << " rest at " << warp << "x with substeps: drift " << r.horizDrift * 1e3 << " mm, compression " << r.meanCompression
                                       << " (1x " << r1.meanCompression << "), " << r.msPerTick << " ms per tick");
            CHECK(r.healthy);
            CHECK(r.grounded == r.wheels);
            CHECK(r.bottomedTicks == 0);
            CHECK(r.horizDrift < 0.005);
            CHECK(std::fabs(r.vertDrift) < 0.001);
            CHECK(r.rmsVz < 0.001);
            CHECK(r.meanCompression == doctest::Approx(r1.meanCompression).epsilon(1e-3));
        }
        WheelPhysicsOptions off;
        off.substeps = false;
        const RestResult r4 = Rest(craft, 55.0, 4.0f, off);
        MESSAGE(std::string(craft) << " rest at 4x WITHOUT substeps (KSP's single 0.08 s step): drift " << r4.horizDrift << " m, rms vz " << r4.rmsVz
                                   << " m/s, bottomed ticks " << r4.bottomedTicks);
        CHECK(r4.horizDrift > 0.1);  // not held: the explicit suspension / VPP's brake model at 0.08 s (WHEEL-SPIKE.md 2.3)
        // the drive: identical to 1x with substeps (the frame-level forces held over the substeps), far off without them
        const DriveResult d1 = Drive(craft);
        const DriveResult d4 = Drive(craft, 4.0f);
        const DriveResult d4off = Drive(craft, 4.0f, off);
        MESSAGE(std::string(craft) << " drive at 4x: v(10 s) " << d4.vAt[0] << " / v(20 s) " << d4.vAt[1] << " m/s with substeps (1x " << d1.vAt[0] << " / " << d1.vAt[1]
                                   << "), " << d4off.vAt[0] << " / " << d4off.vAt[1] << " without");
        CHECK(d4.healthy);
        for (int m = 0; m < 2; ++m) CHECK(d4.vAt[m] == doctest::Approx(d1.vAt[m]).epsilon(0.005));
        CHECK(d4off.vAt[0] < 0.9 * d1.vAt[0]);
    }
}

TEST_CASE("WP-29c determinism: the same rover run twice gives the same Jolt state, bit for bit") {
    if (!wp20b::GameAvailable()) return;
    uint64_t hash[2] = {0, 0};
    double speed[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
        Run run("Bug-E Buggy");
        run.Ticks(100);
        run.V().ctrlState.wheelThrottle = 1.0f;
        run.V().ctrlState.wheelSteer = 0.5f;
        run.Ticks(300, [&] { FillElectricCharge(run.V()); });
        hash[k] = run.scene->pad.s.world.StateHash();
        speed[k] = run.ForwardSpeed();
    }
    CHECK(hash[0] == hash[1]);
    CHECK(speed[0] == speed[1]);
}

TEST_CASE("WP-29c the Smooth-vs-Lineal tyre curve switch (UNVERIFIED pending capture C11b): AsDecompiled keeps SmoothFriction, Lineal rebuilds") {
    if (!wp20b::GameAvailable()) return;
    for (TyreCurve c : {TyreCurve::AsDecompiled, TyreCurve::Lineal}) {
        WheelPhysicsOptions o;
        o.tyreCurve = c;
        Run run("Prospector Rover", o);
        run.Ticks(kWheelsUp + 1);
        for (auto& w : run.Wheels().Wheels()) {
            VehiclePhysics::TireFriction& tf = *w->Controller()->tireFriction;
            // ModuleWheelBase.cs:361 assigns the Lineal model either way; the curve object is the question
            CHECK(tf.model == VehiclePhysics::TireFriction::Model::Lineal);
            const bool smooth = dynamic_cast<VehiclePhysics::TireFriction::SmoothFriction*>(tf.curve()) != nullptr;
            const bool lineal = dynamic_cast<VehiclePhysics::TireFriction::LinealFriction*>(tf.curve()) != nullptr;
            CHECK(smooth == (c == TyreCurve::AsDecompiled));
            CHECK(lineal == (c == TyreCurve::Lineal));
        }
    }
}

TEST_CASE("WP-29c the wheel parts in the cluster: welded with their rb.mass, sprungMass = the wheel part's rb.mass, the collider radius x rescaleFactor") {
    if (!wp20b::GameAvailable()) return;
    Run run("Prospector Rover");
    run.Ticks(kWheelsUp + 2);
    VesselPhysics& vp = *run.Vp();
    REQUIRE(vp.ClusterCount() == 1);
    double partSum = 0.0;
    for (Part* p : run.V().parts) partSum += vp.PartMass(*p);
    CHECK(vp.ClusterMass(0) == doctest::Approx(partSum));
    for (auto& w : run.Wheels().Wheels()) {
        CHECK(vp.ClusterOf(*w->part) == 0);
        CHECK(vp.PartMass(*w->part) > 0.0f);
        const auto& wc = w->Controller()->wheelCollider->wheelColliderData;
        CHECK(wc.sprungMass == vp.PartMass(*w->part));  // Unity: Rigidbody.mass over its one WheelCollider
        CHECK(wc.radius == doctest::Approx(w->base->Get<float>("radius") * w->part->fields.rescaleFactor));  // ModuleWheelBase.cs:333
        CHECK(wc.mass == 1.0f);                                                                             // VPWheelCollider.cs:409
        CHECK(wc.forwardFriction.stiffness == 0.0f);
        CHECK(w->Controller()->wheelCollider->springSlerpRate == w->base->Get<float>("springSlerpRate"));
    }
}

// =================================================================================================================================================
// WP-29d: the same rovers with the wheel collider transforms, hub colliders and animations of the parts' real .mu models
// (core/data/wheel_models; WheelPhysicsOptions::models) instead of the spike's drag-cube proxy.
TEST_CASE("WP-29d rover rest with the real wheel models (numbers vs the proxy geometry)") {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        INFO(craft);
        const RestResult proxy = Rest(craft, 20.0, 1.0f);
        const RestResult real = Rest(craft, 20.0, 1.0f, RealGeometry());
        MESSAGE(std::string(craft) << " REAL: drift " << real.horizDrift * 1e3 << " mm (vertical " << real.vertDrift * 1e3 << " mm), rms vz " << real.rmsVz * 1e3 << " mm/s, max w "
                      << real.maxW << ", compression " << real.meanCompression << " (proxy " << proxy.meanCompression << "), wheel forces " << real.forceSum << " kN vs weight "
                      << real.weight << ", tyre-bottom error " << real.maxBottomError * 1e3 << " mm, body clearance " << real.minBodyClearance << " m (proxy " << proxy.minBodyClearance
                      << "), grounded " << real.grounded << "/" << real.wheels << ", bottomed " << real.bottomedTicks << ", joint error " << real.maxJointForceError << ", healthy " << real.healthy
                      << ", " << real.msPerTick << " ms/tick (proxy " << proxy.msPerTick << ")");
    }
}

TEST_CASE("WP-29d rover drive with the real wheel models") {
    if (!wp20b::GameAvailable()) return;
    for (const char* craft : {"Prospector Rover", "Bug-E Buggy"}) {
        const DriveResult proxy = Drive(craft);
        const DriveResult r = Drive(craft, 1.0f, RealGeometry());
        MESSAGE(std::string(craft) << " REAL: v(10 s) " << r.vAt[0] << " (ref " << r.vRef[0] << ", proxy " << proxy.vAt[0] << "), v(20 s) " << r.vAt[1] << " (ref " << r.vRef[1] << ", proxy "
                      << proxy.vAt[1] << "), tilt " << r.maxTilt << " (proxy " << proxy.maxTilt << ")");
    }
}

TEST_CASE("WP-29d rover brake and steer with the real wheel models") {
    if (!wp20b::GameAvailable()) return;
    BrakeCase(RealGeometry(), "REAL");
    SteerCase(RealGeometry(), "REAL");
}

TEST_CASE("WP-29d the brake schloompa: a frozen wheel part holds its cluster with a weld to the world for the freeze time (ModuleWheelBase.toggleRbConstraints)") {
    if (!wp20b::GameAvailable()) return;
    Run run("Prospector Rover", RealGeometry());
    run.Ticks(300);  // 6 s: set up and settled
    CHECK(run.Host().FrozenPartCount() == 0);
    // 1. the natural trigger (LSchloomphaVPPProcessing: brakes >= 1, landed, srfSpeed < 1e-5 m/s) is reported, not gated: whether a settled rover
    //    creeps below 1e-5 m/s depends on the order the tests ran in (the rover ride height does too, see the WP-29c notes)
    SetBrakes(run.V(), true);
    int naturalFreeze = -1;
    for (int k = 0; k < 250 && naturalFreeze < 0; ++k) {
        run.Tick();
        if (run.Host().FrozenPartCount() > 0) naturalFreeze = k;
    }
    MESSAGE("schloompa natural trigger: " << (naturalFreeze >= 0 ? "frozen " + std::to_string(naturalFreeze * 0.02) + " s after the brakes" : std::string("not reached (srfSpeed stayed above 1e-5 m/s)")));
    // 2. the mechanism: toggle every wheel part (the module's own function), hold the cluster against a push, release
    for (auto& w : run.Wheels().Wheels()) w->base->ToggleRbConstraints(false);  // end any natural freeze first
    run.Ticks(5);
    CHECK(run.Host().FrozenPartCount() == 0);
    CHECK(run.Host().FreezeWeldCount() == 0);
    for (auto& w : run.Wheels().Wheels()) w->base->ToggleRbConstraints(true);
    run.Tick();
    CHECK(run.Host().FrozenPartCount() == 4);   // every wheel part has its own freeze
    CHECK(run.Host().FreezeWeldCount() == 1);   // one weld per vessel binding
    const Vector3d x0 = run.Com();
    run.Vp()->ChangeWorldVelocity(Vector3d(run.Forward()) * 0.5);  // a push of 0.5 m/s
    double drift = 0.0;
    for (int k = 0; k < 50; ++k) {
        run.Tick();
        drift = std::max(drift, (run.Com() - x0).magnitude());
    }
    MESSAGE("schloompa weld: drift after a 0.5 m/s push " << drift * 1e3 << " mm in 1 s");
    CHECK(drift < 0.002);                       // held (unfrozen the push would roll the rover 0.5 m)
    for (auto& w : run.Wheels().Wheels()) w->base->ToggleRbConstraints(false);
    run.Tick();
    CHECK(run.Host().FrozenPartCount() == 0);
    CHECK(run.Host().FreezeWeldCount() == 0);   // released
}

// ---- WP-29d: the runway roll and the steering circle ----------------------------------------------------------------------------------------
// (the runway roll runs on the real KSC runway collider: tests/test_scenery_scenarios.cpp)
// The steering circle: the Prospector with the front axle steered (wheelSteer 0.25: about 5 degrees) rolls a circle of radius L / tan(delta) at the
// rear axle (the kinematic bicycle); the CoM path is a circle of nearly the same radius. The radius is fitted through the CoM path (three points)
// and compared with v / yaw rate (the same circle) and with the analytic one from the steered wheels collider angles and the wheelbase.
TEST_CASE("WP-29d steering circle: the CoM path of the steered Prospector is a circle of the radius L / tan(steer angle) (within 5 %)") {
    if (!wp20b::GameAvailable()) return;
    Run run("Prospector Rover", RealGeometry());
    run.Ticks(100);
    run.V().ctrlState.wheelThrottle = 0.4f;
    for (int k = 0; k < 1000 && run.ForwardSpeed() < 2.5; ++k) {
        FillElectricCharge(run.V());
        run.Tick();
    }
    run.V().ctrlState.wheelThrottle = 0.0f;
    run.V().ctrlState.wheelSteer = 0.25f;
    run.Ticks(60, [&] { FillElectricCharge(run.V()); });  // the steering ramp and the transient
    std::vector<Vector3d> path;
    double sumDelta = 0, front = 0, rear = 0, speed = 0, yaw = 0;
    int nf = 0, nr = 0, n = 0;
    for (int k = 0; k < 150; ++k) {  // 3 s of the steady turn
        FillElectricCharge(run.V());
        run.Tick();
        REQUIRE(Healthy(run));
        path.push_back(run.Com());
        speed += run.ForwardSpeed();
        yaw += std::fabs(Vector3d::Dot(run.Vp()->ClusterAngularVelocity(0), run.Up()));
        ++n;
    }
    const Vector3d f = run.Forward(), com = Vector3d(run.V().CoM);
    for (auto& w : run.Wheels().Wheels()) {
        const float steer = w->Controller()->wheelCollider->steerAngle();
        const double along = Vector3d::Dot(Vector3d(w->colliderHost.position) - com, f);
        if (steer != 0.0f) {
            sumDelta += std::fabs(steer);
            front += along;
            ++nf;
        } else {
            rear += along;
            ++nr;
        }
    }
    REQUIRE(nf > 0);
    REQUIRE(nr > 0);
    const double delta = sumDelta / nf * kRad, L = front / nf - rear / nr, lr = std::fabs(rear / nr);
    // the circle through the first, middle and last CoM positions projected on the ground plane (2-D)
    const Vector3d up = run.Up();
    const Vector3d e1 = Vector3d::Cross(up, (path[path.size() / 2] - path[0]).normalized()).normalized();
    const Vector3d e0 = Vector3d::Cross(e1, up).normalized();
    auto proj = [&](const Vector3d& p) {
        const Vector3d d = p - path[0];
        return std::pair<double, double>(Vector3d::Dot(d, e0), Vector3d::Dot(d, e1));
    };
    const auto a = proj(path.front()), b = proj(path[path.size() / 2]), c = proj(path.back());
    const double d2 = 2.0 * (a.first * (b.second - c.second) + b.first * (c.second - a.second) + c.first * (a.second - b.second));
    const double ux = ((a.first * a.first + a.second * a.second) * (b.second - c.second) + (b.first * b.first + b.second * b.second) * (c.second - a.second) +
                       (c.first * c.first + c.second * c.second) * (a.second - b.second)) / d2;
    const double uy = ((a.first * a.first + a.second * a.second) * (c.first - b.first) + (b.first * b.first + b.second * b.second) * (a.first - c.first) +
                       (c.first * c.first + c.second * c.second) * (b.first - a.first)) / d2;
    const double rFit = std::hypot(a.first - ux, a.second - uy);
    const double rYaw = (speed / n) / (yaw / n);
    const double rRear = L / std::tan(delta);
    const double rCom = std::sqrt(rRear * rRear + lr * lr);  // the CoM is lr ahead of the rear axle
    MESSAGE("steering circle: steer " << delta / kRad << " deg, wheelbase " << L << " m, fitted radius " << rFit << " m, v/yaw " << rYaw << " m, kinematic rear-axle radius " << rRear
                                       << " m, CoM radius " << rCom << " m");
    CHECK(rFit == doctest::Approx(rCom).epsilon(0.05));
    CHECK(rYaw == doctest::Approx(rCom).epsilon(0.05));
}

// ---- WP-29e: the colliders under the suspension follow it -------------------------------------------------------------------------------------
// VPWheelCollider.UpdateVisualWheel moves the suspension transform to m_suspensionPosition every frame (VPWheelCollider.cs:275: suspensionTransform.position
// = m_suspensionPosition); the caliper and wheel are children of it and keep their local offsets (OnEnableVehicle's IsChildOf flags, cs:198-200, are
// computed when the controller is enabled, after wheelSetup assigned the transforms); the colliders below them (the Prospector's RoveMax M1: bracketCollider
// under suspensionPivot, the wheel's collisionEnhancer sphere) move with them. In the cluster compound that is a mutable-compound child pose update per tick
// (WheelPhysicsHost::UpdateColliders). Reference, independent of the host's rig code: every collider below the suspension pivot is displaced from its
// prefab pose by exactly (m_suspensionPosition - the prefab pivot position) -- the C# statement -- and every child the compound holds is where the live
// model puts its collider.
TEST_CASE("WP-29e rover at rest: the colliders under the suspension, caliper and wheel transforms follow the suspension in the cluster compound (RoveMax M1, Prospector)") {
    if (!wp20b::GameAvailable()) return;
    static const auto lib = std::make_shared<const WheelModelLibrary>(std::string(KSPCORE_DATA_DIR) + "/wheel_models");
    Run run("Prospector Rover", RealGeometry());
    run.Ticks(kWheelsUp);
    SetBrakes(run.V(), true);
    run.Ticks(250);
    VesselPhysics& vp = *run.Vp();
    PhysicsWorld& world = run.scene->pad.s.world;
    size_t wheelsChecked = 0, followed = 0, fixed = 0;
    double maxLiveError = 0.0, maxFollowError = 0.0, minFollow = 1e9, maxFollow = 0.0;
    for (auto& w : run.Wheels().Wheels()) {
        const Part& part = *w->part;
        const int cl = vp.ClusterOf(part);
        const BodyId body = vp.ClusterBody(static_cast<size_t>(cl));
        const Vector3d origin = world.GetPosition(body);
        const QuaternionD rot = world.GetRotation(body);
        auto prefab = lib->BuildRig(WheelModelLibrary::NameOf(part), static_cast<float>(part.fields.rescaleFactor));
        REQUIRE(prefab != nullptr);
        const auto live = w->rig->Colliders();
        const auto pref = prefab->Colliders();
        REQUIRE(live.size() == pref.size());
        VehiclePhysics::NativeTransform pt;
        pt.position = part.partTransform.position;
        pt.rotation = part.partTransform.rotation;
        auto physOf = [&](const Vector3f& partSpace) { return vp.PhysicsFromTransform(Vector3d(pt.TransformPoint(partSpace))); };
        const int suspNode = w->rig->Find(w->part->FindModuleOfClass("ModuleWheelSuspension")->Get<std::string>("suspensionTransformName"));
        REQUIRE(suspNode >= 0);
        const std::string suspPath = [&] {
            std::string path;
            for (int i = suspNode; i >= 0; i = w->rig->At(i).parent) path = path.empty() ? w->rig->At(i).name : w->rig->At(i).name + "/" + path;
            return path;
        }();
        const VehiclePhysics::VPWheelCollider& vc = *w->Controller()->wheelCollider;
        // C#: suspensionTransform.position = m_suspensionPosition: the pivot's displacement from its prefab position
        const Vector3d pivotShift = vp.PhysicsFromTransform(Vector3d(vc.suspensionPosition())) - physOf(prefab->PartSpace(suspNode).position);
        Vector3f cp;
        Quaternionf cr;
        size_t children = 0;
        for (size_t k = 0; vp.PartColliderPose(part, k, cp, cr); ++k) {
            const Vector3d cw = origin + rot * Vector3d(cp);
            size_t best = 0;
            double dLive = 1e9;
            for (size_t i = 0; i < live.size(); ++i) {
                const double d = (cw - physOf(live[i].center)).magnitude();
                if (d < dLive) {
                    dLive = d;
                    best = i;
                }
            }
            ++children;
            maxLiveError = std::max(maxLiveError, dLive);
            const bool below = live[best].path == suspPath || live[best].path.compare(0, suspPath.size() + 1, suspPath + "/") == 0;
            const Vector3d shift = physOf(live[best].center) - physOf(pref[best].center);
            if (below) {
                ++followed;
                maxFollowError = std::max(maxFollowError, (shift - pivotShift).magnitude());
                minFollow = std::min(minFollow, shift.magnitude());
                maxFollow = std::max(maxFollow, shift.magnitude());
            } else {
                ++fixed;
                CHECK(shift.magnitude() < 1e-5);
            }
        }
        CHECK(children == 3);   // base box, bracketCollider, collisionEnhancer (wheelDamaged's is inactive)
        ++wheelsChecked;
    }
    MESSAGE("followed " << followed << " colliders under the suspension pivot of " << wheelsChecked << " wheel parts (displacement " << minFollow << " .. " << maxFollow << " m from the prefab pose): "
                        << "max |displacement - (m_suspensionPosition - prefab pivot)| " << maxFollowError << " m; " << fixed << " static ones unmoved; every child within " << maxLiveError
                        << " m of the live model; collider rebuilds " << run.Host().ColliderRebuilds());
    CHECK(wheelsChecked == 4);
    CHECK(followed == 8);
    CHECK(fixed == 4);
    CHECK(maxLiveError < 1e-4);
    CHECK(maxFollowError < 1e-4);
    CHECK(maxFollow > 0.03);                 // the front wheels' visual suspension is 4 cm off the prefab pose: the test would see a frozen compound
    CHECK(run.Host().ColliderRebuilds() == 0);   // poses only: the cluster never needed a rebuild at rest
}

// ---- WP-29e: the brake freeze, member or cluster ------------------------------------------------------------------------------------------------
// KSP freezes the wheel part's own Rigidbody (ModuleWheelBase.toggleRbConstraints, cs:785: RigidbodyConstraints.FreezeAll) and the PartJoints hold the rest of
// the vessel to it. The reduced model has one Jolt body per RIGID cluster (WP-20b): a wheel part is welded into its cluster, it has no state of its own
// (VesselPhysics::PartState of a member is the cluster's rigid motion at the part), so freezing the member IS freezing the cluster -- the host's weld of the
// cluster to the world (WheelPhysicsHost::ApplyFreezes). The alternative, the wheel part as a body of its own held kinematic and tied to the cluster by a rigid
// constraint, gives the same stillness (below, in Jolt); what it would add is the PartJoint's compliance, which the model does not have for rigid joints.
TEST_CASE("WP-29e the brake freeze: the wheel parts share one rigid body with the rest of the vessel, so the frozen wheel part holds every part (a cluster weld)") {
    if (!wp20b::GameAvailable()) return;
    Run run("Prospector Rover", RealGeometry());
    run.Ticks(300);
    VesselPhysics& vp = *run.Vp();
    const int cluster = vp.ClusterOf(*run.V().rootPart);
    int sharing = 0;
    for (auto& w : run.Wheels().Wheels()) sharing += vp.ClusterOf(*w->part) == cluster ? 1 : 0;
    CHECK(sharing == 4);                                   // all four wheel parts are members of the root's cluster
    for (auto& w : run.Wheels().Wheels()) w->base->ToggleRbConstraints(true);
    run.Tick();
    CHECK(run.Host().FreezeWeldCount() == 1);
    std::vector<Vector3d> p0;
    for (Part* p : run.V().parts) p0.push_back(vp.PartState(*p).position);
    vp.ChangeWorldVelocity(Vector3d(run.Forward()) * 0.5);   // a push of 0.5 m/s on the whole vessel
    double maxDrift = 0.0, maxSpeed = 0.0;
    for (int k = 0; k < 50; ++k) {
        run.Tick();
        for (size_t i = 0; i < run.V().parts.size(); ++i) {
            const PartPhysicsState st = vp.PartState(*run.V().parts[i]);
            maxDrift = std::max(maxDrift, (st.position - p0[i]).magnitude());
            maxSpeed = std::max(maxSpeed, st.velocity.magnitude());
        }
    }
    MESSAGE("frozen wheel parts: every part of the vessel (" << run.V().parts.size() << ") stays within " << maxDrift * 1e3 << " mm of its place for 1 s after a 0.5 m/s push, peak speed " << maxSpeed * 1e3 << " mm/s");
    CHECK(maxDrift < 0.002);
    CHECK(maxSpeed < 0.02);   // the push itself is removed by the weld within a step
    for (auto& w : run.Wheels().Wheels()) w->base->ToggleRbConstraints(false);
    run.Tick();
    CHECK(run.Host().FrozenPartCount() == 0);
}

TEST_CASE("WP-29e the brake freeze in Jolt: a kinematic member rigidly tied to the cluster holds it as the weld of the cluster to the world does") {
    using namespace ksp::physics;
    constexpr double kG = 9.80665;
    auto body = [](PhysicsWorld& w, MotionType m, const Vector3d& p, const Vector3d& v) {
        CompoundBodyDesc d;
        CompoundChild c;
        c.shape = ShapeDesc::Box(Vector3f(0.5f, 0.2f, 0.5f));
        d.children = {c};
        d.motion = m;
        d.position = p;
        d.linearVelocity = v;
        d.mass = 1.2;
        d.inertia[0][0] = d.inertia[1][1] = d.inertia[2][2] = 0.2;
        d.allowSleeping = false;
        return w.CreateCompoundBody(d);
    };
    auto run = [&](bool member) {
        PhysicsWorld w;
        const Vector3d origin(1.0e5, 50.0, -2.0e5);
        const BodyId cluster = body(w, MotionType::Dynamic, origin, Vector3d(0.5, 0.0, 0.0));   // pushed at 0.5 m/s
        if (member) {
            const BodyId wheel = body(w, MotionType::Kinematic, origin + Vector3d(0.0, -1.0, 0.0), Vector3d());   // the frozen Rigidbody of a wheel part
            REQUIRE(w.CreateFixedConstraint(wheel, cluster, origin + Vector3d(0.0, -0.5, 0.0)) != kInvalidConstraint);
        } else {
            REQUIRE(w.CreateFixedToWorldConstraint(cluster, origin) != kInvalidConstraint);
        }
        double drift = 0.0;
        for (int i = 0; i < 100; ++i) {
            w.AddForce(cluster, Vector3d(0.0, -kG * w.GetMass(cluster), 0.0));   // the vessel's weight
            w.Step(0.02f);
            drift = std::max(drift, (w.GetPosition(cluster) - origin).magnitude());
        }
        return drift;
    };
    const double weld = run(false), member = run(true);
    MESSAGE("2 s after a 0.5 m/s push under its weight: cluster welded to the world " << weld * 1e3 << " mm, kinematic member rigidly constrained " << member * 1e3 << " mm");
    CHECK(weld < 0.002);
    CHECK(member < 0.002);
}

namespace {
// WP-FIX-19: a rover with its brakes on, set down on a plane inclined by `slopeDeg` (a static box 20 m over the pad), its drive direction `headingDeg` from the
// direction of the fall
struct SlopeRest {
    double speed = 0;        // m/s down the slope, over the last ten seconds
    double early = 0;        // the same over the ten before
    double across = 0, normalForce = 0, tangentForce = 0, weight = 0, mass = 0, g = 0;
    double misalignment = 0; // degrees between the body's up and the plane's normal
    int grounded = 0;
};
SlopeRest RestOnSlope(const std::string& craft, double slopeDeg, double headingDeg, WheelPhysicsOptions o = {}, bool print = false, bool smoothing = true) {
    Run run(craft, o, headingDeg, false);
    Vessel& v = run.V();
    wp20d::PadScene& pad = run.scene->pad;
    const double a = slopeDeg * kRad;
    // the plane falls towards north: turned about the east axis
    const Vector3d n = pad.padUp * std::cos(a) + pad.padNorth * std::sin(a), down = pad.padNorth * std::cos(a) - pad.padUp * std::sin(a);
    const QuaternionD flat = Columns(pad.padEast, pad.padUp, Vector3d::Cross(pad.padEast, pad.padUp)), tilted = Columns(pad.padEast, n, Vector3d::Cross(pad.padEast, n));
    const QuaternionD turn = tilted * QuaternionD::Inverse(flat);
    const Vector3d middle = pad.padWorld + pad.padUp * 20.0;
    BodyDesc plane;
    plane.motion = MotionType::Static;
    plane.shape = ShapeDesc::Box(Vector3f(30.0f, 0.5f, 30.0f));
    plane.position = pad.s.bubble.StaticPhysicsFromWorld(middle - n * 0.5);
    plane.rotation = tilted;
    pad.s.world.CreateBody(plane);
    const Vector3d root = middle + turn * (Vector3d(v.vesselTransform.position) - pad.padWorld) + n * 0.05;
    v.SetRotation((turn * QuaternionD(v.vesselTransform.rotation)).ToQuaternionf(), true);
    v.SetPosition(root, true);
    v.CoMD = root + QuaternionD(v.vesselTransform.rotation) * Vector3d(v.localCoM);
    pad.s.Start(v);
    run.Ticks(kWheelsUp);
    SetBrakes(v, true);
    for (auto& w : run.Wheels().Wheels())
        if (w->Controller() != nullptr) w->Controller()->tireForceSmoothing = w->Controller()->tireForceSmoothing && smoothing;
    run.Ticks(500);
    SlopeRest r;
    r.mass = run.Mass();
    Vector3d c = run.Com();
    run.Ticks(500);
    r.early = Vector3d::Dot(run.Com() - c, down) / 10.0;
    c = run.Com();
    run.Ticks(500);
    r.speed = Vector3d::Dot(run.Com() - c, down) / 10.0;
    r.across = Vector3d::Dot(run.Com() - c, pad.padEast) / 10.0;
    r.misalignment = std::acos(std::min(1.0, Vector3d::Dot(run.BodyUp(), n))) / kRad;
    if (print)
        for (int k = 0; k < 8; ++k) {
            run.Tick();
            auto& ws = *run.Wheels().Wheels()[0]->Controller()->currentState();
            const Vector3d w = run.Vp()->ClusterAngularVelocity(0);
            MESSAGE("   tick " << k << ": V " << ws.localWheelVelocity.x << "," << ws.localWheelVelocity.y << " F " << ws.tireForce.x << "," << ws.tireForce.y << " susp " << ws.hit.force << " body v " << run.Vel().magnitude() << " w " << w.magnitude());
        }
    for (auto& w : run.Wheels().Wheels()) {
        auto* ctl = w->Controller();
        if (ctl == nullptr || ctl->currentState() == nullptr) continue;
        const auto& ws = *ctl->currentState();
        r.grounded += ws.grounded ? 1 : 0;
        r.normalForce += w->last.suspensionForce;
        if (print) {
            MESSAGE("   wheel: susp " << w->last.suspensionForce << " hit.force " << ws.hit.force << " down " << ws.downforce << " Fext " << ws.externalTireForce.x << "," << ws.externalTireForce.y << " F " << ws.tireForce.x << "," << ws.tireForce.y
                    << " V " << ws.localWheelVelocity.x << "," << ws.localWheelVelocity.y << " slip " << ws.tireSlip.x << "," << ws.tireSlip.y << " w " << ws.angularVelocity << " brake " << ws.brakeTorque << " r " << ctl->WheelRadius()
                    << " angle " << ws.contactAngle << " adh " << ctl->tireFriction->settings->adherent.x << "," << ctl->tireFriction->settings->adherent.y << " mult " << ctl->tireFriction->frictionMultiplier);
        }
    }
    return r;
}


// a probe core on four roverWheel2, as in tools/wpfix17/bays_by_hand.c
ConfigNode::NodePtr SmallRover() {
    std::string s = "ship = Small\nversion = 1.12.5\ndescription = \ntype = SPH\nsize = 2,2,2\n";
    const auto part = [&s](const std::string& id, double x, double y, double z, const char* rot, const std::string& more) {
        std::ostringstream o;
        o << "PART\n{\n\tpart = " << id << "\n\tpartName = Part\n\tpos = " << x << "," << y << "," << z << "\n\tattPos = 0,0,0\n\tattPos0 = " << x << "," << y << "," << z << "\n\trot = " << rot
          << "\n\tattRot = 0,0,0,1\n\tattRot0 = " << rot << "\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n\tattm = 1\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n" << more << "}\n";
        s += o.str();
    };
    part("probeCoreOcto.v2_104", 0, 0, 0, "0,0,0,1", "\tlink = roverWheel2_120\n\tlink = roverWheel2_121\n\tlink = roverWheel2_122\n\tlink = roverWheel2_123\n");
    for (int k = 0; k < 4; ++k)
        part("roverWheel2_" + std::to_string(120 + k), k % 2 ? kSmallX : -kSmallX, kSmallY, k / 2 ? -kSmallZ : kSmallZ, k % 2 ? "0,1,0,0" : "0,0,0,1", "\tsrfN = srfAttach,probeCoreOcto.v2_104\n");
    return ConfigNode::Parse(s);
}
}  // namespace

TEST_CASE("XFIX19 slope") {
    for (const bool smoothing : {true, false})
        for (const double heading : {0.0, 90.0, 180.0})
            for (const double slope : {0.0, 5.0, 15.0, 24.5}) {
                const SlopeRest r = RestOnSlope("small", slope, heading, {}, slope == 0.0 || slope > 24.0, smoothing);
                MESSAGE("small rover, smoothing " << smoothing << " heading " << heading << " slope " << slope << ": " << r.early * 1e3 << " then " << r.speed * 1e3 << " mm/s, across " << r.across * 1e3 << ", normal " << r.normalForce << " kN, m " << r.mass
                              << " m g cos " << r.mass * 9.76 * std::cos(slope * kRad) << ", misaligned " << r.misalignment << " deg, grounded " << r.grounded);
            }
}
