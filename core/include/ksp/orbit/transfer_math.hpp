// TransferMath (TransferMath.cs): the numbers behind KSP's maneuver tool, and the fields of TransferDataSimple it works on
// (TransferDataSimple.cs, TransferDataBase.cs). Pure double maths over ksp::Orbit / PatchedConics; no Unity, no UI, no threads.
// The background worker that drives it (TransferTypeSimple.bw_CalculateTransfer and what it calls) is ksp/orbit/transfer_search.hpp.
//
// Ported as KSP writes it, quirks included (each marked "KSP quirk" in transfer_math.cpp). Not ported because nothing in the game
// calls them: TransferMath.Bisect (:865), the string overload of CalculateStartEndXferTimes (:677) and the Alarm Clock's
// CalculateStartEndXferTimes without a start time (:656; the alarm clock is on hold).
//
// Frames: every Vector3d below is what the C# holds (zup local for state vectors of Orbit, see ksp/orbit/orbit.hpp); `transferdV` is
// the node frame (radial, normal, prograde) once FinalizeLambert has run, and a zup-local vector between SolveLambert and it.
#pragma once

#include <memory>

#include "ksp/math/vector3d.hpp"

namespace ksp {

class CelestialBody;
class ManeuverNode;
class Orbit;
class PatchedConicSolver;

namespace transfer {

// TransferDataBase.cs:8
enum class CalculationState { waiting = 0, calculating = 1, failed = 2, complete = 3 };

// TransferDataSimple + TransferDataBase. `solver` stands for `vessel.patchedConicSolver`; `hasVessel` for `vessel != null`.
struct Data {
    // TransferDataBase.cs:20-34
    double startUT = 0.0;
    int positionNodeIdx = 0;
    std::shared_ptr<ManeuverNode> currentPositionNode;
    std::shared_ptr<Orbit> startingOrbit;
    PatchedConicSolver* solver = nullptr;
    bool hasVessel = false;
    double startBurnTime = 0.0;
    int calculationPercentage = 0;
    CalculationState calculationState = CalculationState::waiting;
    // counts CalculationState assignments, for the calculationStateChangedCallback (ManeuverToolUIFrame.SetCalculationState)
    unsigned stateRevision = 0;
    void SetState(CalculationState value) {
        calculationState = value;
        ++stateRevision;
    }

    // TransferDataSimple.cs:23-66
    CelestialBody* sourceBody = nullptr;
    CelestialBody* targetBody = nullptr;
    double arrivalTime = 0.0;
    double optimalPhaseAngleTime = 0.0;
    double transferTime = 0.0;
    double altitudeAtTransferTime = 0.0;
    Vector3d ejectionVelocity;
    Vector3d captureVelocity;
    double phaseAngleTarget = 0.0;
    double phaseAngleCurrent = 0.0;
    double transferPe = 0.0;
    double ejectAngle = 0.0;
    bool ejectAngleRetrograde = false;
    Vector3d transferdV;
    double circularizedV = 0.0;
    double vesselOriginOrbitalSpeed = 0.0;
    double ejectionInclination = 0.0;
    Vector3d sourceBodyVelocity;
    bool correctionBurnRequired = false;
    double correctionBurnTime = 0.0;
    Vector3d correctiondV;
    double otherNodeTime = 0.0;

    // TransferDataSimple.cs:111 SourceBody / :128 TargetBody setters: a change sets calculationPercentage = 0 and state waiting
    void SetSourceBody(CelestialBody* value) {
        if (sourceBody == nullptr || sourceBody != value) {
            calculationPercentage = 0;
            SetState(CalculationState::waiting);
            sourceBody = value;
        }
    }
    void SetTargetBody(CelestialBody* value) {
        if (targetBody == nullptr || targetBody != value) {
            calculationPercentage = 0;
            SetState(CalculationState::waiting);
            targetBody = value;
        }
    }
};

inline constexpr double safetyEnvelope = 1.025;  // TransferMath.cs:10

// body.minOrbitalDistance (CelestialBody.cs:384: CelestialUtilities.GetMinimumOrbitalDistance(this, 1f)). The prefab field keeps its
// serialized 100000 in kspcore (CelestialBody::SetupConstants), so the value is computed when it is read.
double MinOrbitalDistance(CelestialBody& body);
double SafeOrbitRadius(CelestialBody& body);  // TransferMath.cs:755

double AlignmentTime(Data& d, const Orbit* sourceOrbit, const Orbit* targetOrbit, double startUT, double offsetDegrees = 0.0);  // :16
double TransferDV(Data& d, double startUT);                                                                                  // :83
bool SolveLambert(Data& d, double startUT, const Orbit& startOrbit, const Orbit& targetOrbit);                               // :115
double FinalizeLambert(Data& d, double startUT, const Orbit& startOrbit, const Orbit& targetOrbit);                          // :180
void NoBurnRequired(Data& d);                                                                                                // :302
bool SameSOITransfer(const Data& d);                                                                                         // :399
double CalcSameSOITransferDV(Data& d, const Orbit& startOrbit, double overrideTime = -1.0);                                  // :417
// universalTime: Planetarium.GetUniversalTime() is not read here
void CalculateStartEndXferTimes(CelestialBody& sourceBody, CelestialBody& targetBody, double afterUT, double offsetDegrees,
                                double& startTime, double& endTime);                                                         // :665
double CalcCircularizeDV(const Data& d, double newApoapsis);                                                                 // :687
double HohmannTimeOfFlight(const Orbit& origin, const Orbit& destination);                                                   // :994
bool ChangingPeriapsis(const Orbit& start, const Orbit& target, double UT);                                                  // :1150

// :760. `intercept` is the last patch (null on an exception); `patches` counts the CalculatePatch calls (the worker's budget).
bool InterceptBody(const Orbit& startOrbit, CelestialBody& target, const Vector3d& dV, double UT, int maxIter,
                   std::shared_ptr<Orbit>& intercept, double& closestApproach, int* patches = nullptr);

// :315 DVTimeInterCBXfer (world velocity), :826 TimeToANDN, :309 CalculateCorrectionBurn
Vector3d DVTimeInterCBXfer(const Orbit& o, double UT, const Orbit& target, bool syncPhaseAngle, double& burnUT,
                           double& transferTime);
double TimeToANDN(const Orbit& currentOrbit, const Orbit& targetOrbit, double startTime, bool ascending, bool closest,
                  double& otherNode);
Vector3d DeltaVToInterceptAtTime(const Orbit& o, double initialUT, const Orbit& target, double DT, Vector3d& secondDV);  // :343

// :1268 and :1778
void LambertSolver(double mu, const Vector3d& r1, const Vector3d& v1, const Vector3d& r2, const Vector3d& v2, double tof,
                   int nrev, Vector3d& vi, Vector3d& vf);
void SuperiorLambert(double mu, const Vector3d& r1, const Vector3d& v1, const Vector3d& r2, const Vector3d& v2, double tof,
                     Vector3d& vi, Vector3d& vf);

}  // namespace transfer
}  // namespace ksp
