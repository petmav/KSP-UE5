// WP-UE-04: one frame of the flight HUD view-models from the live FlightGlobals state. No ported statement here except the reads the
// C# classes make (cited per field in ksp/ui/flight_hud.hpp); the host calls UpdateFlightHud after its LateUpdate.
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/ui/flight_hud.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

using KSP::UI::Screens::Flight::NavBallBurnVectorInput;
using KSP::UI::Screens::Flight::NavBallInput;

bool GatherNavBallInput(NavBallInput& in) {
    in = NavBallInput{};
    Vessel* v = FlightGlobals::ActiveVessel;
    CelestialBody* cb = FlightGlobals::currentMainBody;
    in.ready = FlightGlobals::ready && v != nullptr && cb != nullptr;
    if (!in.ready) return false;
    PartTransform& rt = v->ReferenceTransform();
    in.targetRotation = rt.rotation;
    in.targetPosition = rt.position;
    in.bodyPosition = cb->position;
    // currentMainBody.transform.up = Transform.rotation * Vector3.up, the transform's rotation being the body's `rotation` (QuaternionD ->
    // Quaternion, CelestialBody.cs:558); a normalisation by Transform.rotation's setter is not modelled
    in.bodyUp = cb->rotation.ToQuaternionf() * Vector3f::up();
    in.bodyRadius = cb->Radius;
    in.isEVA = v->isEVA();
    in.hasFlightCamera = FlightCamera::fetch != nullptr;  // NavBall.cs:105 (the EVA kerbal's attitude follows the camera)
    if (in.hasFlightCamera) {
        in.cameraReferenceFrame = FlightCamera::fetch->getReferenceFrame();
        in.camHdg = FlightCamera::fetch->camHdg;
        in.camPitch = FlightCamera::fetch->camPitch;
    }
    in.speedMode = FlightGlobals::speedDisplayMode();
    in.obtVelocity = FlightGlobals::ship_obtVelocity();
    in.srfVelocity = FlightGlobals::ship_srfVelocity();
    in.tgtVelocity = FlightGlobals::ship_tgtVelocity;
    in.landedOrSplashed = v->LandedOrSplashed();
    in.heightFromTerrain = v->heightFromTerrain;
    in.hasOrbit = v->orbitDriver != nullptr && v->orbitDriver->orbit != nullptr && v->orbitDriver->orbit->referenceBody != nullptr;
    in.CoM = v->CurrentCoM();
    if (in.hasOrbit) {
        // Orbit.GetVel subtracts the active vessel's reference body frame velocity (Orbit.cs:702)
        in.orbitVel = v->orbit().GetVel(v->orbitDriver->referenceBody());
        in.mainBodyPosition = v->mainBody()->position;
    }
    in.hasVesselTargetTransform = FlightGlobals::vesselTargetTransform != nullptr;
    in.vesselTargetDirection = FlightGlobals::vesselTargetDirection;
    in.prelaunch = v->situation == Vessel::Situations::PRELAUNCH;
    in.ctrlPitch = v->ctrlState.pitch;
    in.ctrlYaw = v->ctrlState.yaw;
    in.ctrlRoll = v->ctrlState.roll;
    return true;
}

void UpdateFlightHud(FlightHudView& view, float realDeltaTime) {
    Vessel* v = FlightGlobals::ActiveVessel;
    if (!view.started) {
        view.speedDisplay.Awake();
        view.speedDisplay.OnSetSpeedMode(FlightGlobals::speedDisplayMode());  // SpeedDisplay.Start
        view.altitudeTumbler.vesselState = v ? &v->altimeterDisplayState : nullptr;
        view.altitudeTumbler.Start(v ? std::optional<AltimeterDisplayState>(v->altimeterDisplayState) : std::nullopt);
        view.started = true;
    }
    view.altitudeTumbler.vesselState = v ? &v->altimeterDisplayState : nullptr;
    NavBallInput nb;
    GatherNavBallInput(nb);
    nb.mapIsEnabled = view.mapIsEnabled;  // MapView.MapIsEnabled
    view.navBall.Update(nb);  // NavBall.Update

    NavBallBurnVectorInput bv;
    bv.ready = nb.ready;
    if (v != nullptr && v->patchedConicSolver != nullptr && !v->patchedConicSolver->maneuverNodes.empty()) {
        const auto& node = v->patchedConicSolver->maneuverNodes[0];
        bv.hasManeuverNode = true;
        bv.burnVector = node->GetBurnVector(node->patch.get());
    }
    view.burnVector.LateUpdate(bv, view.navBall);

    if (view.speedDisplay.textTitle.empty() || FlightGlobals::speedDisplayMode() != view.lastSpeedMode) {
        view.speedDisplay.OnSetSpeedMode(FlightGlobals::speedDisplayMode());  // GameEvents.onSetSpeedMode
    }
    view.lastSpeedMode = FlightGlobals::speedDisplayMode();
    view.speedDisplay.LateUpdate(nb.ready, nb.ready ? FlightGlobals::GetDisplaySpeed() : 0.0);

    view.altitudeValue = view.altitudeTumbler.TumblerValue(nb.ready, nb.ready ? v->radarAltitude : 0.0, nb.ready ? v->altitude : 0.0);
    view.altitudeDigits.LateUpdate(realDeltaTime);  // Tumbler.LateUpdate and AltitudeTumbler.LateUpdate run in the same frame
    if (view.altitudeValue) view.altitudeDigits.SetValue(*view.altitudeValue);

    view.verticalSpeed.LateUpdate(nb.ready, nb.ready ? v->verticalSpeed : 0.0);

    if (nb.ready && nb.hasOrbit) view.activeOrbit.UpdateSpline(v->orbit());  // OrbitRendererBase.LateUpdate, REDRAW_AND_RECALCULATE
}

}  // namespace ksp::ui
