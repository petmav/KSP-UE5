// WP-FIX-24: FlightUIModeController.cs, the mode logic.
#include "ksp/input/flight_ui_mode_controller.hpp"

#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/staging/stage_manager.hpp"

namespace ksp {

namespace {
constexpr const char* kStageDockInMap = "stageDockInMap";
}

// FlightUIModeController.cs:194 Start: from MAPMODE to STAGING, both modes STAGING (:157 is Awake)
void FlightUIModeController::Start() {
    Instance = this;
    FlightUIModeControllerSeam::present = true;
    events::GameEvents::OnMapEntered.Add(this, &FlightUIModeController::OnMapViewEnter);
    events::GameEvents::OnMapExited.Add(this, &FlightUIModeController::OnMapViewExit);
    events::GameEvents::onManeuverNodeSelected.Add(this, &FlightUIModeController::OnManNodeSelected);
    started_ = true;
    FlightUIModeControllerSeam::mode = FlightUIMode::MAPMODE;
    SetMode(FlightUIMode::STAGING);
    lastMode_ = FlightUIMode::STAGING;
}

// OnDestroy (line 258 of FlightUIModeController.cs)
FlightUIModeController::~FlightUIModeController() {
    if (!started_) return;
    events::GameEvents::OnMapEntered.Remove(this, &FlightUIModeController::OnMapViewEnter);
    events::GameEvents::OnMapExited.Remove(this, &FlightUIModeController::OnMapViewExit);
    events::GameEvents::onManeuverNodeSelected.Remove(this, &FlightUIModeController::OnManNodeSelected);
    if (Instance == this) {
        Instance = nullptr;
        FlightUIModeControllerSeam::present = false;
    }
}

// FlightUIModeController.cs:451
void FlightUIModeController::SetMode(FlightUIMode mode) {
    if (mode == Mode()) return;
    lastMode_ = Mode();
    FlightUIModeControllerSeam::mode = mode;
    if (mapIsEnabled && mapIsEnabled()) {
        if (mode == FlightUIMode::DOCKING) {
            InputLockManager::ClearControlLocks();  // :478: every lock, as written
            if (StageManager::Instance != nullptr && StageManager::Instance->Visible) InputLockManager::SetControlLock(ControlTypes::None, kStageDockInMap);
        } else if (mode == FlightUIMode::STAGING) {
            InputLockManager::SetControlLock(ControlTypes::None, kStageDockInMap);
        }
    } else if (mode != FlightUIMode::MAPMODE) {
        InputLockManager::RemoveControlLock(kStageDockInMap);
    }
    changed_ = true;
}

// FlightUIModeController.cs:307
void FlightUIModeController::OnStagingPress() {
    if (!InputLockManager::IsUnlocked(ControlTypes::FLIGHTUIMODE)) return;
    if (Mode() == FlightUIMode::MAPMODE)
        SetMode(FlightUIMode::STAGING);
    else if (StageManager::Instance != nullptr)
        StageManager::Instance->ToggleStageStack();
}

// FlightUIModeController.cs:327
void FlightUIModeController::OnDockingPress() {
    if (!InputLockManager::IsUnlocked(ControlTypes::FLIGHTUIMODE)) return;
    SetMode(Mode() == FlightUIMode::DOCKING ? FlightUIMode::STAGING : FlightUIMode::DOCKING);
}

// FlightUIModeController.cs:367
void FlightUIModeController::OnManeuverPress() {
    if (!InputLockManager::IsUnlocked(ControlTypes::FLIGHTUIMODE)) return;
    const bool maneuver = Mode() == FlightUIMode::MANEUVER_INFO || Mode() == FlightUIMode::MANEUVER_EDIT;
    SetMode(maneuver ? FlightUIMode::STAGING : FlightUIMode::MANEUVER_INFO);
}

// FlightUIModeController.cs:387: the map mode, at once back to the mode before it
void FlightUIModeController::OnMapViewEnter() {
    SetMode(FlightUIMode::MAPMODE);
    SetLastMode();
}

// FlightUIModeController.cs:397
void FlightUIModeController::OnMapViewExit() {
    if (Mode() == FlightUIMode::MAPMODE && lastMode_ != FlightUIMode::MAPMODE) SetLastMode();
}

// FlightUIModeController.cs:416
void FlightUIModeController::OnManNodeSelected() {
    if (!disableManNodeEditor) SetMode(FlightUIMode::MANEUVER_EDIT);
}

// FlightUIModeController.cs:424, and :189 FinishedAllTransitionsCallback (here on the next frame: the panels and their times are the shell's)
void FlightUIModeController::Update() {
    if (changed_) {
        changed_ = false;
        events::GameEvents::OnFlightUIModeChanged.Fire(Mode());
    }
    if (InputLockManager::IsUnlocked(ControlTypes::FLIGHTUIMODE)) {
        if (GameSettings::UIMODE_STAGING->GetKeyDown()) OnStagingPress();
        if (GameSettings::UIMODE_DOCKING->GetKeyDown()) OnDockingPress();
    }
}

}  // namespace ksp
