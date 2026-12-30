// WP-34a: the interiors of the flight scene (ksp/interior/interior_system.hpp).
#include "ksp/interior/interior_system.hpp"

#include <algorithm>

#include "ksp/cameras/camera_fx.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/eva/kerbal.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/keycode.hpp"
#include "ksp/interior/internal_modules.hpp"
#include "ksp/math/mathfx.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::interior {

namespace {

bool Paused() { return FlightCamera::env.pause ? FlightCamera::env.pause() : FlightDriver::Pause(); }
Vessel* Active() { return FlightGlobals::ActiveVessel; }

bool Contains(const Vessel* v, const Part* p) {
    return v != nullptr && p != nullptr && std::find(v->parts.begin(), v->parts.end(), p) != v->parts.end();
}

void FireCameraChange(CameraManager::CameraMode mode) {
    events::GameEvents::OnCameraChange.Fire(static_cast<CameraManager_CameraMode>(static_cast<int>(mode)));
    if (FlightCamera::fetch != nullptr) FlightCamera::fetch->OnCameraChange(static_cast<int>(mode));
}

}  // namespace

// ---- InternalCamera ------------------------------------------------------------------------------------------------------------

// InternalCamera.cs:80 (orbitFactor 20)
void InternalCamera::Start() {
    orbitSensitivity = f32store(fx(GameSettings::VAB_CAMERA_ORBIT_SENS) * 20.0f);
    mouseZoomSensitivity = f32store(fx(GameSettings::VAB_CAMERA_ZOOM_SENS) * 10.0f);
    ManualReset(true);
    enabled = false;
}

// InternalCamera.cs:242
void InternalCamera::ManualReset(bool resetFov) {
    currentPitch = 0.0f;
    currentRot = 0.0f;
    if (resetFov) currentZoom = baseZoom;
}

// InternalCamera.cs:252
void InternalCamera::ResetCamera() {
    localRotation = Quaternionf::identity();
    ManualReset(false);
    if (FlightCamera::fetch != nullptr) FlightCamera::fetch->SetFoV(initialZoom);
}

// InternalCamera.cs:230
void InternalCamera::SetFOV(float fieldOfView) {
    initialZoom = fieldOfView;
    currentZoom = baseZoom;
}

// InternalCamera.cs:89 (TrackIR and the SpaceNavigator are not ported: viewPointOffset stays zero)
void InternalCamera::UpdateState() {
    localRotation = UnityNative::Euler(Vector3f(currentPitch, currentRot, 0.0f));
    shakeOffset = Vector3f::zero();
    if (cameras::CameraFX::Instance != nullptr && cameras::CameraFX::Instance->FX.Count() > 0) {
        cameras::CameraFXCollection& stack = cameras::CameraFX::Instance->FX;
        // KSP shakes initialPosition (the eye, the pose's own position here); the wobbles only add, so the offset is shaken from zero
        shakeOffset = stack.GetLocalPositionFX(Vector3f::zero(), f32store(fx(0.01f) * fx(GameSettings::CAMERA_FX_INTERNAL)),
                                               cameras::Views::FlightInternal);
        localRotation = stack.GetLocalRotationFX(localRotation, f32store(fx(0.1f) * fx(GameSettings::CAMERA_FX_INTERNAL)),
                                                 cameras::Views::FlightInternal);
    }
    currentFoV = Mathf::Lerp(currentFoV, f32store(f32store(fx(currentModZoom) * fx(initialZoom)) * fx(currentZoom)),
                             f32store(fx(Time::deltaTime) * 10.0f));
}

// InternalCamera.cs:104
void InternalCamera::Update(float realTime) {
    if (!enabled || Paused()) return;
    const IInputDevice& input = InputEnvironment::Input();
    const float dt = Time::deltaTime;
    if (CameraMouseLook::GetMouseLook(input.GetMouseButtonDown(1))) {
        currentRot = f32store(fx(currentRot) + fx(input.GetAxis("Mouse X")) * fx(orbitSensitivity));
        currentPitch = f32store(fx(currentPitch) - fx(input.GetAxis("Mouse Y")) * fx(orbitSensitivity));
    }
    if (GameSettings::CAMERA_RESET->GetKeyDown()) ManualReset(true);
    const float wheel = GameSettings::AXIS_MOUSEWHEEL->GetAxis();
    const bool overUI = FlightCamera::env.pointerOverUI && FlightCamera::env.pointerOverUI();
    if (wheel != 0.0f && !overUI) currentZoom = f32store(fx(currentZoom) - fx(wheel) * fx(mouseZoomSensitivity));
    // :194 the middle button: a second press within 0.25 s returns to baseZoom, holding it zooms by modZoom
    if (middleClickDouble) {
        if (realTime >= middleClickEnd) {
            middleClickDouble = false;
        } else if (input.GetMouseButtonDown(2)) {
            currentZoom = baseZoom;
            middleClickDouble = false;
        }
    } else if (input.GetMouseButtonDown(2)) {
        middleClickDouble = true;
        middleClickEnd = realTime + 0.25f;
    }
    currentModZoom = input.GetMouseButton(2) ? modZoom : 1.0f;
    if (GameSettings::ZOOM_IN->GetKey()) currentZoom = f32store(fx(currentZoom) - fx(wheel) * fx(mouseZoomSensitivity));
    if (GameSettings::ZOOM_OUT->GetKey()) currentZoom = f32store(fx(currentZoom) + fx(wheel) * fx(mouseZoomSensitivity));
    currentRot = f32store(fx(currentRot) + fx(GameSettings::AXIS_CAMERA_HDG->GetAxis()) * fx(orbitSensitivity));
    currentPitch = f32store(fx(currentPitch) - fx(GameSettings::AXIS_CAMERA_PITCH->GetAxis()) * fx(orbitSensitivity));
    const bool shift = input.GetKey(KeyCode::LeftShift);
    const auto step = [&](float value, double sign) { return f32store(fx(value) + sign * fx(orbitSensitivity) * fx(dt) * 20.0f); };
    if (GameSettings::CAMERA_ORBIT_UP->GetKey() && !shift) currentPitch = step(currentPitch, -1.0);
    if (GameSettings::CAMERA_ORBIT_DOWN->GetKey() && !shift) currentPitch = step(currentPitch, 1.0);
    if (GameSettings::CAMERA_ORBIT_LEFT->GetKey() && !shift) currentRot = step(currentRot, -1.0);
    if (GameSettings::CAMERA_ORBIT_RIGHT->GetKey() && !shift) currentRot = step(currentRot, 1.0);
    currentPitch = Mathf::Clamp(currentPitch, minPitch, maxPitch);
    currentRot = Mathf::Clamp(currentRot, 0.0f - maxRot, maxRot);
    currentZoom = Mathf::Clamp(currentZoom, maxZoom, minZoom);
    UpdateState();
}

// ---- InteriorSystem ------------------------------------------------------------------------------------------------------------

InteriorSystem::InteriorSystem() {
    camera.Start();
    ModuleHooks::cameraSwitch = [this](InternalModel& model, Node& node) {  // InternalCameraSwitch.cs:46
        CameraManager* cm = CameraManager::Instance;
        if (cm == nullptr) return;
        if (cm->currentCameraMode == CameraManager::CameraMode::Internal) {
            if (switchTarget_ != &node)
                SetCameraInternal(model, node);
            else
                SetCameraIVA();
        } else {
            SetCameraInternal(model, node);
        }
    };
    // CrewTransfer despawns and respawns the vessel's IVA around the move
    CrewTransfer::despawnCrew = [this](Vessel& v) { DespawnCrew(v); };
    CrewTransfer::spawnCrew = [this](Vessel& v) {
        if (requested_) SpawnCrew(v);
    };
}

InteriorSystem::~InteriorSystem() {
    ModuleHooks::cameraSwitch = nullptr;
    CrewTransfer::despawnCrew = nullptr;
    CrewTransfer::spawnCrew = nullptr;
}

InternalModel* InteriorSystem::ModelOf(const Part& p) { return static_cast<InternalModel*>(p.internalModel.get()); }

// Part.cs:2225
bool InteriorSystem::SpawnIVA(Part& p) {
    if (p.fields.CrewCapacity <= 0) return false;
    if (!p.internalModel) {  // :7494 CreateInternalModel, :7461 AddInternalPart
        const ConfigNode* config = p.partInfo != nullptr && p.partInfo->internalConfig ? p.partInfo->internalConfig.get() : nullptr;
        if (config != nullptr && config->HasData()) {
            const std::string* name = config->GetValuePtr("name");
            if (name == nullptr) {
                log::Error("Cannot add an InternalPart:ConfigNode contains no InternalPart name");
            } else if (const Definition* space = library.Space(*name)) {
                auto model = std::make_shared<InternalModel>();
                model->library = &library;
                model->part = &p;
                model->Instantiate(*space);
                model->Load(*config);
                p.internalModel = std::move(model);
            } else {
                log::Error("Cannot add an InternalPart: Cannot find internal of name '" + *name + "'");
            }
        }
        if (!p.internalModel) {
            if (p.FindModuleOfClass("KerbalSeat") == nullptr && p.FindModuleOfClass("KerbalEVA") == nullptr)
                log::Warning("[Part]: " + p.gameObjectName + " holds crew but has no interior model defined!");
            return false;
        }
    }
    InternalModel& m = *ModelOf(p);
    m.Initialize(p);
    m.SpawnCrew();
    m.SetVisible(false);
    return true;
}

// Vessel.cs:2121
void InteriorSystem::SpawnCrew(Vessel& v) {
    for (Part* p : v.parts) SpawnIVA(*p);
    if (&v == Active()) {
        spawnedVessel_ = &v;
        spawnedParts_ = v.parts.size();
        if (InInterior()) SetActiveInternalSpace(activePart_);
    }
}

// Vessel.cs:2112 (Part.DespawnIVA :2251 destroys the interior)
void InteriorSystem::DespawnCrew(Vessel& v) {
    for (Part* p : v.parts) {
        if (p->internalModel) switchTarget_ = nullptr;
        p->internalModel.reset();
    }
    if (spawnedVessel_ == &v) spawnedVessel_ = nullptr;
}

void InteriorSystem::Request() {
    requested_ = true;
    if (Vessel* v = Active()) SpawnCrew(*v);
}

void InteriorSystem::Close() {
    CameraManager* cm = CameraManager::Instance;
    if (cm != nullptr && InInterior()) cm->SetCameraFlight();
    requested_ = false;
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr) DespawnCrew(*v);
    activeKerbal_.reset();
    activeKerbalIndex_ = -1;
    spawnedVessel_ = nullptr;
}

bool InteriorSystem::InInterior() const {
    const CameraManager* cm = CameraManager::Instance;
    return cm != nullptr && (cm->currentCameraMode == CameraManager::CameraMode::IVA ||
                             cm->currentCameraMode == CameraManager::CameraMode::Internal);
}

Part* InteriorSystem::activePart() const { return InInterior() && Contains(Active(), activePart_) ? activePart_ : nullptr; }

InternalSeat* InteriorSystem::SeatOf(const ProtoCrewMember& kerbal, Part** part) const {
    Vessel* v = Active();
    if (v == nullptr) return nullptr;
    for (Part* p : v->parts) {
        InternalModel* m = ModelOf(*p);
        if (m == nullptr) continue;
        for (InternalSeat* s : m->seats)
            if (s->spawned && s->crew.get() == &kerbal) {
                if (part != nullptr) *part = p;
                return s;
            }
    }
    return nullptr;
}

// Vessel.cs:4217
void InteriorSystem::SetActiveInternalSpace(Part* visiblePart) {
    Vessel* v = Active();
    if (v == nullptr) return;
    for (Part* p : v->parts)
        if (InternalModel* m = ModelOf(*p)) m->SetVisible(p == visiblePart);
}

// CameraManager.cs:235
bool InteriorSystem::SetCameraIVA() {
    Vessel* v = Active();
    if (v == nullptr || CameraManager::Instance == nullptr) return false;
    if (!requested_) Request();
    if (activeKerbal_ && SeatOf(*activeKerbal_, nullptr) != nullptr) return SetCameraIVA(activeKerbal_, false);
    for (const auto& c : v->GetVesselCrew())
        if (c && SeatOf(*c, nullptr) != nullptr) return SetCameraIVA(c, true);
    return false;
}

// CameraManager.cs:272
bool InteriorSystem::SetCameraIVA(const std::shared_ptr<ProtoCrewMember>& kerbal, bool resetCamera) {
    CameraManager* cm = CameraManager::Instance;
    Vessel* v = Active();
    if (cm == nullptr || v == nullptr || !kerbal) return false;
    Part* part = nullptr;
    InternalSeat* seat = SeatOf(*kerbal, &part);
    if (seat == nullptr) return false;
    FlightCamera* fc = FlightCamera::fetch;
    if (cm->currentCameraMode == CameraManager::CameraMode::Flight && fc != nullptr) cm->existingFlightFoV = fc->FieldOfView;
    if (activeKerbal_ == kerbal && cm->currentCameraMode == CameraManager::CameraMode::IVA) {
        cm->SetCameraFlight();
        return true;
    }
    camera.enabled = false;  // ICameras_DeactivateAll
    if (activeKerbal_ && activeKerbal_ != kerbal) camera.ResetCamera();  // ICameras_ResetAll
    if (fc != nullptr) {
        fc->EnableCamera();
        fc->DeactivateUpdate();
        fc->gameObjectActive = true;
    }
    if (!GameSettings::IVA_RETAIN_CONTROL_POINT) v->SetReferenceTransform(part, false);
    // CameraManager.SetCameraIVA (CameraManager.cs:272): SetTransform(kerbal.eyeTransform, resetCamera), ResetCamera
    camera.localRotation = Quaternionf::identity();
    if (resetCamera) camera.ResetCamera();
    camera.enabled = true;
    switchTarget_ = nullptr;
    activeKerbal_ = kerbal;
    const auto& crew = v->GetVesselCrew();
    const auto it = std::find(crew.begin(), crew.end(), kerbal);
    activeKerbalIndex_ = it == crew.end() ? -1 : static_cast<int>(it - crew.begin());
    activePart_ = part;
    SetActiveInternalSpace(part);
    if (cm->currentCameraMode != CameraManager::CameraMode::IVA) {
        cm->previousCameraMode = cm->currentCameraMode;
        cm->currentCameraMode = CameraManager::CameraMode::IVA;
        FireCameraChange(CameraManager::CameraMode::IVA);
    }
    ApplyCamera();
    return true;
}

// CameraManager.cs:335 (GetNextIVA :349 is evaluated again for the event, as in the C#)
void InteriorSystem::NextCameraIVA() {
    Vessel* v = Active();
    if (v == nullptr) return;
    const std::vector<std::shared_ptr<ProtoCrewMember>> crew = v->GetVesselCrew();
    if (crew.empty()) return;
    const auto next = [&] {
        const int count = static_cast<int>(crew.size());
        const int num = activeKerbalIndex_;
        int i = num + 1;
        for (int guard = 0; i != num && guard <= count; ++i, ++guard) {
            if (i >= count) i = 0;
            if (SeatOf(*crew[static_cast<size_t>(i)], nullptr) != nullptr) break;
        }
        return std::clamp(i, 0, count - 1);
    };
    if (!activeKerbal_ || activeKerbalIndex_ == -1) SetCameraIVA(crew.front(), true);
    SetCameraIVA(crew[static_cast<size_t>(next())], true);
}

// CameraManager.cs:367
void InteriorSystem::SetCameraInternal(InternalModel& model, Node& target) {
    CameraManager* cm = CameraManager::Instance;
    if (cm == nullptr) return;
    FlightCamera* fc = FlightCamera::fetch;
    if (cm->currentCameraMode == CameraManager::CameraMode::Flight && fc != nullptr) cm->existingFlightFoV = fc->FieldOfView;
    camera.ResetCamera();  // ICameras_ResetAll
    if (fc != nullptr) {
        fc->EnableCamera();
        fc->DeactivateUpdate();
    }
    switchTarget_ = &target;
    camera.ResetCamera();  // SetTransform(target, resetCamera: true)
    camera.enabled = true;
    activePart_ = model.part;
    SetActiveInternalSpace(model.part);
    if (cm->currentCameraMode != CameraManager::CameraMode::Internal) cm->previousCameraMode = cm->currentCameraMode;
    cm->currentCameraMode = CameraManager::CameraMode::Internal;
    FireCameraChange(CameraManager::CameraMode::Internal);
    ApplyCamera();
}

void InteriorSystem::LeaveInterior() {
    camera.enabled = false;  // InternalCamera.DisableCamera
    switchTarget_ = nullptr;
    SetActiveInternalSpace(nullptr);
}

// InternalCamera.UpdateState (InternalCamera.cs:89): parent chain, then InternalSpace
bool InteriorSystem::CameraPose(Pose& out) const {
    if (!camera.enabled || !Contains(Active(), activePart_)) return false;
    Vector3f position;
    Quaternionf rotation;
    if (switchTarget_ != nullptr) {
        position = switchTarget_->PointToRoot(Vector3f());
        rotation = switchTarget_->RotationToRoot();
    } else {
        if (!activeKerbal_) return false;
        InternalSeat* seat = SeatOf(*activeKerbal_, nullptr);
        if (seat == nullptr) return false;
        // CameraManager.cs:303: eyeTransform.localPosition = eyeInitialPos + kerbalEyeOffset (scaled for female kerbals)
        Vector3f offset = seat->kerbalEyeOffset;
        Vector3f eye = eyeInitialPos;
        if (activeKerbal_->gender() == ProtoCrewMember::Gender::Female) {
            eye = eyeInitialPosFemale.value_or(eyeInitialPos);
            offset *= GameSettings::FEMALE_EYE_OFFSET_SCALE;
            offset.x = f32store(fx(offset.x) + fx(GameSettings::FEMALE_EYE_OFFSET_X));
            offset.y = f32store(fx(offset.y) + fx(GameSettings::FEMALE_EYE_OFFSET_Y));
            offset.z = f32store(fx(offset.z) + fx(GameSettings::FEMALE_EYE_OFFSET_Z));
        }
        // InternalSeat.cs:58: the kerbal sits under seatTransform at kerbalOffset, scaled by kerbalScale, not rotated
        const Vector3f inSeat = seat->kerbalOffset + Vector3f::Scale(seat->kerbalScale, eye + offset);
        const Node* t = seat->seatTransform;
        const InternalModel& m = seat->model();
        position = t != nullptr ? t->PointToRoot(inSeat) : m.root.PointToRoot(inSeat);
        rotation = t != nullptr ? t->RotationToRoot() : m.root.rotation;
    }
    out.position = position + rotation * camera.shakeOffset;
    out.rotation = rotation * camera.localRotation;
    return true;
}

// InternalCamera.Update (InternalCamera.cs:104)
void InteriorSystem::ApplyCamera() {
    FlightCamera* fc = FlightCamera::fetch;
    Vessel* v = Active();
    Pose p;
    if (fc == nullptr || v == nullptr || !CameraPose(p)) return;
    const PartTransform& t = v->vesselTransform;
    fc->GetCameraTransform().SetPosition(t.rotation * p.position + t.position);
    fc->GetCameraTransform().SetRotation(t.rotation * p.rotation);
    fc->SetFoV(camera.currentFoV);
}

void InteriorSystem::Update(float realTime) {
    if (!requested_) return;
    Vessel* v = Active();
    if (v == nullptr) return;
    if (v != spawnedVessel_ || v->parts.size() != spawnedParts_) {  // a vessel switch, staging, docking
        for (Part* p : v->parts)
            if (!p->internalModel) SpawnIVA(*p);
        spawnedVessel_ = v;
        spawnedParts_ = v->parts.size();
    }
    CameraManager* cm = CameraManager::Instance;
    if (InInterior() && cm != nullptr) {
        // CameraManager.cs:413 OnVesselModified, and the kerbal object the camera hangs on being destroyed
        Part* seatPart = nullptr;
        const bool kerbalGone = cm->currentCameraMode == CameraManager::CameraMode::IVA &&
                                (!activeKerbal_ || SeatOf(*activeKerbal_, &seatPart) == nullptr);
        if (!Contains(v, activePart_) || kerbalGone) cm->SetCameraFlight();
    }
    const bool internalMode = InInterior();
    for (Part* p : v->parts)
        if (InternalModel* m = ModelOf(*p)) m->OnUpdate(internalMode);
    if (internalMode) {
        for (Part* p : v->parts)
            if (InternalModel* m = ModelOf(*p))
                for (const auto& b : m->buttons) b->Tick(realTime);
        camera.Update(realTime);
        ApplyCamera();
    }
}

}  // namespace ksp::interior
