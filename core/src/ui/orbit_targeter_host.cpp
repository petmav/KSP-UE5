// WP-UE-04c: the live half of ksp/ui/orbit_targeter.hpp: the adapters over Orbit and PatchRendering, SetTarget and LateUpdate.
#include <algorithm>

#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/patched_conics.hpp"
#include "ksp/orbit/trajectory.hpp"
#include "ksp/ui/flight_panels.hpp"
#include "ksp/ui/orbit_targeter.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

namespace {

class LivePatch final : public TargetPatch {
public:
    Orbit& o;
    explicit LivePatch(Orbit& orbit) : o(orbit) {}
    int ReferenceBodyId() const override { return o.referenceBody->flightGlobalsIndex; }
    Vector3d BodyPosition() const override { return o.referenceBody->position; }
    double StartUT() const override { return o.StartUT; }
    double ClosestTgtApprUT() const override { return o.closestTgtApprUT; }
    Vector3d OrbitNormal() const override { return o.GetOrbitNormal(); }
    double TrueAnomalyOfZupVector(const Vector3d& v) const override { return o.GetTrueAnomalyOfZupVector(v); }
    bool TAWithinBounds(double tA) const override { return PatchedConics::TAIsWithinPatchBounds(tA, o); }
    double DTForTrueAnomaly(double tA) const override { return o.GetDTforTrueAnomaly(tA, 0.0); }
    double RadiusAtTrueAnomaly(double tA) const override { return o.RadiusAtTrueAnomaly(tA); }
    double TrueAnomalyAtUT(double ut) const override { return o.TrueAnomalyAtUT(ut); }
    Vector3d RelativePositionAtUT(double ut) const override { return o.getRelativePositionAtUT(ut); }
    Vector3d OrbitalVelocityAtUT(double ut) const override { return o.getOrbitalVelocityAtUT(ut); }
    Vector3d PositionAtUT(double ut) const override { return o.getPositionAtUT(ut); }
    bool PeApIntersects(const TargetPatch& other, double threshold) const override {
        return Orbit::PeApIntersects(o, static_cast<const LivePatch&>(other).o, threshold);
    }
    int FindClosestPoints(const TargetPatch& other, double& ffp, double& ffs, double& sfp, double& sfs) const override {
        double cd = 0.0, ccd = 0.0;
        int iterations = 0;
        return Orbit::FindClosestPoints(o, static_cast<const LivePatch&>(other).o, cd, ccd, ffp, ffs, sfp, sfs, 0.0001, 20, iterations);
    }
};

// PatchRendering.cs:455 UpdatePR's relativity and trajectory, for GetScaledSpacePointFromTA (:654) and cb
class LiveRender final : public TargetRender {
public:
    LiveRender(Orbit& patch, const CelestialBody* mainBody, const CelestialBody* focus) : patch_(patch) {
        CelestialBody* ref = patch.referenceBody;
        relativeTo_ = ref->referenceBody();
        relativity_ = PatchRelativityMode(static_cast<RelativityMode>(GameSettings::CONIC_PATCH_DRAW_MODE),
                                          patch.patchEndTransition == Orbit::PatchTransitionType::FINAL, mainBody->HasParent(ref),
                                          ref == mainBody, focus != nullptr && (ref == focus || ref->HasChild(focus)));
        // The conversions read the reference body and the patch (and the zero refBodyPos) only, so the 48 samples of
        // Trajectory.UpdateFromOrbit, which the map lines take, are not computed again for the markers
        trajectory_.patch = &patch;
        trajectory_.referenceBody = patch.referenceBody;
    }
    Vector3d LocalPointFromTA(double tA, double ut) const override {
        const Vector3d p = patch_.getRelativePositionFromTrueAnomaly(tA).xzy();
        switch (relativity_) {
            case RelativityMode::LOCAL_AT_SOI_ENTRY_UT: return trajectory_.ConvertPointToLocalAtUT(p, patch_.StartUT, relativeTo_);
            case RelativityMode::LOCAL_AT_SOI_EXIT_UT: return trajectory_.ConvertPointToLocalAtUT(p, patch_.EndUT, relativeTo_);
            case RelativityMode::RELATIVE: return trajectory_.ConvertPointToRelative(p, ut, relativeTo_);
            case RelativityMode::DYNAMIC:
                return trajectory_.ConvertPointToLerped(p, ut, patch_.referenceBody, relativeTo_,
                                                        Planetarium::GetUniversalTime() + patch_.timeToPe, patch_.EndUT, 2.0);
            default: return trajectory_.ConvertPointToLocal(p);
        }
    }
    Vector3d RefBodyPosition() const override {
        const double from = std::max(Planetarium::GetUniversalTime(), patch_.StartUT);
        switch (relativity_) {
            case RelativityMode::LOCAL_AT_SOI_ENTRY_UT: return trajectory_.GetRefBodyPosLocalAtUT(relativeTo_, patch_.StartUT);
            case RelativityMode::LOCAL_AT_SOI_EXIT_UT: return trajectory_.GetRefBodyPosLocalAtUT(relativeTo_, patch_.EndUT);
            case RelativityMode::RELATIVE: return trajectory_.GetRefBodyPosRelative(relativeTo_);
            case RelativityMode::DYNAMIC:
                return trajectory_.GetRefBodyPosLerped(patch_.referenceBody, relativeTo_, from, patch_.EndUT, 2.0);
            default: return trajectory_.GetRefBodyPosLocal();
        }
    }

private:
    Orbit& patch_;
    CelestialBody* relativeTo_ = nullptr;
    RelativityMode relativity_ = RelativityMode::LOCAL_TO_BODIES;
    mutable Trajectory trajectory_;
};

bool Alive(const Vessel* v, uint32_t id) {
    for (const Vessel* o : FlightGlobals::Vessels)
        if (o == v) return o->persistentId == id;
    return false;
}

const CelestialBody* CameraFocus() {
    const PlanetariumCamera* cam = PlanetariumCamera::fetch;
    if (cam == nullptr || cam->target == nullptr) return nullptr;
    if (cam->target->celestialBody != nullptr) return cam->target->celestialBody;
    return cam->target->vessel != nullptr ? cam->target->vessel->mainBody() : nullptr;
}

}  // namespace

OrbitTargeterHost::OrbitTargeterHost() = default;
OrbitTargeterHost::~OrbitTargeterHost() { Release(); }

// Vessel.cs:2311 DetachPatchedConicsSolver of the target (OrbitTargeter.cs:766)
void OrbitTargeterHost::DetachTarget() {
    if (targetSolver_) {
        if (Alive(targetVessel_, targetVesselId_) && targetVessel_->patchedConicSolver == targetSolver_.get()) {
            targetVessel_->flightPlanNode.ClearData();
            targetSolver_->Save(targetVessel_->flightPlanNode);
            targetVessel_->patchedConicSolver = nullptr;
            targetVessel_->set_PatchedConicsAttached(false);
        } else if (!Alive(targetVessel_, targetVesselId_)) {
            targetSolver_->obtDriver = nullptr;  // the driver went with the vessel
        }
        targetSolver_.reset();
    }
    target_ = nullptr;
    targetBody_ = nullptr;
    targetVessel_ = nullptr;
    targetVesselId_ = 0;
}

void OrbitTargeterHost::Release() {
    DetachTarget();
    host_ = nullptr;
}

void OrbitTargeterHost::SyncTarget() {
    Vessel* active = FlightGlobals::ActiveVessel;
    PatchedConicSolver* own = active != nullptr ? active->patchedConicSolver : nullptr;
    if (own == nullptr || active != host_) {
        // the OrbitTargeter belongs to the vessel's patched conics: a new vessel, a new component
        DetachTarget();
        host_ = own != nullptr ? active : nullptr;
    }
    if (own == nullptr) return;
    if (targetVessel_ != nullptr && !Alive(targetVessel_, targetVesselId_)) DetachTarget();
    ITargetable* tgt = FlightGlobals::VesselTarget();
    OrbitDriver* driver = tgt != nullptr ? tgt->GetOrbitDriver() : nullptr;
    if (driver == active->orbitDriver.get()) driver = nullptr;  // FlightGlobals.cs:690
    if (driver != target_) SetTarget(driver, *own);
}

// OrbitTargeter.cs:755 SetTarget
void OrbitTargeterHost::SetTarget(OrbitDriver* tgt, PatchedConicSolver& own) {
    if (target_ != nullptr) {
        own.targetBody = nullptr;
        DetachTarget();
    }
    target_ = tgt;
    if (tgt != nullptr) {
        targetBody_ = tgt->celestialBody;
        if (targetBody_ != nullptr) {
            own.targetBody = targetBody_;
        } else if (tgt->vessel != nullptr) {
            Vessel* v = tgt->vessel->AsVessel();
            // Vessel.cs:2280 AttachPatchedConicsSolver (the active vessel has one, so patched conics are unlocked)
            if (v != nullptr && !v->PatchedConicsAttached()) {
                targetVessel_ = v;
                targetVesselId_ = v->persistentId;
                targetSolver_ = std::make_unique<PatchedConicSolver>(*tgt);
                v->patchedConicSolver = targetSolver_.get();
                v->set_PatchedConicsAttached(true);
                targetSolver_->DecreasePatchLimit();
                targetSolver_->Load(v->flightPlanNode);
            }
        }
    }
    Vector3d deltaV;
    bool flag = false;
    if (!own.maneuverNodes.empty()) {
        ManeuverNode& node = *own.maneuverNodes[0];
        if (std::abs(node.GetBurnVector(node.patch.get()).magnitude() - node.DeltaV.magnitude()) > 0.0010000000474974513) {
            deltaV = node.DeltaV;
            node.DeltaV = node.GetPartialDv();
            flag = true;
        }
    }
    own.UpdateFlightPlan();
    if (flag) own.maneuverNodes[0]->DeltaV = deltaV;
}

void OrbitTargeterHost::UpdateTargetSolver() {
    if (!targetSolver_ || !Alive(targetVessel_, targetVesselId_)) return;
    targetSolver_->StartMoveNext();
    targetSolver_->Update();
}

// OrbitTargeter.cs:433 LateUpdate, :858 UpdateNodesAndVectors
void OrbitTargeterHost::LateUpdate(bool mapEnabled, std::vector<TargetMarker>& out) {
    out.clear();
    Vessel* active = FlightGlobals::ActiveVessel;
    if (!mapEnabled || target_ == nullptr || active == nullptr || active != host_ || active->patchedConicSolver == nullptr) return;
    if (active->LandedOrSplashed()) return;  // :1028 CanDrawAnyLines
    PatchedConicSolver& solver = *active->patchedConicSolver;

    const bool flightPlan = !solver.maneuverNodes.empty() && !solver.flightPlan.empty();
    const std::vector<std::shared_ptr<Orbit>>& renders = flightPlan ? solver.flightPlan : solver.patches;
    PatchSelectInput select;
    for (const auto& p : renders) select.renderBodies.push_back(p->referenceBody != nullptr ? p->referenceBody->flightGlobalsIndex : -2);
    select.flightPlan = flightPlan;
    select.patchesAhead = solver.patchesAhead;
    if (flightPlan) {
        const std::shared_ptr<Orbit> patch = solver.FindPatchContainingUT(solver.maneuverNodes.back()->UT);
        const auto it = std::find(solver.patches.begin(), solver.patches.end(), patch);
        select.lastNodePatchIndex = it == solver.patches.end() ? -1 : static_cast<int>(it - solver.patches.begin());
    }
    select.hasTarget = true;
    select.targetBodyId = targetBody_ != nullptr ? targetBody_->flightGlobalsIndex : -1;
    Orbit& targetOrbit = *target_->orbit;
    if (targetOrbit.referenceBody == nullptr) return;
    select.targetOrbitBodyId = targetOrbit.referenceBody->flightGlobalsIndex;
    const PatchSelect chosen = ReferencePatchSelect(select);
    Orbit& refPatch = *renders.at(static_cast<size_t>(chosen.index));
    if (refPatch.referenceBody == nullptr) return;

    // getTargetReferencePatch, OrbitTargeter.cs:700
    Orbit* targetPatch = &targetOrbit;
    if (targetVessel_ != nullptr && targetSolver_) {
        for (int i = 0; i <= targetSolver_->patchesAhead; i++) {
            Orbit& o = *targetSolver_->patches.at(static_cast<size_t>(i));
            if (o.referenceBody == refPatch.referenceBody) {
                targetPatch = &o;
                break;
            }
        }
    }
    // DropInvalidTargets, OrbitTargeter.cs:1023
    if (targetBody_ != nullptr && (targetBody_ == refPatch.referenceBody || refPatch.referenceBody->HasParent(targetBody_))) {
        FlightGlobals::SetVesselTarget(nullptr, true);
        return;
    }

    const CelestialBody* mainBody = active->orbitDriver->orbit->referenceBody;
    const CelestialBody* focus = CameraFocus();
    LivePatch ref(refPatch), tgt(*targetPatch);
    const LiveRender render(refPatch, mainBody, focus);
    TargetMarkerInput in;
    in.ref = &ref;
    in.target = &tgt;
    in.render = &render;
    in.targetIsBody = targetBody_ != nullptr;
    in.targetIsVessel = targetBody_ == nullptr && target_->vessel != nullptr;
    in.encountersTarget = chosen.encountersTarget;
    in.now = Planetarium::GetUniversalTime();
    struct Context {
        PatchedConicSolver* solver;
        const CelestialBody* mainBody;
        const CelestialBody* focus;
    } context{targetSolver_.get(), targetVessel_ != nullptr ? targetVessel_->orbitDriver->orbit->referenceBody : nullptr, focus};
    if (targetSolver_) {
        in.targetSolverContext = &context;
        in.targetPatchIndexAtUT = [](const void* c, double ut) {
            const PatchedConicSolver& s = *static_cast<const Context*>(c)->solver;
            const std::shared_ptr<Orbit> patch = s.FindPatchContainingUT(ut);
            const auto it = std::find(s.patches.begin(), s.patches.end(), patch);
            return it == s.patches.end() ? -1 : static_cast<int>(it - s.patches.begin());
        };
        in.targetRenderBody = [](const void* c, int index) {
            const Context& x = *static_cast<const Context*>(c);
            return LiveRender(*x.solver->patches.at(static_cast<size_t>(index)), x.mainBody, x.focus).RefBodyPosition();
        };
    }
    UpdateTargetMarkers(in, out);
}

}  // namespace ksp::ui
