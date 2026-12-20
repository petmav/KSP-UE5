// WP-UE-03: PlanetariumCamera (Assembly-CSharp/PlanetariumCamera.cs), the map view / tracking station camera: a pivot on a MapObject in
// scaled space ("Scaled Camera Pivot"), heading / pitch orbit, zoom limits from the target's radius or orbit, CAMERA_RESET, Tab target
// cycling, pivot smoothing (Vector3.SmoothDamp).
//
// Scaled space (ScaledSpace.cs): positions are world positions * InverseScaleFactor - totalOffset (scaleFactor 6000 in the game's
// ScaledSpace object). The host keeps every MapObject's transform in those units (MapObject.transform: position, rotation). The camera
// pose it reports is in the same units; the snapshot exports it relative to the dominant body's scaled position (DESIGN D10).
//
// Not ported (shell / later packages): the double-click picking of a target under the cursor (Camera.ScreenPointToRay, Renderer.bounds,
// WorldToScreenPoint: needs the shell's projection), TrackIR, the AudioListener, the external navigator control (SpaceNavigator),
// AlarmClockApp.AppFrameHasLock (the alarm clock UI is not in core: false).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/math/vector3d.hpp"

namespace ksp {

class Vessel;
class CelestialBody;

// MapObject.cs as far as the camera reads it: the GameObject name, the transform (scaled space), the body or vessel it stands for
class MapObject {
public:
    std::string name;                     // gameObject.name (GetTargetIndex) / GetName()
    PartTransform transform;              // MapObject.transform (scaled space)
    CelestialBody* celestialBody = nullptr;  // :31
    Vessel* vessel = nullptr;             // :29
    double bodyRadius = 0.0;              // celestialBody.Radius (kept here so a scripted target needs no body)
    double semiMajorAxis = 0.0;           // vessel.orbit.semiMajorAxis
    double sphereOfInfluence = 0.0;       // celestialBody.sphereOfInfluence
    bool IsBody() const { return celestialBody != nullptr || isBody; }
    bool IsVessel() const { return vessel != nullptr || isVessel; }
    bool isBody = false, isVessel = false;  // a scripted target without the core object
};

struct PlanetariumCameraEnvironment {
    std::function<bool()> pause;                    // FlightDriver.Pause; unset = FlightDriver::Pause()
    std::function<bool()> pointerOverUI;            // EventSystem.current.IsPointerOverGameObject(); unset = false
    std::function<bool()> maneuverGizmoHasMouseFocus;  // ManeuverGizmoBase.HasMouseFocus; unset = false
    std::function<float()> deltaTime;               // Time.deltaTime; unset = ksp::Time::deltaTime
    std::function<double()> inverseRotAngle;        // Planetarium.InverseRotAngle; unset = Planetarium::InverseRotAngle()
    std::function<double()> universalTime;          // Planetarium.GetUniversalTime(); unset = 0
    std::function<bool()> loadedSceneIsFlightOrTrackingStation;  // HighLogic.LoadedScene == FLIGHT || TRACKSTATION; unset = true
    std::function<MapObject*()> activeVesselMapObject;  // FlightGlobals.ActiveVessel.mapObject (null without an active vessel)
    std::function<MapObject*()> homeBodyMapObject;   // SetTarget(FlightGlobals.GetHomeBodyName())
    std::function<void(const std::string& message, float duration)> postScreenMessage;  // the target readout (#autoLOC_201093)
};

class PlanetariumCamera {
public:
    static inline PlanetariumCamera* fetch = nullptr;  // :12 (_fetch)
    static inline PlanetariumCameraEnvironment env;
    static constexpr float InverseScaleFactor = 1.0f / 6000.0f;  // ScaledSpace.InverseScaleFactor (1f / scaleFactor, scaleFactor 6000)

    PlanetariumCamera();
    ~PlanetariumCamera();
    PlanetariumCamera(const PlanetariumCamera&) = delete;
    PlanetariumCamera& operator=(const PlanetariumCamera&) = delete;

    // ---- serialized fields (C# initializers; the scene's serialized values are not extracted) ------------------------------------
    float minPitch = -0.95f;
    float maxPitch = 0.95f;
    float startDistance = 30.0f;
    float maxDistance = 150000.0f;
    float minDistance = 3.0f;
    float orbitSensitivity = 0.5f;
    float zoomScaleFactor = 1.2f;
    float sharpness = 10.0f;
    float camPitch = 0.0f;
    float camHdg = 0.0f;
    MapObject* initialTarget = nullptr;
    MapObject* target = nullptr;
    std::vector<MapObject*> targets;
    bool TabSwitchTargets = false;
    bool enabled = true;  // Behaviour.enabled (Activate / Deactivate)

    float Distance() const { return distance; }
    Quaternionf pivotRotation() const { return pivot.rotation(); }

    void Awake();                                       // :118
    void Start();                                       // :140
    void OnDestroy();                                   // :147
    void OnSceneChange(double universalTime);           // :158
    void OnLevelLoaded();                               // :183
    void LateUpdate();                                  // :191
    void OnVesselDestroy(Vessel* vessel, MapObject* vesselMapObject);   // :317
    void onVesselSwitching(MapObject* from, MapObject* to);             // :329
    int AddTarget(MapObject* tgt);                      // :339
    void RemoveTarget(MapObject* tgt);                  // :345
    int SetTarget(const std::string& name);             // :359
    int SetTarget(int tgtIdx);                          // :364
    void SetTarget(MapObject* tgt);                     // :375
    MapObject* FindNearestTarget();                     // :413
    MapObject* FindNearestTarget(const Vector3f& position);  // :418
    void SetDistance(float dist);                       // :439
    int GetTargetIndex(const std::string& targetName) const;  // :444
    MapObject* GetTarget(int index) { return targets.at(static_cast<size_t>(index)); }  // :464
    void Activate();                                    // :469
    void Deactivate();                                  // :488
    cameras::CameraTransform& GetPivot() { return pivot; }            // :498
    cameras::CameraTransform& GetCameraTransform() { return cam; }    // :503
    const cameras::CameraTransform& GetPivot() const { return pivot; }
    const cameras::CameraTransform& GetCameraTransform() const { return cam; }
    float getPitch() const { return f32store(fx(camPitch) * fx(57.29578f)); }  // :555
    float getYaw() const { return f32store(fx(camHdg) * fx(57.29578f)); }      // :560

    // private state (exposed for the snapshot and the gate)
    float minRadiusDistance = 0.0f;
    float translateSmooth = 0.1f;
    Vector3f cameraVel = Vector3f::zero();
    float distance = 0.0f;
    Vector3f endPos = Vector3f::zero();
    Quaternionf endRot = Quaternionf::identity();
    bool externalControl = false;
    double timeSceneLoadRequested = 0.0;

private:
    cameras::CameraTransform pivot;  // "Scaled Camera Pivot"
    cameras::CameraTransform cam;    // base.transform
    void ApplyOrbit(float dt);       // the endRot / pivot / camera statements shared by the two branches of LateUpdate
    void ResetPivot();               // :165
};

}  // namespace ksp
