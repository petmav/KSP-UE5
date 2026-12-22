// WP-UE-04c: OrbitTargeter.cs, the map view's target markers: ascending / descending node, the one or two intersect markers and
// the closest-approach marker, with their captions and the reference-patch selection. The conic maths is behind two small
// interfaces (what OrbitTargeter asks of an Orbit and of a PatchRendering), so the gate can script them; the live adapters and
// SetTarget (OrbitTargeter.cs:755) are in OrbitTargeterHost.
//
// Positions are published in world metres (the point before ScaledSpace.LocalToScaledSpace); the two values KSP computes from
// scaled-space points (the intersect markers' angle) go through the float scaled point as KSP does.
// Not ported: the cursor node, the context menus (the mouse UI) and the dotted lines' material.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"

namespace ksp {
class CelestialBody;
class Orbit;
class OrbitDriver;
class PatchedConicSolver;
class Vessel;
}  // namespace ksp

namespace ksp::ui {

// what OrbitTargeter reads of an Orbit patch
class TargetPatch {
public:
    virtual ~TargetPatch() = default;
    virtual int ReferenceBodyId() const = 0;
    virtual Vector3d BodyPosition() const = 0;                       // referenceBody.position
    virtual double StartUT() const = 0;
    virtual double ClosestTgtApprUT() const = 0;
    virtual Vector3d OrbitNormal() const = 0;                        // GetOrbitNormal
    virtual double TrueAnomalyOfZupVector(const Vector3d& v) const = 0;
    virtual bool TAWithinBounds(double tA) const = 0;                // PatchedConics.TAIsWithinPatchBounds
    virtual double DTForTrueAnomaly(double tA) const = 0;            // GetDTforTrueAnomaly(tA, 0)
    virtual double RadiusAtTrueAnomaly(double tA) const = 0;
    virtual double TrueAnomalyAtUT(double ut) const = 0;
    virtual Vector3d RelativePositionAtUT(double ut) const = 0;
    virtual Vector3d OrbitalVelocityAtUT(double ut) const = 0;
    virtual Vector3d PositionAtUT(double ut) const = 0;              // getPositionAtUT (world)
    virtual bool PeApIntersects(const TargetPatch& other, double threshold) const = 0;
    // Orbit.FindClosestPoints(this, other, ..., 0.0001, 20): the number found, the true anomalies of the two points
    virtual int FindClosestPoints(const TargetPatch& other, double& ffp, double& ffs, double& sfp, double& sfs) const = 0;
};

// what OrbitTargeter reads of the PatchRendering it draws on
class TargetRender {
public:
    virtual ~TargetRender() = default;
    // PatchRendering.GetScaledSpacePointFromTA before LocalToScaledSpace (world metres)
    virtual Vector3d LocalPointFromTA(double tA, double ut) const = 0;
    virtual Vector3d RefBodyPosition() const = 0;                    // cb, before LocalToScaledSpace
};

enum class TargetMarkerKind : int { AscendingNode, DescendingNode, Intersect1Own, Intersect1Target, Intersect2Own, Intersect2Target,
                                    ApproachOwn, ApproachTarget };

struct TargetMarker {
    TargetMarkerKind kind{};
    Vector3d pos, pos2;          // world metres; pos2 is the other end of the dotted line
    bool line = false;           // lineOk with a pos2
    double separation = 0.0;     // intersects and approach: km
    double relSpeed = 0.0;       // intersects: m/s
    double angle = 0.0;          // intersects: radians between the two points seen from the body
    double ut = 0.0;             // intersects and approach
    double relativeInclination = 0.0;  // AN / DN: degrees
    std::string header, line1, line2, line3;
};

// ScaledSpace.cs:28, :120
struct ScaledSpaceFrame {
    Vector3d totalOffset;
    float scaleFactor = 6000.0f;
    Vector3d ToScaled(const Vector3d& p) const;
};

struct TargetMarkerInput {
    const TargetPatch* ref = nullptr;            // refPatch
    const TargetPatch* target = nullptr;         // tgtRefPatch
    const TargetRender* render = nullptr;        // pr
    bool targetIsVessel = false, targetIsBody = false;
    bool encountersTarget = false;
    double now = 0.0;                            // Planetarium.GetUniversalTime
    ScaledSpaceFrame scaled;
    // the target vessel's solver (UpdateISectMarkers): the patch index containing ut (-1 none) and that renderer's cb
    const void* targetSolverContext = nullptr;
    int (*targetPatchIndexAtUT)(const void* context, double ut) = nullptr;
    Vector3d (*targetRenderBody)(const void* context, int index) = nullptr;
};

// OrbitTargeter.cs:858 UpdateNodesAndVectors after its guards (CanDrawAnyLines, DropInvalidTargets): the visible markers
void UpdateTargetMarkers(const TargetMarkerInput& in, std::vector<TargetMarker>& out);

// ---- the reference patch (OrbitTargeter.cs:611 FindPatch, :634 ReferencePatchSelect, :700 getTargetReferencePatch) --------------
struct PatchSelectInput {
    std::vector<int> renderBodies;     // referenceBody of pcr.flightPlanRenders (maneuver case) or pcr.patchRenders
    bool flightPlan = false;           // maneuverNodes.Count > 0 && flightPlanRenders.Count > 0
    int patchesAhead = 0;              // solver.patchesAhead
    int lastNodePatchIndex = 0;        // solver.patches.IndexOf(solver.FindPatchContainingUT(lastNode.UT))
    bool hasTarget = false;
    int targetBodyId = -1;             // target.celestialBody, -1 for a vessel
    int targetOrbitBodyId = -1;        // target.orbit.referenceBody
};
struct PatchSelect {
    int index = 0;                     // pr = list[index]
    bool encountersTarget = false;
};
PatchSelect ReferencePatchSelect(const PatchSelectInput& in);

// OrbitTargeter: the target it was given, the target vessel's conic solver, the markers of a frame.
class OrbitTargeterHost {
public:
    OrbitTargeterHost();
    ~OrbitTargeterHost();
    OrbitTargeterHost(const OrbitTargeterHost&) = delete;
    OrbitTargeterHost& operator=(const OrbitTargeterHost&) = delete;

    // FlightGlobals.SetVesselTarget's ActiveVessel.orbitTargeter.SetTarget (FlightGlobals.cs:688), applied when the target changed
    void SyncTarget();
    // the target vessel's PatchedConicSolver.Start / Update of one frame
    void UpdateTargetSolver();
    // LateUpdate (:172): the markers of this frame (empty without a map, a target or a solver)
    void LateUpdate(bool mapEnabled, std::vector<TargetMarker>& out);
    void Release();                    // the flight scene's objects are going away
    const PatchedConicSolver* TargetSolver() const { return targetSolver_.get(); }

private:
    void SetTarget(OrbitDriver* tgt, PatchedConicSolver& own);   // :769
    void DetachTarget();

    OrbitDriver* target_ = nullptr;
    CelestialBody* targetBody_ = nullptr;
    Vessel* targetVessel_ = nullptr;
    uint32_t targetVesselId_ = 0;
    Vessel* host_ = nullptr;           // the vessel whose orbitTargeter this is
    std::unique_ptr<PatchedConicSolver> targetSolver_;
};

}  // namespace ksp::ui
