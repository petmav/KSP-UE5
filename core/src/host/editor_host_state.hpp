// WP-41a: what editor_host.cpp (scene, frame, picking) and editor_host_ui.cpp (view, commands, files, crew, report, launch) share. Not installed.
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "part_transforms.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/editor/editor_colliders.hpp"
#include "ksp/editor/editor_geometry.hpp"
#include "ksp/editor/editor_logic.hpp"
#include "ksp/editor/editor_types.hpp"
#include "ksp/editor/preflight_tests.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/career/game_variables.hpp"
#include "ksp/host/editor_host.hpp"
#include "ksp/host/editor_pick.hpp"
#include "ksp/host/game_host.hpp"
#include "ksp/host/part_model_host.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/kerbals/crew_manifest.hpp"
#include "ksp/physics/mu_part_colliders.hpp"
#include "ksp/space_center/psystem_setup.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/unity/color.hpp"
#include "ksp/vessel/delta_v.hpp"

namespace ksp::host {

// UnityEngine.Input with the keyboard taken by a text field of the shell (KSPCORE_CMD_EDITOR_TEXT_FOCUS): in KSP a focused TMP_InputField sets a control lock
// for the same purpose (EditorLogic.cs:4061 onShipNameFieldSelected -> Lock(..., "EditorLogic_textInput"))
class EditorInputDevice final : public IInputDevice {
public:
    const IInputDevice* inner = nullptr;
    bool textFocus = false;
    bool GetKey(KeyCode k) const override { return !textFocus && inner->GetKey(k); }
    bool GetKeyDown(KeyCode k) const override { return !textFocus && inner->GetKeyDown(k); }
    bool GetKeyUp(KeyCode k) const override { return !textFocus && inner->GetKeyUp(k); }
    float GetAxis(const std::string& n) const override { return inner->GetAxis(n); }
    bool GetMouseButton(int b) const override { return inner->GetMouseButton(b); }
    bool GetMouseButtonDown(int b) const override { return inner->GetMouseButtonDown(b); }
    bool GetMouseButtonUp(int b) const override { return inner->GetMouseButtonUp(b); }
    Vector3f mousePosition() const override { return inner->mousePosition(); }
    std::u16string inputString() const override { return textFocus ? std::u16string() : inner->inputString(); }
    std::vector<std::string> GetJoystickNames() const override { return inner->GetJoystickNames(); }
};

struct EditorHost::State final : IEditorScene {
    struct Staging final : EditorLogicStagingHost {
        State* s;
        explicit Staging(State* st) : EditorLogicStagingHost(st->editor), s(st) {}
        int FrameCount() const override;
        void PlayOneShot(const char* cue) override;
    };
    // the camera of kspcore_editor_set_camera
    struct Camera {
        double position[3] = {0.0, 15.0, -12.0};   // host choice until the shell gives a pose: looking along +z at the VAB's spawn height
        Quaternionf rotation = Quaternionf::identity();
        double fov = 60.0, nearClip = 0.0;
    } camera;
    struct Handle {
        int axis = 0;
        Vector3f local{};      // the handle's axis in the gizmo's space
        Vector3f direction{};  // world
        Vector3f position{};
        float radius = 0.0f;
        bool visible = true, hovered = false, dragged = false;
    };
    struct Paint {             // what EditorLogic.highlightSelected left on a part
        Color color{};
        bool lit = false;
        float opacity = 1.0f;
    };

    EditorServices svc;
    EditorSceneValues& values;
    explicit State(EditorServices services, EditorSceneValues& v) : svc(std::move(services)), values(v) {}

    // ---- the scene's objects (declaration order = construction order)
    std::unique_ptr<GameVariables> gameVariables;                  // only when the process has none
    std::unique_ptr<physics::MuPartColliders> muColliders;
    std::unique_ptr<EditorModelColliders> modelColliders;
    std::unique_ptr<PartTransforms> transforms;  // WP-FIX-20: what the parts' modules find in their models
    std::unique_ptr<PSystemSetup> setup;
    std::unique_ptr<PartModelHost> models;
    std::unique_ptr<EditorPick> pick;
    EditorDriver driver;
    EditorBounds bounds;
    EditorLogic editor;
    Staging staging{this};
    std::unique_ptr<StageManager> stageManager;
    std::unique_ptr<VesselDeltaV> deltaV;
    ShipConstruct* deltaVShip = nullptr;
    EditorInputDevice input;
    bool composed = false, started = false;
    uint64_t serial = 0;                       // frames of the scene

    std::vector<Part*> alive;                  // the parts of this frame that are not destroyed
    std::set<const Part*> gone;                // destroyed parts already forgotten
    std::map<const Part*, Paint> paint;
    std::vector<Handle> handles;
    int dragHandle = -1;
    Vector3f handlePos0{}, handleAxis0{}, mouse0{}, planeNormal{}, v0{};
    float pixel2World = 0.0f, dAngle = 0.0f;

    // ---- crew, report, launch
    int reportDelay = -1;                      // frames until EngineersReport.runDesignConcernTests
    std::vector<std::unique_ptr<PreFlightTests::IDesignConcern>> concerns;
    std::vector<PreFlightTests::IDesignConcern*> failedConcerns;
    std::unique_ptr<PreFlightCheck> check;
    enum class LaunchStep { None, Proceed, Abort } launchStep = LaunchStep::None;
    int launchDelay = 0;
    std::string savedCraftPath, savedPath, launchSiteName;

    // ---- what the last calls handed out
    std::deque<std::string> viewText, listText;
    std::vector<kspcore_editor_part> viewParts;
    std::vector<kspcore_editor_node> viewNodes;
    std::vector<kspcore_editor_gizmo_handle> viewHandles;
    std::vector<kspcore_editor_launch_site> viewSites;
    kspcore_editor_view view{};
    std::vector<kspcore_editor_seat> seats;
    std::vector<kspcore_editor_kerbal> kerbals;
    std::vector<kspcore_editor_concern> concernView;
    std::deque<std::vector<uint32_t>> concernParts;
    std::string checkText[5];

    // ---- editor_vehicle_host.cpp (WP-40d)
    struct Vehicle;
    std::shared_ptr<Vehicle> vehicle;
    Vehicle& Vehicles();
    Part* PartById(uint32_t id);

    // ---- editor_host.cpp
    void Compose();
    void Start();
    void ApplySceneValues();
    void Teardown();
    void FixedUpdate();
    void Update();
    void LateUpdate();
    void RefreshAlive();
    void StartNewParts();
    void StartPart(Part& p);
    void UpdatePartMass(Part& p);
    void PlaceThrustTransforms();
    void PlaceRendererBounds();
    void OnAboutToSaveShip(ShipConstruct* ship);
    int LayerOf(Part& p) const;
    bool InShip(const Part* p) const;
    bool Held(const Part* p) const;            // below the selected part or one of its symmetry copies while st_place runs
    void SyncDeltaV();
    // events of the delta-v model and the report
    void OnShipModified(ShipConstruct*);
    void OnCrewModified(VesselCrewManifest*);
    void OnStagingChanged();
    void OnStageCount(int);
    void OnPartDirty(Part*);
    void OnFuelLookup(events::GameEvents::HostedFromToAction<bool, Part*>);
    void OnFlowState(events::GameEvents::HostedFromToAction<PartResource*, bool>);
    void OnEngineDirty(ModuleEngines*);
    void OnEngineIncluded(ModuleEngines*);
    void OnMultiMode(MultiModeEngine*);
    void OnShowPartList();
    void OnEditorStarted();
    void Listen(bool on);
    // the camera's rays (Camera.ScreenPointToRay / WorldToScreenPoint)
    Vector3f CameraForward() const { return camera.rotation * Vector3f(0.0f, 0.0f, 1.0f); }
    double CameraDistance(const Vector3f& p) const;
    void ScreenRay(const Vector3f& screen, double o[3], double d[3]) const;
    // IEditorScene
    Vector3f CameraPosition() override;
    EditorRay ScreenPointToRay(const Vector3f& screenPoint) override;
    Vector3f WorldToScreenPoint(const Vector3f& worldPoint) override;
    std::optional<EditorSurfaceHit> Raycast(const EditorRay& ray, float maxDistance, int layerMask) override;
    bool NodeIconUnderCursor(Part& part, AttachNode& node, const Vector3f& worldPointOfSelectedNode) override;
    float FindPartSurface(Part& p, const Vector3f& origin, const Vector3f& direction, const Vector3f& fromParent, const EditorSurfaceHit& hit, Vector3f& srfNormal) override;
    bool PointerOverUI() override { return svc.uiHover != nullptr && *svc.uiHover; }
    void PlayOneShot(EditorClip clip) override;
    Part* HoveredPart();
    // the gizmos
    void PlaceHandles();
    int HandleUnderMouse(bool offset);
    void UpdateGizmos();
    void EndDrag();
    static float NodeScale(const AttachNode& n);

    // ---- editor_host_ui.cpp
    void OnCrewStep(EditorCrewStep step);
    void ResetCrew(bool autoHire);
    void RefreshCrew();
    bool PartAttached(uint32_t craftId) const;
    bool PartExists(uint32_t craftId) const;
    void BuildConcerns();
    void TickReport();
    void RunReport();
    void TickLaunch();
    void PrepareLimits();
    PreFlightTests::PreFlightEnvironment& PreparePreFlight();
    bool SaveWouldOverwrite() const;
    void Notify(const std::string& text, float duration);
    std::shared_ptr<VesselCrewManifest>& Manifest() { return *svc.manifest; }
    void SetManifest(std::shared_ptr<VesselCrewManifest> m);
    void BuildView();
    const char* Keep(std::deque<std::string>& pool, std::string text) { return pool.emplace_back(std::move(text)).c_str(); }
};

}  // namespace ksp::host
