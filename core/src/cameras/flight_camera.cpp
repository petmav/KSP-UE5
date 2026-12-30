// WP-UE-03: FlightCamera, CameraMouseLook, CameraManager (flight). See include/ksp/cameras/flight_camera.hpp.
#include "ksp/cameras/camera_fx.hpp"
#include "ksp/cameras/flight_camera.hpp"

#include <stdexcept>

#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/control_types.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/input/keycode.hpp"
#include "ksp/input/mouse.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/math/mathfx.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/targetable.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {

namespace {

using cameras::CameraNativeOps;
using cameras::CameraTransform;
using cameras::NativeLerp;
using GE = events::GameEvents;
namespace KSPLoc = ksp::KSP::Localization;

const Vector3f kUp(0.0f, 1.0f, 0.0f);
const Vector3f kRight(1.0f, 0.0f, 0.0f);
const Vector3f kForward(0.0f, 0.0f, 1.0f);
const Vector3f kBack(0.0f, 0.0f, -1.0f);

FlightCameraEnvironment& E() { return FlightCamera::env; }

Vessel* ActiveVesselOf() { return E().activeVessel ? E().activeVessel() : FlightGlobals::ActiveVessel; }

const PartTransform* VesselTransformOf(Vessel* v) {
    if (E().vesselTransform) return E().vesselTransform(v);
    return v != nullptr ? &v->vesselTransform : nullptr;
}

const PartTransform* ReferenceTransformOf(Vessel* v) {
    if (E().referenceTransform) return E().referenceTransform(v);
    return &v->ReferenceTransform();
}

CameraBodyFrame MainBodyOf(Vessel* v) {
    if (E().mainBody) return E().mainBody(v);
    const CelestialBody* b = v->mainBody();
    return CameraBodyFrame{b->position, b->Radius};
}

bool IsEVA(Vessel* v) { return E().isEVA ? E().isEVA(v) : v->isEVA(); }

Vector3f LocalCoMOf(Vessel* v) { return E().localCoM ? E().localCoM(v) : v->localCoM; }

Vector3f CoMOffsetOf(Part* p) {
    // Part.CoMOffset: core's Part has no CoMOffset field yet (the cfg's CoMOffset is a physics-model input); unset = zero
    return E().CoMOffset ? E().CoMOffset(p) : Vector3f::zero();
}

Vessel* PartVesselOf(Part* p) { return E().partVessel ? E().partVessel(p) : p->vessel; }

Part* RootPartOf(Vessel* v) { return E().rootPart ? E().rootPart(v) : v->rootPart; }

const PartTransform* PartTransformOf(Part* p) { return E().partTransform ? E().partTransform(p) : &p->partTransform; }

float UnscaledDeltaTime() { return E().unscaledDeltaTime ? E().unscaledDeltaTime() : Time::deltaTime; }

bool MouseDoubleClick(int button) {
    if (E().mouseDoubleClick) return E().mouseDoubleClick(button);
    switch (button) {
        case 0: return Mouse::Left.GetDoubleClick();
        case 1: return Mouse::Right.GetDoubleClick();
        default: return Mouse::Middle.GetDoubleClick();
    }
}

bool Pause() { return E().pause ? E().pause() : FlightDriver::Pause(); }
bool UIShowing() { return E().uiShowing ? E().uiShowing() : true; }
bool PointerOverUI() { return E().pointerOverUI ? E().pointerOverUI() : false; }

// the Description of FlightCamera.Modes (FlightCamera.cs:23-35), through displayDescription (Localizer.Format)
const char* ModeDescription(FlightCamera::Modes m) {
    switch (m) {
        case FlightCamera::Modes::AUTO: return "#autoLOC_6003102";
        case FlightCamera::Modes::FREE: return "#autoLOC_6003103";
        case FlightCamera::Modes::ORBITAL: return "#autoLOC_6002359";
        case FlightCamera::Modes::CHASE: return "#autoLOC_6003104";
        default: return "#autoLOC_6003105";
    }
}

// (Vector3)Vector3d: the implicit conversion, (float) per component
Vector3f ToFloat(const Vector3d& v) { return Vector3f(static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)); }

// FlightGlobals.cs:1594 getFoR(mode, referenceTransform, orbit, body): the frames the camera asks for (SRF_NORTH, OBT_ABS, SHP_REL);
// FoRupAxis = (Vector3)getUpAxis(body, referenceTransform.position)
Quaternionf GetFoRCore(FoRModes mode, const PartTransform& referenceTransform, const CameraBodyFrame& body) {
    const Vector3f FoRupAxis = ToFloat((Vector3d(referenceTransform.position) - body.position).normalized());
    switch (mode) {
        case FoRModes::SRF_NORTH:
            return UnityNative::LookRotation(CameraNativeOps::AngleAxis(90.0f, Vector3f::Cross(kUp, FoRupAxis)) * -FoRupAxis, FoRupAxis);
        case FoRModes::OBT_CTR:
            return UnityNative::LookRotation(-FoRupAxis, kUp);
        case FoRModes::SHP_REL:
            return UnityNative::LookRotation(referenceTransform.rotation * kUp, -(referenceTransform.rotation * kForward));
        case FoRModes::SRF_VEL:
        case FoRModes::SRF_HDG:
        case FoRModes::OBT_PLN:
        case FoRModes::OBT_VEL:
            // the velocity / heading frames (Vector3.Slerp, orbit velocity) are the navball's; FlightCamera never asks for them
            throw std::logic_error("FlightGlobals.getFoR: frame not used by the flight camera");
        default:
            return Quaternionf::identity();
    }
}

}  // namespace

// =================================================================================================================================
// FlightCamera
// =================================================================================================================================

FlightCamera::FlightCamera() { cam.cameraParent = &pivot; }

FlightCamera::~FlightCamera() { OnDestroy(); }

float FlightCamera::AltitudeAtPos(const Vector3f& position) const {
    // FlightGlobals.cs:1461 getAltitudeAtPos(Vector3): (float)getAltitudeAtPos((Vector3d)position, getMainBody(position))
    CameraBodyFrame b;
    if (E().mainBodyAt) {
        b = E().mainBodyAt(position);
    } else {
        const CelestialBody* body = FlightGlobals::getMainBody(Vector3d(position));
        b = CameraBodyFrame{body->position, body->Radius};
    }
    return static_cast<float>(Vector3d::Distance(Vector3d(position), b.position) - b.radius);
}

float FlightCamera::AltitudeAtPos(const Vector3f& position, Vessel* bodyOf) const {
    // FlightGlobals.cs:1466 getAltitudeAtPos(Vector3, CelestialBody)
    const CameraBodyFrame b = MainBodyOf(bodyOf);
    return static_cast<float>(Vector3d::Distance(Vector3d(position), b.position) - b.radius);
}

// FlightGlobals.cs:1630 GetFoR(mode) = fetch.getFoR(mode, ActiveVessel.ReferenceTransform, ActiveVessel.orbit, ActiveVessel.mainBody)
Quaternionf FlightCamera::GetFoRFromFlightGlobals(FoRModes m) {
    Vessel* av = ActiveVesselOf();
    return GetFoRCore(m, *ReferenceTransformOf(av), MainBodyOf(av));
}

// FlightCamera.cs:245
void FlightCamera::Awake() {
    if (fetch != nullptr && fetch != this) return;  // DestroyImmediate(gameObject): a second camera never becomes active
    fetch = this;
    RegisterEvents();
    awake = true;
}

void FlightCamera::RegisterEvents() {
    GE::onVesselChange.Add(this, &FlightCamera::OnVesselChangeEvent);
}

void FlightCamera::RemoveEvents() {
    GE::onVesselChange.Remove(this, &FlightCamera::OnVesselChangeEvent);
}

// FlightCamera.cs:262
void FlightCamera::Start() {
    // pivot = new GameObject("main camera pivot").transform; base.transform.parent = pivot (the camera rig's cameras, far clips,
    // underwater fog and reflection probe are the shell's)
    cam.SetParent(&pivot, true);
}

// FlightCamera.cs:301 (the coroutine after FlightGlobals.ready)
void FlightCamera::Startup() {
    OnCameraChange(0);  // CameraManager.CameraMode.Flight
    camPitch = 0.2f;
    camHdg = 0.3f;
    offsetHdg = 0.0f;
    offsetPitch = 0.0f;
    mode = Modes::AUTO;
    distance = startDistance;
    AdjustDistanceToFit(ActiveVesselOf());
    cam.localPosition = kBack * distance;
    cam.SetLocalRotation(Quaternionf::identity());
    orbitSensitivity = GameSettings::FLT_CAMERA_ORBIT_SENS;
    zoomScaleFactor = GameSettings::FLT_CAMERA_ZOOM_SENS;
    cameraWobbleSensitivity = GameSettings::FLT_CAMERA_WOBBLE;
    lastFoR = GetFoRFromFlightGlobals((GetAutoModeForVessel(ActiveVesselOf()) == Modes::ORBITAL) ? FoRModes::OBT_ABS : FoRModes::SRF_NORTH);
    FoRlerp = 1.0f;
    SetTargetVessel(ActiveVesselOf());
    ResumeFoV();
}

// FlightCamera.cs:326
void FlightCamera::OnDestroy() {
    if (awake) {
        RemoveEvents();
        awake = false;
    }
    if (vesselTarget != nullptr) {
        vesselTarget->OnJustAboutToBeDestroyed -= Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
        vesselTarget = nullptr;
    }
    if (partTarget != nullptr) {
        partTarget->OnJustAboutToBeDestroyed -= Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
        partTarget = nullptr;
    }
    if (fetch == this) fetch = nullptr;
}

// FlightCamera.cs:352
void FlightCamera::ClearTarget() {
    if (fetch != nullptr) fetch->SetTargetNone();
}

// FlightCamera.cs:360
void FlightCamera::SetTarget(Vessel* vessel) {
    if (fetch != nullptr) fetch->SetTargetVessel(vessel);
}

// FlightCamera.cs:368
void FlightCamera::SetTarget(Part* part) {
    if (fetch != nullptr) fetch->SetTargetPart(part);
}

// FlightCamera.cs:376
void FlightCamera::SetTarget(const PartTransform* transform) {
    if (fetch != nullptr) fetch->SetTargetTransform(transform);
}

// FlightCamera.cs:384
void FlightCamera::SetTargetNone() { SetTarget(nullptr, TargetMode::None); }

// FlightCamera.cs:389
void FlightCamera::SetTargetVessel(Vessel* vessel) {
    if (vessel == nullptr) throw NullReferenceException("FlightCamera.SetTargetVessel: vessel.vesselTransform of null");
    SetTarget(VesselTransformOf(vessel), false, TargetMode::Vessel, vessel, RootPartOf(vessel));
}

// FlightCamera.cs:394
void FlightCamera::SetTargetPart(Part* part) {
    if (part == nullptr) throw NullReferenceException("FlightCamera.SetTargetPart: part.partTransform of null");
    Vessel* v = PartVesselOf(part);
    // a root part's GameObject carries the Vessel component too (target.GetComponent<Vessel>() is that vessel)
    SetTarget(PartTransformOf(part), false, TargetMode::Part, (v != nullptr && RootPartOf(v) == part) ? v : nullptr, part);
}

// FlightCamera.cs:399
void FlightCamera::SetTargetTransform(const PartTransform* tgt) { SetTarget(tgt, false, TargetMode::Transform); }

// FlightCamera.cs:404
void FlightCamera::SetTarget(const PartTransform* tgt, TargetMode tm) { SetTarget(tgt, false, tm); }

// FlightCamera.cs:409
void FlightCamera::SetTarget(const PartTransform* tgt, bool keepWorldPos, TargetMode tm, Vessel* ownerVessel, Part* ownerPart) {
    endPos = Vector3f::zero();
    if (vesselTarget != nullptr) {
        // vesselTarget.parts[i].LoseCameraAim(): the part highlighter (shell presentation)
        vesselTarget->OnJustAboutToBeDestroyed -= Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
        vesselTarget = nullptr;
    }
    if (partTarget != nullptr) {
        partTarget->OnJustAboutToBeDestroyed -= Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
        partTarget = nullptr;
    }
    // AbortExternalControl(): no navigator device holds the camera (SpaceNavigator camera control is not wired)
    if (tm != TargetMode::None && tgt != nullptr) {
        target = tgt;
        targetIsPivot = false;
        if (tm == TargetMode::Vessel && (vesselTarget = ownerVessel) != nullptr) {
            targetMode = TargetMode::Vessel;
            vesselTarget->OnJustAboutToBeDestroyed += Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
            if (IsEVA(vesselTarget))
                cameraWobbleSensitivity = 0.0f;
            else
                cameraWobbleSensitivity = GameSettings::FLT_CAMERA_WOBBLE;
            endPos = LocalCoMOf(vesselTarget);
            pivot.SetParent(target, keepWorldPos);
            if (!keepWorldPos) pivot.localPosition = endPos;
        } else if ((partTarget = ownerPart) != nullptr) {
            targetMode = TargetMode::Part;
            partTarget->OnJustAboutToBeDestroyed += Delegate<void()>::Bind(this, &FlightCamera::OnTargetDestroyed);
            // partTarget.GainCameraAim(): the part highlighter (shell presentation)
            cameraWobbleSensitivity = GameSettings::FLT_CAMERA_WOBBLE;
            endPos = CoMOffsetOf(partTarget);
            pivot.SetParent(target, keepWorldPos);
            if (!keepWorldPos) pivot.localPosition = endPos;
        } else {
            targetMode = TargetMode::Transform;
            endPos = Vector3f::zero();
            pivot.SetParent(target, false);
            pivot.localPosition = endPos;
            distance = Mathf::Clamp(distance, minDistOnDestroy, maxDistOnDestroy);
        }
    } else {
        targetMode = TargetMode::None;
        target = nullptr;
        targetIsPivot = true;  // target = pivot
        distance = Mathf::Clamp(distance, minDistOnDestroy, maxDistOnDestroy);
        endPos = pivot.position();
        pivot.SetParent(static_cast<const PartTransform*>(nullptr), true);
        mode = Modes::FREE;
    }
}

// FlightCamera.cs:487
void FlightCamera::SetDistance(float dist) { distance = Mathf::Clamp(dist, minDistance, maxDistance); }

// FlightCamera.cs:492
void FlightCamera::SetDistanceImmediate(float dist) {
    distance = Mathf::Clamp(dist, minDistance, maxDistance);
    cam.localPosition = kBack * distance;
}

// FlightCamera.cs:503
void FlightCamera::setMode(Modes m) {
    mode = m;
    // MonoBehaviour.print("Camera Mode: " + mode); the readout: Localizer.Format("#autoLOC_133776", mode.displayDescription())
    if (E().postScreenMessage)
        E().postScreenMessage(KSPLoc::Localizer::Format("#autoLOC_133776", {KSPLoc::Localizer::Format(ModeDescription(mode))}), 3.0f);
    if (mode == Modes::AUTO) autoMode = GetAutoModeForVessel(ActiveVesselOf());
    lastFoR = frameOfReference;
    FoRlerp = 0.0f;
    offsetHdg = 0.0f;
    offsetPitch = 0.0f;
    GE::OnFlightCameraAngleChange.Fire(static_cast<FlightCamera_Modes>(static_cast<int>(m)));
}

// FlightCamera.cs:525
void FlightCamera::setModeImmediate(Modes m) {
    setMode(m);
    FoRlerp = 1.0f;
}

// FlightCamera.cs:531
void FlightCamera::SetNextMode() {
    if (InputLockManager::IsUnlocked(ControlTypes::CAMERAMODES)) {
        Vessel* av = ActiveVesselOf();
        if (targetMode != TargetMode::Vessel || vesselTarget != av) SetTargetVessel(av);
        setMode(static_cast<Modes>((static_cast<int>(mode) + 1) % 5));
    }
}

// FlightCamera.cs:561
void FlightCamera::LateUpdate() {
    if (!enabled || !gameObjectActive) return;  // Unity calls LateUpdate only on an enabled behaviour of an active object
    Vessel* av = ActiveVesselOf();
    if (vesselTarget != nullptr) {
        cameraAlt = AltitudeAtPos(cam.position(), vesselTarget);
    } else if (partTarget != nullptr) {
        cameraAlt = AltitudeAtPos(cam.position(), PartVesselOf(partTarget));
        if (PartVesselOf(partTarget) != av && (cam.position() - VesselTransformOf(av)->position).sqrMagnitude() > 4000000.0f) {
            SetTargetVessel(av);
            return;
        }
    } else {
        cameraAlt = AltitudeAtPos(cam.position());
    }
    if (!updateActive || (target == nullptr && !targetIsPivot) || (Pause() && UIShowing())) return;
    nextMove = Vector3f::zero();
    const IInputDevice& input = InputEnvironment::Input();
    if (InputLockManager::IsUnlocked(ControlTypes::CAMERACONTROLS) || (Pause() && !UIShowing())) {
        if (GameSettings::AXIS_MOUSEWHEEL->GetAxis() != 0.0f && !PointerOverUI()) {
            if (GameSettings::MODIFIER_KEY->GetKey()) {
                FieldOfView = Mathf::Clamp(f32store(fx(FieldOfView) + fx(GameSettings::AXIS_MOUSEWHEEL->GetAxis()) * 5.0), fovMin, fovMax);
                SetFoV(FieldOfView);
            } else {
                nextMove.z = f32store(fx(Mathf::Clamp(f32store(fx(distance) * (1.0 - fx(GameSettings::AXIS_MOUSEWHEEL->GetAxis()))), minDistance, maxDistance)) - fx(distance));
            }
        }
        if (GameSettings::ZOOM_IN->GetKey()) {
            if (GameSettings::MODIFIER_KEY->GetKey()) {
                FieldOfView = Mathf::Clamp(f32store(fx(FieldOfView) + 5.0 * fx(UnscaledDeltaTime())), fovMin, fovMax);
                SetFoV(FieldOfView);
            } else {
                nextMove.z = f32store(fx(Mathf::Clamp(f32store(fx(distance) / (1.0 + fx(zoomScaleFactor) * fx(0.04f))), minDistance, maxDistance)) - fx(distance));
            }
        }
        if (GameSettings::ZOOM_OUT->GetKey()) {
            if (GameSettings::MODIFIER_KEY->GetKey()) {
                FieldOfView = Mathf::Clamp(f32store(fx(FieldOfView) - 5.0 * fx(UnscaledDeltaTime())), fovMin, fovMax);
                SetFoV(FieldOfView);
            } else {
                nextMove.z = f32store(fx(Mathf::Clamp(f32store(fx(distance) * (1.0 + fx(zoomScaleFactor) * fx(0.04f))), minDistance, maxDistance)) - fx(distance));
            }
        }
        if (CameraMouseLook::GetMouseLook()) {
            nextMove.y = f32store(fx(input.GetAxis("Mouse X")) * fx(orbitSensitivity));
            nextMove.x = f32store(fx(input.GetAxis("Mouse Y")) * fx(orbitSensitivity));
        }
        nextMove.y = f32store(fx(nextMove.y) + fx(GameSettings::AXIS_CAMERA_HDG->GetAxis()) * fx(orbitSensitivity));
        nextMove.x = f32store(fx(nextMove.x) + fx(GameSettings::AXIS_CAMERA_PITCH->GetAxis()) * fx(orbitSensitivity));
        if (input.GetMouseButton(2)) {
            offsetHdg = f32store(fx(offsetHdg) + fx(input.GetAxis("Mouse X")) * fx(orbitSensitivity) * 0.5);
            offsetPitch = f32store(fx(offsetPitch) - fx(input.GetAxis("Mouse Y")) * fx(orbitSensitivity) * 0.5);
        }
        if (MouseDoubleClick(2)) {
            offsetHdg = 0.0f;
            offsetPitch = 0.0f;
            SetDefaultFoV();
        }
        offsetPitch = Mathf::Clamp(offsetPitch, f32store((0.0 - fx(mainCameraFieldOfView)) * 0.5 * fx(Mathf::Deg2Rad)),
                                   f32store(fx(mainCameraFieldOfView) * 0.5 * fx(Mathf::Deg2Rad)));
        offsetHdg = Mathf::Clamp(offsetHdg, f32store((0.0 - fx(mainCameraFieldOfView)) * 0.5 * fx(Mathf::Deg2Rad)),
                                 f32store(fx(mainCameraFieldOfView) * 0.5 * fx(Mathf::Deg2Rad)));
        // GameSettings.TRACKIR_ENABLED && TrackIRisActive(): TrackIR is not ported (FlightCamera.cs:543 reads the TrackIR settings)
        tIRyaw = 0.0f;
        tIRpitch = 0.0f;
        tIRroll = 0.0f;
        if (GameSettings::CAMERA_ORBIT_UP->GetKey()) nextMove.x = f32store(-1.0 * fx(UnscaledDeltaTime()));
        if (GameSettings::CAMERA_ORBIT_DOWN->GetKey()) nextMove.x = f32store(1.0 * fx(UnscaledDeltaTime()));
        if (GameSettings::CAMERA_ORBIT_LEFT->GetKey()) nextMove.y = f32store(1.0 * fx(UnscaledDeltaTime()));
        if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey()) nextMove.y = f32store(-1.0 * fx(UnscaledDeltaTime()));
    }
    FoRlerp = Mathf::Clamp01(f32store(fx(FoRlerp) + fx(UnscaledDeltaTime()) * fx(orientationSharpness)));
    // updateFoR(GetChaseFoR(v), FoRlerp): C# evaluates the arguments left to right, and GetChaseFoR resets FoRlerp on a chase-mode
    // change (FlightCamera.cs:852); C++ leaves the order unspecified (GCC and MSVC read FoRlerp first), so the frame is computed
    // before FoRlerp is read
    switch (mode) {
        case Modes::AUTO: {
            switch (autoMode) {
                case Modes::ORBITAL: { const Quaternionf f = GetCameraFoR(FoRModes::OBT_ABS); updateFoR(f, FoRlerp); } break;
                case Modes::FREE: { const Quaternionf f = GetCameraFoR(FoRModes::SRF_NORTH); updateFoR(f, FoRlerp); } break;
                default: break;
            }
            const Modes autoModeForVessel = GetAutoModeForVessel(av);
            if (autoMode != autoModeForVessel) {
                lastFoR = frameOfReference;
                FoRlerp = 0.0f;
                autoMode = autoModeForVessel;
            }
            break;
        }
        case Modes::FREE:
            { const Quaternionf f = GetCameraFoR(FoRModes::SRF_NORTH); updateFoR(f, FoRlerp); }
            break;
        case Modes::ORBITAL: {
            const double radar = E().radarAltitude ? E().radarAltitude(av) : av->radarAltitude;
            if (radar < 2000.0)
                setMode(static_cast<Modes>((static_cast<int>(mode) + 1) % 4));
            else
                { const Quaternionf f = GetCameraFoR(FoRModes::OBT_ABS); updateFoR(f, FoRlerp); }
            break;
        }
        case Modes::CHASE:
            { const Quaternionf f = GetChaseFoR(av); updateFoR(f, FoRlerp); }
            break;
        case Modes::LOCKED:
            if (IsEVA(av))
                setMode(Modes::FREE);
            else
                { const Quaternionf f = GetCameraFoR(FoRModes::SHP_REL); updateFoR(f, FoRlerp); }
            break;
    }
    if (FoRlerp != 1.0f) SetCamCoordsFromPosition(cam.position());
    camPitch = f32store(fx(camPitch) - fx(nextMove.x));
    camHdg = f32store(fx(camHdg) + fx(nextMove.y));
    distance = f32store(fx(distance) + fx(nextMove.z));
    UpdateCameraTransform();
}

// FlightCamera.cs:732
void FlightCamera::UpdateCameraTransform() {
    Vessel* av = ActiveVesselOf();
    {
        // FlightGlobals.upAxis (:240) = getUpAxis(ActiveVessel.mainBody, ActiveVessel.transform.position), a Vector3d stored to a Vector3
        const CameraBodyFrame b = MainBodyOf(av);
        upAxis = ToFloat((Vector3d(VesselTransformOf(av)->position) - b.position).normalized());
    }
    terrainPitch = minPitch;
    meshPitch = minPitch;
    minHeight = Mathf::Lerp(minHeightAtMinDist, minHeightAtMaxDist, Mathf::InverseLerp(minDistance, maxDistance, distance));
    camPitch = Mathf::Min(maxPitch, camPitch);
    if (FoRMode == FoRModes::SRF_HDG || FoRMode == FoRModes::SRF_NORTH || FoRMode == FoRModes::SRF_VEL) {
        Vector3f hitPoint;
        const Vector3f origin = pivot.position() + upAxis * distance;
        if (E().raycastTerrain && E().raycastTerrain(origin, -upAxis, f32store(fx(distance) * 2.0), hitPoint)) {
            meshPitch = Mathf::Atan2(f32store(fx(AltitudeAtPos(hitPoint)) + fx(minHeight) - fx(AltitudeAtPos(pivot.position()))),
                                     f32store(fx(distance) * fx(Mathf::Cos(camPitch))));
            terrainPitch = Mathf::Max(terrainPitch, meshPitch);
        }
    }
    float num = 0.0f;
    switch (targetMode) {
        case TargetMode::None:
            num = AltitudeAtPos(pivot.TransformPoint(endPos));
            endPos = Vector3f::zero();
            break;
        case TargetMode::Vessel:
            num = AltitudeAtPos(pivot.TransformPoint(endPos), vesselTarget);
            endPos = LocalCoMOf(vesselTarget);
            break;
        case TargetMode::Part:
            num = AltitudeAtPos(pivot.TransformPoint(endPos), PartVesselOf(partTarget));
            endPos = CoMOffsetOf(partTarget);
            break;
        case TargetMode::Transform:
            num = AltitudeAtPos(pivot.TransformPoint(endPos));
            endPos = Vector3f::zero();
            break;
    }
    const float depthToUnlock = E().cameraDepthToUnlock ? E().cameraDepthToUnlock() : PhysicsGlobals::CameraDepthToUnlock();
    if (fx(num) > fx(depthToUnlock)) {
        // (float)Math.Max(camPitch, Math.Max(terrainPitch, Math.Atan2(minHeight - num, distance * Mathf.Cos(camPitch)))): double arguments
        const double a = dotnet::Math::Atan2(fx(minHeight) - fx(num), fx(distance) * fx(Mathf::Cos(camPitch)));
        endPitch = static_cast<float>(dotnet::Math::Max(fx(camPitch), dotnet::Math::Max(fx(terrainPitch), a)));
    } else {
        endPitch = dotnet::Math::Max(camPitch, terrainPitch);  // Math.Max(float, float)
    }
    pivot.SetRotation(frameOfReference * CameraNativeOps::AngleAxis(f32store(fx(camHdg) * fx(57.29578f)), kUp) *
                      CameraNativeOps::AngleAxis(f32store(fx(endPitch) * fx(57.29578f)), kRight));
    if (targetMode != TargetMode::None)
        pivot.localPosition = Vector3f::Lerp(pivot.localPosition, endPos, f32store(fx(pivotTranslateSharpness) * fx(UnscaledDeltaTime())));
    if (!targetIsPivot && target != nullptr) {
        Vector3f angularVelocity;
        if (E().targetRigidbody && E().targetRigidbody(target, angularVelocity)) {
            const Quaternionf pr = pivot.rotation();
            const Vector3f local = (UnityNative::Inverse(pr) * angularVelocity).normalized();
            const Vector3f targetUp = target->rotation * kUp;  // target.transform.up
            const Vector3f euler = Vector3f::ProjectOnPlane(local, targetUp) * angularVelocity.magnitude() * cameraWobbleSensitivity;
            pivot.SetRotation(pivot.rotation() * CameraNativeOps::Euler(euler));
        }
    }
    camFXPos = kBack * distance;
    camFXRot = UnityNative::LookRotation(-cam.localPosition, kUp);
    // the shake (camera_fx.hpp); with no CameraFX or an empty list both values stay
    if (cameras::CameraFX::Instance != nullptr && cameras::CameraFX::Instance->FX.Count() > 0) {
        cameras::CameraFXCollection& stack = cameras::CameraFX::Instance->FX;
        camFXPos = stack.GetLocalPositionFX(camFXPos, f32store(1.0f * fx(GameSettings::CAMERA_FX_EXTERNAL)), cameras::Views::FlightExternal);
        camFXRot = stack.GetLocalRotationFX(camFXRot, f32store(fx(0.06f) * fx(GameSettings::CAMERA_FX_EXTERNAL)), cameras::Views::FlightExternal);
    }
    cam.localPosition = Vector3f::Lerp(cam.localPosition, camFXPos, f32store(fx(sharpness) * fx(UnscaledDeltaTime())));
    cam.SetLocalRotation(camFXRot);
    if (terrainPitch > minPitch && camPitch < terrainPitch) {
        localPitch = Mathf::Max(Mathf::Min(f32store(fx(camPitch) - fx(endPitch)), 0.0f), -0.87964594f);
        if (localPitch <= -0.87964594f)
            camPitch = lastLocalPitch;
        else
            lastLocalPitch = camPitch;
        cam.Rotate(kRight, f32store(fx(localPitch) * fx(57.29578f)), CameraTransform::Space::Self);
    } else {
        camPitch = endPitch;
        localPitch = 0.0f;
        lastLocalPitch = 0.0f;
    }
    cam.Rotate(pivot.up(), f32store(fx(offsetHdg) * fx(57.29578f)), CameraTransform::Space::World);
    cam.Rotate(kRight, f32store(fx(offsetPitch) * fx(57.29578f)), CameraTransform::Space::Self);
}

// FlightCamera.cs:819
Quaternionf FlightCamera::GetCameraFoR(FoRModes m) {
    FoRMode = m;
    return GetFoRFromFlightGlobals(m);
}

// FlightCamera.cs:825
void FlightCamera::updateFoR(const Quaternionf& FoR, float lerpT) {
    tgtFoR = FoR;
    frameOfReference = NativeLerp(lastFoR, tgtFoR, Mathfx::Hermite(0.0f, 1.0f, lerpT));
}

// FlightCamera.cs:831
FlightCamera::Modes FlightCamera::GetAutoModeForVessel(Vessel* v) {
    if (E().landedOrSplashed ? E().landedOrSplashed(v) : v->LandedOrSplashed()) return Modes::FREE;
    const double ecc = E().eccentricity ? E().eccentricity(v) : v->orbit().eccentricity;
    if (ecc < 1.0) {
        const double pea = E().PeA ? E().PeA(v) : v->orbit().PeA();
        if (pea > 0.0) {
            const double atm = E().atmospheresAtPeA ? E().atmospheresAtPeA(v)
                                                    : FlightGlobals::getStaticPressure(pea, v->orbit().referenceBody) * PhysicsGlobals::KpaToAtmospheres();
            if (atm < 0.009999999776482582) return Modes::ORBITAL;
        }
        return Modes::FREE;
    }
    const double alt = E().altitude ? E().altitude(v) : v->altitude;
    if (alt > MainBodyOf(v).radius * 0.5) return Modes::ORBITAL;
    return Modes::FREE;
}

// FlightCamera.cs:852
Quaternionf FlightCamera::GetChaseFoR(Vessel* v) {
    chaseBaseMode = GetAutoModeForVessel(v);
    const Modes modes = chaseBaseMode;
    if (modes != Modes::FREE && modes == Modes::ORBITAL)
        chaseBaseRot = GetCameraFoR(FoRModes::OBT_ABS);
    else
        chaseBaseRot = GetCameraFoR(FoRModes::SRF_NORTH);
    chaseFUp = chaseBaseRot * kUp;
    chaseFwd = chaseBaseRot * kForward;
    Vector3f targetPosition;
    bool hasTarget = false;
    if (E().vesselTargetPosition) {
        hasTarget = E().vesselTargetPosition(targetPosition);
    } else if (FlightGlobals::VesselTarget() != nullptr) {
        hasTarget = true;
        targetPosition = FlightGlobals::VesselTarget()->GetTransform()->position;
    }
    if (hasTarget) {
        chaseOrt = (targetPosition - VesselTransformOf(v)->position).normalized();
        if (chaseMode == ChaseMode::Target_YUp || Mathf::Abs(Vector3f::Dot(chaseOrt, chaseFUp)) < 0.7f) {
            chaseFwd = Vector3f::ProjectOnPlane(chaseOrt, chaseFUp);
            chaseMode = ChaseMode::Target_YUp;
        }
        if (chaseBaseMode == Modes::ORBITAL && (chaseMode == ChaseMode::Target_SrfUp || Mathf::Abs(Vector3f::Dot(chaseOrt, chaseFUp)) > 0.9f)) {
            chaseFUp = chaseFwd;
            chaseFwd = Vector3f::ProjectOnPlane(chaseOrt, chaseFwd);
            chaseMode = ChaseMode::Target_SrfUp;
        }
    } else if ((E().displaySpeed ? E().displaySpeed() : FlightGlobals::GetDisplaySpeed()) > 5.0) {
        const Vector3d vel = E().displayVelocity ? E().displayVelocity() : FlightGlobals::GetDisplayVelocity();
        chaseOrt = ToFloat(vel.normalized());
        if (Mathf::Abs(Vector3f::Dot(chaseOrt, chaseFUp)) < 0.99f) {
            chaseFwd = Vector3f::ProjectOnPlane(ToFloat(vel.normalized()), chaseFUp);
            chaseMode = ChaseMode::Velocity;
        } else {
            chaseMode = ChaseMode::Parked;
        }
    } else {
        chaseMode = ChaseMode::Parked;
    }
    if (chaseModePrev != chaseMode) {
        FoRlerp = 0.0f;
        lastFoR = frameOfReference;
        chaseModePrev = chaseMode;
    }
    return UnityNative::LookRotation(chaseFwd, chaseFUp);
}

// FlightCamera.cs:907
void FlightCamera::TargetActiveVessel() {
    Vessel* av = ActiveVesselOf();
    const bool active = av != nullptr && (E().activeInHierarchy ? E().activeInHierarchy(av) : true);
    if (active)
        SetTargetVessel(av);
    else
        SetTargetTransform(nullptr);
}

// FlightCamera.cs:919
void FlightCamera::OnTargetDestroyed() {
    Vessel* av = ActiveVesselOf();
    if (targetMode == TargetMode::Vessel) {
        if (vesselTarget != av) {
            TargetActiveVessel();
            return;
        }
    } else if (targetMode == TargetMode::Part && partTarget != nullptr && PartVesselOf(partTarget) != nullptr) {
        Vessel* pv = PartVesselOf(partTarget);
        if (partTarget == RootPartOf(pv)) {
            if (pv != av)
                TargetActiveVessel();
            else
                ClearTarget();
        } else {
            SetTargetVessel(pv);
        }
        return;
    }
    ClearTarget();
}

// FlightCamera.cs:961
void FlightCamera::EnableCamera() {
    camerasEnabled = true;
    mainCameraFieldOfView = FieldOfView;  // every camera's fieldOfView = FieldOfView; the AudioListener follows the main camera
}

// FlightCamera.cs:977
void FlightCamera::DisableCamera() { camerasEnabled = false; }

// FlightCamera.cs:987
void FlightCamera::DisableCamera(bool disableAudioListener) {
    if (disableAudioListener) {
        DisableCamera();
        return;
    }
    camerasEnabled = false;  // the AudioListener object moves to the camera's parent (shell presentation)
}

// FlightCamera.cs:1028
void FlightCamera::SetDefaultFoV() { SetFoV(fovDefault); }

// FlightCamera.cs:1033
void FlightCamera::ResumeFoV() { SetFoV(FieldOfView); }

// FlightCamera.cs:1038
void FlightCamera::SetFoV(float fov) {
    mainCameraFieldOfView = fov;  // cameras[i].fieldOfView = fov; ScaledCamera.Instance.SetFoV(fov) is the shell's
    FieldOfView = fov;
}

// FlightCamera.cs:1049
void FlightCamera::ResetFoV() { SetFoV(fovDefault); }

// FlightCamera.cs:1054
void FlightCamera::OnSceneSwitch(const PartTransform* systemRoot) {
    SetTargetTransform(systemRoot);  // AbortExternalControl(); SetTargetTransform(PSystemSetup.Instance.transform)
}

// FlightCamera.cs:1060
void FlightCamera::OnVesselChange(Vessel* vessel, const PartTransform* systemRoot) {
    if (vessel == nullptr)
        pivot.SetParent(systemRoot, true);  // pivot.parent = PSystemSetup.Instance.transform
    else
        pivot.SetParent(VesselTransformOf(vessel), true);  // pivot.parent = vessel.transform
    cam.SetParent(&pivot, true);  // base.transform.parent = pivot (already its parent: no change)
    AdjustDistanceToFit(vessel);
}

// FlightCamera.cs:1076
void FlightCamera::AdjustDistanceToFit(Vessel* vessel) {
    if (vessel == nullptr) return;
    const Vector3f vector = E().craftSize ? E().craftSize(vessel) : ShipConstruction::CalculateCraftSize(vessel->parts, vessel->rootPart);
    // KSPCameraUtil.GetDistanceToFit(objSize, cameraFOV) (KSPCameraUtil.cs, line 29)
    const float fit = f32store(fx(Mathf::Max(vector.x, Mathf::Max(vector.y, vector.z))) * 0.5 *
                               (1.0 / fx(Mathf::Tan(f32store(fx(FieldOfView) * fx(Mathf::Deg2Rad) * 0.5)))));
    const float data = Mathf::Max(f32store(fx(fit) * fx(vesselSwitchBackoffFOVFactor) + fx(vesselSwitchBackoffPadding)), distance);
    SetDistance(data);
    // GameEvents.OnCameraDistanceAdjustedToFitVessel.Fire(vessel, data, vector): no listener in core
}

// FlightCamera.cs:1087
void FlightCamera::MinDistanceBackaway() {
    if (fetch != nullptr) fetch->AdjustDistanceToFit(ActiveVesselOf());
}

// FlightCamera.cs:1105
void FlightCamera::SetCamCoordsFromPosition(const Vector3f& wPos) {
    Vector3f vector = wPos - pivot.position();
    const float magnitude = vector.magnitude();
    vector = vector.normalized();  // vector.Normalize()
    vector = UnityNative::Inverse(frameOfReference) * vector;
    camHdg = f32store(fx(Mathf::Atan2(f32store(0.0 - fx(vector.z)), vector.x)) - fx(1.57079637f));  // - (float)Math.PI / 2f
    camPitch = Mathf::Atan2(vector.y, Mathf::Sqrt(f32store(fx(vector.x) * fx(vector.x) + fx(vector.z) * fx(vector.z))));
    distance = magnitude;
    pivot.SetRotation(getRotation(camPitch, camHdg));
}

// FlightCamera.cs:1133
void FlightCamera::OnNavigatorHandoff() {
    enabled = true;
    pivot.SetRotation(getRotation(camPitch, camHdg));
}

// FlightCamera.cs:1142
Quaternionf FlightCamera::getRotation(float pitch, float hdg) const {
    return tgtFoR * CameraNativeOps::AngleAxis(f32store(fx(hdg) * fx(57.29578f)), kUp) *
           CameraNativeOps::AngleAxis(f32store(fx(pitch) * fx(57.29578f)), kRight);
}

// FlightCamera.cs:1162
void FlightCamera::OnCameraChange(int cameraManagerMode) {
    // "Camera 00".nearClipPlane: IVA (CameraManager.CameraMode.IVA = 3) or the default
    camera00NearClipPlane = cameraManagerMode == 3 ? camera00IVANearClipPlane : camera00DefaultNearClipPlane;
}

// =================================================================================================================================
// CameraMouseLook
// =================================================================================================================================

namespace {
bool MouseLookDoubleClick(int button) { return MouseDoubleClick(button); }
}  // namespace

// CameraMouseLook.cs:10
bool CameraMouseLook::GetMouseLook(bool arbitraryLock) {
    const IInputDevice& input = InputEnvironment::Input();
    if (!GameSettings::CAMERA_MOUSE_TOGGLE->GetKeyDown() && (!GameSettings::CAMERA_DOUBLECLICK_MOUSELOOK || !MouseLookDoubleClick(1)) &&
        !(!mouseLocked && arbitraryLock)) {
        if (mouseLocked) {
            if (input.GetMouseButtonDown(1) || MouseLookDoubleClick(0) || MouseLookDoubleClick(2) || input.GetKeyDown(KeyCode::Escape)) {
                SetMouseLook(false);
                if (input.GetMouseButton(1)) return true;
            }
            return mouseLocked;
        }
        return input.GetMouseButton(1);
    }
    SetMouseLook(!mouseLocked);
    return mouseLocked;
}

// CameraMouseLook.cs:32
void CameraMouseLook::SetMouseLook(bool mLock) {
    if (mLock && !mouseLocked) {
        InputLockManager::SetControlLock(ControlTypes::ACTIONS_ALL | ControlTypes::EDITOR_PAD_PICK_PLACE | ControlTypes::EDITOR_PAD_PICK_COPY |
                                             ControlTypes::EDITOR_GIZMO_TOOLS | ControlTypes::EDITOR_ROOT_REFLOW | ControlTypes::KSC_FACILITIES |
                                             ControlTypes::GUI | ControlTypes::MAP_UI,
                                         "CameraMouseLook");
    }
    if (!mLock && mouseLocked) InputLockManager::RemoveControlLock("CameraMouseLook");
    cursorLocked = mLock;
    cursorVisible = !mLock;
    mouseLocked = mLock;
}

// =================================================================================================================================
// CameraManager (flight)
// =================================================================================================================================

// CameraManager.cs:47
void CameraManager::Start() {
    SetCameraFlight();
    // GameEvents.onVesselWasModified.Add(OnVesselModified): the IVA kerbal check (WP-34)
}

// CameraManager.cs:53
void CameraManager::OnDestroy() {
    if (Instance == this) Instance = nullptr;
}

// CameraManager.cs:62
void CameraManager::Update() {
    const bool paused = FlightCamera::env.pause ? FlightCamera::env.pause() : FlightDriver::Pause();
    if (!InputLockManager::IsUnlocked(ControlTypes::CAMERAMODES) || paused) return;
    if (GameSettings::MODIFIER_KEY->GetKey() && GameSettings::CAMERA_MODE->GetKeyDown()) {
        // currentCameraMode == Flight: KerbalPortraitGallery.ToggleIVAOverlay() (UI, WP-34)
    } else if (GameSettings::CAMERA_MODE->GetKeyDown()) {
        NextCameraMode();
    }
    if (GameSettings::CAMERA_NEXT->GetKeyDown()) NextCamera();
    // MissionSystem.EnforceCameraModeAndLocks(): no mission runs in the flight host
}

// CameraManager.cs:86
void CameraManager::NextCameraMode() {
    switch (currentCameraMode) {
        case CameraMode::Flight:
            // :89 SetCameraIVA() returns false without an IVA kerbal, so SetCameraFlight()
            if (env.canIVA && !env.canIVA()) break;
            if (!env.setCameraIVA || !env.setCameraIVA()) SetCameraFlight();
            break;
        case CameraMode::IVA:
            SetCameraFlight();
            break;
        case CameraMode::Internal:  // :103
            if (env.setCameraIVA) env.setCameraIVA();
            break;
        default:
            break;
    }
}

// CameraManager.cs:124
void CameraManager::NextCamera() {
    if (currentCameraMode == CameraMode::Flight && FlightCamera::fetch != nullptr) FlightCamera::fetch->SetNextMode();
    if (currentCameraMode == CameraMode::IVA && env.nextCameraIVA) env.nextCameraIVA();
}

// CameraManager.cs:141
void CameraManager::SetCameraMode(CameraMode m) {
    switch (m) {
        case CameraMode::Flight: SetCameraFlight(); break;
        case CameraMode::IVA:
        case CameraMode::Internal:
            if (env.setCameraIVA) env.setCameraIVA();
            break;
        default: break;
    }
}

// CameraManager.cs:160
void CameraManager::SetCameraFlight() {
    // MissionSystem.AllowCameraSwitch(Flight): true; ICameras_DeactivateAll() and IVADisable are the interior's
    if (env.leaveInterior) env.leaveInterior();
    Vessel* av = FlightCamera::env.activeVessel ? FlightCamera::env.activeVessel() : FlightGlobals::ActiveVessel;
    if (av != nullptr && !FlightCamera::env.activeVessel) av->RecallReferenceTransform();
    FlightCamera* fc = FlightCamera::fetch;
    if (fc != nullptr) {
        fc->gameObjectActive = true;
        fc->EnableCamera();
        fc->ResumeFoV();
        fc->ActivateUpdate();
    }
    previousCameraMode = currentCameraMode;
    currentCameraMode = CameraMode::Flight;
    if (existingFlightFoV > 0.0f && fc != nullptr) fc->SetFoV(existingFlightFoV);
    GE::OnCameraChange.Fire(static_cast<CameraManager_CameraMode>(static_cast<int>(CameraMode::Flight)));
    if (fc != nullptr) fc->OnCameraChange(static_cast<int>(CameraMode::Flight));  // FlightCamera.OnCameraChange is that event's listener
}

// CameraManager.cs:196
void CameraManager::SetCameraMap() {
    FlightCamera* fc = FlightCamera::fetch;
    if (currentCameraMode == CameraMode::Flight && fc != nullptr) existingFlightFoV = fc->FieldOfView;
    if (env.canUseMap && !env.canUseMap()) {
        if (env.postScreenMessage) env.postScreenMessage(KSPLoc::Localizer::Format("#autoLOC_7003264"), 5.0f);
        return;
    }
    if (env.leaveInterior) env.leaveInterior();
    Vessel* av = FlightCamera::env.activeVessel ? FlightCamera::env.activeVessel() : FlightGlobals::ActiveVessel;
    if (av != nullptr && !FlightCamera::env.activeVessel) av->RecallReferenceTransform();
    // ScaledCamera.Instance.SetFoV(60f): the scaled-space camera is gone in the shell (DESIGN D10)
    if (fc != nullptr) {
        fc->DisableCamera(false);
        fc->gameObjectActive = false;
    }
    previousCameraMode = currentCameraMode;
    currentCameraMode = CameraMode::Map;
    GE::OnCameraChange.Fire(static_cast<CameraManager_CameraMode>(static_cast<int>(CameraMode::Map)));
    if (fc != nullptr) fc->OnCameraChange(static_cast<int>(CameraMode::Map));
}

}  // namespace ksp
