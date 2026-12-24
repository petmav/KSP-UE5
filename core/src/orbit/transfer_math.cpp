// TransferMath.cs (decompiled Assembly-CSharp), see ksp/orbit/transfer_math.hpp.
// The C# wraps almost every function in `try { } catch (Exception) { log; return <default> }`; here the same defaults are
// returned for the C++ exceptions, and a C# NullReferenceException (a body without an orbit) is thrown as std::runtime_error.
#include "ksp/orbit/transfer_math.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/contracts/fineprint_lite.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/math/quaterniond.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/patched_conics.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp::transfer {
namespace {

namespace M = dotnet::Math;

constexpr double kPI = 3.141592653589793;
constexpr double kDeg = kPI / 180.0;

void Warn(const std::exception& e) { log::Warning(std::string("[TransferMath]: Exception: ") + e.what()); }

// `body.orbit` / `body.GetOrbit()`: the Sun has none (NullReferenceException in KSP)
const Orbit& OrbitOf(const CelestialBody* body) {
    const Orbit* o = body != nullptr ? BodyOrbit(body) : nullptr;
    if (o == nullptr) throw std::runtime_error("NullReferenceException: CelestialBody.orbit");
    return *o;
}

// implicit Vector3d -> Vector3, a Quaternion.AngleAxis rotation in float32 and back: `Quaternion.AngleAxis(a, axis) * v`
Vector3d RotateFloat(float angle, const Vector3d& axis, const Vector3d& v) {
    const Vector3f r = UnityNative::AngleAxis(angle, axis.ToVector3f()) * v.ToVector3f();
    return Vector3d(static_cast<double>(r.x), static_cast<double>(r.y), static_cast<double>(r.z));
}

// Math.Sign(double) throws ArithmeticException on NaN
int SignThrowing(double v) {
    if (std::isnan(v)) throw std::runtime_error("ArithmeticException: Math.Sign(NaN)");
    return v < 0.0 ? -1 : (v > 0.0 ? 1 : 0);
}

using BisectFunc = std::function<double(double)>;

// TransferMath.cs:902 (the `sign` argument is never given, so `Math.Sign(num2) != sign` is never evaluated)
double Root(const BisectFunc& f, double a, double b, double tol, int maxIterations = 50) {
    double num = f(a);
    double num2 = f(b);
    if (num * num2 >= 0.0) {
        log::Info("[TransferMath]:  Root method values cannot bracket the root.");
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (std::fabs(num) < std::fabs(num2)) {
        std::swap(a, b);
        std::swap(num, num2);
    }
    double num5 = std::numeric_limits<double>::max();
    double num6 = a;
    double num7 = num;
    bool flag = true;
    double num9 = 0.0;
    double num10 = 0.0;
    // KSP quirk: maxIterations is counted and never tested
    static_cast<void>(maxIterations);
    while (num2 != 0.0 && std::fabs(a - b) > tol) {
        num9 = ((num == num7 || num2 == num7) ? (b - num2 * (b - a) / (num2 - num))
                                              : (a * num2 * num7 / (num - num2) / (num - num7) + b * num * num7 / (num2 - num) / (num2 - num7) +
                                                 num6 * num * num2 / (num7 - num) / (num7 - num2)));
        const double num11 = (3.0 * a + b) / 4.0;
        if (((num9 > num11 && num9 < b) || (num9 < num11 && num9 > b)) && (!flag || !(std::fabs(num9 - b) >= std::fabs(b - num6) / 2.0)) &&
            (flag || std::fabs(num9 - b) < std::fabs(num6 - num5) / 2.0)) {
            if ((flag && std::fabs(b - num6) < tol) || (!flag && std::fabs(num6 - num5) < tol)) {
                num9 = (a + b) / 2.0;
                flag = true;
            } else {
                flag = false;
            }
        } else {
            num9 = (a + b) / 2.0;
            flag = true;
        }
        num10 = f(num9);
        num5 = num6;
        num6 = b;
        num7 = num2;
        if (num * num10 < 0.0) {
            b = num9;
            num2 = num10;
        } else {
            a = num9;
            num = num10;
        }
        if (std::fabs(num) < std::fabs(num2)) {
            std::swap(a, b);
            std::swap(num, num2);
        }
    }
    return b;
}

// TransferMath.cs:1001
double OrbitalPeriod(const CelestialBody* body, double apoapsis, double periapsis) {
    if (body == nullptr) return -1.0;
    const double x = (apoapsis + periapsis) / 2.0;
    return M::Sqrt(4.0 * M::Pow(kPI, 2.0) * M::Pow(x, 3.0) / body->gravParameter);
}

// TransferMath.cs:989
double CalcTransferTime(const Orbit& origOrb, const Orbit& destOrb, double transTime) {
    const double r1 = origOrb.GetRadiusAtUT(transTime);
    const double r2 = destOrb.GetRadiusAtPhaseAngle(origOrb.PhaseAngle(transTime) + kPI);
    return 0.5 * OrbitalPeriod(destOrb.referenceBody, r1, r2);
}

// TransferMath.cs:1263
Orbit TransferOrbit(const Orbit& o, double UT, const Vector3d& dV) {
    return Orbit::OrbitFromStateVectors(o.referenceBody->position + o.getRelativePositionAtUT(UT).xzy(),
                                        o.getOrbitalVelocityAtUT(UT).xzy() + dV, o.referenceBody, UT);
}

// TransferMath.cs:1160
Vector3d DVToChangePeriapsis(const Orbit& o, double UT, double newPe) {
    try {
        const double magnitude = o.getRelativePositionAtUT(UT).xzy().magnitude();
        newPe = UtilMath::Clamp(newPe, 1.0, magnitude - 1.0);
        const bool flag = newPe > o.PeR();
        const Vector3d burnDir = static_cast<double>(flag ? 1 : -1) * o.Horizontal(UT);
        double a = 0.0;
        double num;
        if (flag) {
            num = 0.25;
            while (TransferOrbit(o, UT, num * burnDir).PeR() < newPe) {
                a = num;
                num *= 2.0;
                if (num > 100000.0) break;
            }
        } else {
            num = std::fabs(Vector3d::Dot(o.getOrbitalVelocityAtUT(UT).xzy(), burnDir));
        }
        const BisectFunc f = [&](double testDeltaV) { return TransferOrbit(o, UT, testDeltaV * burnDir).PeR() - newPe; };
        double num2 = 0.0;
        try {
            num2 = Root(f, a, num, 1E-08);
        } catch (const std::exception&) {
            num2 = 0.0;
        }
        if (std::isnan(num2)) num2 = 0.0;
        return num2 * burnDir;
    } catch (const std::exception& e) {
        Warn(e);
        return Vector3d::zero();
    }
}

// TransferMath.cs:1218
Vector3d DVToChangeApoapsis(const Orbit& o, double UT, double newAp) {
    try {
        const double magnitude = o.getRelativePositionAtUT(UT).xzy().magnitude();
        if (newAp > 0.0) newAp = M::Max(newAp, magnitude + 1.0);
        const bool flag = (o.ApR() > 0.0 && newAp < 0.0) || ((!(o.ApR() < 0.0) || !(newAp > 0.0)) && newAp > o.ApR());
        const Vector3d burnDir = static_cast<double>(flag ? 1 : -1) * o.Prograde(UT);
        const double a = 0.0;
        const double b = flag ? 10000.0 : o.getOrbitalVelocityAtUT(UT).xzy().magnitude();
        const BisectFunc f = [&](double testDeltaV) { return 1.0 / TransferOrbit(o, UT, testDeltaV * burnDir).ApR() - 1.0 / newAp; };
        double num = 0.0;
        try {
            num = Root(f, a, b, 1E-08);
        } catch (const std::exception&) {
            num = 0.0;
        }
        if (std::isnan(num)) num = 0.0;
        return num * burnDir;
    } catch (const std::exception& e) {
        Warn(e);
        return Vector3d::zero();
    }
}

// TransferMath.cs:1088
Vector3d DVApPhaseHohmann(const Orbit& o, const Orbit& target, double UT, double& aPPhaseAng) {
    try {
        const Vector3d vec = -o.getRelativePositionAtUT(UT).xzy();
        const double num = target.RadiusAtTrueAnomaly(target.TrueAnomalyFromVector(vec));
        Vector3d vector3d;
        if (num > o.ApR()) {
            vector3d = DVToChangeApoapsis(o, UT, num);
            if (std::isnan(vector3d.x)) vector3d = Vector3d::zero();
            const Orbit orbit = TransferOrbit(o, UT, vector3d);
            const double nextApoapsisTime = orbit.GetNextApoapsisTime(UT);
            const Vector3d vector3d2 = RotateFloat(0.0f - static_cast<float>(orbit.LAN), Planetarium::up(), Planetarium::right());
            const Vector3d vector3d3 =
                RotateFloat(static_cast<float>(orbit.argumentOfPeriapsis), -orbit.GetOrbitNormal().xzy().normalized(), vector3d2);
            const Vector3d vec2 = (0.0 - orbit.ApR()) * vector3d3;
            const double tA = target.TrueAnomalyFromVector(vec2);
            aPPhaseAng = 360.0 * (target.TimeOfTrueAnomaly(tA, UT) - nextApoapsisTime) / target.period;
        } else {
            vector3d = DVToChangePeriapsis(o, UT, num);
            if (std::isnan(vector3d.x)) vector3d = Vector3d::zero();
            const Orbit orbit2 = TransferOrbit(o, UT, vector3d);
            const double nextPeriapsisTime = orbit2.GetNextPeriapsisTime(UT);
            const Vector3d vector3d4 = RotateFloat(0.0f - static_cast<float>(orbit2.LAN), Planetarium::up(), Planetarium::right());
            const Vector3d vector3d5 =
                RotateFloat(static_cast<float>(orbit2.argumentOfPeriapsis), -orbit2.GetOrbitNormal().xzy().normalized(), vector3d4);
            const Vector3d vec3 = orbit2.PeR() * vector3d5;
            const double tA2 = target.TrueAnomalyFromVector(vec3);
            aPPhaseAng = 360.0 * (target.TimeOfTrueAnomaly(tA2, UT) - nextPeriapsisTime) / target.period;
        }
        if (std::isnan(aPPhaseAng)) aPPhaseAng = 0.0;
        aPPhaseAng = UtilMath::ClampDegrees180(aPPhaseAng);
        return vector3d;
    } catch (const std::exception& e) {
        Warn(e);
        aPPhaseAng = 0.0;
        return Vector3d::zero();
    }
}

// TransferMath.cs:1011
Vector3d DVTimeHohmann(const Orbit& o, const Orbit& target, double UT, bool findBestUT, double& burnUT) {
    try {
        const double num = Orbit::SynodicPeriod(o, target);
        double aPPhaseAng = 0.0;
        const Vector3d result = DVApPhaseHohmann(o, target, UT, aPPhaseAng);
        if (!findBestUT) {
            burnUT = UT;
            return result;
        }
        double num2 = UT;
        double num3 = UT + 1.5 * num;
        constexpr int num4 = 30;
        const double num5 = (num3 - num2) / 30.0;
        int num6 = 1;
        while (true) {
            if (num6 <= num4) {
                const double num7 = num2 + num5 * static_cast<double>(num6);
                double aPPhaseAng2 = 0.0;
                DVApPhaseHohmann(o, target, num7, aPPhaseAng2);
                if (!(std::fabs(aPPhaseAng2) < 90.0) || SignThrowing(aPPhaseAng) == SignThrowing(aPPhaseAng2)) {
                    if (num6 == 1 && std::fabs(aPPhaseAng) < 0.5 && SignThrowing(aPPhaseAng) == SignThrowing(aPPhaseAng2)) break;
                    aPPhaseAng = aPPhaseAng2;
                    num6++;
                    continue;
                }
                num2 = num7 - num5;
                num3 = num7;
            }
            burnUT = 0.0;
            const BisectFunc f = [&](double testTime) {
                double a4 = 0.0;
                DVApPhaseHohmann(o, target, testTime, a4);
                return a4;
            };
            try {
                burnUT = Root(f, num2, num3, 1E-08);
            } catch (const std::exception&) {
                burnUT = UT;
            }
            if (std::isnan(burnUT)) burnUT = UT;
            double aPPhaseAng3 = 0.0;
            return DVApPhaseHohmann(o, target, burnUT, aPPhaseAng3);
        }
        burnUT = UT;
        return result;
    } catch (const std::exception& e) {
        Warn(e);
        burnUT = UT;
        return Vector3d::zero();
    }
}

// TransferMath.cs:588 (the fourth argument, `startPeriapsis`, is the transfer periapsis and is not read)
Vector3d CalcdV(Data& d, const Orbit& startObit, bool findBestUT) {
    try {
        double burnUT = d.startBurnTime;
        const Vector3d r = DVTimeHohmann(startObit, OrbitOf(d.targetBody), d.startBurnTime, findBestUT, burnUT);
        d.startBurnTime = burnUT;
        return r;
    } catch (const std::exception& e) {
        Warn(e);
        return Vector3d::zero();
    }
}

// The transform.right / transform.up of a body (CelestialBody.cs:537-538): bodyTransform.rotation = `rotation`, in float32.
// kspcore leaves CelestialBody::transformRight / transformUp to a shell, so they are derived here. Only the angle between them
// enters the result (an orbit built from position up and velocity right).
QuaternionD BodyRotation(const CelestialBody& body) {
    const QuaternionD& q = body.rotation;
    if (q.x == 0.0 && q.y == 0.0 && q.z == 0.0 && q.w == 0.0) return QuaternionD::identity();
    return q;
}

Vector3d TransformDirection(const CelestialBody& body, const Vector3f& local) {
    const QuaternionD q = BodyRotation(body);
    const Vector3f r = q.ToQuaternionf() * local;
    return Vector3d(static_cast<double>(r.x), static_cast<double>(r.y), static_cast<double>(r.z));
}

// The angle `num` / `num4` of DVTimeInterCBXfer and CalcdVReturn: how far the velocity of an ejection orbit that starts at
// its periapsis (distance semiMajorAxis, speed num3) turns until the sphere of influence.
struct Ejection {
    double speed = 0.0;
    double turn = 0.0;  // degrees
    double timeToSoi = 0.0;
};

Ejection EjectionFrom(const Orbit& o, const Vector3d& fromThat) {
    const double num = 0.5 * fromThat.sqrMagnitude() - o.referenceBody->gravParameter / o.referenceBody->sphereOfInfluence;
    const double semiMajorAxis = o.semiMajorAxis;
    const double num2 = num + o.referenceBody->gravParameter / semiMajorAxis;
    Ejection e;
    e.speed = M::Sqrt(2.0 * num2);
    const Vector3d pos = o.referenceBody->position + semiMajorAxis * TransformDirection(*o.referenceBody, Vector3f::up());
    const Vector3d vel = e.speed * TransformDirection(*o.referenceBody, Vector3f::right());
    const Orbit orbit = Orbit::OrbitFromStateVectors(pos, vel, o.referenceBody, 0.0);
    e.timeToSoi = orbit.GetNextTimeOfRadius(0.0, o.referenceBody->sphereOfInfluence);
    const Vector3d xzy = orbit.getOrbitalVelocityAtUT(e.timeToSoi).xzy();
    e.turn = std::fabs(Vector3d::Angle(vel, xzy));
    return e;
}

// TransferMath.cs:609
Vector3d CalcdVReturn(Data& d, const Orbit& startOrbit, double burnTime, double newPeriapsis) {
    try {
        const Orbit& orbit = OrbitOf(startOrbit.referenceBody);
        const Orbit orbit2(orbit.inclination, orbit.eccentricity, newPeriapsis, orbit.LAN, orbit.argumentOfPeriapsis,
                           orbit.meanAnomalyAtEpoch, orbit.epoch, d.targetBody);
        const double num = burnTime;
        const Vector3d fromThat = (!(orbit2.semiMajorAxis < orbit.semiMajorAxis)) ? DVToChangeApoapsis(orbit, num, orbit2.semiMajorAxis)
                                                                                  : DVToChangePeriapsis(orbit, num, orbit2.semiMajorAxis);
        const Vector3d normalized = Vector3d::Exclude(-startOrbit.GetOrbitNormal().xzy().normalized(), fromThat).normalized();
        const Ejection ej = EjectionFrom(startOrbit, fromThat);
        const Vector3d vec = RotateFloat(0.0f - static_cast<float>(90.0 + ej.turn), -startOrbit.GetOrbitNormal().xzy().normalized(), normalized);
        const double tA = startOrbit.TrueAnomalyFromVector(vec);
        burnTime = startOrbit.TimeOfTrueAnomaly(tA, num - startOrbit.period);
        if (num - burnTime > startOrbit.period / 2.0 || burnTime < num) burnTime += startOrbit.period;
        const Vector3d vector3d3 = RotateFloat(0.0f - static_cast<float>(ej.turn), -startOrbit.GetOrbitNormal().xzy().normalized(), normalized);
        const Vector3d vector3d4 = ej.speed * vector3d3;
        const Vector3d xzy2 = startOrbit.getOrbitalVelocityAtUT(burnTime).xzy();
        d.startBurnTime = burnTime;
        return vector3d4 - xzy2;
    } catch (const std::exception& e) {
        Warn(e);
        return Vector3d::zero();
    }
}

// TransferMath.cs:720
double EjectionAngleCalc(const Vector3d& vsoi, double theta, Vector3d prograde) {
    const Vector3d normalized = vsoi.normalized();
    const double x = normalized.x;
    const double y = normalized.y;
    const double z = normalized.z;
    const double num = M::Cos(theta);
    const double num2 = (0.0 - x) / y;
    const double num3 = 1.0 + num2 * num2;
    const double num4 = 2.0 * num2 * num / y;
    const double num5 = num * num / (y * y) - 1.0;
    const double num6 = (!(num4 < 0.0)) ? (-0.5 * (num4 + M::Sqrt(num4 * num4 - 4.0 * num3 * num5)))
                                        : (-0.5 * (num4 - M::Sqrt(num4 * num4 - 4.0 * num3 * num5)));
    double num7 = num6 / num3;
    double y2 = num2 * num7 + num / y;
    try {
        if (SignThrowing(Vector3d::Cross(Vector3d(num7, y2, 0.0), Vector3d(x, y, z))[2]) != SignThrowing(kPI - theta)) {
            num7 = num5 / num6;
            y2 = num2 * num7 + num / y;
        }
    } catch (const std::exception& e) {
        log::Info(e.what());
        return 0.0;
    }
    prograde = Vector3d(prograde.x, prograde.y, 0.0);
    if (Vector3d::Cross(Vector3d(num7, y2, 0.0), prograde).z < 0.0)
        return kPI * 2.0 - M::Acos(Vector3d::Dot(Vector3d(num7, y2, 0.0), prograde));
    return M::Acos(Vector3d::Dot(Vector3d(num7, y2, 0.0), prograde));
}

// TransferMath.cs:354
void CalcEjectionValues(const Data& d, double& ejectionDVNormal, double& ejectionDVPrograde, double& ejectionAngle,
                        bool& ejectionAngleisRetrograde) {
    try {
        if (d.sourceBody == nullptr || d.targetBody == nullptr) throw std::runtime_error("NullReferenceException: SourceBody / TargetBody");
        const double gravParameter = d.sourceBody->gravParameter;
        const double sphereOfInfluence = d.sourceBody->sphereOfInfluence;
        const double magnitude = d.ejectionVelocity.magnitude();
        const double num = M::Sqrt(magnitude * magnitude + 2.0 * d.vesselOriginOrbitalSpeed * d.vesselOriginOrbitalSpeed -
                                   2.0 * gravParameter / sphereOfInfluence);
        ejectionDVNormal = num * M::Sin(d.ejectionInclination);
        ejectionDVPrograde = num * M::Cos(d.ejectionInclination) - d.vesselOriginOrbitalSpeed;
        // (ejectionHeading = Atan2(prograde, normal) is written by KSP and read by nothing)
        const double num2 = gravParameter / (d.vesselOriginOrbitalSpeed * d.vesselOriginOrbitalSpeed);
        const double num3 = num2 * num * num / gravParameter - 1.0;
        double num4 = M::Acos((num2 / (1.0 - num3) * (1.0 - num3 * num3) - sphereOfInfluence) / (num3 * sphereOfInfluence));
        num4 += M::Asin(num * num2 / (magnitude * sphereOfInfluence));
        ejectionAngle = EjectionAngleCalc(d.ejectionVelocity, num4, d.sourceBodyVelocity.normalized());
        if (OrbitOf(d.targetBody).semiMajorAxis < OrbitOf(d.sourceBody).semiMajorAxis) {
            ejectionAngleisRetrograde = true;
            ejectionAngle -= kPI;
            if (ejectionAngle < 0.0) ejectionAngle += kPI * 2.0;
        } else {
            ejectionAngleisRetrograde = false;
        }
    } catch (const std::exception&) {
        ejectionAngle = 0.0;
        ejectionDVPrograde = 0.0;
        ejectionDVNormal = 0.0;
        ejectionAngleisRetrograde = false;
    }
}

// ---- Gooding's Lambert solver (TransferMath.cs:1350-1776) ----------------------------------------------------------------

// TransferMath.cs:1583
double D8RT(double x) { return M::Sqrt(M::Sqrt(M::Sqrt(x))); }

// TransferMath.cs:1586
void LamGTL(double Mm, double Q, double QSQFM1, double X, double N, double& T, double& DT, double& D2T, double& D3T, int& IGTL) {
    constexpr double num = 0.4;
    T = 0.0;
    DT = 0.0;
    D2T = 0.0;
    D3T = 0.0;
    IGTL++;
    const bool flag = N == -1.0;
    const bool flag2 = N >= 1.0;
    const bool flag3 = N >= 2.0;
    const bool flag4 = N == 3.0;
    const double num2 = Q * Q;
    const double num3 = X * X;
    const double num4 = (1.0 - X) * (1.0 + X);
    if (!flag && !(Mm > 0.0) && !(X < 0.0) && std::fabs(num4) <= num) {
        double num5 = 1.0;
        double num6 = 0.0;
        double num7 = 0.0;
        double num8 = 0.0;
        if (flag2) num6 = 1.0;
        if (flag3) num7 = 1.0;
        if (flag4) num8 = 1.0;
        double num9 = 4.0;
        double num10 = Q * QSQFM1;
        int num11 = 0;
        double num12 = 0.0;
        if (Q < 0.5) num12 = 1.0 - Q * num2;
        if (Q >= 0.5) num12 = (1.0 / (1.0 + Q) + Q) * QSQFM1;
        double num13 = num9 / 3.0;
        T = num13 * num12;
        double num14 = T;
        do {
            num11++;
            const double num15 = num11;
            num5 *= num4;
            if (flag2 && num11 > 1) num6 *= num4;
            if (flag3 && num11 > 2) num7 *= num4;
            if (flag4 && num11 > 3) num8 *= num4;
            num9 = num9 * (num15 - 0.5) / num15;
            num10 *= num2;
            num12 += num10;
            num14 = T;
            const double num16 = num9 / (2.0 * num15 + 3.0);
            double num17 = num16 * num12;
            T -= num5 * ((1.5 * num15 + 0.25) * num17 / (num15 * num15 - 0.25) - num13 * num10);
            num13 = num16;
            num17 *= num15;
            if (flag2) DT += num17 * num6;
            if (flag3) D2T += num17 * num7 * (num15 - 1.0);
            if (flag4) D3T += num17 * num8 * (num15 - 1.0) * (num15 - 2.0);
        } while (static_cast<double>(num11) < N || T != num14);
        if (flag4) D3T = 8.0 * X * (1.5 * D2T - num3 * D3T);
        if (flag3) D2T = 2.0 * (2.0 * num3 * D2T - DT);
        if (flag2) DT = -2.0 * X * DT;
        T /= num3;
        return;
    }
    const double num18 = M::Sqrt(std::fabs(num4));
    const double num19 = M::Sqrt(QSQFM1 + num2 * num3);
    const double num20 = Q * X;
    double num21 = 0.0;
    double num22 = 0.0;
    double num23 = 0.0;
    double num24 = 0.0;
    double num25 = 0.0;
    double num26 = 0.0;
    if (num20 <= 0.0) {
        num21 = num19 - num20;
        num22 = Q * num19 - X;
    }
    if (num20 < 0.0 && flag) {
        num23 = QSQFM1 / num21;
        num24 = QSQFM1 * (num2 * num4 - num3) / num22;
    }
    if ((num20 == 0.0 && flag) || num20 > 0.0) {
        num23 = num19 + num20;
        num24 = Q * num19 + X;
    }
    if (num20 > 0.0) {
        num21 = QSQFM1 / num23;
        num22 = QSQFM1 * (num2 * num4 - num3) / num24;
    }
    if (!flag) {
        num25 = (!(num20 * num4 >= 0.0)) ? ((num3 - num2 * num4) / (X * num19 - Q * num4)) : (X * num19 + Q * num4);
        num26 = num21 * num18;
        if (X <= 1.0) {
            T = Mm * kPI + M::Atan2(num26, num25);
        } else if (num26 > num) {
            T = M::Log(num26 + num25);
        } else {
            const double num27 = num26 / (num25 + 1.0);
            double num28 = 2.0 * num27;
            const double num29 = num27 * num27;
            T = num28;
            double num30 = 1.0;
            double num31 = T;
            do {
                num30 += 2.0;
                num28 *= num29;
                num31 = T;
                T += num28 / num30;
            } while (T != num31);
        }
    }
    T = 2.0 * (T / num18 + num22) / num4;
    if (flag2 && num19 != 0.0) {
        double num32 = Q / num19;
        const double num33 = num32 * num32;
        num32 *= num33;
        DT = (3.0 * X * T - 4.0 * (num21 + num20 * QSQFM1) / num19) / num4;
        if (flag3) D2T = (3.0 * T + 5.0 * X * DT + 4.0 * num32 * QSQFM1) / num4;
        if (flag4) D3T = (8.0 * DT + 7.0 * X * D2T - 12.0 * num32 * num33 * X * QSQFM1) / num4;
    } else {
        DT = num22;
        D2T = num24;
        D3T = num23;
    }
}

// TransferMath.cs:1435
void LamGXL(double Mm, double Q, double QSQFM1, double TIN, int& N, double& X, double& XPL, int& IGTL) {
    constexpr double num = 1.7;
    constexpr double num2 = 0.5;
    constexpr double num3 = 0.03;
    constexpr double num4 = 0.15;
    constexpr double num5 = 1.0;
    constexpr double num6 = 0.24;
    constexpr double num7 = 3E-07;
    double T = 0.0, DT = 0.0, D2T = 0.0, D3T = 0.0;
    double num8 = 0.0;
    const double num9 = M::Atan2(QSQFM1, 2.0 * Q) / kPI;
    if (Mm == 0.0) {
        N = 1;
        LamGTL(Mm, Q, QSQFM1, 0.0, 0.0, T, DT, D2T, D3T, IGTL);
        const double num10 = TIN - T;
        if (num10 <= 0.0) {
            X = T * num10 / (-4.0 * TIN);
            return;
        }
        X = (0.0 - num10) / (num10 + 4.0);
        num8 = X + num * M::Sqrt(2.0 * (1.0 - num9));
        if (num8 < 0.0) X -= M::Sqrt(D8RT(0.0 - num8)) * (X + M::Sqrt(num10 / (num10 + 1.5 * T)));
        num8 = 4.0 / (4.0 + num10);
        X *= 1.0 + X * (num2 * num8 - num3 * X * M::Sqrt(num8));
        return;
    }
    double num11 = 1.0 / (1.5 * (Mm + 0.5) * kPI);
    if (num9 < 0.5) num11 = D8RT(2.0 * num9) * num11;
    if (num9 > 0.5) num11 = (2.0 - D8RT(2.0 - 2.0 * num9)) * num11;
    double T2 = 0.0;
    double num12 = 0.0;
    bool flag = false;
    for (int i = 1; i <= 12; i++) {
        LamGTL(Mm, Q, QSQFM1, num11, 3.0, T2, DT, D2T, D3T, IGTL);
        if (D2T != 0.0) {
            const double num13 = num11;
            num11 -= DT * D2T / (D2T * D2T - DT * D3T / 2.0);
            if (!(std::fabs(num13 / num11 - 1.0) > num7)) {
                flag = true;
                break;
            }
            continue;
        }
        flag = true;
        break;
    }
    if (!flag) {
        N = -1;
        return;
    }
    const double num14 = TIN - T2;
    bool flag2 = true;
    if (num14 < 0.0) {
        N = 0;
        return;
    }
    if (num14 == 0.0) {
        X = num11;
        N = 1;
        return;
    }
    N = 3;
    if (D2T == 0.0) D2T = 6.0 * Mm * kPI;
    X = M::Sqrt(num14 / (D2T / 2.0 + num14 / M::Pow(1.0 - num11, 2.0)));
    num8 = num11 + X;
    num8 = num8 * 4.0 / (4.0 + num14) + M::Pow(1.0 - num8, 2.0);
    X = X * (1.0 - (1.0 + Mm + num5 * (num9 - 0.5)) / (1.0 + num4 * Mm) * X * (num2 * num8 + num3 * X * M::Sqrt(num8))) + num11;
    num12 = D2T / 2.0;
    if (X >= 1.0) {
        N = 1;
        flag2 = false;
    }
    double T3 = 0.0;
    while (true) {
        if (flag2) {
            for (int j = 0; j < 3; j++) {
                LamGTL(Mm, Q, QSQFM1, X, 2.0, T3, DT, D2T, D3T, IGTL);
                T3 = TIN - T3;
                if (DT != 0.0) X += T3 * DT / (DT * DT + T3 * D2T / 2.0);
            }
            if (N != 3) break;
            N = 2;
            XPL = X;
        }
        flag2 = true;
        LamGTL(Mm, Q, QSQFM1, 0.0, 0.0, T, DT, D2T, D3T, IGTL);
        const double num15 = T - T2;
        const double num16 = TIN - T;
        if (num16 <= 0.0) {
            X = num11 - M::Sqrt(num14 / (num12 - num14 * (num12 / num15 - 1.0 / M::Pow(num11, 2.0))));
            continue;
        }
        X = (0.0 - num16) / (num16 + 4.0);
        num8 = X + num * M::Sqrt(2.0 * (1.0 - num9));
        if (num8 < 0.0) X -= M::Sqrt(D8RT(0.0 - num8)) * (X + M::Sqrt(num16 / (num16 + 1.5 * T)));
        num8 = 4.0 / (4.0 + num16);
        X *= 1.0 + (1.0 + Mm + num6 * (num9 - 0.5)) / (1.0 + num4 * Mm) * X * (num2 * num8 - num3 * X * M::Sqrt(num8));
        if (X <= -1.0) {
            N--;
            if (N == 1) X = XPL;
        }
    }
}

struct RhgSolution {
    int N = 0;
    double VR11 = 0.0, VT11 = 0.0, VR12 = 0.0, VT12 = 0.0, VR21 = 0.0, VT21 = 0.0, VR22 = 0.0, VT22 = 0.0;
};

// TransferMath.cs:1350
RhgSolution LambertRHG(double GM, double R1, double R2, double TH, double TDELT) {
    RhgSolution s;
    constexpr double num8 = kPI * 2.0;
    int IGTL = 0;
    double num9 = TH;
    int num10 = 0;
    while (num9 > num8) {
        num9 = num8;  // KSP quirk: `num9 = (num9 = num8)`, not a subtraction
        num10++;
    }
    num9 /= 2.0;
    const double num11 = R1 - R2;
    const double num12 = R1 * R2;
    const double num13 = 4.0 * num12 * M::Pow(M::Sin(num9), 2.0);
    const double num14 = M::Pow(num11, 2.0) + num13;
    const double num15 = M::Sqrt(num14);
    const double num16 = (R1 + R2 + num15) / 2.0;
    const double num17 = M::Sqrt(GM * num16 / 2.0);
    const double qSQFM = num15 / num16;
    const double q = M::Sqrt(num12) * M::Cos(num9) / num16;
    double num18 = 0.0;
    double d = 1.0;
    if (num15 != 0.0) {
        num18 = num11 / num15;
        d = num13 / num14;
    }
    const double tIN = 4.0 * num17 * TDELT / M::Pow(num16, 2.0);
    double num19 = 0.0, X = 0.0, XPL = 0.0, T = 0.0, DT = 0.0, D2T = 0.0, D3T = 0.0;
    LamGXL(num10, q, qSQFM, tIN, s.N, X, XPL, IGTL);
    for (int i = 1; i <= s.N; i++) {
        num19 = (i != 1) ? XPL : X;
        LamGTL(num10, q, qSQFM, num19, -1.0, T, DT, D2T, D3T, IGTL);
        double num20 = num17 * D3T * M::Sqrt(d);
        const double num21 = num17 * (DT - D2T * num18) / R1;
        const double num22 = num20 / R1;
        const double num23 = (0.0 - num17) * (DT + D2T * num18) / R2;
        num20 /= R2;
        if (i == 1) {
            s.VR11 = num21;
            s.VT11 = num22;
            s.VR12 = num23;
            s.VT12 = num20;
        } else {
            s.VR21 = num21;
            s.VT21 = num22;
            s.VR22 = num23;
            s.VT22 = num20;
        }
    }
    return s;
}

}  // namespace

// CelestialBody.cs:384
double MinOrbitalDistance(CelestialBody& body) { return Contracts::Lite::CelestialUtilities::GetMinimumOrbitalDistance(&body, 1.0f); }

// TransferMath.cs:755
double SafeOrbitRadius(CelestialBody& body) { return MinOrbitalDistance(body) * safetyEnvelope; }

// TransferMath.cs:994
double HohmannTimeOfFlight(const Orbit& origin, const Orbit& destination) {
    const double num = (origin.semiMajorAxis + destination.semiMajorAxis) * 0.5;
    const double gravParameter = origin.referenceBody->gravParameter;
    return kPI * M::Sqrt(num * num * num / gravParameter);
}

// TransferMath.cs:16
double AlignmentTime(Data& d, const Orbit* sourceOrbit, const Orbit* targetOrbit, double startUT, double offsetDegrees) {
    try {
        if (sourceOrbit != nullptr && targetOrbit != nullptr) {
            const bool num = SameSOITransfer(d);
            const bool flag = sourceOrbit->GetRelativeInclination(*targetOrbit) > 90.0;
            double num2 = 0.0;
            double num3 = 0.0;
            const auto spin = [&]() {
                return UtilMath::TwoPI / targetOrbit->period -
                       ((sourceOrbit->period == 0.0 || !sourceOrbit->referenceBody->rotates) ? 0.0 : (UtilMath::TwoPI / sourceOrbit->period));
            };
            const auto wrap = [&]() {
                if (num2 > 0.0 && num3 > 0.0) num2 -= UtilMath::TwoPI;
                if (num2 < 0.0) num2 += UtilMath::TwoPI;
            };
            if (num) {
                d.phaseAngleTarget = UtilMath::ClampRadians(
                    kPI * (1.0 - M::Pow((sourceOrbit->GetRadiusAtUT(startUT) + targetOrbit->semiMajorAxis) / (2.0 * targetOrbit->semiMajorAxis), 1.5)));
                double lat = 0.0, lon = 0.0, alt = 0.0;
                sourceOrbit->referenceBody->GetLatLonAltOrbital(sourceOrbit->getPositionAtUT(startUT), lat, lon, alt);
                d.phaseAngleCurrent = UtilMath::ClampRadians(targetOrbit->PhaseAngle(startUT) - sourceOrbit->PhaseAngle(startUT, lon));
                num2 = d.phaseAngleCurrent - (d.phaseAngleTarget + offsetDegrees * kDeg);
                num3 = spin();
                wrap();
            } else if (!flag) {
                d.phaseAngleTarget = UtilMath::ClampRadians(
                    kPI * (1.0 - M::Pow((sourceOrbit->semiMajorAxis + targetOrbit->semiMajorAxis) / (2.0 * targetOrbit->semiMajorAxis), 1.5)));
                d.phaseAngleCurrent = UtilMath::ClampRadians(targetOrbit->PhaseAngle(startUT) - sourceOrbit->PhaseAngle(startUT));
                num2 = d.phaseAngleCurrent - (d.phaseAngleTarget + offsetDegrees * kDeg);
                num3 = spin();
                wrap();
            } else {
                d.phaseAngleTarget = UtilMath::TwoPI - UtilMath::ClampRadians(
                    kPI * (1.0 - M::Pow((sourceOrbit->semiMajorAxis + targetOrbit->semiMajorAxis) / (2.0 * targetOrbit->semiMajorAxis), 1.5)));
                d.phaseAngleCurrent = UtilMath::TwoPI - UtilMath::ClampRadians(targetOrbit->PhaseAngle(startUT) - sourceOrbit->PhaseAngle(startUT));
                num2 = d.phaseAngleCurrent - (d.phaseAngleTarget + offsetDegrees * kDeg);
                num3 = UtilMath::TwoPI / targetOrbit->period + UtilMath::TwoPI / sourceOrbit->period;
            }
            return std::fabs(num2 / num3);
        }
        return -1.0;
    } catch (const std::exception& e) {
        Warn(e);
        return -1.0;
    }
}

// TransferMath.cs:83
double TransferDV(Data& d, double startUT) {
    try {
        if (d.hasVessel && d.startingOrbit != nullptr && d.targetBody != nullptr && d.sourceBody != nullptr) {
            if (!SolveLambert(d, startUT, *d.startingOrbit, OrbitOf(d.targetBody))) return -1.0;
            d.circularizedV = 0.0;
            return d.transferdV.magnitude() + d.circularizedV;
        }
        return -1.0;
    } catch (const std::exception& e) {
        Warn(e);
        return -1.0;
    }
}

// TransferMath.cs:115
bool SolveLambert(Data& d, double startUT, const Orbit& startOrbit, const Orbit& targetOrbit) {
    try {
        d.startBurnTime = startUT;
        d.arrivalTime = startUT + d.transferTime;
        const Orbit& sourceAroundParent = OrbitOf(startOrbit.referenceBody);
        double tA = sourceAroundParent.TrueAnomalyAtUT(startUT);
        Vector3d pos, vel, pos2, vel2, vi, vf;
        d.altitudeAtTransferTime = startOrbit.getRelativePositionAtUT(startUT).magnitude() - startOrbit.referenceBody->Radius;
        sourceAroundParent.GetOrbitalStateVectorsAtTrueAnomaly(tA, startUT, false, pos, vel);
        tA = targetOrbit.TrueAnomalyAtUT(d.arrivalTime);
        targetOrbit.GetOrbitalStateVectorsAtTrueAnomaly(tA, d.arrivalTime, false, pos2, vel2);
        double gravParameter = targetOrbit.referenceBody->gravParameter;
        const double transferTime = d.transferTime;
        SuperiorLambert(gravParameter, pos, vel, pos2, vel2, transferTime, vi, vf);
        d.ejectionVelocity = vi - vel;
        d.captureVelocity = vel2 - vf;
        d.sourceBodyVelocity = vel;
        double magnitude = d.ejectionVelocity.magnitude();
        gravParameter = startOrbit.referenceBody->gravParameter;
        if (d.startingOrbit == nullptr) throw std::runtime_error("NullReferenceException: startingOrbit");
        const double magnitude2 = d.startingOrbit->getRelativePositionAtUT(startUT).magnitude();
        const double sphereOfInfluence = startOrbit.referenceBody->sphereOfInfluence;
        const double num = M::Sqrt(gravParameter / magnitude2);
        const double num2 = M::Sqrt(magnitude * magnitude + 2.0 * num * num - 2.0 * gravParameter / sphereOfInfluence);
        d.vesselOriginOrbitalSpeed = num;
        const double num3 = magnitude2 * num2 * num2 / gravParameter - 1.0;
        const double num4 = magnitude2 * (1.0 + num3) / (1.0 - num3);
        if (num4 > 0.0 && num4 <= sphereOfInfluence) return false;
        if (!(d.ejectionVelocity.z == 0.0)) {
            const double num5 = d.ejectionVelocity.z / magnitude;
            d.ejectionInclination = M::Asin(num5);
            magnitude = M::Sqrt(num * num + num2 * num2 - 2.0 * num * num2 * M::Sqrt(1.0 - num5 * num5));
        } else {
            d.ejectionInclination = 0.0;
            magnitude = num2 - num;
        }
        d.transferdV = d.ejectionVelocity.normalized() * magnitude;
        return true;
    } catch (const std::exception& e) {
        Warn(e);
        return false;
    }
}

// TransferMath.cs:180
double FinalizeLambert(Data& d, double startUT, const Orbit& startOrbit, const Orbit& targetOrbit) {
    try {
        if (!SolveLambert(d, startUT, startOrbit, targetOrbit)) {
            d.calculationPercentage = 0;
            d.SetState(CalculationState::failed);
            return -1.0;
        }
        double ejectionDVNormal = 0.0, ejectionDVPrograde = 0.0, ejectionAngle = 0.0;
        bool retrograde = false;
        CalcEjectionValues(d, ejectionDVNormal, ejectionDVPrograde, ejectionAngle, retrograde);
        d.ejectAngle = ejectionAngle;
        Vector3d pos, vel;
        startOrbit.GetOrbitalStateVectorsAtUT(startUT, pos, vel);
        d.ejectAngleRetrograde = retrograde;
        d.transferdV = Vector3d(0.0, ejectionDVNormal, ejectionDVPrograde);
        return d.transferdV.magnitude() + d.correctiondV.magnitude();
    } catch (const std::exception& e) {
        Warn(e);
        return -1.0;
    }
}

// TransferMath.cs:302
void NoBurnRequired(Data& d) {
    d.correctionBurnRequired = false;
    d.correctionBurnTime = 0.0;
    d.correctiondV = Vector3d::zero();
}

// TransferMath.cs:399
bool SameSOITransfer(const Data& d) {
    CelestialBody* source = d.sourceBody;
    CelestialBody* target = d.targetBody;
    if (source == nullptr || target == nullptr) throw std::runtime_error("NullReferenceException: SourceBody / TargetBody");
    if (!source->HasChild(target) && !source->HasParent(target) && !source->isStar && !target->isStar) {
        if (source->referenceBody() != nullptr && target->referenceBody() != nullptr) return source->referenceBody()->name() == target->name();
        return false;
    }
    return true;
}

// TransferMath.cs:417 (:412 passes -1)
double CalcSameSOITransferDV(Data& d, const Orbit& startOrbit, double overrideTime) {
    try {
        bool findBestUT = true;
        const Orbit& targetOrbit = OrbitOf(d.targetBody);
        if (Orbit::RelativeInclination(startOrbit, targetOrbit) > 1.0) {
            findBestUT = false;
            const bool flag = startOrbit.GetRelativeInclination(targetOrbit) > 90.0;
            if (overrideTime > -1.0) {
                d.startBurnTime = overrideTime;
            } else {
                const double startBurnTime = TimeToANDN(startOrbit, targetOrbit, d.startBurnTime, false, !flag, d.otherNodeTime);
                d.startBurnTime = startBurnTime;
            }
        }
        Vector3d zero;
        d.transferPe = SafeOrbitRadius(*d.targetBody) * 2.0 - d.targetBody->Radius;
        if (d.sourceBody->HasParent(d.targetBody)) {
            const Orbit destOrb(0.0, 0.0, d.transferPe + d.targetBody->Radius, 1.0, 1.0, 1.0, 1.0, d.targetBody);
            d.transferTime = CalcTransferTime(OrbitOf(startOrbit.referenceBody), destOrb, d.startBurnTime);
            d.arrivalTime = d.startBurnTime + d.transferTime;
            zero = CalcdVReturn(d, startOrbit, d.startBurnTime, d.transferPe);
        } else {
            d.transferTime = CalcTransferTime(startOrbit, targetOrbit, d.startBurnTime);
            d.arrivalTime = d.startBurnTime + d.transferTime;
            zero = CalcdV(d, startOrbit, findBestUT);
        }
        Vector3d zero2;
        if (d.startingOrbit == nullptr) throw std::runtime_error("NullReferenceException: startingOrbit");
        if (d.startingOrbit->referenceBody->isStar) {
            double tA = d.startingOrbit->TrueAnomalyAtUT(d.startBurnTime);
            zero2 = d.startingOrbit->getOrbitalVelocityAtTrueAnomaly(tA, false).xzy();
            tA = targetOrbit.TrueAnomalyAtUT(d.arrivalTime);
            d.captureVelocity = targetOrbit.getOrbitalVelocityAtTrueAnomaly(tA, false).xzy();
        } else {
            zero2 = startOrbit.getOrbitalVelocityAtUT(d.startBurnTime).xzy();
            d.captureVelocity = targetOrbit.getOrbitalVelocityAtUT(d.arrivalTime).xzy();
        }
        d.ejectionVelocity = zero2 + Vector3d(0.0, 0.0, zero.z);
        d.altitudeAtTransferTime = startOrbit.getRelativePositionAtUT(d.startBurnTime).magnitude() - startOrbit.referenceBody->Radius;
        d.circularizedV = 0.0;
        d.transferdV = zero;
        return zero.magnitude() + d.circularizedV;
    } catch (const std::exception& e) {
        Warn(e);
        return 0.0;
    }
}

// TransferMath.cs:665 (a fresh TransferDataSimple: its two body setters only)
void CalculateStartEndXferTimes(CelestialBody& sourceBody, CelestialBody& targetBody, double afterUT, double offsetDegrees,
                                double& startTime, double& endTime) {
    endTime = 0.0;
    startTime = 0.0;
    Data d;
    d.SetSourceBody(&sourceBody);
    d.SetTargetBody(&targetBody);
    startTime = AlignmentTime(d, BodyOrbit(&sourceBody), BodyOrbit(&targetBody), afterUT, offsetDegrees);
    endTime = AlignmentTime(d, BodyOrbit(&sourceBody), BodyOrbit(&targetBody), afterUT, 0.0 - offsetDegrees);
}

// TransferMath.cs:687
double CalcCircularizeDV(const Data& d, double newApoapsis) {
    try {
        if (newApoapsis > 0.0) {
            if (d.targetBody == nullptr || d.startingOrbit == nullptr || d.sourceBody == nullptr)
                throw std::runtime_error("NullReferenceException: TransferDataSimple");
            double magnitude = d.captureVelocity.magnitude();
            const double num = M::Sqrt(d.targetBody->gravParameter / newApoapsis);
            magnitude = M::Sqrt(magnitude * magnitude + 2.0 * num * num - 2.0 * d.targetBody->gravParameter / d.targetBody->sphereOfInfluence) - num;
            magnitude = (d.ejectionVelocity.normalized() * magnitude).magnitude();
            if (d.startingOrbit->referenceBody->isStar || d.sourceBody->HasParent(d.targetBody))
                magnitude = d.captureVelocity.magnitude() - magnitude;
            return magnitude;
        }
        return 0.0;
    } catch (const std::exception& e) {
        Warn(e);
        return 0.0;
    }
}

// TransferMath.cs:760
bool InterceptBody(const Orbit& startOrbit, CelestialBody& target, const Vector3d& dV, double UT, int maxIter,
                   std::shared_ptr<Orbit>& intercept, double& closestApproach, int* patches) {
    closestApproach = std::numeric_limits<double>::max();
    // KSP runs this on the background worker (CheckEncounter computes the target-approach marker there)
    struct Background {
        const bool was = PatchedConics::IsBackgroundThread;
        Background() { PatchedConics::IsBackgroundThread = true; }
        ~Background() { PatchedConics::IsBackgroundThread = was; }
    } background;
    try {
        maxIter = std::max(maxIter, 5);
        // TransferMath.cs:12 `solverParameters` with maxTimeSolverIterations = 10 (CalculatePatch writes only counters into it)
        PatchedConics::SolverParameters solverParameters;
        solverParameters.maxTimeSolverIterations = 10;
        auto orbit = std::make_shared<Orbit>();
        Orbit::State state;
        startOrbit.GetOrbitalStateVectorsAtUT(UT, state);
        const Vector3d xzy = state.pos.xzy();
        const Vector3d xzy2 = state.vel.xzy();
        const Quaternionf look = UnityNative::LookRotation(xzy2.ToVector3f(), Vector3d::Cross(-xzy, xzy2).ToVector3f());
        const Vector3d vector3d = QuaternionD(look) * dV;
        Orbit start = startOrbit;  // the patch links of the C# point at the live object; nothing reads them back
        orbit->previousPatch = &start;
        orbit->UpdateFromFixedVectors(xzy.xzy(), xzy2.xzy() + vector3d.xzy(), startOrbit.referenceBody, UT);
        orbit->patchStartTransition = Orbit::PatchTransitionType::MANEUVER;
        orbit->StartUT = UT;
        orbit->EndUT = (orbit->eccentricity < 1.0) ? (UT + orbit->period) : orbit->period;
        int num = 0;
        auto orbit2 = std::make_shared<Orbit>();
        std::vector<std::shared_ptr<Orbit>> chain{orbit, orbit2};
        PatchedConics::CalculatePatch(*orbit, *orbit2, orbit->epoch, solverParameters, &target);
        if (patches != nullptr) ++*patches;
        const auto approach = [&]() {
            if ((orbit->referenceBody == &target || orbit->referenceBody == target.referenceBody()) &&
                (orbit->closestTgtApprUT > 0.0 || orbit->patchEndTransition == Orbit::PatchTransitionType::ENCOUNTER) && orbit->ClAppr > 0.0)
                closestApproach = M::Min(closestApproach, orbit->ClAppr);
        };
        approach();
        while (orbit->referenceBody != &target && num < maxIter) {
            if (orbit2->referenceBody == nullptr) orbit2->referenceBody = orbit->referenceBody;
            orbit = orbit2;
            orbit2 = std::make_shared<Orbit>();
            chain.push_back(orbit2);
            orbit2->previousPatch = orbit.get();
            PatchedConics::CalculatePatch(*orbit, *orbit2, orbit->epoch, solverParameters, &target);
            if (patches != nullptr) ++*patches;
            orbit2->previousPatch = orbit.get();
            approach();
            num++;
        }
        intercept = std::make_shared<Orbit>(*orbit);
        intercept->previousPatch = nullptr;  // the chain ends with this call
        intercept->nextPatch = nullptr;
        intercept->closestEncounterPatch = nullptr;
        return intercept->referenceBody == &target;
    } catch (const std::exception& e) {
        Warn(e);
        intercept = nullptr;
        return false;
    }
}

// TransferMath.cs:826
double TimeToANDN(const Orbit& currentOrbit, const Orbit& targetOrbit, double startTime, bool ascending, bool closest, double& otherNode) {
    try {
        otherNode = 0.0;
        double num = 0.0;
        if (ascending || closest) {
            num = currentOrbit.TimeOfTrueAnomaly(Orbit::AscendingNodeTrueAnomaly(currentOrbit, targetOrbit), startTime);
            if (ascending) return num;
        }
        const double num2 = currentOrbit.TimeOfTrueAnomaly(Orbit::DescendingNodeTrueAnomaly(currentOrbit, targetOrbit), startTime);
        if (closest && num < num2) {
            otherNode = num2;
            return num;
        }
        otherNode = num;
        return num2;
    } catch (const std::exception& e) {
        Warn(e);
        otherNode = 0.0;
        return 0.0;
    }
}

// TransferMath.cs:315
Vector3d DVTimeInterCBXfer(const Orbit& o, double UT, const Orbit& target, bool syncPhaseAngle, double& burnUT, double& transferTime) {
    double burnUT2 = 0.0;
    const Orbit* parent = o.referenceBody != nullptr ? BodyOrbit(o.referenceBody) : nullptr;
    const Vector3d fromThat = DVTimeHohmann(parent == nullptr ? o : *parent, target, UT, syncPhaseAngle, burnUT2);
    const Vector3d normalized = Vector3d::Exclude(-o.GetOrbitNormal().xzy().normalized(), fromThat).normalized();
    const Ejection ej = EjectionFrom(o, fromThat);
    transferTime = ej.timeToSoi;
    const Vector3d vec = RotateFloat(0.0f - static_cast<float>(90.0 + ej.turn), -o.GetOrbitNormal().xzy().normalized(), normalized);
    const double tA = o.TrueAnomalyFromVector(vec);
    burnUT = o.TimeOfTrueAnomaly(tA, burnUT2 - o.period);
    if (burnUT2 - burnUT > o.period / 2.0 || burnUT < UT) burnUT += o.period;
    const Vector3d vector3d2 = RotateFloat(0.0f - static_cast<float>(ej.turn), -o.GetOrbitNormal().xzy().normalized(), normalized);
    const Vector3d vector3d3 = ej.speed * vector3d2;
    const Vector3d xzy2 = o.getOrbitalVelocityAtUT(burnUT).xzy();
    return vector3d3 - xzy2;
}

// TransferMath.cs:343 (:309 CalculateCorrectionBurn calls it with DT = arrivalTime - burnUT)
Vector3d DeltaVToInterceptAtTime(const Orbit& o, double initialUT, const Orbit& target, double DT, Vector3d& secondDV) {
    double tA = o.TrueAnomalyAtUT(initialUT);
    Vector3d pos, vel, pos2, vel2, vi, vf;
    o.GetOrbitalStateVectorsAtTrueAnomaly(tA, initialUT, false, pos, vel);
    tA = target.TrueAnomalyAtUT(initialUT + DT);
    target.GetOrbitalStateVectorsAtTrueAnomaly(tA, initialUT + DT, false, pos2, vel2);
    LambertSolver(target.referenceBody->gravParameter, pos, vel, pos2, vel2, DT, 0, vi, vf);
    secondDV = vel2 - vf;
    return vi - vel;
}

// TransferMath.cs:1150
bool ChangingPeriapsis(const Orbit& start, const Orbit& target, double UT) {
    const Vector3d vec = -start.getRelativePositionAtUT(UT).xzy();
    return target.RadiusAtTrueAnomaly(target.TrueAnomalyFromVector(vec)) <= start.ApR();
}

// TransferMath.cs:1268
void LambertSolver(double mu, const Vector3d& r1, const Vector3d& v1, const Vector3d& r2, const Vector3d& v2, double tof, int nrev,
                   Vector3d& vi, Vector3d& vf) {
    static_cast<void>(v2);
    const double magnitude = r1.magnitude();
    const double magnitude2 = r2.magnitude();
    Vector3d lhs = Vector3d::Cross(r1, v1);
    lhs = lhs / lhs.magnitude();
    const Vector3d vector3d = r1 / magnitude;
    const Vector3d vector3d2 = r2 / magnitude2;
    Vector3d vector3d3 = Vector3d::Cross(vector3d, vector3d2);
    vector3d3 = vector3d3 / vector3d3.magnitude();
    double num = Vector3d::Dot(vector3d, vector3d2);
    if (num > 1.0) num = 1.0;
    if (num < -1.0) num = -1.0;
    num = M::Acos(num);
    double num2 = Vector3d::Dot(lhs, vector3d3);
    if (num2 > 1.0) num2 = 1.0;
    if (num2 < -1.0) num2 = -1.0;
    num2 = M::Acos(num2);
    if (num2 > kPI / 2.0 && tof > 0.0) {
        num = kPI * 2.0 - num;
        vector3d3 = -vector3d3;
    }
    if (num2 < kPI / 2.0 && tof < 0.0) {
        num = kPI * 2.0 - num;
        vector3d3 = -vector3d3;
    }
    const Vector3d lhs2 = vector3d3;
    Vector3d vector3d4 = Vector3d::Cross(vector3d3, vector3d);
    vector3d4 = vector3d4 / vector3d4.magnitude();
    Vector3d vector3d5 = Vector3d::Cross(lhs2, vector3d2);
    vector3d5 = vector3d5 / vector3d5.magnitude();
    num += kPI * 2.0 * static_cast<double>(std::abs(nrev));
    const RhgSolution s = LambertRHG(mu, magnitude, magnitude2, num, tof);
    if (nrev > 0 && (s.N == -1 || s.N == 0)) {
        vi = Vector3d::zero();
        vf = Vector3d::zero();
    }
    if (nrev > 0 && s.N > 1) {
        vi = s.VR21 * vector3d + s.VR21 * vector3d4;  // KSP quirk: the radial speed on both axes
        vf = s.VR22 * vector3d2 + s.VT22 * vector3d5;
    } else {
        vi = s.VR11 * vector3d + s.VT11 * vector3d4;
        vf = s.VR12 * vector3d2 + s.VT12 * vector3d5;
    }
}

// TransferMath.cs:1778
void SuperiorLambert(double mu, const Vector3d& r1, const Vector3d& v1, const Vector3d& r2, const Vector3d& v2, double tof, Vector3d& vi,
                     Vector3d& vf) {
    static_cast<void>(v1);
    static_cast<void>(v2);
    try {
        const double magnitude = r1.magnitude();
        const double magnitude2 = r2.magnitude();
        const double num = std::fabs((r2 - r1).magnitude());
        const double num2 = magnitude + magnitude2 + num;
        const double num3 = magnitude + magnitude2 - num;
        double angleParameter = M::Sqrt(num3 / num2);
        if (Vector3d::Cross(r1, r2).z < 0.0) angleParameter = 0.0 - angleParameter;
        const double nTime = 4.0 * tof * M::Sqrt(mu / (num2 * num2 * num2));
        const double num4 = 2.0 / 3.0 * (1.0 - angleParameter * angleParameter * angleParameter);
        const auto fy = [angleParameter](double xd) {
            return (angleParameter < 0.0) ? (0.0 - M::Sqrt(1.0 - angleParameter * angleParameter * (1.0 - xd * xd)))
                                          : M::Sqrt(1.0 - angleParameter * angleParameter * (1.0 - xd * xd));
        };
        const BisectFunc bisectFunc = [&](double xx) {
            const double num14 = fy(xx);
            const double num15 = M::Sqrt(xx * xx - 1.0);
            const double num16 = M::Sqrt(num14 * num14 - 1.0);
            return (kPI / 2.0 - M::Atan(num14 / num16) - (kPI / 2.0 - M::Atan(xx / num15)) + xx * num15 - num14 * num16) /
                       (num15 * num15 * num15) -
                   nTime;
        };
        const BisectFunc f = [&](double xx) {
            const double num11 = fy(xx);
            const double num12 = M::Sqrt(1.0 - xx * xx);
            const double num13 = M::Sqrt(1.0 - num11 * num11);
            return (kPI / 2.0 - M::Atan(xx / num12) - M::Atan(num13 / num11) - xx * num12 + num11 * num13) / (num12 * num12 * num12) - nTime;
        };
        double num5;
        double num6;
        if (std::fabs(nTime - num4) < 1E-06) {
            num5 = 1.0;
            num6 = (!(angleParameter < 0.0)) ? 1 : -1;
        } else if (nTime < num4) {
            double a = 1.0;
            double num7 = 2.0;
            while (bisectFunc(num7) > 0.0) {
                a = num7;
                num7 *= 2.0;
            }
            num5 = Root(bisectFunc, a, num7, 1E-06);
            num6 = fy(num5);
        } else {
            const double num8 = M::Acos(angleParameter) + angleParameter * M::Sqrt(1.0 - angleParameter * angleParameter);
            if (std::fabs(nTime - num8) < 1E-06) {
                num5 = 0.0;
                num6 = fy(num5);
            } else {
                double a2 = 0.0;
                double b = 1.0;
                if (nTime > num8) {
                    a2 = -1.0;
                    b = 0.0;
                }
                num5 = Root(f, a2, b, 1E-06);
                num6 = fy(num5);
            }
        }
        const double num9 = M::Sqrt(mu) * (num6 * (1.0 / M::Sqrt(num3)) + num5 * (1.0 / M::Sqrt(num2)));
        const double num10 = M::Sqrt(mu) * (num6 * (1.0 / M::Sqrt(num3)) - num5 * (1.0 / M::Sqrt(num2)));
        const Vector3d vector3d = (r2 - r1) * (num9 / num);
        vf = vector3d - r2 * (num10 / magnitude2);
        vi = vector3d + r1 * (num10 / magnitude);
    } catch (const std::exception& e) {
        Warn(e);
        vi = Vector3d::zero();
        vf = Vector3d::zero();
    }
}

}  // namespace ksp::transfer
