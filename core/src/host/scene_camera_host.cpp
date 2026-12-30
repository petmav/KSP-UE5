// WP-47b: the editor and space center cameras of the game host.
#include "ksp/host/scene_camera_host.hpp"

#include <cmath>
#include <cstring>
#include <stdexcept>

#include "ksp/cameras/camera_prefabs.hpp"
#include "ksp/cameras/editor_camera.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/cameras/space_center_camera.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/host/editor_host.hpp"
#include "ksp/math/quaterniond.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/terrain/pqs.hpp"

namespace ksp::host {

using cameras::EditorCameraBoundsPrefab;

namespace {

// the KSC city's pose on Kerbin (PQSCity.Orientate, WP-42)
struct KscPose {
    Vector3d position;
    QuaternionD rotation;
};

KscPose KscOn(CelestialBody& kerbin) {
    for (const PQSCityPrefab& p : StockPQSCities()) {
        if (std::string(p.bodyName) != "Kerbin" || std::string(p.name) != "KSC") continue;
        PQS sphere;
        sphere.radius = kerbin.Radius;
        PQSCity city(p, &kerbin, &sphere);
        city.Orientate();
        return {Vector3d(city.localPosition), QuaternionD(city.localRotation)};
    }
    throw std::runtime_error("no stock Kerbin/KSC PQSCity");
}

// the hall the editor shows: the scene of the facility's level (UpgradeableInteriorScene.cs)
const EditorCameraBoundsPrefab& HallBounds(EditorFacility facility) {
    const bool sph = facility == EditorFacility::SPH;
    const float level = ScenarioUpgradeableFacilities::GetFacilityLevel(sph ? SpaceCenterFacility::SpaceplaneHangar
                                                                             : SpaceCenterFacility::VehicleAssemblyBuilding);
    static const EditorCameraBoundsPrefab halls[2][3] = {
        {cameras::kEditorBoundsVAB0, cameras::kEditorBoundsVAB1, cameras::kEditorBoundsVAB2},
        {cameras::kEditorBoundsSPH0, cameras::kEditorBoundsSPH1, cameras::kEditorBoundsSPH2}};
    const int index = level < 0.25f ? 0 : level < 0.75f ? 1 : 2;  // normalised level of three
    return halls[sph ? 1 : 0][index];
}

}  // namespace

struct SceneCameraHost::Impl {
    EditorHost* editor = nullptr;
    EditorFacility facility = EditorFacility::None;
    std::unique_ptr<cameras::EditorCameraController> editorCamera;
    std::unique_ptr<cameras::SpaceCenterCamera2> ksc;
    CelestialBody* kerbin = nullptr;
    KscPose pose{};

    // SpaceCenterCameraPosition's frame on the body: a point of it, its scale applied
    Vector3d BodyFixed(const Vector3f& local) const {
        using P = cameras::SpaceCenterCameraPositionPrefab;
        const QuaternionD own(Quaternionf(P::localRotation[0], P::localRotation[1], P::localRotation[2], P::localRotation[3]));
        const Vector3d at(Vector3f(P::localPosition[0], P::localPosition[1], P::localPosition[2]));
        return pose.position + pose.rotation * (at + own * (Vector3d(local) * static_cast<double>(P::localScale)));
    }

    void StartEditorCamera() {
        facility = EditorDriver::editorFacility;
        editorCamera.reset();
        if (facility == EditorFacility::SPH)
            editorCamera = std::make_unique<cameras::SPHCamera>();
        else
            editorCamera = std::make_unique<cameras::VABCamera>();
        cameras::EditorCameraEnvironment& env = editorCamera->env;
        env.partCount = [this] {
            ShipConstruct* ship = editor->Ship();
            return ship != nullptr ? static_cast<int>(ship->Parts().size()) : 0;
        };
        env.craftCenter = [this] { return ShipConstruction::FindCraftCenter(*editor->Ship(), true); };
        env.craftSize = [this] { return ShipConstruction::CalculateCraftSize(*editor->Ship()); };
        env.scenarioNonResumable = [] {
            const Game* g = HighLogic::CurrentGame();
            return g != nullptr && g->Mode == Game::Modes::SCENARIO_NON_RESUMABLE;
        };
        env.pointerOverUI = [this] { return editor->PointerOverUI(); };
        ApplyBounds();
        editorCamera->Start();
    }

    void ApplyBounds() {
        const EditorCameraBoundsPrefab& b = HallBounds(facility);
        editor->SetCameraBounds(b.cameraStartDistance, b.cameraMaxDistance, b.cameraMinDistance,
                                Vector3f(b.offsetCenter[0], b.offsetCenter[1], b.offsetCenter[2]),
                                Vector3f(b.offsetExtent[0], b.offsetExtent[1], b.offsetExtent[2]));
    }
};

SceneCameraHost::SceneCameraHost() : impl_(std::make_unique<Impl>()) {}
SceneCameraHost::~SceneCameraHost() { Stop(); }

void SceneCameraHost::StartEditor(EditorHost& editor) {
    Stop();
    impl_->editor = &editor;
    impl_->StartEditorCamera();
}

void SceneCameraHost::StartSpaceCenter(CelestialBody& kerbin, const bool& uiHover) {
    Stop();
    Impl& s = *impl_;
    s.kerbin = &kerbin;
    s.pose = KscOn(kerbin);
    s.ksc = std::make_unique<cameras::SpaceCenterCamera2>();
    cameras::SpaceCenterCameraEnvironment& env = s.ksc->env;
    env.pointerOverUI = [&uiHover] { return uiHover; };
    s.ksc->env.surfaceHeight = [&s](const Vector3f& local) {
        PQS* pqs = s.kerbin->pqsController;
        return pqs != nullptr ? pqs->GetSurfaceHeight(s.BodyFixed(local)) - s.kerbin->Radius : 0.0;
    };
    s.ksc->Start();
}

void SceneCameraHost::Stop() {
    Impl& s = *impl_;
    if (s.editorCamera || s.ksc) CameraMouseLook::SetMouseLook(false);  // CameraMouseLook.OnLevelLoaded
    s.editorCamera.reset();
    s.ksc.reset();
    s.editor = nullptr;
    s.kerbin = nullptr;
}

bool SceneCameraHost::Active() const { return impl_->editorCamera != nullptr || impl_->ksc != nullptr; }

void SceneCameraHost::Update() {
    Impl& s = *impl_;
    if (s.ksc) s.ksc->Update();
    if (!s.editorCamera) return;
    if (s.facility != EditorDriver::editorFacility) s.StartEditorCamera();  // EditorDriver.SwitchEditor enables the other camera
    s.ApplyBounds();
    s.editorCamera->Frame();
    const Vector3f p = s.editorCamera->position();
    const Quaternionf r = s.editorCamera->rotation();
    const double position[3] = {p.x, p.y, p.z};
    const float rotation[4] = {r.x, r.y, r.z, r.w};
    s.editor->SetCamera(position, rotation, s.editorCamera->env.fieldOfView, 0.0f);
}

void SceneCameraHost::Info(kspcore_scene_camera_info& o) const {
    std::memset(&o, 0, sizeof o);
    o.struct_size = sizeof o;
    const Impl& s = *impl_;
    Quaternionf r = Quaternionf::identity();
    o.mouse_look_locked = CameraMouseLook::MouseLocked() ? 1 : 0;
    o.body_rotation[3] = 1.0f;
    if (s.editorCamera) {
        const cameras::EditorCameraController& c = *s.editorCamera;
        o.kind = s.facility == EditorFacility::SPH ? KSPCORE_SCENE_CAMERA_SPH : KSPCORE_SCENE_CAMERA_VAB;
        const Vector3f p = c.position();
        o.position[0] = p.x, o.position[1] = p.y, o.position[2] = p.z;
        r = c.rotation();
        o.field_of_view = c.env.fieldOfView;
        o.pitch_degrees = c.getPitch();
        o.heading_degrees = c.getYaw();
        o.distance = c.Distance();
    } else if (s.ksc) {
        o.kind = KSPCORE_SCENE_CAMERA_SPACE_CENTER;
        // the flight camera in the parent frame, composed with SpaceCenterCameraPosition and the body
        const Vector3d p = s.kerbin->rotation * s.BodyFixed(s.ksc->position());
        o.position[0] = p.x, o.position[1] = p.y, o.position[2] = p.z;
        const Quaternionf local = s.ksc->rotation();
        using P = cameras::SpaceCenterCameraPositionPrefab;
        const QuaternionD own(Quaternionf(P::localRotation[0], P::localRotation[1], P::localRotation[2], P::localRotation[3]));
        const QuaternionD world = s.kerbin->rotation * s.pose.rotation * own * QuaternionD(local);
        r = Quaternionf(static_cast<float>(world.x), static_cast<float>(world.y), static_cast<float>(world.z), static_cast<float>(world.w));
        const QuaternionD& k = s.kerbin->rotation;
        o.body_rotation[0] = static_cast<float>(k.x), o.body_rotation[1] = static_cast<float>(k.y);
        o.body_rotation[2] = static_cast<float>(k.z), o.body_rotation[3] = static_cast<float>(k.w);
        o.field_of_view = 60.0f;  // FlightCamera.fovDefault (the flight camera is the space center's camera)
        o.near_clip = 0.21f;      // FlightCamera.camera00DefaultNearClipPlane of the scene file
        o.pitch_degrees = s.ksc->getPitch();
        o.heading_degrees = s.ksc->getYaw();
        o.distance = s.ksc->GetZoom();
    } else {
        return;
    }
    o.valid = 1;
    o.rotation[0] = r.x, o.rotation[1] = r.y, o.rotation[2] = r.z, o.rotation[3] = r.w;
}

}  // namespace ksp::host
