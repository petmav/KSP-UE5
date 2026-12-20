// WP-UE-03: PlanetariumCamera (see include/ksp/cameras/planetarium_camera.hpp).
#include "ksp/cameras/planetarium_camera.hpp"

#include <algorithm>

#include "ksp/celestial/planetarium.hpp"
#include "ksp/input/control_types.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/input/keycode.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/cameras/flight_camera.hpp"  // CameraMouseLook

namespace ksp {

namespace {

using cameras::CameraNativeOps;
using cameras::CameraTransform;

const Vector3f kUp(0.0f, 1.0f, 0.0f);
const Vector3f kRight(1.0f, 0.0f, 0.0f);
const Vector3f kBack(0.0f, 0.0f, -1.0f);

PlanetariumCameraEnvironment& E() { return PlanetariumCamera::env; }

bool Pause() { return E().pause ? E().pause() : FlightDriver::Pause(); }
float DeltaTime() { return E().deltaTime ? E().deltaTime() : Time::deltaTime; }

}  // namespace

PlanetariumCamera::PlanetariumCamera() = default;

PlanetariumCamera::~PlanetariumCamera() { OnDestroy(); }

// PlanetariumCamera.cs:118
void PlanetariumCamera::Awake() {
    fetch = this;
    // CreatePivot (:131): new GameObject("Scaled Camera Pivot"); base.transform.parent = pivot
    cam.SetParent(&pivot, true);
    // GameEvents.onVesselDestroy / onGameSceneLoadRequested / onVesselSwitching: the host calls OnVesselDestroy, OnSceneChange and
    // onVesselSwitching with the vessels' MapObjects (core's vessels have no MapObject)
}

// PlanetariumCamera.cs:140
void PlanetariumCamera::Start() {
    distance = startDistance;
    cam.localPosition = kBack * distance;
    SetTarget(target);
}

// PlanetariumCamera.cs:147
void PlanetariumCamera::OnDestroy() {
    if (fetch == this) fetch = nullptr;
}

// PlanetariumCamera.cs:158
void PlanetariumCamera::OnSceneChange(double universalTime) {
    timeSceneLoadRequested = universalTime;
    cam.SetParent(static_cast<const PartTransform*>(nullptr), true);  // base.transform.parent = ScaledSpace.Instance.transform (a root at the origin)
    ResetPivot();
}

// PlanetariumCamera.cs:165
void PlanetariumCamera::ResetPivot() {
    pivot.SetParent(static_cast<const PartTransform*>(nullptr), true);  // pivot.parent = ScaledSpace.Instance.transform
    pivot.SetLocalRotation(Quaternionf::identity());
}

// PlanetariumCamera.cs:183
void PlanetariumCamera::OnLevelLoaded() { SetTarget(initialTarget); }

void PlanetariumCamera::ApplyOrbit(float dt) {
    endRot = CameraNativeOps::AngleAxis(f32store(fx(camHdg) * fx(57.29578f) + fx(static_cast<float>(E().inverseRotAngle ? E().inverseRotAngle() : Planetarium::InverseRotAngle()))), kUp);
    pivot.SetRotation(endRot);
    pivot.Rotate(cam.right(), f32store(fx(camPitch) * fx(57.29578f)), CameraTransform::Space::World);
    cam.localPosition = Vector3f::Lerp(cam.localPosition, kBack * distance, f32store(fx(sharpness) * fx(dt)));
    cam.SetLocalRotation(UnityNative::LookRotation(-cam.localPosition, kUp));
}

// PlanetariumCamera.cs:191
void PlanetariumCamera::LateUpdate() {
    if (!enabled) return;
    if (target == nullptr || Pause()) return;
    const IInputDevice& input = InputEnvironment::Input();
    const float dt = DeltaTime();
    if (InputLockManager::IsUnlocked(ControlTypes::CAMERACONTROLS) && GameSettings::CAMERA_RESET->GetKeyDown()) {
        // AbortExternalControl()
        MapObject* av = E().activeVesselMapObject ? E().activeVesselMapObject() : nullptr;
        if (av != nullptr) {
            SetTarget(av);
            const float a = f32store(fx(static_cast<float>(target->semiMajorAxis)) * fx(InverseScaleFactor) * 0.5);
            SetDistance(Mathf::Clamp(distance, Mathf::Max(a, minDistance), maxDistance));
        } else {
            SetTarget(E().homeBodyMapObject ? E().homeBodyMapObject() : nullptr);
            if (target != nullptr)
                SetDistance(Mathf::Clamp(distance, startDistance, static_cast<float>(target->sphereOfInfluence * 1.5 * fx(InverseScaleFactor))));
        }
    }
    // Mouse.Left.GetDoubleClick() target picking (Camera.ScreenPointToRay / Renderer.bounds / WorldToScreenPoint): the shell's projection,
    // not ported
    if (InputLockManager::IsUnlocked(ControlTypes::CAMERACONTROLS)) {
        if (TabSwitchTargets && input.GetKeyDown(KeyCode::Tab) && !input.GetKey(KeyCode::LeftShift)) {
            const int idx = static_cast<int>(std::find(targets.begin(), targets.end(), target) - targets.begin());
            const int i0 = idx < static_cast<int>(targets.size()) ? idx : -1;
            SetTarget(targets[static_cast<size_t>((i0 + 1) % static_cast<int>(targets.size()))]);
        }
        if (TabSwitchTargets && input.GetKeyDown(KeyCode::Tab) && input.GetKey(KeyCode::LeftShift)) {
            const int idx = static_cast<int>(std::find(targets.begin(), targets.end(), target) - targets.begin());
            const int i0 = idx < static_cast<int>(targets.size()) ? idx : -1;
            SetTarget(targets.at(static_cast<size_t>(i0 - 1 + ((i0 - 1 < 0) ? static_cast<int>(targets.size()) : 0))));
        }
        if (!externalControl) {
            const bool gizmo = E().maneuverGizmoHasMouseFocus && E().maneuverGizmoHasMouseFocus();
            const bool overUI = E().pointerOverUI && E().pointerOverUI();
            const float lo = Mathf::Max(minDistance, minRadiusDistance);
            if (GameSettings::AXIS_MOUSEWHEEL->GetAxis() != 0.0f && !gizmo && !overUI)
                distance = Mathf::Clamp(f32store(fx(distance) * (1.0 - fx(GameSettings::AXIS_MOUSEWHEEL->GetAxis()) * fx(zoomScaleFactor))), lo, maxDistance);
            if (GameSettings::ZOOM_IN->GetKey())
                distance = Mathf::Clamp(f32store(fx(distance) / (1.0 + fx(zoomScaleFactor) * fx(0.04f))), Mathf::Max(minDistance, minRadiusDistance), maxDistance);
            if (GameSettings::ZOOM_OUT->GetKey())
                distance = Mathf::Clamp(f32store(fx(distance) * (1.0 + fx(zoomScaleFactor) * fx(0.04f))), Mathf::Max(minDistance, minRadiusDistance), maxDistance);
            if (CameraMouseLook::GetMouseLook()) {
                camHdg = f32store(fx(camHdg) + fx(input.GetAxis("Mouse X")) * fx(orbitSensitivity));
                camPitch = f32store(fx(camPitch) - fx(input.GetAxis("Mouse Y")) * fx(orbitSensitivity));
            }
            camHdg = f32store(fx(camHdg) - fx(GameSettings::AXIS_CAMERA_HDG->GetAxis()) * fx(orbitSensitivity));
            camPitch = f32store(fx(camPitch) - fx(GameSettings::AXIS_CAMERA_PITCH->GetAxis()) * fx(orbitSensitivity));
            if (GameSettings::CAMERA_ORBIT_UP->GetKey()) camPitch = f32store(fx(camPitch) + 1.0 * fx(dt));
            if (GameSettings::CAMERA_ORBIT_DOWN->GetKey()) camPitch = f32store(fx(camPitch) - 1.0 * fx(dt));
            if (GameSettings::CAMERA_ORBIT_LEFT->GetKey()) camHdg = f32store(fx(camHdg) + 1.0 * fx(dt));
            if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey()) camHdg = f32store(fx(camHdg) - 1.0 * fx(dt));
            camPitch = Mathf::Clamp(camPitch, minPitch, maxPitch);
            ApplyOrbit(dt);
            // TrackIR (GameSettings.TRACKIR.Instance.activeMap / activeTrackingStation): not ported, the tIR angles stay 0
        }
    }
    if (InputLockManager::IsAllLocked(ControlTypes::All)) {  // || AlarmClockApp.AppFrameHasLock(): the alarm clock UI is not in core
        ApplyOrbit(dt);
    }
    pivot.localPosition = Vector3f::SmoothDamp(pivot.localPosition, endPos, cameraVel, translateSmooth, Mathf::Infinity, dt);
}

// PlanetariumCamera.cs:317
void PlanetariumCamera::OnVesselDestroy(Vessel* vessel, MapObject* vesselMapObject) {
    const double ut = E().universalTime ? E().universalTime() : 0.0;
    if (target != nullptr && target->vessel != nullptr && target->vessel == vessel && ut - timeSceneLoadRequested > 2.0)
        SetTarget(FindNearestTarget());
    if (std::find(targets.begin(), targets.end(), vesselMapObject) != targets.end()) RemoveTarget(vesselMapObject);
}

// PlanetariumCamera.cs:329
void PlanetariumCamera::onVesselSwitching(MapObject* from, MapObject* to) {
    if (from != nullptr) {
        AddTarget(to);
        SetTarget(to);
        RemoveTarget(from);
    }
}

// PlanetariumCamera.cs:339
int PlanetariumCamera::AddTarget(MapObject* tgt) {
    targets.push_back(tgt);
    return static_cast<int>(targets.size()) - 1;
}

// PlanetariumCamera.cs:345
void PlanetariumCamera::RemoveTarget(MapObject* tgt) {
    const auto it = std::find(targets.begin(), targets.end(), tgt);
    if (it != targets.end()) targets.erase(it);
    if (tgt == target) SetTarget(FindNearestTarget());
}

// PlanetariumCamera.cs:359
int PlanetariumCamera::SetTarget(const std::string& name) { return SetTarget(GetTargetIndex(name)); }

// PlanetariumCamera.cs:364
int PlanetariumCamera::SetTarget(int tgtIdx) {
    if (tgtIdx < static_cast<int>(targets.size()) && tgtIdx >= 0) {
        SetTarget(targets[static_cast<size_t>(tgtIdx)]);
        return tgtIdx;
    }
    SetTarget(E().activeVesselMapObject ? E().activeVesselMapObject() : nullptr);
    return -1;
}

// PlanetariumCamera.cs:375
void PlanetariumCamera::SetTarget(MapObject* tgt) {
    if (tgt == nullptr || (E().loadedSceneIsFlightOrTrackingStation && !E().loadedSceneIsFlightOrTrackingStation())) return;
    // AbortExternalControl()
    target = tgt;
    pivot.SetParent(&tgt->transform, true);  // pivot.parent = tgt.transform
    endPos = Vector3f::zero();
    if (tgt->IsBody()) {
        minRadiusDistance = f32store(fx(static_cast<float>(tgt->bodyRadius)) * fx(InverseScaleFactor) * 2.0);
        if (distance < minRadiusDistance) distance = minRadiusDistance;
    } else {
        minRadiusDistance = 0.0f;
        if (tgt->IsVessel()) {
            const float a = f32store(fx(static_cast<float>(tgt->semiMajorAxis)) * fx(InverseScaleFactor) * 0.5);
            distance = Mathf::Clamp(distance, Mathf::Max(a, minDistance), maxDistance);
        }
    }
    cameraVel = Vector3f::zero();
    distance = Mathf::Clamp(distance, Mathf::Max(minDistance, minRadiusDistance), maxDistance);
    // Debug.Log("[PlanetariumCamera]: Focus: " + name); the readout; GameEvents.onPlanetariumTargetChanged / OnMapFocusChange (no listener)
    if (E().postScreenMessage)
        E().postScreenMessage(KSP::Localization::Localizer::Format("#autoLOC_201093", {target->name}), 3.0f);
}

// PlanetariumCamera.cs:413
MapObject* PlanetariumCamera::FindNearestTarget() { return FindNearestTarget(pivot.position()); }

// PlanetariumCamera.cs:418
MapObject* PlanetariumCamera::FindNearestTarget(const Vector3f& position) {
    MapObject* result = nullptr;
    float num = 3.40282347e+38f;  // float.MaxValue
    for (MapObject* m : targets) {
        if (m == nullptr || !m->IsBody()) continue;
        const float sqr = (position - m->transform.position).sqrMagnitude();
        if (sqr < num) {
            num = sqr;
            result = m;
        }
    }
    return result;
}

// PlanetariumCamera.cs:439
void PlanetariumCamera::SetDistance(float dist) { distance = Mathf::Clamp(dist, minDistance, maxDistance); }

// PlanetariumCamera.cs:444
int PlanetariumCamera::GetTargetIndex(const std::string& targetName) const {
    for (size_t i = 0; i < targets.size(); ++i)
        if (targets[i]->name == targetName) return static_cast<int>(i);
    return -1;
}

// PlanetariumCamera.cs:469
void PlanetariumCamera::Activate() {
    cam.SetParent(&pivot, true);  // base.transform.parent = pivot (the AudioListener is the shell's)
    enabled = true;
}

// PlanetariumCamera.cs:488
void PlanetariumCamera::Deactivate() {
    cam.SetParent(static_cast<const PartTransform*>(nullptr), true);  // base.transform.parent = ScaledSpace.Instance.transform
    ResetPivot();
    enabled = false;
}

}  // namespace ksp
