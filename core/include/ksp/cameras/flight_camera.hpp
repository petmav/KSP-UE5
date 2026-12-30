// WP-UE-03: FlightCamera (Assembly-CSharp/FlightCamera.cs), the flight scene's external camera: modes AUTO / FREE / ORBITAL / CHASE /
// LOCKED, mouse orbit, zoom, field of view, frame-of-reference blending, the terrain pitch clamp, vessel / part / transform targets.
// CameraMouseLook (CameraMouseLook.cs) is the static helper it calls; CameraManager (CameraManager.cs) the flight-scene switch between the
// flight camera and the map camera (IVA / internal cameras are WP-34's).
//
// Engine side. FlightCamera is a MonoBehaviour on the "Camera 00" rig; here the object owns its two transforms (the "main camera pivot"
// and the camera itself, ksp/cameras/camera_natives.hpp) and reports the pose the shell applies to its camera (DESIGN 5.2). Unity's
// cameras (Camera 00 / Camera 01, their FOV, near clip), the AudioListener, the reflection probe, ScaledCamera and the highlighter are
// shell presentation: the values KSP writes to them are kept as fields (FieldOfView, nearClipPlane), nothing else. The CameraFX shake is
// applied here (ksp/cameras/camera_fx.hpp, WP-47b).
//
// What the camera reads from the scene goes through FlightCameraEnvironment (seams; defaults read core's FlightGlobals / Vessel / Part,
// the host fills the rest). A unit gate drives the class with a scripted environment (tests/test_cameras.cpp).
#pragma once

#include <functional>
#include <string>

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/math/vector3d.hpp"
#include "ksp/orbit/targeting_modes.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp {

class Vessel;
class Part;

// The body a position is measured against (FlightGlobals.getAltitudeAtPos(pos, body) = |pos - body.position| - body.Radius)
struct CameraBodyFrame {
    Vector3d position;
    double radius = 0.0;
};

// What FlightCamera.cs reads from the scene. Unset members fall back to core's objects (see flight_camera.cpp).
struct FlightCameraEnvironment {
    // FlightGlobals.ActiveVessel
    std::function<Vessel*()> activeVessel;
    // FlightGlobals.fetch.VesselTarget: the target's GetTransform().position, false without a target
    std::function<bool(Vector3f& targetPosition)> vesselTargetPosition;
    // FlightGlobals.GetDisplaySpeed() / GetDisplayVelocity() (the navball speed of the active vessel)
    std::function<double()> displaySpeed;
    std::function<Vector3d()> displayVelocity;
    // Vessel queries
    std::function<const PartTransform*(Vessel*)> vesselTransform;           // Vessel.vesselTransform (the camera's target transform)
    std::function<const PartTransform*(Vessel*)> referenceTransform;        // Vessel.ReferenceTransform (SHP_REL frame, FoR up axis)
    std::function<Vector3f(Vessel*)> localCoM;                              // Vessel.localCoM
    std::function<CameraBodyFrame(Vessel*)> mainBody;                       // Vessel.mainBody (position, Radius)
    std::function<bool(Vessel*)> isEVA;                                     // Vessel.isEVA
    std::function<bool(Vessel*)> landedOrSplashed;                          // Vessel.LandedOrSplashed
    // GetAutoModeForVessel (FlightCamera.cs:780): orbit.eccentricity, orbit.PeA, FlightGlobals.getStaticPressure(orbit.PeA,
    // orbit.referenceBody) * PhysicsGlobals.KpaToAtmospheres, Vessel.altitude
    std::function<double(Vessel*)> eccentricity;
    std::function<double(Vessel*)> PeA;
    std::function<double(Vessel*)> atmospheresAtPeA;
    std::function<double(Vessel*)> altitude;
    std::function<double(Vessel*)> radarAltitude;                           // Vessel.radarAltitude
    std::function<bool(Vessel*)> activeInHierarchy;                         // vessel.gameObject.activeInHierarchy
    std::function<Vector3f(Vessel*)> craftSize;                             // ShipConstruction.CalculateCraftSize(vessel.parts, vessel.rootPart)
    // Part queries (TargetMode.Part)
    std::function<const PartTransform*(Part*)> partTransform;               // Part.partTransform
    std::function<Vector3f(Part*)> CoMOffset;                               // Part.CoMOffset
    std::function<Vessel*(Part*)> partVessel;                               // Part.vessel
    std::function<Part*(Vessel*)> rootPart;                                 // Vessel.rootPart
    // target.GetComponentCached<Rigidbody>() of the target transform: false when the transform has no Rigidbody; else its
    // angularVelocity (world, rad/s)
    std::function<bool(const PartTransform* target, Vector3f& angularVelocity)> targetRigidbody;
    // FlightGlobals.getMainBody(position) (getAltitudeAtPos without a body)
    std::function<CameraBodyFrame(const Vector3f& position)> mainBodyAt;
    // Physics.Raycast(origin, direction, out hit, maxDistance, 32768 = layer 15 "Local Scenery", QueryTriggerInteraction.Ignore)
    std::function<bool(const Vector3f& origin, const Vector3f& direction, float maxDistance, Vector3f& hitPoint)> raycastTerrain;
    // FlightDriver.Pause, UIMasterController.Instance.IsUIShowing, EventSystem.current.IsPointerOverGameObject()
    std::function<bool()> pause;
    std::function<bool()> uiShowing;
    std::function<bool()> pointerOverUI;
    // Mouse.Left / Right / Middle.GetDoubleClick() (button 0 / 1 / 2)
    std::function<bool(int button)> mouseDoubleClick;
    // PhysicsGlobals.CameraDepthToUnlock (Physics.cfg cameraDepthToUnlock); unset = PhysicsGlobals::CameraDepthToUnlock()
    std::function<float()> cameraDepthToUnlock;
    // Time.unscaledDeltaTime (the real frame delta)
    std::function<float()> unscaledDeltaTime;
    // ScreenMessages.PostScreenMessage(cameraModeReadout): the localised text (#autoLOC_133776 with the mode's description)
    std::function<void(const std::string& message, float duration)> postScreenMessage;
    // GameSettings.TRACKIR_ENABLED && TrackIRisActive(): TrackIR is not ported (always inactive), the axes are 0
};

class FlightCamera {
public:
    enum class TargetMode { None, Vessel, Part, Transform };          // FlightCamera.cs:15
    enum class Modes { AUTO, FREE, ORBITAL, CHASE, LOCKED };          // :23
    enum class ChaseMode { Parked, Velocity, Target_SrfUp, Target_YUp, Null };  // :37

    static inline FlightCamera* fetch = nullptr;                      // :142
    static inline FlightCameraEnvironment env;

    FlightCamera();
    ~FlightCamera();
    FlightCamera(const FlightCamera&) = delete;
    FlightCamera& operator=(const FlightCamera&) = delete;

    // ---- serialized fields (C# initializers; the scene's serialized values are not extracted, STATUS.md WP-UE-03) -------------------
    float minPitch = -0.95f;
    float maxPitch = 1.55f;
    float startDistance = 30.0f;
    float maxDistance = 150000.0f;
    float minDistance = 3.0f;
    float minDistOnDestroy = 75.0f;
    float maxDistOnDestroy = 400.0f;
    float minHeightAtMaxDist = 10000.0f;
    float minHeightAtMinDist = 10.0f;
    float minHeight = 0.0f;
    float orbitSensitivity = 0.05f;
    float zoomScaleFactor = 1.2f;
    float sharpness = 10.0f;
    float pivotTranslateSharpness = 0.5f;
    float orientationSharpness = 0.05f;
    float cameraWobbleSensitivity = 0.1f;
    float camPitch = 0.0f;
    float camHdg = 0.0f;
    float cameraAlt = 0.0f;
    float camera00IVANearClipPlane = 0.1f;
    float camera00DefaultNearClipPlane = 0.21f;
    Vessel* vesselTarget = nullptr;
    Part* partTarget = nullptr;
    TargetMode targetMode = TargetMode::None;
    Vector3f upAxis = Vector3f::zero();
    Vector3f tgtUpAxis = Vector3f::zero();
    Modes mode = Modes::AUTO;
    Modes autoMode = Modes::FREE;
    FoRModes FoRMode = FoRModes::SRF_NORTH;
    Vector3f targetDirection = Vector3f::zero();
    Vector3f endDirection = Vector3f::zero();
    bool updateActive = true;
    float fovDefault = 60.0f;
    float fovMin = 20.0f;
    float fovMax = 160.0f;
    float FieldOfView = 60.0f;
    float vesselSwitchBackoffFOVFactor = 1.5f;
    float vesselSwitchBackoffPadding = 10.0f;
    bool enabled = true;  // Behaviour.enabled (OnNavigatorTakeOver turns it off)

    // the engine cameras (Camera 00 is mainCamera): the values KSP writes to them
    float mainCameraFieldOfView = 60.0f;  // cameras[i].fieldOfView (every camera gets the same value)
    float camera00NearClipPlane = 0.21f;  // "Camera 00".nearClipPlane (OnCameraChange)
    bool camerasEnabled = true;           // cameras[i].enabled (EnableCamera / DisableCamera)
    bool gameObjectActive = true;         // gameObject.activeSelf (CameraManager)

    // ---- properties -------------------------------------------------------------------------------------------------------------
    float Distance() const { return distance; }                                  // :218
    Quaternionf pivotRotation() const { return pivot.rotation(); }              // :220
    static float CamPitch() { return fetch->camPitch; }                         // :222
    static void CamPitch(float value) { fetch->camPitch = value; fetch->endPitch = value; }
    static float CamHdg() { return fetch->camHdg; }                             // :235
    static void CamHdg(float value) { fetch->camHdg = value; }
    static int CamMode() { return static_cast<int>(fetch->mode); }              // :247
    static FoRModes FrameOfReferenceMode() { return fetch->FoRMode; }          // :249
    const PartTransform* Target() const { return targetIsPivot ? nullptr : target; }  // :251 (null also while the pivot is the target)

    // ---- lifecycle --------------------------------------------------------------------------------------------------------------
    void Awake();                          // :245
    void Start();                          // :262
    void Startup();                        // :301 (the coroutine body after `while (!FlightGlobals.ready) yield return null`)
    void OnDestroy();                      // :326

    // ---- targets ----------------------------------------------------------------------------------------------------------------
    static void ClearTarget();                                       // :352
    static void SetTarget(Vessel* vessel);                           // :360
    static void SetTarget(Part* part);                               // :368
    static void SetTarget(const PartTransform* transform);           // :376
    void SetTargetNone();                                            // :384
    void SetTargetVessel(Vessel* vessel);                            // :389
    void SetTargetPart(Part* part);                                  // :394
    void SetTargetTransform(const PartTransform* tgt);               // :399
    void SetTarget(const PartTransform* tgt, TargetMode targetMode); // :404
    // :409. `kind` says which object owns `tgt` (C#: target.GetComponent<Vessel>() / GetComponent<Part>()); `owner` is that object.
    void SetTarget(const PartTransform* tgt, bool keepWorldPos, TargetMode targetMode, Vessel* ownerVessel = nullptr, Part* ownerPart = nullptr);
    void TargetActiveVessel();                                       // :907
    void OnTargetDestroyed();                                        // :919 (Vessel / Part OnJustAboutToBeDestroyed)

    // ---- distance, mode, field of view ------------------------------------------------------------------------------------------
    void SetDistance(float dist);                                    // :487
    void SetDistanceImmediate(float dist);                           // :492
    static void SetMode(Modes m) { fetch->setMode(m); }             // :498
    void setMode(Modes m);                                           // :503
    static void SetModeImmediate(Modes m) { fetch->setModeImmediate(m); }  // :520
    void setModeImmediate(Modes m);                                  // :525
    void SetNextMode();                                              // :531
    void SetDefaultFoV();                                            // :1028
    void ResumeFoV();                                                // :1033
    void SetFoV(float fov);                                          // :1038
    void ResetFoV();                                                 // :1049
    void EnableCamera();                                             // :961
    void DisableCamera();                                            // :977
    void DisableCamera(bool disableAudioListener);                   // :986
    void DeactivateUpdate() { updateActive = false; }                // :951
    void ActivateUpdate() { updateActive = true; }                   // :956

    // ---- per frame --------------------------------------------------------------------------------------------------------------
    void LateUpdate();                                               // :561
    void UpdateCameraTransform();                                    // :732

    Quaternionf GetCameraFoR(FoRModes mode);                         // :819
    void updateFoR(const Quaternionf& FoR, float lerpT);             // :825
    static Modes GetAutoModeForVessel(Vessel* v);                    // :831
    Quaternionf GetChaseFoR(Vessel* v);                              // :852

    // ---- events -----------------------------------------------------------------------------------------------------------------
    void OnSceneSwitch(const PartTransform* systemRoot);            // :1054 (onGameSceneLoadRequested; PSystemSetup.Instance.transform)
    void OnVesselChange(Vessel* vessel, const PartTransform* systemRoot = nullptr);  // :1060
    void AdjustDistanceToFit(Vessel* vessel);                        // :1076
    static void MinDistanceBackaway();                               // :1087
    void OnCameraChange(int cameraManagerMode);                      // :1162 (CameraManager.CameraMode as int; 3 = IVA)

    // ---- navigation helpers ------------------------------------------------------------------------------------------------------
    cameras::CameraTransform& GetPivot() { return pivot; }                    // :1095
    cameras::CameraTransform& GetCameraTransform() { return cam; }            // :1100
    const cameras::CameraTransform& GetPivot() const { return pivot; }
    const cameras::CameraTransform& GetCameraTransform() const { return cam; }
    void SetCamCoordsFromPosition(const Vector3f& wPos);             // :1105
    void OnNavigatorHandoff();                                       // :1133
    Quaternionf getRotation(float pitch, float hdg) const;           // :1142
    Quaternionf getReferenceFrame() const { return tgtFoR; }         // :1147
    float getPitch() const { return f32store(fx(camPitch) * fx(57.29578f)); }  // :1152
    float getYaw() const { return f32store(fx(camHdg) * fx(57.29578f)); }      // :1157

    // ---- state the C# keeps private (exposed for the snapshot and the gate) -----------------------------------------------------
    Quaternionf frameOfReference = Quaternionf::identity();
    Quaternionf tgtFoR = Quaternionf::identity();
    Quaternionf lastFoR = Quaternionf::identity();
    float distance = 0.0f;
    Vector3f endPos = Vector3f::zero();
    float terrainPitch = 0.0f;
    float meshPitch = 0.0f;
    float endPitch = 0.0f;
    float localPitch = 0.0f;
    float lastLocalPitch = 0.0f;
    float offsetPitch = 0.0f;
    float offsetHdg = 0.0f;
    float tIRpitch = 0.0f, tIRyaw = 0.0f, tIRroll = 0.0f;
    Vector3f camFXPos = Vector3f::zero();
    Quaternionf camFXRot = Quaternionf::identity();
    Vector3f nextMove = Vector3f::zero();
    float FoRlerp = 0.0f;
    Vector3f chaseFwd = Vector3f::zero();
    Vector3f chaseFUp = Vector3f::zero();
    Vector3f chaseOrt = Vector3f::zero();
    Quaternionf chaseBaseRot = Quaternionf::identity();
    ChaseMode chaseMode = ChaseMode::Parked;
    ChaseMode chaseModePrev = ChaseMode::Null;
    Modes chaseBaseMode = Modes::AUTO;

private:
    cameras::CameraTransform pivot;  // "main camera pivot" (Start: new GameObject)
    cameras::CameraTransform cam;    // base.transform (the camera object, child of the pivot)
    const PartTransform* target = nullptr;
    bool targetIsPivot = false;  // `target = pivot` (SetTarget with no target)
    bool awake = false;
    void RegisterEvents();
    void RemoveEvents();
    void OnVesselChangeEvent(Vessel* v) { OnVesselChange(v); }
    void OnCameraChangeEvent(int m) { OnCameraChange(m); }
    float AltitudeAtPos(const Vector3f& position) const;                         // FlightGlobals.getAltitudeAtPos(Vector3)
    float AltitudeAtPos(const Vector3f& position, Vessel* bodyOf) const;         // getAltitudeAtPos(Vector3, vessel.mainBody)
    Quaternionf GetFoRFromFlightGlobals(FoRModes mode);                          // FlightGlobals.GetFoR(mode)
};

// CameraMouseLook.cs: the static mouse-look toggle (right button held, or locked by CAMERA_MOUSE_TOGGLE)
class CameraMouseLook {
public:
    static bool MouseLocked() { return mouseLocked; }                 // :8
    static bool GetMouseLook(bool arbitraryLock = false);            // :10
    static void SetMouseLook(bool mLock);                            // :32
    static void ResetStatics() { mouseLocked = false; }
    // Cursor.lockState / Cursor.visible as KSP last set them (shell presentation)
    static inline bool cursorLocked = false;
    static inline bool cursorVisible = true;

private:
    static inline bool mouseLocked = false;
};

// CameraManager.cs (flight scene): the camera mode switch between the flight camera and the map camera. The IVA / internal cameras
// (WP-34a) are reached through Environment; MissionSystem.EnforceCameraModeAndLocks / AllowCameraSwitch allow everything.
class CameraManager {
public:
    enum class CameraMode { Flight, Map, External, IVA, Internal };  // :9

    static inline CameraManager* Instance = nullptr;
    // what CameraManager touches outside the flight camera: the map camera (PlanetariumCamera.Activate / Deactivate via MapView) and the
    // game parameters' CanUseMap
    struct Environment {
        std::function<bool()> canUseMap;                                  // HighLogic.CurrentGame.Parameters.Flight.CanUseMap; unset = true
        std::function<void(const std::string&, float)> postScreenMessage;  // unset = dropped
        // WP-34a (ksp/interior/interior_system.hpp): the IVA cameras. Unset: NextCameraMode keeps the flight camera.
        std::function<bool()> canIVA;          // HighLogic.CurrentGame.Parameters.Flight.CanIVA; unset = true
        std::function<bool()> setCameraIVA;    // CameraManager.SetCameraIVA() (:235)
        std::function<void()> nextCameraIVA;   // NextCameraIVA (:335)
        std::function<void()> leaveInterior;   // SetCameraFlight / SetCameraMap: ICameras_DeactivateAll, IVADisable
    };
    static inline Environment env;

    CameraMode previousCameraMode = CameraMode::Flight;
    CameraMode currentCameraMode = CameraMode::Flight;
    float existingFlightFoV = -1.0f;
    float existingIVAFoV = -1.0f;

    void Awake() { Instance = this; }                                // :42
    void Start();                                                    // :47
    void OnDestroy();                                                // :53
    void Update();                                                   // :62
    void NextCameraMode();                                           // :87
    void NextCamera();                                               // :124
    void SetCameraMode(CameraMode mode);                             // :141
    void SetCameraFlight();                                          // :160
    void SetCameraMap();                                             // :196
};

}  // namespace ksp
