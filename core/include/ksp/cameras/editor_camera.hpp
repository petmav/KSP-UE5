// WP-47b: the editor cameras, VABCamera.cs and SPHCamera.cs. Each owns its "camera pivot" and the camera under it
// (ksp/cameras/camera_natives.hpp); Frame() is one Unity frame: Update, then the Start coroutine's placement on the second one.
// Input is core's GameSettings bindings and InputEnvironment::Input(); the clamps are ksp::EditorBounds::Instance.
//
// Not ported: TrackIR (localRotation stays identity), OnNavigatorTakeOver / OnNavigatorHandoff / SetCamCoordsFromPosition
// (SpaceNavigator), the reflection cube map.
#pragma once

#include <functional>

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp::cameras {

struct EditorCameraEnvironment {
    std::function<bool()> pointerOverUI;                 // EventSystem.current.IsPointerOverGameObject(); unset = false
    std::function<int()> partCount;                      // EditorLogic.fetch.ship.Parts.Count; unset = 0
    std::function<Vector3f()> craftCenter;               // ShipConstruction.FindCraftCenter(ship, excludeClamps: true)
    std::function<Vector3f()> craftSize;                 // ShipConstruction.CalculateCraftSize(ship)
    std::function<bool()> scenarioNonResumable;          // HighLogic.CurrentGame.Mode == Game.Modes.SCENARIO_NON_RESUMABLE
    float fieldOfView = 60.0f;                           // GetComponent<Camera>().fieldOfView
};

class EditorCameraController {
public:
    EditorCameraEnvironment env;
    virtual ~EditorCameraController();
    EditorCameraController(const EditorCameraController&) = delete;
    EditorCameraController& operator=(const EditorCameraController&) = delete;

    virtual void Start() = 0;
    void Frame();                       // Update; from the second frame on also the deferred SetInitialCameraPosition
    virtual void Update() = 0;
    virtual void OnEditorRestart() = 0;
    void OnEditorShipLoad() { SetInitialCameraPosition(); }
    virtual void ResetCamera() = 0;
    virtual void PlaceCamera(const Vector3f& focusPoint, float dist) = 0;

    Vector3f position() const { return cam.position(); }
    Quaternionf rotation() const { return cam.rotation(); }
    Vector3f pivotPosition() const { return pivot.position(); }
    Quaternionf pivotRotation() const { return pivot.rotation(); }
    float Distance() const { return distance; }
    float getPitch() const;             // degrees
    float getYaw() const;

    float minHeight = 0, maxHeight = 0, minPitch = 0, maxPitch = 0, startDistance = 0, maxDistance = 0, minDistance = 0;
    float orbitSensitivity = 0, mouseZoomSensitivity = 0, sharpness = 0, initialHeight = 0, initialPitch = 0, initialHeading = 0,
          scrollHeight = 0, camPitch = 0, camHdg = 0, camInitialMinDistance = 0;
    float distance = 0, clampedScrollHeight = 0;
    Vector3f endPos = Vector3f::zero();
    Quaternionf endRot = Quaternionf::identity();
    CameraTransform pivot, cam;

protected:
    EditorCameraController() { cam.SetParent(&pivot, false); }
    virtual void SetInitialCameraPosition() = 0;
    void StartCommon();
    int frames_ = 0;
    bool placePending_ = false;
    bool listening_ = false;
    void Listen(bool on);

private:
    struct Listener;
};

class VABCamera : public EditorCameraController {
public:
    VABCamera();  // the values of the editor scene
    void Start() override;
    void Update() override;
    void OnEditorRestart() override;
    void ResetCamera() override;
    void PlaceCamera(const Vector3f& focusPoint, float dist) override;

private:
    void SetInitialCameraPosition() override;
    void UpdateCamera(bool smooth);
};

class SPHCamera : public EditorCameraController {
public:
    SPHCamera();
    float offsetSensitivityAtMinDist = 0, offsetSensitivityAtMaxDist = 0, offsetSensitivity = 0, maxDisplaceX = 0, maxDisplaceZ = 0;
    Vector3f offset = Vector3f::zero();
    void Start() override;
    void Update() override;
    void OnEditorRestart() override;
    void ResetCamera() override;
    void PlaceCamera(const Vector3f& focusPoint, float dist) override;

private:
    void SetInitialCameraPosition() override;
    void UpdateCamera();
};

}  // namespace ksp::cameras
