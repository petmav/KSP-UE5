// WP-47b: the space center camera, SpaceCenterCamera2.cs (1.12.5's spaceCenter scene carries this one; SpaceCenterCamera.cs is not in it).
//
// Frame. KSP nests the camera object `t` under the KSC's "SpaceCenterCameraPosition" transform (InitialPosition here, the parent frame:
// SpaceCenterCameraPositionPrefab, which has a scale of 0.8 that applies to everything below it) and the flight camera under
// "CameraTransform" under `t`. The class keeps `t` and `cameraTransform` as they are in that parent frame; position() / rotation() are
// the flight camera's pose in it, unscaled. The host composes the parent.
//
// KSP has no "move to a facility" camera in 1.12.5: nothing outside the class calls into it. Not ported: TrackIR, the SpaceNavigator.
#pragma once

#include <functional>

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp::cameras {

struct SpaceCenterCameraEnvironment {
    std::function<bool()> pointerOverUI;  // EventSystem.current.IsPointerOverGameObject(); unset = false
    // pqs.GetSurfaceHeight(pqs.transform.InverseTransformPoint(t.parent.TransformPoint(pos))) - pqs.radius; unset = 0
    std::function<double(const Vector3f& parentLocal)> surfaceHeight;
};

class SpaceCenterCamera2 {
public:
    enum class CameraMode { Rover, Overview };

    SpaceCenterCameraEnvironment env;

    // serialized (the constructor takes the scene's values)
    CameraMode mode;
    int keyModeSwitch;
    bool useAlphaNumKeysFactor;
    float rotationInitial, rotateSpeed, mouseSpeed, movementRadius, elevationSpeed, elevationInitial, elevationMin, elevationMax,
        zoomSpeed, zoomInitial, zoomMin, zoomMax, altitudeInitial;
    float altitudeMin = 10.0f, altitudeMax = 10.0f;

    // state
    float speed = 1.0f, mousePitch = 0.0f, zoom = 10.0f, altitude = 10.0f, rotationAngle = 0.0f, elevationAngle = 0.0f, height = 0.0f;
    Vector3f pos = Vector3f::zero();
    CameraTransform t, cameraTransform;

    SpaceCenterCamera2();
    SpaceCenterCamera2(const SpaceCenterCamera2&) = delete;
    SpaceCenterCamera2& operator=(const SpaceCenterCamera2&) = delete;

    void Start() { ResetCamera(); }
    void Update();
    void SwitchMode();
    void ResetCamera();
    float GetZoom() const { return zoom; }
    float getPitch() const { return elevationAngle; }
    float getYaw() const { return rotationAngle; }
    Vector3f position() const { return cameraTransform.position(); }
    Quaternionf rotation() const { return cameraTransform.rotation(); }

private:
    void InputSpeedFactor();
    void InputMovement();
    void InputCamera();
    float GetSpeed() const;
    void Pitch(float amount);
    void Altitude(float amount);
    void Rotate(float amount);
    void Elevate(float amount);
    void Zoom(float amount);
    void Translate(const Vector3f& movement);
    void UpdateTransform();
};

}  // namespace ksp::cameras
