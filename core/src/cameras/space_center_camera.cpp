// WP-47b: SpaceCenterCamera2.cs.
#include "ksp/cameras/space_center_camera.hpp"

#include "ksp/cameras/camera_prefabs.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::cameras {

SpaceCenterCamera2::SpaceCenterCamera2() {
    using P = SpaceCenterCamera2Prefab;
    mode = static_cast<CameraMode>(P::mode);
    keyModeSwitch = P::keyModeSwitch;
    useAlphaNumKeysFactor = P::useAlphaNumKeysFactor;
    rotationInitial = P::rotationInitial, rotateSpeed = P::rotateSpeed, mouseSpeed = P::mouseSpeed, movementRadius = P::movementRadius;
    elevationSpeed = P::elevationSpeed, elevationInitial = P::elevationInitial, elevationMin = P::elevationMin;
    elevationMax = P::elevationMax, zoomSpeed = P::zoomSpeed, zoomInitial = P::zoomInitial, zoomMin = P::zoomMin, zoomMax = P::zoomMax;
    altitudeInitial = P::altitudeInitial;
    cameraTransform.SetParent(&t, false);
}

// SpaceCenterCamera2.cs:145
void SpaceCenterCamera2::Update() {
    if (InputLockManager::IsLocked(ControlTypes::CAMERACONTROLS)) return;
    if (keyModeSwitch != 0 && InputEnvironment::Input().GetKeyDown(static_cast<KeyCode>(keyModeSwitch))) SwitchMode();
    if (useAlphaNumKeysFactor) InputSpeedFactor();
    InputMovement();
    InputCamera();
    UpdateTransform();
}

// SpaceCenterCamera2.cs:169
void SpaceCenterCamera2::SwitchMode() { mode = mode == CameraMode::Rover ? CameraMode::Overview : CameraMode::Rover; }

// SpaceCenterCamera2.cs:181
void SpaceCenterCamera2::ResetCamera() {
    altitude = altitudeInitial;
    elevationAngle = elevationInitial;
    zoom = zoomInitial;
    rotationAngle = rotationInitial;
    pos = Vector3f::zero();
}

// SpaceCenterCamera2.cs:198
void SpaceCenterCamera2::InputSpeedFactor() {
    const IInputDevice& input = InputEnvironment::Input();
    if (input.GetKeyDown(KeyCode::Alpha0)) speed = 0.1f;
    if (input.GetKeyDown(KeyCode::Alpha1)) speed = 1.0f;
    if (input.GetKeyDown(KeyCode::Alpha2)) speed = 10.0f;
    if (input.GetKeyDown(KeyCode::Alpha3)) speed = 100.0f;
}

// SpaceCenterCamera2.cs:218
void SpaceCenterCamera2::InputMovement() {
    const IInputDevice& input = InputEnvironment::Input();
    const auto key = [&input](KeyCode a, KeyCode b) { return input.GetKey(a) || input.GetKey(b); };
    const auto minus = [](float v) { return f32store(0.0f - fx(v)); };
    if (key(KeyCode::UpArrow, KeyCode::W)) Translate(Vector3f(0.0f, 0.0f, GetSpeed()));
    if (key(KeyCode::DownArrow, KeyCode::S)) Translate(Vector3f(0.0f, 0.0f, minus(GetSpeed())));
    if (key(KeyCode::LeftArrow, KeyCode::A)) Translate(Vector3f(minus(GetSpeed()), 0.0f, 0.0f));
    if (key(KeyCode::RightArrow, KeyCode::D)) Translate(Vector3f(GetSpeed(), 0.0f, 0.0f));
    if (key(KeyCode::PageUp, KeyCode::C)) Altitude(f32store(fx(GetSpeed()) / 1000.0f));
    if (key(KeyCode::PageDown, KeyCode::Z)) Altitude(f32store(fx(minus(GetSpeed())) / 1000.0f));
    if (input.GetKey(KeyCode::X)) altitude = 10.0f;
}

// SpaceCenterCamera2.cs:250
void SpaceCenterCamera2::InputCamera() {
    if (env.pointerOverUI && env.pointerOverUI()) return;
    const IInputDevice& input = InputEnvironment::Input();
    const bool mouseLook = CameraMouseLook::GetMouseLook();
    if (mouseLook || input.GetMouseButton(2)) {
        const auto look = [&input](const char* axis, float sign, float scale) {
            const float v = input.GetAxis(axis);
            return f32store(sign < 0.0f ? (0.0f - fx(v)) * fx(scale) : fx(v) * fx(scale));
        };
        if (mouseLook) {
            Rotate(look("Mouse X", 1.0f, rotateSpeed));
            if (mode == CameraMode::Overview)
                Elevate(look("Mouse Y", -1.0f, elevationSpeed));
            else
                Pitch(look("Mouse Y", -1.0f, elevationSpeed));
        } else {
            const float x = f32store(fx(input.GetAxis("Mouse X")) * fx(GetSpeed()) * 10.0f);
            const float z = f32store(fx(input.GetAxis("Mouse Y")) * fx(GetSpeed()) * 10.0f);
            Translate(Vector3f(x, 0.0f, z));
        }
    }
    const float axis = GameSettings::AXIS_MOUSEWHEEL->GetAxis();
    if (axis != 0.0f) Zoom(f32store(fx(axis) * (0.0f - fx(zoomSpeed) / fx(Time::deltaTime))));
}

// SpaceCenterCamera2.cs:294
float SpaceCenterCamera2::GetSpeed() const {
    const IInputDevice& input = InputEnvironment::Input();
    const float shift = input.GetKey(KeyCode::LeftShift) ? 10.0f : 1.0f;
    const float ctrl = input.GetKey(KeyCode::LeftControl) ? 0.1f : 1.0f;
    return f32store(fx(speed) * fx(shift) * fx(ctrl));
}

// SpaceCenterCamera2.cs:299
void SpaceCenterCamera2::Pitch(float amount) {
    mousePitch = f32store(fx(mousePitch) + fx(amount) * fx(Time::deltaTime));
    mousePitch = Mathf::Clamp(mousePitch, -85.0f, 85.0f);
}

// SpaceCenterCamera2.cs:305
void SpaceCenterCamera2::Altitude(float amount) {
    altitude = f32store(fx(altitude) + fx(amount) * fx(Time::deltaTime));
    altitude = Mathf::Clamp(altitude, altitudeMin, altitudeMax);
}

// SpaceCenterCamera2.cs:311
void SpaceCenterCamera2::Rotate(float amount) { rotationAngle = f32store(fx(rotationAngle) + fx(amount) * fx(Time::deltaTime)); }

// SpaceCenterCamera2.cs:316
void SpaceCenterCamera2::Elevate(float amount) {
    elevationAngle = f32store(fx(elevationAngle) + fx(amount) * fx(Time::deltaTime));
    elevationAngle = Mathf::Clamp(elevationAngle, elevationMin, elevationMax);
}

// SpaceCenterCamera2.cs:322
void SpaceCenterCamera2::Zoom(float amount) {
    zoom = f32store(fx(zoom) + fx(amount) * fx(Time::deltaTime));
    zoom = zoom < zoomMax ? zoom : zoomMax;  // Math.Min / Math.Max of non-NaN floats
    zoom = zoom > zoomMin ? zoom : zoomMin;
}

// SpaceCenterCamera2.cs:329
void SpaceCenterCamera2::Translate(const Vector3f& movement) {
    const Vector3f vector = pos + CameraNativeOps::AngleAxis(rotationAngle, Vector3f(0.0f, 1.0f, 0.0f)) * movement;
    if (fx(vector.sqrMagnitude()) < fx(movementRadius) * fx(movementRadius))
        pos = vector;
    else
        pos = vector.normalized() * movementRadius;
}

// SpaceCenterCamera2.cs:342, UpdateTransformRover :382, UpdateTransformOverview :391
void SpaceCenterCamera2::UpdateTransform() {
    const Vector3f up(0.0f, 1.0f, 0.0f), right(1.0f, 0.0f, 0.0f);
    t.SetLocalRotation(CameraNativeOps::AngleAxis(rotationAngle, up) * CameraNativeOps::AngleAxis(mousePitch, right));
    const float surface = static_cast<float>(env.surfaceHeight ? env.surfaceHeight(pos) : 0.0);
    height = f32store(fx(altitude) + fx(surface));
    t.localPosition = pos + Vector3f(0.0f, height, 0.0f);
    if (mode == CameraMode::Rover) {
        cameraTransform.localPosition = Vector3f::zero();
        cameraTransform.SetLocalRotation(Quaternionf::identity());
        return;
    }
    const Quaternionf elevation = CameraNativeOps::AngleAxis(elevationAngle, right);
    cameraTransform.localPosition = elevation * Vector3f(0.0f, 0.0f, f32store(0.0f - fx(zoom)));
    cameraTransform.SetLocalRotation(elevation);
}

}  // namespace ksp::cameras
