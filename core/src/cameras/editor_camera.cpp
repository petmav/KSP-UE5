// WP-47b: VABCamera.cs, SPHCamera.cs.
#include "ksp/cameras/editor_camera.hpp"

#include <memory>

#include "ksp/cameras/camera_prefabs.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/editor/editor_geometry.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::cameras {

using events::GameEvents;

namespace {

constexpr float kRad2Deg = 57.29578f;

// KSPCameraUtil.GetDistanceToFit(objSize, cameraFOV) (KSPCameraUtil.cs:28)
float DistanceToFit(const Vector3f& size, float fov) {
    const float tan = Mathf::Tan(f32store(fx(fov) * fx(Mathf::Deg2Rad) * 0.5));
    return f32store(fx(Mathf::Max(size.x, Mathf::Max(size.y, size.z))) * 0.5 * (1.0 / fx(tan)));
}

bool CameraControlsFree(const EditorCameraEnvironment& env) {
    return InputLockManager::IsUnlocked(ControlTypes::CAMERACONTROLS) && !(env.pointerOverUI && env.pointerOverUI());
}

Vector3f Up() { return Vector3f(0.0f, 1.0f, 0.0f); }
Vector3f Right() { return Vector3f(1.0f, 0.0f, 0.0f); }
Vector3f Forward() { return Vector3f(0.0f, 0.0f, 1.0f); }
Vector3f Back() { return Vector3f(0.0f, 0.0f, -1.0f); }

float Added(float a, float b) { return f32store(fx(a) + fx(b)); }
float Subtracted(float a, float b) { return f32store(fx(a) - fx(b)); }
float Times(float a, float b) { return f32store(fx(a) * fx(b)); }
float Plus(float a, float b, float c) { return f32store(fx(a) + fx(b) * fx(c)); }
float Less(float a, float b, float c) { return f32store(fx(a) - fx(b) * fx(c)); }

}  // namespace

struct EditorCameraController::Listener {
    EditorCameraController* c;
    void Restart() { c->OnEditorRestart(); }
    void Load(ShipConstruct*, KSP::UI::Screens::CraftBrowserDialog_LoadType) { c->OnEditorShipLoad(); }
    static inline std::vector<std::unique_ptr<Listener>> live;
};

void EditorCameraController::Listen(bool on) {
    if (on == listening_) return;
    listening_ = on;
    if (on) {
        Listener::live.push_back(std::make_unique<Listener>(Listener{this}));
        GameEvents::onEditorRestart.Add(Listener::live.back().get(), &Listener::Restart);
        GameEvents::onEditorLoad.Add(Listener::live.back().get(), &Listener::Load);
        return;
    }
    for (size_t i = 0; i < Listener::live.size(); ++i) {
        if (Listener::live[i]->c != this) continue;
        GameEvents::onEditorRestart.Remove(Listener::live[i].get(), &Listener::Restart);
        GameEvents::onEditorLoad.Remove(Listener::live[i].get(), &Listener::Load);
        Listener::live.erase(Listener::live.begin() + static_cast<std::ptrdiff_t>(i));
        return;
    }
}

// the listeners go as in the OnDestroy of VABCamera.cs:90 and SPHCamera.cs:97
EditorCameraController::~EditorCameraController() { Listen(false); }

void EditorCameraController::StartCommon() {
    pivot.SetLocalRotation(Quaternionf::identity());
    orbitSensitivity = GameSettings::VAB_CAMERA_ORBIT_SENS;
    mouseZoomSensitivity = GameSettings::VAB_CAMERA_ZOOM_SENS;
    frames_ = 0;
    placePending_ = true;
}

void EditorCameraController::Frame() {
    Update();
    if (placePending_ && frames_ >= 1) {
        placePending_ = false;
        SetInitialCameraPosition();
    }
    ++frames_;
}

float EditorCameraController::getPitch() const { return Times(camPitch, kRad2Deg); }
float EditorCameraController::getYaw() const { return Times(camHdg, kRad2Deg); }

// ---- VABCamera ----------------------------------------------------------------------------------------------------------------------
VABCamera::VABCamera() {
    using P = VABCameraPrefab;
    minHeight = P::minHeight, maxHeight = P::maxHeight, minPitch = P::minPitch, maxPitch = P::maxPitch;
    startDistance = P::startDistance, maxDistance = P::maxDistance, minDistance = P::minDistance;
    orbitSensitivity = P::orbitSensitivity, mouseZoomSensitivity = P::mouseZoomSensitivity, sharpness = P::sharpness;
    initialHeight = P::initialHeight, initialPitch = P::initialPitch, initialHeading = P::initialHeading;
    scrollHeight = P::scrollHeight, camPitch = P::camPitch, camHdg = P::camHdg, camInitialMinDistance = P::camInitialMinDistance;
}

// VABCamera.cs:64 Start
void VABCamera::Start() {
    StartCommon();
    distance = startDistance;
    ResetCamera();
    UpdateCamera(false);
}

// VABCamera.cs:96
void VABCamera::OnEditorRestart() {
    camPitch = initialPitch;
    camHdg = initialHeading;
    scrollHeight = initialHeight;
}

// VABCamera.cs:108
void VABCamera::SetInitialCameraPosition() {
    if (env.partCount && env.partCount() > 0) {
        const Vector3f center = env.craftCenter ? env.craftCenter() : Vector3f::zero();
        const Vector3f size = env.craftSize ? env.craftSize() : Vector3f::zero();
        const float dist = Mathf::Max(DistanceToFit(size, Times(env.fieldOfView, 0.4f)), camInitialMinDistance);
        PlaceCamera(Up() * center.y, dist);
    } else if (env.scenarioNonResumable && env.scenarioNonResumable()) {
        PlaceCamera(Vector3f(0.0f, 15.0f, 0.0f), startDistance);
    } else {
        PlaceCamera(EditorBounds::Instance != nullptr ? EditorBounds::Instance->rootPartSpawnPoint : Vector3f::zero(), startDistance);
    }
    if (!listening_) {
        // the rest of Start after the first placement
        initialHeight = scrollHeight;
        Listen(true);
    }
}

// VABCamera.cs:126
void VABCamera::PlaceCamera(const Vector3f& focusPoint, float dist) {
    scrollHeight = focusPoint.y;
    distance = dist;
}

// VABCamera.cs:132
void VABCamera::Update() {
    const IInputDevice& input = InputEnvironment::Input();
    const float dt = Time::deltaTime;
    if (CameraControlsFree(env)) {
        const float wheel = GameSettings::AXIS_MOUSEWHEEL->GetAxis();
        if (wheel != 0.0f) {
            if (GameSettings::Editor_zoomScrollModifier->GetKey())
                distance = Mathf::Clamp(Less(distance, wheel, 5.0f), minDistance, maxDistance);
            else
                scrollHeight = Mathf::Clamp(Plus(clampedScrollHeight, wheel, 5.0f), minHeight, maxHeight);
        }
        if (GameSettings::SCROLL_VIEW_UP->GetKey()) scrollHeight = Mathf::Clamp(Added(clampedScrollHeight, 0.1f), minHeight, maxHeight);
        if (GameSettings::SCROLL_VIEW_DOWN->GetKey())
            scrollHeight = Mathf::Clamp(Subtracted(clampedScrollHeight, 0.1f), minHeight, maxHeight);
        if (input.GetMouseButton(2))
            distance = Mathf::Clamp(Less(distance, input.GetAxis("Mouse Y"), mouseZoomSensitivity), minDistance, maxDistance);
        if (GameSettings::ZOOM_IN->GetKey()) distance = Mathf::Clamp(Subtracted(distance, mouseZoomSensitivity), minDistance, maxDistance);
        if (GameSettings::ZOOM_OUT->GetKey()) distance = Mathf::Clamp(Added(distance, mouseZoomSensitivity), minDistance, maxDistance);
        if (CameraMouseLook::GetMouseLook()) {
            camHdg = Plus(camHdg, input.GetAxis("Mouse X"), orbitSensitivity);
            camPitch = Less(camPitch, input.GetAxis("Mouse Y"), orbitSensitivity);
        }
        camHdg = Less(camHdg, GameSettings::AXIS_CAMERA_HDG->GetAxis(), orbitSensitivity);
        camPitch = Less(camPitch, GameSettings::AXIS_CAMERA_PITCH->GetAxis(), orbitSensitivity);
        if (!InputLockManager::IsLocked(ControlTypes::GUI)) {
            if (GameSettings::CAMERA_ORBIT_UP->GetKey()) camPitch = Plus(camPitch, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_DOWN->GetKey()) camPitch = Less(camPitch, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_LEFT->GetKey()) camHdg = Plus(camHdg, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey()) camHdg = Less(camHdg, 1.0f, dt);
        }
    }
    UpdateCamera(true);
    cam.SetLocalRotation(Quaternionf::identity());
}

// VABCamera.cs:205
void VABCamera::UpdateCamera(bool smooth) {
    camPitch = Mathf::Clamp(camPitch, Mathf::Max(minPitch, Mathf::Atan2(Subtracted(minHeight, scrollHeight), distance)), maxPitch);
    endRot = CameraNativeOps::AngleAxis(Times(camHdg, kRad2Deg), Up());
    endRot = endRot * CameraNativeOps::AngleAxis(Times(camPitch, kRad2Deg), Right());
    clampedScrollHeight = scrollHeight;
    endPos = EditorBounds::ClampToCameraBounds(Up() * scrollHeight, endRot * Forward(), clampedScrollHeight);
    distance = EditorBounds::ClampCameraDistance(distance);
    if (smooth) {
        const float t = Times(sharpness, Time::deltaTime);
        pivot.SetRotation(NativeLerp(pivot.rotation(), endRot, t));
        pivot.SetPosition(Vector3f::Lerp(pivot.position(), endPos, t));
        cam.localPosition = Vector3f::Lerp(cam.localPosition, Back() * distance, t);
    } else {
        pivot.SetRotation(endRot);
        pivot.SetPosition(endPos);
        cam.localPosition = Back() * distance;
    }
}

// VABCamera.cs:227
void VABCamera::ResetCamera() {
    scrollHeight = initialHeight;
    camPitch = initialPitch;
    camHdg = initialHeading;
}

// ---- SPHCamera ----------------------------------------------------------------------------------------------------------------------
SPHCamera::SPHCamera() {
    using P = SPHCameraPrefab;
    minHeight = P::minHeight, maxHeight = P::maxHeight, minPitch = P::minPitch, maxPitch = P::maxPitch;
    startDistance = P::startDistance, maxDistance = P::maxDistance, minDistance = P::minDistance;
    orbitSensitivity = P::orbitSensitivity, mouseZoomSensitivity = P::mouseZoomSensitivity, sharpness = P::sharpness;
    initialHeight = P::initialHeight, initialPitch = P::initialPitch, initialHeading = P::initialHeading;
    scrollHeight = P::scrollHeight, camPitch = P::camPitch, camHdg = P::camHdg, camInitialMinDistance = P::camInitialMinDistance;
    offsetSensitivityAtMinDist = P::offsetSensitivityAtMinDist, offsetSensitivityAtMaxDist = P::offsetSensitivityAtMaxDist;
    maxDisplaceX = P::maxDisplaceX, maxDisplaceZ = P::maxDisplaceZ;
}

// SPHCamera.cs:74 Start
void SPHCamera::Start() {
    StartCommon();
    distance = startDistance;
    Listen(true);
}

// SPHCamera.cs:103
void SPHCamera::OnEditorRestart() { ResetCamera(); }

// SPHCamera.cs:113
void SPHCamera::SetInitialCameraPosition() {
    if (env.partCount && env.partCount() > 0) {
        const Vector3f center = env.craftCenter ? env.craftCenter() : Vector3f::zero();
        const Vector3f size = env.craftSize ? env.craftSize() : Vector3f::zero();
        PlaceCamera(Up() * center.y, DistanceToFit(size, Times(env.fieldOfView, 0.4f)));
    } else {
        PlaceCamera(EditorBounds::Instance != nullptr ? EditorBounds::Instance->rootPartSpawnPoint : Vector3f::zero(), startDistance);
    }
}

// SPHCamera.cs:127
void SPHCamera::PlaceCamera(const Vector3f& focusPoint, float dist) {
    scrollHeight = focusPoint.y;
    endPos = Vector3f(focusPoint.x, 0.0f, focusPoint.z);
    distance = dist;
}

// SPHCamera.cs:134
void SPHCamera::Update() {
    const IInputDevice& input = InputEnvironment::Input();
    const float dt = Time::deltaTime;
    if (CameraControlsFree(env)) {
        const float wheel = GameSettings::AXIS_MOUSEWHEEL->GetAxis();
        if (wheel != 0.0f) {
            if (!GameSettings::Editor_zoomScrollModifier->GetKey())
                distance = Mathf::Clamp(Less(distance, wheel, 5.0f), minDistance, maxDistance);
            else
                scrollHeight = Mathf::Clamp(Plus(clampedScrollHeight, wheel, 5.0f), minHeight, maxHeight);
        }
        if (GameSettings::ZOOM_IN->GetKey()) distance = Mathf::Clamp(Subtracted(distance, mouseZoomSensitivity), minDistance, maxDistance);
        if (GameSettings::ZOOM_OUT->GetKey()) distance = Mathf::Clamp(Added(distance, mouseZoomSensitivity), minDistance, maxDistance);
        if (GameSettings::SCROLL_VIEW_UP->GetKey()) scrollHeight = Mathf::Clamp(Added(clampedScrollHeight, 0.1f), minHeight, maxHeight);
        if (GameSettings::SCROLL_VIEW_DOWN->GetKey())
            scrollHeight = Mathf::Clamp(Subtracted(clampedScrollHeight, 0.1f), minHeight, maxHeight);
        const bool mouseLook = CameraMouseLook::GetMouseLook();
        const bool shift = input.GetKey(KeyCode::LeftShift);
        if (mouseLook && !shift) {
            camHdg = Plus(camHdg, input.GetAxis("Mouse X"), orbitSensitivity);
            camPitch = Less(camPitch, input.GetAxis("Mouse Y"), orbitSensitivity);
        }
        camHdg = Less(camHdg, GameSettings::AXIS_CAMERA_HDG->GetAxis(), orbitSensitivity);
        camPitch = Less(camPitch, GameSettings::AXIS_CAMERA_PITCH->GetAxis(), orbitSensitivity);
        if (!InputLockManager::IsLocked(ControlTypes::GUI)) {
            if (GameSettings::CAMERA_ORBIT_UP->GetKey() && !shift) camPitch = Plus(camPitch, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_DOWN->GetKey() && !shift) camPitch = Less(camPitch, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_LEFT->GetKey() && !shift) camHdg = Plus(camHdg, 1.0f, dt);
            if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey() && !shift) camHdg = Less(camHdg, 1.0f, dt);
        }
        offsetSensitivity = Mathf::Lerp(offsetSensitivityAtMinDist, offsetSensitivityAtMaxDist,
                                        Mathf::InverseLerp(minDistance, maxDistance, distance));
        if (!input.GetMouseButton(2) && (!mouseLook || !shift))
            offset = Vector3f::zero();
        else
            offset = Vector3f(input.GetAxis("Mouse X"), 0.0f, input.GetAxis("Mouse Y")) * offsetSensitivity;
        if (!InputLockManager::IsLocked(ControlTypes::CAMERACONTROLS)) {
            const float step = f32store(fx(offsetSensitivity) * 30.0f * fx(dt));
            if (GameSettings::CAMERA_ORBIT_UP->GetKey() && shift) offset.z = Added(offset.z, step);
            if (GameSettings::CAMERA_ORBIT_DOWN->GetKey() && shift) offset.z = Subtracted(offset.z, step);
            if (GameSettings::CAMERA_ORBIT_LEFT->GetKey() && shift) offset.x = Subtracted(offset.x, step);
            if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey() && shift) offset.x = Added(offset.x, step);
        }
    }
    UpdateCamera();
    cam.SetLocalRotation(Quaternionf::identity());
}

// the second half of SPHCamera.Update (:218-:250)
void SPHCamera::UpdateCamera() {
    camPitch = Mathf::Clamp(camPitch, Mathf::Max(minPitch, Mathf::Atan2(Subtracted(minHeight, scrollHeight), distance)), maxPitch);
    endRot = CameraNativeOps::AngleAxis(Times(camHdg, kRad2Deg), Up());
    endRot = endRot * CameraNativeOps::AngleAxis(Times(camPitch, kRad2Deg), Right());
    if (offset != Vector3f::zero()) {
        if (env.pointerOverUI && env.pointerOverUI())
            offset = Vector3f::zero();
        else
            offset = CameraNativeOps::AngleAxis(Times(camHdg, kRad2Deg), Up()) * offset;
    }
    endPos = endPos + offset;
    endPos = Vector3f(Mathf::Clamp(endPos.x, f32store(0.0f - fx(maxDisplaceX)), maxDisplaceX), scrollHeight,
                      Mathf::Clamp(endPos.z, f32store(0.0f - fx(maxDisplaceZ)), maxDisplaceZ));
    clampedScrollHeight = scrollHeight;
    endPos = EditorBounds::ClampToCameraBounds(endPos, endRot * Forward(), clampedScrollHeight);
    distance = EditorBounds::ClampCameraDistance(distance);
    const float t = Times(sharpness, Time::deltaTime);
    pivot.SetRotation(NativeLerp(pivot.rotation(), endRot, t));
    pivot.SetPosition(Vector3f::Lerp(pivot.position(), endPos, t));
    cam.localPosition = Vector3f::Lerp(cam.localPosition, Back() * distance, t);
}

// SPHCamera.cs:253
void SPHCamera::ResetCamera() {
    distance = startDistance;
    scrollHeight = initialHeight;
    camPitch = initialPitch;
    camHdg = initialHeading;
    endPos = Vector3f::zero();
}

}  // namespace ksp::cameras
