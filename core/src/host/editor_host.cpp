// WP-41a: the editor scene of the game host: composition, the frame, the camera's rays, the gizmo handles (include/ksp/host/editor_host.hpp).
// C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/. The view, the commands and the calls of kspcore_editor.h are in editor_host_ui.cpp.
#include "editor_host_state.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

#include "host_internal.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/aero/lifting_surface.hpp"
#include "ksp/career/career.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/science/science.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/editor/editor_reroot.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/input/mouse.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/parts/mu_model.hpp"
#include "ksp/physics/part_forces.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scenery_colliders.hpp"
#include "ksp/ui/hud_host.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using events::GameEvents;

namespace {

constexpr int kDefaultEquivalent = 8519681;                       // LayerUtil.DefaultEquivalent
constexpr int kHoverMask = 8519681 | 0x4000000 | 2;               // Part.layerMask (Part.cs:1147) | layer 1, on which EditorLogic keeps the held part
constexpr int kDeltaVOwner = 4101;                                // the VesselDeltaV MonoBehaviour as a coroutine owner

std::shared_ptr<const mu::Model> LoadColliderModel(const std::string& path) {
    const std::string file = ProcessModelFile(path);
    if (file.empty()) return nullptr;
    try {
        return std::make_shared<const mu::Model>(mu::ReadModelFile(file));
    } catch (const std::exception&) {
        return nullptr;
    }
}

const char* CueOf(EditorClip c) {  // the AudioClip fields of EditorLogic.cs:60-84
    switch (c) {
        case EditorClip::PartGrab: return "partGrabClip";
        case EditorClip::PartRelease: return "partReleaseClip";
        case EditorClip::Attach: return "attachClip";
        case EditorClip::CannotPlace: return "cannotPlaceClip";
        case EditorClip::TweakGrab: return "tweakGrabClip";
        case EditorClip::TweakRelease: return "tweakReleaseClip";
        case EditorClip::DeletePart: return "deletePartClip";
        case EditorClip::ReRoot: return "reRootClip";
    }
    return "";
}

Vector3f Forward(const double v[3]) { return Vector3f(static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])); }

// q * v in double (the camera's pose comes in double / float from the shell; the rays are cast in double)
void Rotate(const Quaternionf& q, const double v[3], double out[3]) {
    const double x = q.x, y = q.y, z = q.z, w = q.w;
    const double tx = 2.0 * (y * v[2] - z * v[1]), ty = 2.0 * (z * v[0] - x * v[2]), tz = 2.0 * (x * v[1] - y * v[0]);
    out[0] = v[0] + w * tx + (y * tz - z * ty);
    out[1] = v[1] + w * ty + (z * tx - x * tz);
    out[2] = v[2] + w * tz + (x * ty - y * tx);
}

// float % float (exact in IEEE arithmetic)
float CsRem(float x, float y) { return static_cast<float>(std::fmod(static_cast<double>(x), static_cast<double>(y))); }  // std-math-ok

}  // namespace

// ---- scene values -----------------------------------------------------------------------------------------------------------------------

void EditorSceneValues::Apply(const kspcore_editor_scene_values& v) {
    if ((v.mask & KSPCORE_EDITOR_SCENE_BOUNDS) != 0u) {
        boundsSet = true;
        for (int i = 0; i < 3; ++i) boundsCenter[i] = v.bounds_center[i], boundsSize[i] = v.bounds_size[i];
    }
    if ((v.mask & KSPCORE_EDITOR_SCENE_SPAWN) != 0u) {
        spawnSet = true;
        for (int i = 0; i < 3; ++i) spawnPoint[i] = v.spawn_point[i];
    }
    if ((v.mask & KSPCORE_EDITOR_SCENE_DRAG) != 0u) dragSharpness = v.drag_sharpness;
    if ((v.mask & KSPCORE_EDITOR_SCENE_NODE_MARKER) != 0u) nodeMarkerHalfSize = v.node_marker_half_size;
    if ((v.mask & KSPCORE_EDITOR_SCENE_GIZMO) != 0u) {
        gizmoHandleDistance = v.gizmo_handle_distance;
        gizmoHandleRadius = v.gizmo_handle_radius;
    }
}

int EditorHost::State::Staging::FrameCount() const { return Time::frameCount; }
void EditorHost::State::Staging::PlayOneShot(const char* cue) {
    const double d[1] = {1.0};
    s->svc.post(KSPCORE_EVENT_SOUND_CUE, 0, 0, 0, cue, d, 1);
}

EditorHost::EditorHost(EditorServices services, EditorSceneValues& values) : s_(std::make_unique<State>(std::move(services), values)) {}
EditorHost::~EditorHost() { s_->Teardown(); }
void EditorHost::Compose() { s_->Compose(); }
void EditorHost::Start() { s_->Start(); }
void EditorHost::UpdateScript() { s_->Update(); }
void EditorHost::FixedUpdateScript() { s_->FixedUpdate(); }
void EditorHost::LateUpdateScript() { s_->LateUpdate(); }

Part* EditorHost::FindPart(uint32_t id) const {
    for (Part* p : s_->editor.SceneParts())
        if (p != nullptr && p->instanceID == id && !s_->editor.IsDestroyed(p)) return p;
    return nullptr;
}

bool EditorHost::SelectingRoot() const { return s_->started && s_->editor.fsm.CurrentState() == &s_->editor.st_podSelect; }

std::vector<Part*> EditorHost::ShipParts() {
    std::vector<Part*> out;
    for (Part* p : CollectParts())
        if (s_->InShip(p)) out.push_back(p);
    return out;
}

const std::vector<Part*>& EditorHost::CollectParts() {
    s_->RefreshAlive();
    for (Part* p : s_->alive) s_->models->Collect(*p);
    return s_->alive;
}

void EditorHost::SetCamera(const double position[3], const float rotation[4], float verticalFov, float nearClip) {
    if (!(verticalFov > 0.0f && verticalFov < 180.0f)) throw std::invalid_argument("vertical_fov must be between 0 and 180 degrees");
    State::Camera& c = s_->camera;
    for (int i = 0; i < 3; ++i) c.position[i] = position[i];
    c.rotation = Quaternionf(rotation[0], rotation[1], rotation[2], rotation[3]);
    c.fov = static_cast<double>(verticalFov);
    c.nearClip = nearClip > 0.0f ? static_cast<double>(nearClip) : 0.0;
}

// =================================================================================================================================
// composition
// =================================================================================================================================

void EditorHost::State::Compose() {
    const GameConfig& cfg = *svc.config;
    composed = true;
    // PhysicsGlobals.Start (PhysicsGlobals.cs:2752); the lift curves and the atmosphere of the body lift read these
    PhysicsGlobals::Instance()->bodyLiftCurve = PhysicsGlobals::GetLiftingSurfaceCurve("BodyLift");
    PhysicsGlobals::Instance()->CalculateValues(svc.bodies, svc.sun);
    if (GameVariables::Instance == nullptr) gameVariables = std::make_unique<GameVariables>();
    PrepareLimits();

    // the parts' models before any part exists (their modules look transforms up from OnAwake on), their colliders
    models = std::make_unique<PartModelHost>(
        [](const Part& p) { return p.partInfo != nullptr ? GameProcess::Prototype(GameProcess::ModelId(p.partInfo->name)) : nullptr; }, nullptr);
    models->Install();
    muColliders = std::make_unique<physics::MuPartColliders>([](const std::string& path) { return LoadColliderModel(path); });
    modelColliders = std::make_unique<EditorModelColliders>();
    modelColliders->AddRepositoryLibraries(cfg.dataDir);
    modelColliders->AddLiveModels([this](Part& p) { return models->LiveRig(p); });  // WP-FIX-19: only the colliders of the chosen variant
    modelColliders->AddMuColliders(*muColliders);
    pick = std::make_unique<EditorPick>([this](Part& p) -> const mu::PartModelRig* { return models->LiveRig(p).get(); },
                                        [this](const Part& p) { return muColliders->Shapes(p); });
    engineTransforms = std::make_unique<wp17b::EngineThrustTransforms>(wp17b::EngineThrustTransforms::Load(cfg.dataDir + "/engine_thrust_transforms.json"));
    ModuleEngines::findModelTransforms = [this](Part& p, const std::string& name) {  // Part.FindModelTransforms for the stock engines (WP-17b data)
        std::vector<PartTransform> out;
        if (p.partInfo == nullptr) return out;
        const auto it = engineTransforms->Parts().find(p.partInfo->name);
        if (it == engineTransforms->Parts().end()) return out;
        for (const auto& t : it->second.transforms) {
            if (t.name != name) continue;
            PartTransform l;
            l.position = t.partSpacePosition;
            l.rotation = wp17b::EngineThrustTransforms::ChainRotation(t);
            out.push_back(physics::ChildTransform(p.partTransform, l));
        }
        return out;
    };

    // ModuleLiftingSurface.OnCenterOfLiftQuery (ModuleLiftingSurface.cs:373): the home body's speed of sound outside a flight
    ModuleLiftingSurface::hooks.speedOfSound = [this](double pressure, double density) { return svc.kerbin->GetSpeedOfSound(pressure, density); };

    // PSystemSetup lives in every scene of the game; the editor asks it for the launch sites only (no PQS is loaded: no spawn transforms)
    setup = std::make_unique<PSystemSetup>();
    setup->Awake();
    for (const SceneryFacility& f : LoadSceneryColliders(cfg.dataDir + "/scenery/scenery_colliders.json").facilities) {
        PSystemSetup::SpaceCenterFacility fac;
        fac.name = f.name;
        fac.pqsName = f.pqsName;
        fac.facilityTransformName = f.facilityTransformName;
        fac.facilityName = f.facilityTransformName.substr(f.facilityTransformName.find_last_of('/') + 1);  // PSystemSetup.cs:109
        fac.facilityDisplayName = f.facilityName;
        fac.editorFacility = static_cast<EditorFacility>(f.editorFacility);
        for (const auto& [name, url] : f.spawnPoints) {
            PSystemSetup::SpaceCenterFacility::SpawnPoint sp;
            sp.name = name;
            sp.spawnTransformURL = url;
            fac.spawnPoints.push_back(sp);
        }
        setup->facilities.push_back(std::move(fac));
    }

    DeltaVGlobals::homeBody = svc.kerbin;
    DeltaVGlobals::appValues = std::make_unique<DeltaVAppValues>(svc.kerbin);
    DeltaVGlobals::_doStockSimulations = DeltaVGameSettings::DELTAV_CALCULATIONS_ENABLED;
}

void EditorHost::SceneValuesChanged() { s_->ApplySceneValues(); }

void EditorHost::State::ApplySceneValues() {
    State& s = *this;
    const bool vab = EditorDriver::editorFacility != EditorFacility::SPH;
    // the EditorBounds object of the VABscenery / SPHscenery Unity scenes: not in the decompiled code (STATUS.md "WP-41a": host choice)
    s.bounds.rootPartSpawnPoint = s.values.spawnSet ? Vector3f(s.values.spawnPoint[0], s.values.spawnPoint[1], s.values.spawnPoint[2])
                                                    : Vector3f(0.0f, vab ? 15.0f : 10.0f, 0.0f);
    s.bounds.constructionBounds = s.values.boundsSet
                                      ? Bounds(Vector3f(s.values.boundsCenter[0], s.values.boundsCenter[1], s.values.boundsCenter[2]),
                                               Vector3f(s.values.boundsSize[0], s.values.boundsSize[1], s.values.boundsSize[2]))
                                      : Bounds(Vector3f::zero(), Vector3f::one() * 3.40282347E+38f);
    s.editor.dragSharpness = s.values.dragSharpness;
}

void EditorHost::State::Start() {
    // EditorDriver.Awake (EditorDriver.cs:70)
    EditorDriver::fetch = &driver;
    if (EditorDriver::editorFacility == EditorFacility::None) EditorDriver::editorFacility = EditorFacility::VAB;
    const bool vab = EditorDriver::editorFacility == EditorFacility::VAB;
    EditorDriver::host.editorLogicPresent = [] { return true; };
    EditorDriver::host.setEditorLogicLaunchSite = [this](const std::string& site) { launchSiteName = site; };
    EditorDriver::host.directoryExists = [](const std::string& path) {
        std::error_code ec;
        return fs::is_directory(fs::path(path), ec);
    };

    // the seams of the placement loop
    EditorEnvironment& env = EditorEnvironment::Current();
    env = EditorEnvironment{};
    env.editorFacility = EditorDriver::editorFacility;
    InstallEditorScene(env, *this);
    modelColliders->Install(env);
    env.mouseOverGizmo = [this](bool offset) { return HandleUnderMouse(offset) >= 0; };
    env.crewAssignment = [this](EditorCrewStep step) { OnCrewStep(step); };
    env.onPartDestroyed = [](Part& p) {  // Part.OnDestroy (Part.cs:2004)
        GameEvents::onPartDestroyed.Fire(&p);
        p.RemoveStageIcon();
    };
    env.postScreenMessage = [this](const std::string& text) { Notify(text, 5.0f); };
    env.onHighlightSelected = [this](Part& p, bool attach, bool reset) {
        // EditorLogic.highlightSelected (EditorLogic.cs:3968): the part and its children, the root part excepted
        const std::function<void(Part&)> rec = [&](Part& q) {
            if (&q == editor.RootPart()) return;
            const HighlighterColors& c = GameSettings::highlighterColors;
            if (reset)
                paint.erase(&q);
            else
                paint[&q] = Paint{attach ? c.colorPartEditorAttached : c.colorPartEditorDetached, true, attach ? 0.6f : 0.4f};
            for (Part* child : q.children) rec(*child);
        };
        rec(p);
    };
    env.raycastAll = [this](const EditorRay& ray, float maxDistance, int mask) {  // CompoundPart.cs:535; one hit per part, near to far
        std::vector<CompoundRayHit> out;
        std::vector<Part*> parts = alive;
        while (const auto hit = pick->Raycast(ray, maxDistance, mask, parts, [this](Part& p) { return LayerOf(p); })) {
            out.push_back(CompoundRayHit{hit->part, hit->point, hit->normal, hit->distance, pick->Shapes(*hit->part)[hit->shape].name});
            parts.erase(std::remove(parts.begin(), parts.end(), hit->part), parts.end());
        }
        return out;
    };
    env.compoundRaycast = [this](CompoundPart& self, const Vector3f& origin, const Vector3f& direction, float maxDistance,
                                 int mask) -> std::optional<CompoundRayHit> {  // CompoundPart.cs:612
        std::vector<Part*> parts = alive;
        parts.erase(std::remove(parts.begin(), parts.end(), static_cast<Part*>(&self)), parts.end());
        const auto hit = pick->Raycast(EditorRay(origin, direction), maxDistance, mask, parts, [this](Part& p) { return LayerOf(p); });
        if (!hit) return std::nullopt;
        return CompoundRayHit{hit->part, hit->point, hit->normal, hit->distance, pick->Shapes(*hit->part)[hit->shape].name};
    };
    ShipConstruct::partTechAvailable = [](const AvailablePart& p) { return ResearchAndDevelopment::PartTechAvailable(&p); };  // ShipConstruct.cs:441
    ShipConstruct::postScreenMessage = [this](const std::string& text) { Notify(text, 5.0f); };
    ShipConstruct::editorRootPart = [this] { return editor.RootPart(); };

    input.inner = InputEnvironment::device;
    input.textFocus = false;
    InputEnvironment::device = &input;
    Mouse::ResetStatics();
    Mouse::hoveredPartProvider = [this] { return HoveredPart(); };

    bounds.Awake();
    stageManager = std::make_unique<StageManager>(&staging);
    stageManager->Awake();
    EditorLogic::fetch = &editor;
    editor.Awake();
    Listen(true);

    // EditorDriver.Start (EditorDriver.cs:110): the persistent file is the game from here on
    ShipConstructionEnvironment& se = ShipConstruction::env;
    std::shared_ptr<Game> game(GamePersistence::LoadGame("persistent", HighLogic::SaveFolder(), true, false));
    if (!game) throw std::runtime_error("the editor needs the save's persistent file: " + HighLogic::SaveFolder());
    HighLogic::currentGameOwner = game;
    HighLogic::CurrentGame(game.get());
    game->Load();
    se.SaveFolder = HighLogic::SaveFolder();
    se.CurrentGame = game.get();
    se.editorFacility = EditorDriver::editorFacility;
    // EditorDriver.DefaultCraftSavePath: what the craft browser's directory selection leaves (DirectoryController); the save's own folder here
    const std::string ships = ShipConstruction::GetShipsPathFor(se.SaveFolder, EditorDriver::editorFacility);
    std::error_code ec;
    fs::create_directories(fs::path(ships), ec);
    EditorDriver::SetDefaultSaveFolder(ships.back() == '/' ? ships.substr(0, ships.size() - 1) : ships);
    se.DefaultCraftSavePath = EditorDriver::DefaultCraftSavePath;
    se.isStockLaunchSite = [this](const std::string& name) { return setup->IsStockLaunchSite(name); };
    EditorDriver::SetInputLockFromGameParameters();
    EditorDriver::setupValidLaunchSites();
    editor.symmetryMethod = vab ? SymmetryMethod::Radial : SymmetryMethod::Mirror;
    editor.vesselRotation = vab ? Quaternionf::identity() : UnityNative::AngleAxis(90.0f, Vector3f(1.0f, 0.0f, 0.0f));  // Quaternion.Euler(90, 0, 0)
    EditorDriver::setLaunchSite(vab ? game->defaultVABLaunchSite : game->defaultSPHLaunchSite);
    launchSiteName = EditorDriver::SelectedLaunchSiteName().empty() ? (vab ? "LaunchPad" : "Runway") : EditorDriver::SelectedLaunchSiteName();

    // EditorLogic.Start (EditorLogic.cs:545)
    BuildConcerns();
    editor.startupBehaviour = static_cast<EditorLogic::StartupBehaviour>(EditorDriver::StartupBehaviour);
    editor.filePathToLoad = EditorDriver::filePathToLoad;
    editor.restartingEditor = driver.restartingEditor;
    ApplySceneValues();
    started = true;
    editor.Start();
    driver.restartingEditor = false;  // EditorDriver.onEditorStarted (EditorDriver.cs:259)
    editor.restartingEditor = false;
    if (editor.FlagURL.empty()) editor.FlagURL = game->flagURL.value_or("");  // EditorLogic.cs:592 FlagSetup
    se.editorShip = editor.ship;
    SyncDeltaV();
    RefreshAlive();
}

void EditorHost::State::Teardown() {
    if (!composed) return;
    Listen(false);
    ksp::ui::Sources().deltaV = nullptr;
    if (svc.scheduler != nullptr) svc.scheduler->StopAllCoroutines(kDeltaVOwner);
    deltaV.reset();
    check.reset();
    concerns.clear();
    // EditorLogic.OnDestroy (:519), then the other singletons
    editor.OnDestroy();
    if (EditorLogic::fetch == &editor) EditorLogic::fetch = nullptr;
    stageManager.reset();
    bounds.OnDestroy();
    // EditorDriver.OnDestroy (EditorDriver.cs:252)
    InputLockManager::RemoveControlLock("EditorDriver_AppFocus");
    InputLockManager::RemoveControlLock("EditorDriver_GameParameters");
    for (const char* lock : {"EditorLogic_launchSequence", "Editor_outOfPartMode", "EditorLogic_rootPartMode", "EmptyName", "CompoundPart_Placement", "Saving"})
        InputLockManager::RemoveControlLock(lock);  // the locks of EditorLogic's own OnDestroy (EditorLogic.cs:519-538)
    if (EditorDriver::fetch == &driver) EditorDriver::fetch = nullptr;
    EditorDriver::host = EditorDriver::Host{};
    Mouse::ResetStatics();
    Mouse::hoveredPartProvider = nullptr;
    if (InputEnvironment::device == &input) InputEnvironment::device = input.inner;
    EditorEnvironment::Current() = EditorEnvironment{};
    EditorLimits::Instance() = EditorLimits{};
    EditorReRootUtil::context = {};
    EditorGizmos::GizmoOffset::coordSpace = UnityEngine::Space::World;
    EditorGizmos::GizmoRotate::coordSpace = UnityEngine::Space::Self;
    PreFlightTests::PreFlightEnvironment::Current() = {};
    CrewAssignmentEnvironment::activeCrewLimit = nullptr;
    CrewAssignmentEnvironment::recruitHireCost = nullptr;
    CrewAssignmentEnvironment::canAfford = nullptr;
    CrewAssignmentEnvironment::fundingPresent = nullptr;
    CrewAssignmentEnvironment::postScreenMessage = nullptr;
    ShipConstruct::partTechAvailable = nullptr;
    ShipConstruct::postScreenMessage = nullptr;
    ShipConstruct::editorRootPart = nullptr;
    ShipConstruction::env = ShipConstructionEnvironment{};
    ModuleEngines::findModelTransforms = nullptr;
    ModuleLiftingSurface::hooks.speedOfSound = nullptr;
    DeltaVGlobals::homeBody = nullptr;
    DeltaVGlobals::appValues.reset();
    setup.reset();
    composed = false;
}

// =================================================================================================================================
// the frame
// =================================================================================================================================

void EditorHost::State::RefreshAlive() {
    alive.clear();
    for (Part* p : editor.SceneParts()) {
        if (p == nullptr) continue;
        if (!editor.IsDestroyed(p)) {
            alive.push_back(p);
        } else if (gone.insert(p).second) {
            pick->Forget(p);
            paint.erase(p);
        }
    }
}

bool EditorHost::State::InShip(const Part* p) const { return editor.ship != nullptr && editor.ship->Contains(p); }

bool EditorHost::State::Held(const Part* p) const {
    const Part* sel = editor.SelectedPart();
    if (sel == nullptr || editor.fsm.CurrentState() != &editor.st_place) return false;
    for (const Part* q = p; q != nullptr; q = q->parent) {
        if (q == sel) return true;
        for (const Part* c : sel->symmetryCounterparts)
            if (q == c && !InShip(q)) return true;
    }
    return false;
}

// The layer EditorLogic leaves a part on: 0 in the ship (EditorLogic.cs:3938 addToShip, :1981), 1 at the cursor and for parts let go in the air
// (:1778, :2932 SetLayerRecursive(1, ...))
int EditorHost::State::LayerOf(Part& p) const { return InShip(&p) && !Held(&p) ? 0 : 1; }

void EditorHost::State::StartNewParts() {
    RefreshAlive();
    for (Part* p : alive)
        if (!p->fields.editorStarted) StartPart(*p);
}

// Part.Start (Part.cs:1663-1960), the editor's branches
void EditorHost::State::StartPart(Part& p) {
    models->BeforePartStart(p);
    const StartState state = p.GetModuleStartState(true, false, std::nullopt);
    p.ModulesOnStart(state);        // :1727
    p.StartStaging();
    p.SetMirror(Vector3f::one());  // :1759
    Part::StartContext ctx;
    ctx.editor = true;
    p.StartData(ctx);               // editorStarted
    if (auto* c = dynamic_cast<CompoundPart*>(&p)) c->OnStartComplete();
    p.ModulesOnStartFinished(state);
    UpdatePartMass(p);
}

// Part.FixedUpdate (Part.cs:4094), the editor's branch: the mass with the crew the assignment puts into the part
void EditorHost::State::UpdatePartMass(Part& p) {
    p.kerbalMass = p.kerbalInventoryMass = p.kerbalResourceMass = 0.0f;
    p.UpdateMass();
    p.fields.resourceMass = p.GetResourceMass();
    VesselCrewManifest* manifest = ShipConstruction::ShipManifest;
    if (manifest == nullptr) return;
    const VesselCrewManifest::PartManifest pcm = manifest->GetPartCrewManifest(p.fields.craftID);
    if (!pcm) return;
    const bool seat = p.FindModuleOfClass("KerbalSeat") != nullptr;
    float mass = p.fields.mass;
    for (const std::shared_ptr<ProtoCrewMember>& k : pcm->GetPartCrew()) {
        if (!k) continue;
        float num = PhysicsGlobals::KerbalCrewMass();
        if (seat) {
            const AvailablePart* eva = PartCrewManifest::GetPartInfoByName(k->GetKerbalEVAPartName());
            PartModule* m = eva != nullptr && eva->partPrefab ? eva->partPrefab->FindModuleOfClass("KerbalEVA") : nullptr;
            if (m == nullptr) continue;
            num = f32store(fx(m->Get<float>("initialMass")) * fx(m->Get<float>("massMultiplier")));
        }
        mass = f32store(fx(mass) + fx(num));
        p.kerbalMass = f32store(fx(p.kerbalMass) + fx(num));
        num = k->ResourceMass();
        mass = f32store(fx(mass) + fx(num));
        p.kerbalResourceMass = f32store(fx(p.kerbalResourceMass) + fx(num));
        num = k->InventoryMass();
        mass = f32store(fx(mass) + fx(num));
        p.kerbalInventoryMass = f32store(fx(p.kerbalInventoryMass) + fx(num));
    }
    p.fields.mass = mass;
}

// ModuleEngines.thrustTransforms are Unity transforms, which follow the part; the port keeps poses. The multipliers are the prefab's
// (ModuleEngines.cs:692: equal shares; no stock engine has a transformMultipliers node), read before this scene knew the transforms.
void EditorHost::State::PlaceThrustTransforms() {
    for (Part* p : alive) {
        const int count = static_cast<int>(p->Modules().Count());
        for (int i = 0; i < count; ++i) {
            auto* e = dynamic_cast<ModuleEngines*>(p->Modules().GetModule(static_cast<size_t>(i)));
            if (e == nullptr) continue;
            e->thrustTransforms = ModuleEngines::findModelTransforms(*p, e->Get<std::string>("thrustVectorTransformName"));
            if (e->thrustTransformMultipliers.size() != e->thrustTransforms.size())
                e->thrustTransformMultipliers.assign(e->thrustTransforms.size(), 1.0f / static_cast<float>(e->thrustTransforms.size()));
        }
    }
}

// Renderer.bounds of every part, which ShipConstruction.CalculateCraftSize (ShipConstruction.cs:564) merges: the world box of the part's drag cube box
// (DragCubeBox; 4 digits in PartDatabase.cfg). Unity too turns a mesh's local box into a world box.
void EditorHost::State::PlaceRendererBounds() {
    for (Part* p : alive) {
        const PartTransform& t = p->partTransform;
        const Vector3f axes[3] = {t.right(), t.up(), t.forward()};
        const physics::ColliderProxy c = DragCubeBox(*p);
        const float half[3] = {c.halfExtents.x, c.halfExtents.y, c.halfExtents.z};
        Vector3f e = Vector3f::zero();
        for (int i = 0; i < 3; ++i) e += Vector3f(std::fabs(axes[i].x), std::fabs(axes[i].y), std::fabs(axes[i].z)) * half[i];
        PartModelRenderer r;
        r.name = "model";
        r.bounds = Bounds(t.TransformPoint(c.center), e * 2.0f);
        p->modelRenderers.assign(1, r);
    }
}
void EditorHost::State::OnAboutToSaveShip(ShipConstruct*) {
    RefreshAlive();
    PlaceRendererBounds();
}

void EditorHost::State::FixedUpdate() {
    if (!started) return;
    StartNewParts();
    for (Part* p : alive) {
        UpdatePartMass(*p);
        models->FixedUpdate(*p);
    }
    editor.FixedUpdate();
    PlaceThrustTransforms();
    if (deltaV) deltaV->CheckDirtyAndRun(*svc.scheduler, kDeltaVOwner);  // VesselDeltaV.FixedUpdate (VesselDeltaV.cs:234)
}

void EditorHost::State::Update() {
    if (!started) return;
    ++serial;
    StartNewParts();
    svc.applyCommands();
    Mouse::Update();
    UpdateGizmos();       // GizmoHandle's mouse messages come before Update
    editor.Update();
    TickLaunch();
    StartNewParts();
    for (Part* p : alive) models->Update(*p);
    // Unity's coroutine pass
    editor.RunCoroutines();
    Mouse::ResumeCoroutines();
    if (stageManager) stageManager->Tick(static_cast<double>(Time::deltaTime));
    TickReport();
    StartNewParts();
    for (Part* p : alive) models->UpdateAnimations(*p, Time::deltaTime);
    ShipConstruction::env.editorShip = editor.ship;
    SyncDeltaV();
}

void EditorHost::State::LateUpdate() {
    if (!started) return;
    editor.LateUpdate();
    // PartSelector.LateUpdate (PartSelector.cs:69): the root tool's candidates
    if (!editor.rootCandidates.empty() && !PointerOverUI() &&
        ((Mouse::Left.GetClick() && !Mouse::Left.WasDragging()) || (Mouse::Right.GetClick() && !Mouse::Right.WasDragging()))) {
        Part* hover = Mouse::HoveredPart;
        if (hover != nullptr && std::find(editor.rootCandidates.begin(), editor.rootCandidates.end(), hover) != editor.rootCandidates.end())
            editor.OnNewRootSelect(hover);
    }
    RefreshAlive();
    for (Part* p : alive) models->LateUpdate(*p);
    PlaceHandles();
}

// ---- delta-v ------------------------------------------------------------------------------------------------------------------------------

// ShipConstruct.LoadShip and EditorLogic.OnPodSpawn give the ship a VesselDeltaV (ShipConstruct.cs:690, EditorLogic.cs:2890)
void EditorHost::State::SyncDeltaV() {
    if (deltaVShip == editor.ship) return;
    ksp::ui::Sources().deltaV = nullptr;
    svc.scheduler->StopAllCoroutines(kDeltaVOwner);
    deltaV.reset();
    deltaVShip = editor.ship;
    if (editor.ship == nullptr) return;
    deltaV = VesselDeltaV::Create(editor.ship);
    deltaV->Start();
    deltaV->SetCalcsDirty(true, true);
    ksp::ui::Sources().deltaV = deltaV.get();
}

void EditorHost::State::Listen(bool on) {
    // VesselDeltaV.Start (VesselDeltaV.cs:187-232) and EngineersReport.Awake (KSP/UI/Screens/EngineersReport.cs:203)
    auto wire = [this, on](auto& event, auto method) {
        if (on)
            event.Add(this, method);
        else
            event.Remove(this, method);
    };
    wire(GameEvents::onEditorShipModified, &State::OnShipModified);
    wire(GameEvents::onEditorShipCrewModified, &State::OnCrewModified);
    wire(GameEvents::StageManager::OnGUIStageSequenceModified, &State::OnStagingChanged);
    wire(GameEvents::StageManager::OnStagingSeparationIndices, &State::OnStagingChanged);
    wire(GameEvents::StageManager::OnGUIStageAdded, &State::OnStageCount);
    wire(GameEvents::StageManager::OnGUIStageRemoved, &State::OnStageCount);
    wire(GameEvents::onPartPriorityChanged, &State::OnPartDirty);
    wire(GameEvents::onPartResourceListChange, &State::OnPartDirty);
    wire(GameEvents::onPartCrossfeedStateChange, &State::OnPartDirty);
    wire(GameEvents::onPartFuelLookupStateChange, &State::OnFuelLookup);
    wire(GameEvents::onPartResourceFlowStateChange, &State::OnFlowState);
    wire(GameEvents::onEngineThrustPercentageChanged, &State::OnEngineDirty);
    wire(GameEvents::onChangeEngineDVIncludeState, &State::OnEngineIncluded);
    wire(GameEvents::onMultiModeEngineSwitchActive, &State::OnMultiMode);
    wire(GameEvents::onEditorShowPartList, &State::OnShowPartList);
    wire(GameEvents::onEditorStarted, &State::OnEditorStarted);
    wire(GameEvents::onAboutToSaveShip, &State::OnAboutToSaveShip);
}

void EditorHost::State::OnShipModified(ShipConstruct*) {
    if (deltaV) deltaV->SetCalcsDirty(false, true);
    reportDelay = 2;
}
void EditorHost::State::OnCrewModified(VesselCrewManifest*) {
    if (deltaV) deltaV->SetCalcsDirty(false);
    reportDelay = 2;
}
void EditorHost::State::OnStagingChanged() {
    if (deltaV) deltaV->SetCalcsDirty(true, true);
    reportDelay = 2;
}
void EditorHost::State::OnStageCount(int) { OnStagingChanged(); }
void EditorHost::State::OnPartDirty(Part*) {
    if (deltaV) deltaV->SetCalcsDirty(true);
}
void EditorHost::State::OnFuelLookup(GameEvents::HostedFromToAction<bool, Part*>) {
    if (deltaV) deltaV->SetCalcsDirty(true, true);
}
void EditorHost::State::OnFlowState(GameEvents::HostedFromToAction<PartResource*, bool>) {
    if (deltaV) deltaV->SetCalcsDirty(true, true);
}
void EditorHost::State::OnEngineDirty(ModuleEngines*) {
    if (deltaV) deltaV->SetCalcsDirty(true, true);
}
void EditorHost::State::OnEngineIncluded(ModuleEngines*) {
    if (deltaV) deltaV->SetCalcsDirty(true);
}
void EditorHost::State::OnMultiMode(MultiModeEngine*) {
    if (deltaV) deltaV->SetCalcsDirty(true, true);
}
void EditorHost::State::OnShowPartList() { reportDelay = 2; }
void EditorHost::State::OnEditorStarted() { reportDelay = 5; }  // EngineersReport.cs:271: three frames before the routine's own two

// =================================================================================================================================
// the camera
// =================================================================================================================================

Vector3f EditorHost::State::CameraPosition() { return Forward(camera.position); }

double EditorHost::State::CameraDistance(const Vector3f& p) const {
    const double d[3] = {p.x - camera.position[0], p.y - camera.position[1], p.z - camera.position[2]};
    return dotnet::Math::Sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

void EditorHost::State::ScreenRay(const Vector3f& screen, double o[3], double d[3]) const {
    const double w = InputEnvironment::screenWidth, h = InputEnvironment::screenHeight;
    const double t = dotnet::Math::Tan(camera.fov * 0.5 * 3.14159265358979323846 / 180.0);
    const double local[3] = {(2.0 * screen.x / w - 1.0) * t * (w / h), (2.0 * screen.y / h - 1.0) * t, 1.0};
    double v[3];
    Rotate(camera.rotation, local, v);
    const double len = dotnet::Math::Sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; ++i) {
        o[i] = camera.position[i] + v[i] * camera.nearClip;
        d[i] = v[i] / len;
    }
}

EditorRay EditorHost::State::ScreenPointToRay(const Vector3f& screenPoint) {
    double o[3], d[3];
    ScreenRay(screenPoint, o, d);
    EditorRay r;
    r.origin = Forward(o);
    r.direction = Forward(d);
    return r;
}

Vector3f EditorHost::State::WorldToScreenPoint(const Vector3f& p) {
    const double rel[3] = {p.x - camera.position[0], p.y - camera.position[1], p.z - camera.position[2]};
    const Quaternionf inv(-camera.rotation.x, -camera.rotation.y, -camera.rotation.z, camera.rotation.w);
    double v[3];
    Rotate(inv, rel, v);
    const double w = InputEnvironment::screenWidth, h = InputEnvironment::screenHeight;
    const double t = dotnet::Math::Tan(camera.fov * 0.5 * 3.14159265358979323846 / 180.0);
    const double z = v[2] == 0.0 ? 1e-9 : v[2];
    return Vector3f(static_cast<float>((v[0] / (z * t * (w / h)) + 1.0) * 0.5 * w), static_cast<float>((v[1] / (z * t) + 1.0) * 0.5 * h), static_cast<float>(v[2]));
}

std::optional<EditorSurfaceHit> EditorHost::State::Raycast(const EditorRay& ray, float maxDistance, int layerMask) {
    const auto hit = pick->Raycast(ray, maxDistance, layerMask, alive, [this](Part& p) { return LayerOf(p); });
    if (!hit) return std::nullopt;
    const PickShape& shape = pick->Shapes(*hit->part)[hit->shape];
    EditorSurfaceHit out;
    out.part = hit->part;
    out.point = hit->point;
    out.normal = hit->normal;
    out.colliderName = shape.name;
    out.noAttachTag = shape.tag == "NoAttach";
    return out;
}

float EditorHost::State::NodeScale(const AttachNode& n) {  // EditorLogicBase.cs:165
    return f32store(fx(n.radius) * (n.size == 0 ? 0.5 : static_cast<double>(n.size)));
}

// checkAttach (EditorLogic.cs:3568-3580): the marker's Renderer.bounds against the ray through the held part's node, or that node inside them
bool EditorHost::State::NodeIconUnderCursor(Part& part, AttachNode& node, const Vector3f& worldPoint) {
    const Vector3f c = part.partTransform.TransformPoint(node.position);
    const double e = static_cast<double>(values.nodeMarkerHalfSize) * NodeScale(node);
    const double centre[3] = {c.x, c.y, c.z}, point[3] = {worldPoint.x, worldPoint.y, worldPoint.z};
    bool inside = true;
    for (int i = 0; i < 3; ++i) inside = inside && std::fabs(point[i] - centre[i]) <= e;
    if (inside) return true;
    double o[3], d[3], lo = 0.0, hi = 1e30;
    ScreenRay(WorldToScreenPoint(worldPoint), o, d);
    for (int i = 0; i < 3; ++i) {  // slabs
        if (std::fabs(d[i]) < 1e-12) {
            if (std::fabs(o[i] - centre[i]) > e) return false;
            continue;
        }
        double a = (centre[i] - e - o[i]) / d[i], b = (centre[i] + e - o[i]) / d[i];
        if (a > b) std::swap(a, b);
        lo = std::max(lo, a);
        hi = std::min(hi, b);
    }
    return lo <= hi;
}

float EditorHost::State::FindPartSurface(Part& p, const Vector3f& origin, const Vector3f& direction, const Vector3f& fromParent, const EditorSurfaceHit& hit,
                                         Vector3f& srfNormal) {
    return pick->FindPartSurface(p, origin, direction, fromParent, hit.normal, srfNormal);
}

void EditorHost::State::PlayOneShot(EditorClip clip) {
    const double d[1] = {1.0};
    svc.post(KSPCORE_EVENT_SOUND_CUE, 0, 0, 0, CueOf(clip), d, 1);
}

// Mouse.CheckHoveredPart (Mouse.cs:322)
Part* EditorHost::State::HoveredPart() {
    const Vector3f m = InputEnvironment::Input().mousePosition();
    if (m.x < 0.0f || m.y < 0.0f || m.x >= static_cast<float>(InputEnvironment::screenWidth) || m.y >= static_cast<float>(InputEnvironment::screenHeight)) return nullptr;
    const auto hit = pick->Raycast(ScreenPointToRay(m), 0.0f, kHoverMask, alive, [this](Part& p) { return LayerOf(p); });
    return hit ? hit->part : nullptr;
}

// =================================================================================================================================
// the gizmo handles (EditorGizmos/GizmoOffsetHandle.cs, GizmoRotateHandle.cs; the prefabs' geometry is the host's choice)
// =================================================================================================================================

void EditorHost::State::PlaceHandles() {
    const EditorGizmos::GizmoOffset* off = editor.OffsetGizmo();
    const EditorGizmos::GizmoRotate* rot = editor.RotateGizmo();
    const size_t want = off != nullptr ? 6u : rot != nullptr ? 3u : 0u;
    if (handles.size() != want) {
        handles.assign(want, Handle{});
        dragHandle = -1;
        for (size_t i = 0; i < want; ++i) {
            handles[i].axis = static_cast<int>(i);
            const size_t axis = off != nullptr ? i / 2 : i;
            const float sign = off != nullptr && i % 2 == 1 ? -1.0f : 1.0f;
            handles[i].local = Vector3f(axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f);
        }
    }
    if (want == 0) return;
    const PartTransform& t = off != nullptr ? off->transform : rot->transform;
    const float dist = static_cast<float>(CameraDistance(t.position));
    const Vector3f fwd = CameraForward();
    for (Handle& h : handles) {
        h.direction = t.rotation * h.local;
        if (off != nullptr) {
            h.position = t.position + h.direction * (values.gizmoHandleDistance * dist);
            h.radius = values.gizmoHandleRadius * dist;
            h.visible = h.dragged || !(Vector3f::Dot(h.position - t.position, fwd) > 0.0f);  // GizmoOffset.cs:131 LateUpdate, GizmoOffsetHandle.cs:93
        } else {
            h.position = t.position;
            h.radius = values.gizmoHandleDistance * dist;
        }
    }
}

int EditorHost::State::HandleUnderMouse(bool offset) {
    if ((offset ? static_cast<const void*>(editor.OffsetGizmo()) : static_cast<const void*>(editor.RotateGizmo())) == nullptr) return -1;
    PlaceHandles();
    double o[3], d[3];
    ScreenRay(InputEnvironment::Input().mousePosition(), o, d);
    int best = -1;
    double bestT = 1e30;
    const auto test = [&](int i, const double c[3], double radius) {  // a sphere of `radius` about c on the ray
        const double m[3] = {c[0] - o[0], c[1] - o[1], c[2] - o[2]};
        const double t = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
        const double q = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] - t * t;
        if (t > 0.0 && q <= radius * radius && t < bestT) {
            bestT = t;
            best = i;
        }
    };
    constexpr int kSegments = 72;
    for (size_t i = 0; i < handles.size(); ++i) {
        const Handle& h = handles[i];
        if (!h.visible) continue;
        if (offset) {
            const double c[3] = {h.position.x, h.position.y, h.position.z};
            test(static_cast<int>(i), c, h.radius);
            continue;
        }
        // the ring as a chain of spheres
        const PartTransform& t = editor.RotateGizmo()->transform;
        const double tube = std::max(static_cast<double>(values.gizmoHandleRadius) * 0.5 * CameraDistance(t.position), h.radius * 3.1416 / kSegments);
        const Vector3f u = t.rotation * Vector3f(h.local.y, h.local.z, h.local.x), v = t.rotation * Vector3f(h.local.z, h.local.x, h.local.y);
        for (int k = 0; k < kSegments; ++k) {
            const double a = 2.0 * 3.14159265358979323846 * k / kSegments, cs = dotnet::Math::Cos(a) * h.radius, sn = dotnet::Math::Sin(a) * h.radius;
            const double c[3] = {h.position.x + cs * u.x + sn * v.x, h.position.y + cs * u.y + sn * v.y, h.position.z + cs * u.z + sn * v.z};
            test(static_cast<int>(i), c, tube);
        }
    }
    return best;
}

void EditorHost::State::EndDrag() {
    if (dragHandle < 0) return;
    if (EditorGizmos::GizmoOffset* off = editor.OffsetGizmo(); off != nullptr && off->isDragging) off->OnHandleMoveEnd();        // GizmoOffsetHandle.cs:82
    if (EditorGizmos::GizmoRotate* rot = editor.RotateGizmo(); rot != nullptr && rot->isDragging) rot->OnHandleRotateEnd(handleAxis0, dAngle);
    if (dragHandle < static_cast<int>(handles.size())) handles[static_cast<size_t>(dragHandle)].dragged = false;
    dragHandle = -1;
}

void EditorHost::State::UpdateGizmos() {
    PlaceHandles();
    EditorGizmos::GizmoOffset* off = editor.OffsetGizmo();
    EditorGizmos::GizmoRotate* rot = editor.RotateGizmo();
    if (off == nullptr && rot == nullptr) {
        dragHandle = -1;
        return;
    }
    const IInputDevice& in = InputEnvironment::Input();
    const Vector3f mouse = in.mousePosition();
    // the point of the mouse on the rotation plane; false: the ray does not meet it
    const auto onPlane = [&](Vector3f& out) {
        double o[3], d[3];
        ScreenRay(mouse, o, d);
        const Vector3f& c = rot->transform.position;
        const double den = d[0] * planeNormal.x + d[1] * planeNormal.y + d[2] * planeNormal.z;
        const double num = (c.x - o[0]) * planeNormal.x + (c.y - o[1]) * planeNormal.y + (c.z - o[2]) * planeNormal.z;
        if (std::fabs(den) < 1e-9 || num / den <= 0.0) return false;
        const double t = num / den;
        const double p[3] = {o[0] + t * d[0], o[1] + t * d[1], o[2] + t * d[2]};
        out = Forward(p);
        return true;
    };
    if (dragHandle < 0) {
        const int over = PointerOverUI() ? -1 : HandleUnderMouse(off != nullptr);
        for (size_t i = 0; i < handles.size(); ++i) handles[i].hovered = static_cast<int>(i) == over;
        if (over < 0 || !in.GetMouseButtonDown(0)) return;
        Handle& h = handles[static_cast<size_t>(over)];
        if (off != nullptr) {  // GizmoOffsetHandle.cs:60 On_MouseDown
            handlePos0 = h.position;
            handleAxis0 = handlePos0 - off->transform.position;
            mouse0 = mouse;
            const Vector3f a = WorldToScreenPoint(h.position), b = WorldToScreenPoint(off->transform.position);
            const Vector2f axis(a.x - b.x, a.y - b.y);
            if (!(axis.magnitude() > 1.0f)) return;  // the axis points at the camera: C# divides by about zero here
            pixel2World = handleAxis0.magnitude() / axis.magnitude();
            off->OnHandleMoveStart();
        } else {               // GizmoRotateHandle.cs On_MouseDown
            handleAxis0 = h.direction;
            planeNormal = handleAxis0 * Mathf::Sign(0.0f - Vector3f::Dot(handleAxis0, CameraForward()));
            if (!onPlane(v0)) return;
            dAngle = 0.0f;
            rot->OnHandleRotateStart();
        }
        dragHandle = over;
        h.dragged = true;
        return;
    }
    Handle& h = handles[static_cast<size_t>(dragHandle)];
    if (in.GetMouseButton(0)) {
        if (off != nullptr) {  // :70 On_MouseDrag
            const Vector3f a = WorldToScreenPoint(h.position), b = WorldToScreenPoint(off->transform.position);
            const Vector2f axis(a.x - b.x, a.y - b.y);
            const float len = axis.magnitude();
            if (len > 0.0f) {
                const Vector2f m(mouse.x - mouse0.x, mouse.y - mouse0.y);
                float dOffset = f32store((fx(m.x) * fx(axis.x) + fx(m.y) * fx(axis.y)) / fx(len) * fx(pixel2World));
                if (off->useGrid) dOffset -= CsRem(dOffset, off->SnapInterval());
                off->OnHandleMove(handleAxis0.normalized(), dOffset);
            }
        } else {
            Vector3f p;
            if (onPlane(p)) {
                const Vector3f c = rot->transform.position;
                float a = UtilMath::WrapAround(KSPUtil::BearingDegrees((c - v0).normalized(), (c - p).normalized(), handleAxis0), 0.0f, 360.0f);
                if (a == a) {
                    if (rot->useAngleSnap) a -= CsRem(a, rot->SnapDegrees());
                    dAngle = a;
                    rot->OnHandleRotate(handleAxis0, dAngle);
                }
            }
        }
    } else {
        EndDrag();
    }
}

}  // namespace ksp::host
