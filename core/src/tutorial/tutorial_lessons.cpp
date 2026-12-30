// WP-57a: what the lessons share (tutorial_lessons.hpp).
#include "tutorial_lessons.hpp"

#include <algorithm>

#include "ksp/input/flight_input_handler.hpp"

namespace ksp::tutorial {

// DirectionTarget.cs, Update(direction)
void DirectionTarget::Point(const Vector3d& dir) {
    direction = dir;
    Vessel* v = lesson::Av();
    if (v == nullptr) return;
    const Vector3f at = v->GetTransform()->position;
    PositionTarget::Update(Vector3d(at.x, at.y, at.z) + 10000.0 * dir);
}

// DirectionTarget.cs, Update(v, pitch, heading, degrees: true)
void DirectionTarget::Point(Vessel& v, double pitch, double heading) {
    pitch = UtilMath::DegreesToRadians(pitch);
    heading = UtilMath::DegreesToRadians(heading);
    const Vector3d flat = dotnet::Math::Cos(heading) * v.north + dotnet::Math::Sin(heading) * v.east;
    Point(dotnet::Math::Cos(pitch) * flat + dotnet::Math::Sin(pitch) * v.up);
}

namespace lesson {

Vessel* Av() { return FlightGlobals::ActiveVessel; }

bool Exists(const Part* p) {
    if (p == nullptr) return false;
    for (const Vessel* v : FlightGlobals::Vessels)
        if (v != nullptr && std::find(v->parts.begin(), v->parts.end(), p) != v->parts.end()) return true;
    return false;
}

bool Exists(const PartModule* m) {
    if (m == nullptr) return false;
    for (const Vessel* v : FlightGlobals::Vessels) {
        if (v == nullptr) continue;
        for (Part* p : v->parts)
            if (p != nullptr && p->FindModuleImplementing([m](PartModule& x) { return &x == m; }) != nullptr) return true;
    }
    return false;
}

namespace {
bool Named(const Part& p, std::initializer_list<const char*> names) {
    if (p.partInfo == nullptr) return false;
    for (const char* n : names)
        if (p.partInfo->name == n) return true;
    return false;
}
}  // namespace

Part* FindPartFromEnd(Vessel& v, std::initializer_list<const char*> names) {
    for (size_t count = v.parts.size(); count-- > 0;)
        if (Named(*v.parts[count], names)) return v.parts[count];
    return nullptr;
}

Part* FindPart(Vessel& v, std::initializer_list<const char*> names) {
    for (Part* p : v.parts)
        if (Named(*p, names)) return p;
    return nullptr;
}

ModuleEngines* Engine(Part* p) {
    if (p == nullptr) return nullptr;
    return dynamic_cast<ModuleEngines*>(p->FindModuleImplementing([](PartModule& m) { return dynamic_cast<ModuleEngines*>(&m) != nullptr; }));
}

ModuleParachute* Chute(Part* p) {
    if (p == nullptr) return nullptr;
    return dynamic_cast<ModuleParachute*>(p->FindModuleImplementing([](PartModule& m) { return dynamic_cast<ModuleParachute*>(&m) != nullptr; }));
}

double ResourceAmount(Part& p, const char* resource) {
    PartResource* r = p.Resources.Get(resource);
    return r != nullptr ? r->amount : 0.0;
}

void Lock(ControlTypes types, const char* id) { InputLockManager::SetControlLock(types, id); }
void Unlock(const char* id) { InputLockManager::RemoveControlLock(id); }

ControlTypes AllBut(std::initializer_list<ControlTypes> keep) {
    ControlTypes all = ControlTypes::None;
    for (ControlTypes t : keep) all |= t;
    return ~all;
}

std::string Key(const std::shared_ptr<KeyBinding>& k) { return k ? k->name() : std::string(); }

bool InIvaMode() { return CameraManager::Instance != nullptr && CameraManager::Instance->currentCameraMode == CameraManager::CameraMode::IVA; }

bool OutOfInterior() {
    return CameraManager::Instance == nullptr || (CameraManager::Instance->currentCameraMode != CameraManager::CameraMode::Internal &&
                                                  CameraManager::Instance->currentCameraMode != CameraManager::CameraMode::IVA);
}

bool DockingUiMode() { return FlightUIModeController::Instance != nullptr && FlightUIModeController::Instance->Mode() == FlightUIMode::DOCKING; }

bool MapEnabled() { return CameraManager::Instance != nullptr && CameraManager::Instance->currentCameraMode == CameraManager::CameraMode::Map; }

bool Dead() { return Av() != nullptr && Av()->state == Vessel::State::DEAD; }

bool Aligned(Vessel& v, const DirectionTarget& target, float dot) {
    return Vector3f::Dot(target.direction.normalized().ToVector3f(), v.ReferenceTransform().up()) >= dot;
}

}  // namespace lesson

void FlightLesson::AddIvaBonusPage(const char* titleKey, const std::string& text) {
    ivaBonusPage = NewPage("ivaBonusPage", titleKey);
    TutorialPage* page = ivaBonusPage;
    OnEnter(page, [this, page] {
        page->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
        instructor.PlayEmote("anim_idle_lookAround");
    });
    SetDialog(page, {Label(text)});
    page->SetAdvanceCondition([this] {
        if (!lesson::OutOfInterior()) return false;
        DismissDisplay();
        return true;
    });
    Tutorial->AddState(page);
}

void FlightLesson::AddDockingBonusPage(const char* titleKey) {
    dockingCtrlBonusPage = NewPage("dockingCtrlBonusPage", titleKey);
    TutorialPage* page = dockingCtrlBonusPage;
    OnEnter(page, [this, page] {
        lesson::Lock(ControlTypes::STAGING, "flightTutorial");
        page->onAdvanceConditionMet.GoToStateOnEvent = Tutorial->lastPage;
        instructor.PlayEmote("anim_idle_lookAround");
    });
    SetDialog(page, {Label(Loc("#autoLOC_6005086"))});
    page->SetAdvanceCondition([this] {
        if (lesson::DockingUiMode()) return false;
        DismissDisplay();
        return true;
    });
    Tutorial->AddState(page);
}

void FlightLesson::AddIvaEvent() {
    KFSMEvent* ev = NewEvent("Found IVA Mode");
    ev->GoToStateOnEvent = ivaBonusPage;
    ev->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return lesson::InIvaMode(); });
    Tutorial->AddEventExcluding(ev, {ivaBonusPage});
}

void FlightLesson::AddDockingEvent() {
    KFSMEvent* ev = NewEvent("Found Docking Mode");
    ev->GoToStateOnEvent = dockingCtrlBonusPage;
    ev->OnCheckCondition = KFSMEventCondition::Lambda(this, [](KFSMState*) { return lesson::DockingUiMode(); });
    Tutorial->AddEventExcluding(ev, {dockingCtrlBonusPage, ivaBonusPage});
}

}  // namespace ksp::tutorial
