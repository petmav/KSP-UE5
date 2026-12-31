// WP-33d: EVA construction with the mouse (construction_host.hpp).
#include "construction_host.hpp"

#include <algorithm>
#include <cmath>

#include <cstring>

#include "host_internal.hpp"
#include "inventory_host.hpp"
#include "ksp/eva/kerbal_eva.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/editor/editor_logic.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/modules/module_cargo_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/contact_host.hpp"
#include "ksp/physics/flight_integrator.hpp"
#include "ksp/physics/physics_bubble.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {

namespace {
constexpr int kAllLayers = -1;
constexpr uint32_t kGroundLayer = 15;           // Physics.Raycast(..., 32768) (EVAConstructionModeEditor.cs:393)
constexpr float kNodeMarkerHalfSize = 0.5f;     // Unity's primitive sphere (EditorSceneValues)
constexpr float kHandleDistance = 0.12f, kHandleRadius = 0.02f;  // fractions of camera - gizmo (the editor host's)

bool KeyDown(const std::shared_ptr<KeyBinding>& k) { return k && k->GetKeyDown(); }
bool KeyHeld(const std::shared_ptr<KeyBinding>& k) { return k && k->GetKey(); }
float CsRem(float a, float b) { return std::fmod(a, b); }  // std-math-ok: C# float %, the exact remainder

uint32_t IdOf(const Part* p) { return p != nullptr && p->vessel != nullptr ? p->fields.flightID : 0u; }
}  // namespace

ConstructionHost::ConstructionHost(const InventoryHostScene& scene, EVAConstructionModeController& controller, EVAConstructionModeEditor& editor,
                                   EVAConstructionToolsUI& tools)
    : scene_(scene), controller_(controller), editor_(editor), tools_(tools) {
    pick_ = std::make_unique<EditorPick>(
        [this](Part& p) -> const mu::PartModelRig* { return scene_.partRig ? scene_.partRig(p) : nullptr; },
        [this](const Part& p) { return scene_.partFileShapes ? scene_.partFileShapes(p) : std::vector<mu::PartColliderShape>(); });

    EVAConstructionEnvironment::onEffect = [this](const std::string& name, Part* part) { Effect(name, part); };
    EVAConstructionEnvironment::groundRaycast = [this]() -> std::optional<EVAConstructionEnvironment::GroundHit> {
        if (!camera_) return std::nullopt;
        physics::PhysicsBubble& bubble = *scene_.bubble;
        const EditorRay ray = MouseRay();
        std::vector<physics::PhysicsWorld::RayHitShape> hits;
        bubble.World().RayCastAll(bubble.PhysicsFromWorld(Vector3d(ray.origin)), Vector3d(ray.direction), 10000.0, physics::PhysicsWorld::kLayerAll, false, hits);
        for (const physics::PhysicsWorld::RayHitShape& h : hits) {  // nearest first
            if (!(h.distance > 0.0)) continue;
            bool isPart = false;
            for (const auto& b : bubble.Host().Bindings()) isPart = isPart || b->ClusterOfBody(h.body) >= 0;
            if (isPart || bubble.Contacts().StaticInfo(h.userData).layer != static_cast<int>(kGroundLayer)) continue;
            return EVAConstructionEnvironment::GroundHit{ray.origin + ray.direction * static_cast<float>(h.distance), h.normal.ToVector3f()};
        }
        return std::nullopt;
    };
    EVAConstructionEnvironment::cameraPlanePoint = [this]() -> std::optional<Vector3f> {  // EVAConstructionModeEditor.cs:407
        Vessel* active = FlightGlobals::ActiveVessel;
        if (!camera_ || active == nullptr) return std::nullopt;
        const EditorRay ray = MouseRay();
        const Vector3f normal = CameraForward();
        const float den = Vector3f::Dot(ray.direction, normal);
        if (std::fabs(den) < 1e-6f) return std::nullopt;
        const float t = Vector3f::Dot(active->ReferenceTransform().position - ray.origin, normal) / den;
        if (!(t > 0.0f)) return std::nullopt;
        return ray.origin + ray.direction * t;
    };
    EVAConstructionEnvironment::surfaceRaycastAll = [this] {
        std::vector<EditorSurfaceHit> out;
        if (!camera_) return out;
        if (const auto hit = PickPart(MouseRay(), editor_.SelectedPart())) {
            const PickShape& shape = pick_->Shapes(*hit->part)[hit->shape];
            EditorSurfaceHit h;
            h.part = hit->part;
            h.point = hit->point;
            h.normal = hit->normal;
            h.colliderName = shape.name;
            h.noAttachTag = shape.tag == "NoAttach";
            out.push_back(h);
        }
        return out;
    };
    EVAConstructionEnvironment::nodeIconUnderCursor = [this](Part& p, AttachNode& n, const Vector3f& w) { return NodeIconUnderCursor(p, n, w); };
    EVAConstructionEnvironment::getBoundsPoints = [](Part& p, const Vector3f& normal, float& centre) {
        return InventoryEnvironment::getBoundsPoints ? InventoryEnvironment::getBoundsPoints(p, normal, centre) : 0.0f;
    };
    EVAConstructionEnvironment::cargoColliderCount = [this](Part& held) {
        contacts_ = HeldContacts(held);
        return contacts_.size();
    };
    EVAConstructionEnvironment::cargoColliderPart = [this](Part&, size_t i) -> Part* { return i < contacts_.size() ? contacts_[i] : nullptr; };
    EVAConstructionEnvironment::addVessel = [](const ConfigNode& node) -> ProtoVessel* {
        if (InventoryEnvironment::addVessel) InventoryEnvironment::addVessel(node);
        return nullptr;
    };
    EVAConstructionEnvironment::uniqueFlightID = [] { return InventoryEnvironment::uniqueFlightID ? InventoryEnvironment::uniqueFlightID() : 0u; };
    EVAConstructionEnvironment::bodyRotation = InventoryEnvironment::bodyRotation;
    EVAConstructionEnvironment::currentOrbit = [](Vessel& v) { return v.orbit(); };
    EVAConstructionEnvironment::orbitalPos = [](Vessel& v) { return v.orbit().pos; };
    editor_.onPartJoinedVessel = [this](Part& p) {  // Part.OnAttachFlight's WaitForStart (Part.cs:2610)
        if (p.vessel == nullptr) return;
        scene_.bubble->Host().RequestRebind(*p.vessel);
        physics::StartPartInFlight(*p.vessel, p);
        scene_.bubble->Host().RequestRebind(*p.vessel);
    };
    InventoryEnvironment::destroyPartObject = [this](Part& p) { editor_.ReleaseOwned(&p); };

    EditorEnvironment& env = EditorEnvironment::Current();
    env.findPartSurface = [this](Part& p, const Vector3f& origin, const Vector3f& direction, const Vector3f& fromParent, const EditorSurfaceHit& hit,
                                 Vector3f& srfNormal) { return pick_->FindPartSurface(p, origin, direction, fromParent, hit.normal, srfNormal); };
}

ConstructionHost::~ConstructionHost() {
    offset_.reset();
    rotate_.reset();
    EditorEnvironment::Current().findPartSurface = nullptr;
    EditorEnvironment::Current().fineTweak = false;
    InventoryEnvironment::destroyPartObject = nullptr;
    editor_.onPartJoinedVessel = nullptr;
    EVAConstructionEnvironment::onEffect = nullptr;
    EVAConstructionEnvironment::groundRaycast = nullptr;
    EVAConstructionEnvironment::cameraPlanePoint = nullptr;
    EVAConstructionEnvironment::surfaceRaycastAll = nullptr;
    EVAConstructionEnvironment::nodeIconUnderCursor = nullptr;
    EVAConstructionEnvironment::getBoundsPoints = nullptr;
    EVAConstructionEnvironment::cargoColliderCount = nullptr;
    EVAConstructionEnvironment::cargoColliderPart = nullptr;
    EVAConstructionEnvironment::addVessel = nullptr;
    EVAConstructionEnvironment::uniqueFlightID = nullptr;
    EVAConstructionEnvironment::bodyRotation = nullptr;
    EVAConstructionEnvironment::currentOrbit = nullptr;
    EVAConstructionEnvironment::orbitalPos = nullptr;
    EVAConstructionEnvironment::hoveredPart = nullptr;
    EVAConstructionEnvironment::mouseButtonUp0 = false;
}

bool ConstructionHost::Open() const { return controller_.IsOpen() && controller_.panelMode == EVAConstructionModeController::PanelMode::Construction; }

Vector3d ConstructionHost::BodyCentre() const { return FlightGlobals::currentMainBody != nullptr ? FlightGlobals::currentMainBody->position : Vector3d(); }

// ---- the camera -------------------------------------------------------------------------------------------------------------------

void ConstructionHost::SetCamera(const double position[3], const float rotation[4], float fov, float nearClip) {
    for (int i = 0; i < 3; ++i) camPos_[i] = position[i];
    camRot_ = Quaternionf(rotation[0], rotation[1], rotation[2], rotation[3]);
    fov_ = fov;
    nearClip_ = nearClip;
    camera_ = true;
}

// relative to the active vessel: in orbit a position about the body is a frame's flight behind by the time the ray is cast
Vector3f ConstructionHost::CameraPosition() const {
    const Vector3f origin = FlightGlobals::ActiveVessel != nullptr ? FlightGlobals::ActiveVessel->vesselTransform.position : Vector3f();
    return origin + Vector3f(static_cast<float>(camPos_[0]), static_cast<float>(camPos_[1]), static_cast<float>(camPos_[2]));
}
Vector3f ConstructionHost::CameraForward() const { return camRot_ * Vector3f::forward(); }

// Camera.ScreenPointToRay
void ConstructionHost::ScreenRay(const Vector3f& screen, double o[3], double d[3]) const {
    const double w = InputEnvironment::screenWidth, h = InputEnvironment::screenHeight;
    const double t = dotnet::Math::Tan(fov_ * 0.5 * 3.14159265358979323846 / 180.0);
    const Vector3f local(static_cast<float>((2.0 * screen.x / w - 1.0) * t * (w / h)), static_cast<float>((2.0 * screen.y / h - 1.0) * t), 1.0f);
    const Vector3f v = (camRot_ * local).normalized();
    const Vector3f p = CameraPosition() + v * (nearClip_ * local.magnitude());
    o[0] = p.x, o[1] = p.y, o[2] = p.z;
    d[0] = v.x, d[1] = v.y, d[2] = v.z;
}

Vector3f ConstructionHost::WorldToScreen(const Vector3f& world) const {
    const Vector3f rel = world - CameraPosition();
    const Vector3f v = Quaternionf(-camRot_.x, -camRot_.y, -camRot_.z, camRot_.w) * rel;
    const double w = InputEnvironment::screenWidth, h = InputEnvironment::screenHeight;
    const double t = dotnet::Math::Tan(fov_ * 0.5 * 3.14159265358979323846 / 180.0);
    const double z = v.z == 0.0f ? 1e-9 : v.z;
    return Vector3f(static_cast<float>((v.x / (z * t * (w / h)) + 1.0) * 0.5 * w), static_cast<float>((v.y / (z * t) + 1.0) * 0.5 * h), v.z);
}

EditorRay ConstructionHost::MouseRay() const {
    double o[3], d[3];
    ScreenRay(InputEnvironment::Input().mousePosition(), o, d);
    EditorRay r;
    r.origin = Vector3f(static_cast<float>(o[0]), static_cast<float>(o[1]), static_cast<float>(o[2]));
    r.direction = Vector3f(static_cast<float>(d[0]), static_cast<float>(d[1]), static_cast<float>(d[2]));
    return r;
}

// ---- what the rays meet -----------------------------------------------------------------------------------------------------------

std::vector<Part*> ConstructionHost::Pickable(const Part* except) const {
    std::vector<Part*> out;
    for (Vessel* v : FlightGlobals::VesselsLoaded) {
        if (v == nullptr) continue;
        for (Part* p : v->parts)
            if (p != nullptr && p != except) out.push_back(p);
    }
    return out;
}

std::optional<EditorPickHit> ConstructionHost::PickPart(const EditorRay& ray, const Part* except) {
    return pick_->Raycast(ray, 10000.0f, kAllLayers, Pickable(except), [](Part&) { return 0; });
}

// The marker's Renderer.bounds against the ray through the held part's node, or that node inside them (as EditorLogic.checkAttach)
bool ConstructionHost::NodeIconUnderCursor(Part& part, AttachNode& node, const Vector3f& worldPoint) const {
    if (!camera_) return false;
    const Vector3f c = part.partTransform.TransformPoint(node.position);
    const double e = static_cast<double>(kNodeMarkerHalfSize) * (node.radius * (node.size == 0 ? 0.5 : static_cast<double>(node.size)));
    const double centre[3] = {c.x, c.y, c.z}, point[3] = {worldPoint.x, worldPoint.y, worldPoint.z};
    bool inside = true;
    for (int i = 0; i < 3; ++i) inside = inside && std::fabs(point[i] - centre[i]) <= e;
    if (inside) return true;
    double o[3], d[3], lo = 0.0, hi = 1e30;
    ScreenRay(WorldToScreen(worldPoint), o, d);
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

// The trigger contacts of the held part (Part.OnTriggerEnter, Part.cs:3871): a collider of a part, or of something else (nullptr). Asked of the
// physics world at the ghost's pose; Unity's layer matrix is not applied.
std::vector<Part*> ConstructionHost::HeldContacts(Part& held) {
    physics::PhysicsBubble& bubble = *scene_.bubble;
    std::vector<Part*> out;
    std::vector<physics::PhysicsWorld::ShapeOverlap> found;
    for (physics::PlacedShape s : PlacedColliders(scene_.partShapes(held), held.partTransform, false)) {
        s.position = bubble.PhysicsFromWorld(s.position);
        bubble.World().OverlapShapeShapes(s, physics::PhysicsWorld::kLayerAll, found);
        for (const physics::PhysicsWorld::ShapeOverlap& o : found) {
            Part* part = nullptr;
            bool isBody = false;
            for (const auto& b : bubble.Host().Bindings())
                if (b->ClusterOfBody(o.body) >= 0) part = b->PartAt(o.subShapeUserData), isBody = true;
            if (part == &held) continue;
            if (!isBody && bubble.Contacts().StaticInfo(o.userData).layer == 1) continue;
            out.push_back(part);
        }
    }
    return out;
}

// ---- the frame --------------------------------------------------------------------------------------------------------------------

void ConstructionHost::Poll() {
    const IInputDevice& in = InputEnvironment::Input();
    const Vector3f mouse = in.mousePosition();
    EVAConstructionEnvironment::mouseIsMoving = mouse.x != lastMouse_.x || mouse.y != lastMouse_.y;
    lastMouse_ = mouse;
    EVAConstructionEnvironment::pointerOverUI = scene_.pointerOverUI && scene_.pointerOverUI();
    Part* held = editor_.evaConstructionMode == ConstructionMode::Place ? editor_.SelectedPart() : nullptr;
    const auto hit = camera_ && !EVAConstructionEnvironment::pointerOverUI ? PickPart(MouseRay(), held) : std::nullopt;
    EVAConstructionEnvironment::hoveredPart = hit ? hit->part : nullptr;
    EVAConstructionEnvironment::mouseButtonUp0 = camera_ && in.GetMouseButtonUp(0);
    InventoryEnvironment::MODIFIER_KEY_DOWN = KeyHeld(GameSettings::MODIFIER_KEY);
    EditorEnvironment::Current().fineTweak = KeyHeld(GameSettings::Editor_fineTweak);
}

void ConstructionHost::Update() {
    controller_.Update();
    if (!Open()) {
        offset_.reset();
        rotate_.reset();
        handles_.clear();
        drag_ = -1;
        rotateKey_ = 0;
        highlightPart_ = nullptr;
        highlight_.clear();
        EVAConstructionEnvironment::hoveredPart = nullptr;
        EVAConstructionEnvironment::mouseButtonUp0 = false;
        editor_.FlushDestroyed();
        return;
    }
    Poll();
    tools_.Update(KeyDown(GameSettings::Editor_modePlace), KeyDown(GameSettings::Editor_modeOffset), KeyDown(GameSettings::Editor_modeRotate));
    SyncGizmos();
    const bool dragged = drag_ >= 0;
    UpdateGizmos();
    if (dragged || drag_ >= 0) EVAConstructionEnvironment::mouseButtonUp0 = false;  // the gizmo takes the click

    EVAConstructionModeEditor::UpdateInput in;
    in.snapToggleKeyDown = KeyDown(GameSettings::Editor_toggleAngleSnap);
    in.coordToggleKeyUp = GameSettings::Editor_coordSystem && GameSettings::Editor_coordSystem->GetKeyUp();
    in.pauseKeyDown = KeyDown(GameSettings::PAUSE);
    const std::pair<const std::shared_ptr<KeyBinding>*, EditorLogicBase::RotationKey> keys[] = {
        {&GameSettings::Editor_yawLeft, EditorLogicBase::RotationKey::YawLeft},     {&GameSettings::Editor_yawRight, EditorLogicBase::RotationKey::YawRight},
        {&GameSettings::Editor_rollLeft, EditorLogicBase::RotationKey::RollLeft},   {&GameSettings::Editor_rollRight, EditorLogicBase::RotationKey::RollRight},
        {&GameSettings::Editor_pitchUp, EditorLogicBase::RotationKey::PitchUp},     {&GameSettings::Editor_pitchDown, EditorLogicBase::RotationKey::PitchDown}};
    for (const auto& k : keys)
        if (KeyDown(*k.first)) in.rotationKey = k.second;
    if (rotateKey_ >= KSPCORE_CONSTRUCTION_YAW_LEFT && rotateKey_ <= KSPCORE_CONSTRUCTION_PITCH_DOWN) in.rotationKey = keys[rotateKey_ - 1].second;
    editor_.resetRotationKeyDown = KeyDown(GameSettings::Editor_resetRotation) || rotateKey_ == KSPCORE_CONSTRUCTION_ROTATE_RESET;
    rotateKey_ = 0;
    editor_.Update(in);
    editor_.resetRotationKeyDown = false;
    SyncGizmos();
    PlaceHandles();
}

void ConstructionHost::BeforeSave() {
    UIPartActionControllerInventory* inv = UIPartActionControllerInventory::Instance;
    Part* held = editor_.SelectedPart();
    if (held == nullptr || held->isAttached() || editor_.backedUpPart == nullptr || inv == nullptr || inv->currentInventorySlotClicked != nullptr) return;
    // as EVAConstructionModeEditor.OnConstructionMode(false) (EVAConstructionModeEditor.cs:1603)
    editor_.DestroyHeldPart();
    inv->ResetInventoryCacheValues();
    editor_.RestoreLastAttachedPart();
}

bool ConstructionHost::SetMode(int mode) {
    if (!Open() || mode < 0 || mode > 2) return false;
    const ConstructionMode want = static_cast<ConstructionMode>(mode);
    tools_.SetMode(want);
    return tools_.constructionMode == want;
}

void ConstructionHost::Effect(const std::string& name, Part* part) {
    if (name.rfind("audio:", 0) == 0) {
        if (scene_.soundCue) scene_.soundCue(name.substr(6));
    } else if (name.rfind("highlight:", 0) == 0) {
        const size_t end = name.find(':', 10);
        const std::string color = name.substr(10, end == std::string::npos ? end : end - 10);
        highlight_ = color == "default" ? std::string() : color;
        highlightPart_ = color == "default" ? nullptr : part;
    } else if (name == "part:CreateAttachJoint") {
        Moved(part);
    }
}

void ConstructionHost::Moved(Part* part) {
    if (part == nullptr || part->vessel == nullptr || part == part->vessel->rootPart) return;
    part->UpdateOrgPosAndRot(part->vessel->rootPart);
    if (physics::VesselPhysics* vp = scene_.bubble->Host().Find(*part->vessel)) vp->Repose(part);
    scene_.bubble->Host().RequestRebind(*part->vessel);
}

// ---- the gizmos (EditorGizmos/GizmoOffsetHandle.cs, GizmoRotateHandle.cs; the handles' geometry is the editor host's) ------------------

void ConstructionHost::SyncGizmos() {
    Part* p = editor_.SelectedPart();
    const bool wantOffset = editor_.gizmoOffsetActive && p != nullptr && p->vessel != nullptr;
    const bool wantRotate = editor_.gizmoRotateActive && p != nullptr && p->vessel != nullptr;
    if (!wantOffset || gizmoPart_ != p) offset_.reset();
    if (!wantRotate || gizmoPart_ != p) rotate_.reset();
    gizmoPart_ = p;
    if (!wantOffset && !wantRotate) return;
    EditorGizmos::GizmoHost h;
    h.transform = &p->partTransform;
    h.parent = p->parent != nullptr ? &p->parent->partTransform : nullptr;
    h.part = p;
    if (wantOffset) {
        if (!offset_) {
            offset_.emplace(EditorGizmos::GizmoOffset::Attach(
                h, p->fields.initRotation,
                [this](const Vector3f& d) {
                    Vector3f at = offset_->transform.position;
                    editor_.OnOffsetGizmoUpdate(d, at);
                    offset_->transform.position = at;
                    Moved(gizmoPart_);
                },
                [this](const Vector3f& d) {
                    editor_.OnOffsetGizmoUpdated(d);
                    Moved(gizmoPart_);
                }));
            Moved(p);  // the part is physicsless from here on (EVAConstructionModeEditor.cs:1561): it rides on its parent
        }
        if (offset_->CoordSpace() != editor_.gizmoOffsetSpace) offset_->SetCoordSystem(editor_.gizmoOffsetSpace);
        offset_->useGrid = InventoryEnvironment::VAB_USE_ANGLE_SNAP;
        if (!offset_->isDragging) offset_->transform.position = p->partTransform.position;
    } else {
        if (!rotate_) {
            rotate_.emplace(EditorGizmos::GizmoRotate::Attach(
                h, p->partTransform.position, p->fields.initRotation,
                [this](const Quaternionf& d) {
                    editor_.OnRotateGizmoUpdate(d, rotate_->transform.rotation, rotate_->HostRot0());
                    Moved(gizmoPart_);
                },
                [this](const Quaternionf& d) {
                    editor_.OnRotateGizmoUpdated(d);
                    Moved(gizmoPart_);
                }));
            rotate_->Start();
            Moved(p);
        }
        if (rotate_->CoordSpace() != editor_.gizmoRotateSpace) rotate_->SetCoordSystem(editor_.gizmoRotateSpace);
        rotate_->useAngleSnap = InventoryEnvironment::VAB_USE_ANGLE_SNAP;
        if (!rotate_->isDragging) rotate_->transform.position = p->partTransform.position;
    }
}

void ConstructionHost::PlaceHandles() {
    const size_t want = offset_ ? 6u : rotate_ ? 3u : 0u;
    if (handles_.size() != want) {
        handles_.assign(want, Handle{});
        drag_ = -1;
        for (size_t i = 0; i < want; ++i) {
            const size_t axis = offset_ ? i / 2 : i;
            const float sign = offset_ && i % 2 == 1 ? -1.0f : 1.0f;
            handles_[i].local = Vector3f(axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f);
        }
    }
    if (want == 0 || !camera_) return;
    const PartTransform& t = offset_ ? offset_->transform : rotate_->transform;
    const float dist = (t.position - CameraPosition()).magnitude();
    const Vector3f fwd = CameraForward();
    for (Handle& h : handles_) {
        h.direction = t.rotation * h.local;
        if (offset_) {
            h.position = t.position + h.direction * (kHandleDistance * dist);
            h.radius = kHandleRadius * dist;
            h.visible = h.dragged || !(Vector3f::Dot(h.position - t.position, fwd) > 0.0f);  // GizmoOffset.cs:131 LateUpdate
        } else {
            h.position = t.position;
            h.radius = kHandleDistance * dist;
        }
    }
}

int ConstructionHost::HandleUnderMouse() {
    double o[3], d[3];
    ScreenRay(InputEnvironment::Input().mousePosition(), o, d);
    int best = -1;
    double bestT = 1e30;
    const auto test = [&](int i, const Vector3f& c, double radius) {  // a sphere of `radius` about c on the ray
        const double m[3] = {c.x - o[0], c.y - o[1], c.z - o[2]};
        const double t = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
        const double q = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] - t * t;
        if (t > 0.0 && q <= radius * radius && t < bestT) {
            bestT = t;
            best = i;
        }
    };
    constexpr int kSegments = 72;
    for (size_t i = 0; i < handles_.size(); ++i) {
        const Handle& h = handles_[i];
        if (!h.visible) continue;
        if (offset_) {
            test(static_cast<int>(i), h.position, h.radius);
            continue;
        }
        // the ring as a chain of spheres
        const PartTransform& t = rotate_->transform;
        const double tube = std::max(static_cast<double>(kHandleRadius) * 0.5 * (t.position - CameraPosition()).magnitude(), h.radius * 3.1416 / kSegments);
        const Vector3f u = t.rotation * Vector3f(h.local.y, h.local.z, h.local.x), v = t.rotation * Vector3f(h.local.z, h.local.x, h.local.y);
        for (int k = 0; k < kSegments; ++k) {
            const double a = 2.0 * 3.14159265358979323846 * k / kSegments;
            test(static_cast<int>(i), h.position + u * static_cast<float>(dotnet::Math::Cos(a) * h.radius) + v * static_cast<float>(dotnet::Math::Sin(a) * h.radius), tube);
        }
    }
    return best;
}

void ConstructionHost::EndDrag() {
    if (drag_ < 0) return;
    if (offset_ && offset_->isDragging) offset_->OnHandleMoveEnd();                               // GizmoOffsetHandle.cs:82
    if (rotate_ && rotate_->isDragging) rotate_->OnHandleRotateEnd(handleAxis0_, dAngle_);
    if (drag_ < static_cast<int>(handles_.size())) handles_[static_cast<size_t>(drag_)].dragged = false;
    drag_ = -1;
}

void ConstructionHost::UpdateGizmos() {
    PlaceHandles();
    if ((!offset_ && !rotate_) || !camera_) {
        drag_ = -1;
        return;
    }
    const IInputDevice& in = InputEnvironment::Input();
    const Vector3f mouse = in.mousePosition();
    // the point of the mouse on the rotation plane; false: the ray does not meet it
    const auto onPlane = [&](Vector3f& out) {
        const EditorRay ray = MouseRay();
        const float den = Vector3f::Dot(ray.direction, planeNormal_);
        const float num = Vector3f::Dot(rotate_->transform.position - ray.origin, planeNormal_);
        if (std::fabs(den) < 1e-9f || num / den <= 0.0f) return false;
        out = ray.origin + ray.direction * (num / den);
        return true;
    };
    if (drag_ < 0) {
        const int over = EVAConstructionEnvironment::pointerOverUI ? -1 : HandleUnderMouse();
        for (size_t i = 0; i < handles_.size(); ++i) handles_[i].hovered = static_cast<int>(i) == over;
        if (over < 0 || !in.GetMouseButtonDown(0)) return;
        Handle& h = handles_[static_cast<size_t>(over)];
        if (offset_) {  // GizmoOffsetHandle.cs:60 On_MouseDown
            handlePos0_ = h.position;
            handleAxis0_ = handlePos0_ - offset_->transform.position;
            mouse0_ = mouse;
            const Vector3f a = WorldToScreen(h.position), b = WorldToScreen(offset_->transform.position);
            const Vector2f axis(a.x - b.x, a.y - b.y);
            if (!(axis.magnitude() > 1.0f)) return;  // the axis points at the camera: C# divides by about zero here
            pixel2World_ = handleAxis0_.magnitude() / axis.magnitude();
            offset_->OnHandleMoveStart();
        } else {        // GizmoRotateHandle.cs On_MouseDown
            handleAxis0_ = h.direction;
            planeNormal_ = handleAxis0_ * Mathf::Sign(0.0f - Vector3f::Dot(handleAxis0_, CameraForward()));
            if (!onPlane(v0_)) return;
            dAngle_ = 0.0f;
            rotate_->OnHandleRotateStart();
        }
        drag_ = over;
        h.dragged = true;
        return;
    }
    Handle& h = handles_[static_cast<size_t>(drag_)];
    if (!in.GetMouseButton(0)) {
        EndDrag();
        return;
    }
    if (offset_) {  // :70 On_MouseDrag
        const Vector3f a = WorldToScreen(h.position), b = WorldToScreen(offset_->transform.position);
        const Vector2f axis(a.x - b.x, a.y - b.y);
        const float len = axis.magnitude();
        if (len > 0.0f) {
            const Vector2f m(mouse.x - mouse0_.x, mouse.y - mouse0_.y);
            float dOffset = f32store((fx(m.x) * fx(axis.x) + fx(m.y) * fx(axis.y)) / fx(len) * fx(pixel2World_));
            if (offset_->useGrid) dOffset -= CsRem(dOffset, offset_->SnapInterval());
            offset_->OnHandleMove(handleAxis0_.normalized(), dOffset);
        }
    } else {
        Vector3f p;
        if (onPlane(p)) {
            const Vector3f c = rotate_->transform.position;
            float a = UtilMath::WrapAround(KSPUtil::BearingDegrees((c - v0_).normalized(), (c - p).normalized(), handleAxis0_), 0.0f, 360.0f);
            if (a == a) {
                if (rotate_->useAngleSnap) a -= CsRem(a, rotate_->SnapDegrees());
                dAngle_ = a;
                rotate_->OnHandleRotate(handleAxis0_, dAngle_);
            }
        }
    }
}

// ---- what the shell draws ---------------------------------------------------------------------------------------------------------

bool ConstructionHost::View(kspcore_construction_view& out) {
    text_.clear();
    viewHandles_.clear();
    viewNodes_.clear();
    const uint32_t size = out.struct_size;
    kspcore_construction_view v{};
    v.struct_size = sizeof v;
    v.held_part_name = v.held_title = v.highlight = "";
    v.open = Open() ? 1u : 0u;
    v.mode = static_cast<int32_t>(editor_.evaConstructionMode);
    v.angle_snap = InventoryEnvironment::VAB_USE_ANGLE_SNAP ? 1u : 0u;
    Vessel* active = FlightGlobals::ActiveVessel;
    if (active != nullptr && active->evaController != nullptr) {
        if (auto* k = dynamic_cast<KerbalEVA*>(active->evaController)) v.welding = k->fsm && (k->fsm->CurrentState() == k->st_weld || k->fsm->CurrentState() == k->st_weldAcquireHeading) ? 1u : 0u;
    }
    const Vector3d centre = BodyCentre();
    const Vector3f origin = active != nullptr ? active->vesselTransform.position : Vector3f();
    const Vector3d originRel = Vector3d(origin) - centre;
    v.origin[0] = originRel.x, v.origin[1] = originRel.y, v.origin[2] = originRel.z;
    const auto at = [&](const Vector3f& world, double to[3]) {
        const Vector3d r = Vector3d(world) - centre;
        to[0] = r.x, to[1] = r.y, to[2] = r.z;
    };
    UIPartActionControllerInventory* inv = UIPartActionControllerInventory::Instance;
    Part* selected = editor_.SelectedPart();
    const bool place = editor_.evaConstructionMode == ConstructionMode::Place;
    Part* held = inv != nullptr ? inv->CurrentCargoPart() : nullptr;
    if (held == nullptr && place && v.open != 0u) held = selected;
    if (held != nullptr) {
        v.held = 1u;
        v.held_id = IdOf(held);
        if (held->partInfo != nullptr) {
            v.held_part_name = Keep(held->partInfo->name);
            v.held_title = Keep(held->partInfo->title);
            v.held_model_id = GameProcess::ModelId(held->partInfo->name);
        }
        at(held->partTransform.position, v.held_position);
        const Quaternionf& r = held->partTransform.rotation;
        v.held_rotation[0] = r.x, v.held_rotation[1] = r.y, v.held_rotation[2] = r.z, v.held_rotation[3] = r.w;
        auto* cargo = dynamic_cast<ModuleCargoPart*>(held->FindModuleOfClass("ModuleCargoPart"));
        const float mass = cargo != nullptr ? cargo->MassForWeightTesting() : held->fields.mass;
        v.held_mass = f32store(fx(mass) + fx(held->GetResourceMass()));
        v.too_heavy = EVAConstructionUtil::IsUnderConstructionWeightLimit(*held) ? 0u : 1u;
        if (v.open != 0u && place && selected == held) {
            const bool can = v.too_heavy == 0u;
            v.attach = can && editor_.attachmentPossible && !editor_.attachmentNull ? 1u : 0u;
            v.valid = can && (v.attach != 0u || editor_.IsPlacementValid()) ? 1u : 0u;
            v.on_ground = editor_.isPlacementOnGround ? 1u : 0u;
            if (v.attach != 0u && editor_.attachment.potentialParent != nullptr) {
                v.attach_parent_id = IdOf(editor_.attachment.potentialParent);
                v.attach_mode = static_cast<int32_t>(editor_.attachment.mode);
            }
        }
    }
    if (!place && selected != nullptr) v.selected_id = IdOf(selected);
    v.hovered_id = v.open != 0u ? IdOf(EVAConstructionEnvironment::hoveredPart) : 0u;
    if (v.open != 0u && highlightPart_ != nullptr && (highlightPart_ == held || highlightPart_ == selected)) {
        v.highlight_id = IdOf(highlightPart_);
        v.highlight = Keep(highlight_);
    }

    if (offset_ || rotate_) {
        const PartTransform& t = offset_ ? offset_->transform : rotate_->transform;
        v.gizmo = offset_ ? KSPCORE_EDITOR_GIZMO_OFFSET : KSPCORE_EDITOR_GIZMO_ROTATE;
        const UnityEngine::Space space = offset_ ? editor_.gizmoOffsetSpace : editor_.gizmoRotateSpace;
        v.space = space == UnityEngine::Space::Self ? KSPCORE_EDITOR_SPACE_SELF : KSPCORE_EDITOR_SPACE_WORLD;
        at(t.position, v.gizmo_position);
        v.gizmo_rotation[0] = t.rotation.x, v.gizmo_rotation[1] = t.rotation.y, v.gizmo_rotation[2] = t.rotation.z, v.gizmo_rotation[3] = t.rotation.w;
        for (const Handle& h : handles_) {
            kspcore_editor_gizmo_handle g{};
            g.struct_size = sizeof g;
            g.axis = static_cast<int32_t>(viewHandles_.size());
            const Vector3f rel = h.position - origin;
            g.direction[0] = h.direction.x, g.direction[1] = h.direction.y, g.direction[2] = h.direction.z;
            g.position[0] = rel.x, g.position[1] = rel.y, g.position[2] = rel.z;
            g.radius = h.radius;
            g.visible = h.visible;
            g.hovered = h.hovered;
            g.dragged = h.dragged;
            viewHandles_.push_back(g);
        }
    }

    if (v.open != 0u && place && selected != nullptr) {
        std::vector<Part*> parts{selected};
        for (Vessel* vessel : editor_.attachVessels)
            for (Part* p : vessel->parts)
                if (p != selected) parts.push_back(p);
        for (Part* p : parts) {
            for (const AttachNode& n : p->attachNodes) {
                if (!editor_.HasNodeIcon(&n)) continue;
                kspcore_editor_node e{};
                e.struct_size = sizeof e;
                e.part_id = IdOf(p);
                e.node_id = Keep(n.id);
                e.kind = n.nodeType == AttachNodeType::Dock ? KSPCORE_EDITOR_NODE_DOCK : KSPCORE_EDITOR_NODE_STACK;
                const Vector3f pos = p->partTransform.TransformPoint(n.position) - origin;
                const Vector3f dir = p->partTransform.TransformDirection(n.orientation).normalized();
                e.position[0] = pos.x, e.position[1] = pos.y, e.position[2] = pos.z;
                e.direction[0] = dir.x, e.direction[1] = dir.y, e.direction[2] = dir.z;
                e.scale = f32store(fx(n.radius) * (n.size == 0 ? 0.5 : static_cast<double>(n.size)));
                e.color[1] = e.color[3] = 1.0f;
                viewNodes_.push_back(e);
            }
        }
    }
    v.gizmo_handle_count = static_cast<uint32_t>(viewHandles_.size());
    v.gizmo_handles = viewHandles_.data();
    v.node_count = static_cast<uint32_t>(viewNodes_.size());
    v.nodes = viewNodes_.data();
    std::memcpy(&out, &v, std::min<size_t>(size, sizeof v));
    out.struct_size = size;
    return true;
}

}  // namespace ksp::host
