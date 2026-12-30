// WP-57a, private to src/tutorial: what the lessons read of the game (the C# reads these statics and components directly) and the
// three pages the flight lessons share.
#pragma once

#include <initializer_list>
#include <memory>
#include <string>

#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/math/util_math.hpp"
#include "ksp/input/flight_ui_mode_controller.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/orbit/position_target.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/tutorial/tutorial_scenario.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::tutorial {

// DirectionTarget.cs: a PositionTarget 10 km from the active vessel along a direction
class DirectionTarget : public PositionTarget {
public:
    Vector3d direction;
    DirectionTarget(const std::string& name, const std::string& displayName) : PositionTarget(name, displayName) {}
    ~DirectionTarget() override { FlightGlobals::ForgetTarget(this); }
    void Point(const Vector3d& dir);                                        // DirectionTarget.cs, Update(Vector3d)
    void Point(Vessel& v, double pitch, double heading);                    // DirectionTarget.cs, Update(v, pitch, heading, degrees: true)
};

namespace lesson {

Vessel* Av();                                             // FlightGlobals.ActiveVessel
bool Exists(const Part* p);                               // Unity's `p != null` of a destroyed part
bool Exists(const PartModule* m);
Part* FindPartFromEnd(Vessel& v, std::initializer_list<const char*> names);  // while (count-- > 0) ... partInfo.name
Part* FindPart(Vessel& v, std::initializer_list<const char*> names);          // parts.Find
ModuleEngines* Engine(Part* p);                           // Modules.GetModule<ModuleEngines>()
ModuleParachute* Chute(Part* p);
double ResourceAmount(Part& p, const char* resource);     // Resources[name].amount
void Lock(ControlTypes types, const char* id);
void Unlock(const char* id);
ControlTypes AllBut(std::initializer_list<ControlTypes> keep);              // ~(a | b | ...)
std::string Key(const std::shared_ptr<KeyBinding>& k);    // KeyBinding.name
bool InIvaMode();                                         // CameraManager.currentCameraMode == IVA
bool OutOfInterior();                                     // neither IVA nor Internal
bool DockingUiMode();                                     // FlightUIModeController.Instance.Mode == DOCKING
bool MapEnabled();                                        // MapView.MapIsEnabled
bool Dead();                                              // ActiveVessel.state == DEAD
bool Aligned(Vessel& v, const DirectionTarget& target, float dot);  // Vector3.Dot(target.direction.normalized, ReferenceTransform.up) >= dot

}  // namespace lesson

// WP-57b: what the other lessons build their pages with
class PagedLesson : public TutorialScenario {
public:
    using TutorialScenario::TutorialScenario;

protected:
    TutorialPage* Page(const std::string& name, const char* titleKey, std::vector<TutorialItem> items) {
        TutorialPage* p = NewPage(name, titleKey);
        p->dialog = TutorialDialog{p->name, std::move(items)};
        Tutorial->AddPage(p);
        return p;
    }
    TutorialItem Next(const char* key, std::function<bool()> enabled = {}) {
        return Button(Loc(key), [this] { Tutorial->GoToNextPage(); }, std::move(enabled));
    }
    // OnEnter: StopRepeatingEmote, then the emote ("" for none)
    void Emote(TutorialPage* page, const char* emote) {
        OnEnter(page, [this, emote] {
            instructor.StopRepeatingEmote();
            if (*emote != '\0') instructor.PlayEmote(emote);
        });
    }
};

// The flight lessons of Gene Kerman, with the pages they share
class FlightLesson : public TutorialScenario {
public:
    using TutorialScenario::TutorialScenario;

protected:
    TutorialPage* ivaBonusPage = nullptr;
    TutorialPage* dockingCtrlBonusPage = nullptr;

    void OnAssetSetup() override { instructorPrefabName = "Instructor_Gene"; }

    // "ivaBonusPage": shown while the camera is inside the craft, back to the page left (AddState, no forward page)
    void AddIvaBonusPage(const char* titleKey, const std::string& text);
    // "dockingCtrlBonusPage": shown while the staging area is in docking mode
    void AddDockingBonusPage(const char* titleKey);
    // "Found IVA Mode" and "Found Docking Mode" (AddEventExcluding); call after the states they exclude exist
    void AddIvaEvent();
    void AddDockingEvent();
};

}  // namespace ksp::tutorial
