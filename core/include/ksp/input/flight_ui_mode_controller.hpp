// WP-FIX-24: the mode logic of FlightUIModeController.cs (staging / docking / map / maneuver). The panels that slide in and out are the shell's.
// The mode itself lives in FlightUIModeControllerSeam (input_binding.hpp), where InputBinding.CompareSwitchState reads it.
#pragma once

#include <functional>

#include "ksp/input/input_binding.hpp"

namespace ksp {

class FlightUIModeController {
public:
    static inline FlightUIModeController* Instance = nullptr;

    std::function<bool()> mapIsEnabled;  // MapView.MapIsEnabled; unset: false
    bool disableManNodeEditor = false;

    FlightUIModeController() = default;
    ~FlightUIModeController();
    FlightUIModeController(const FlightUIModeController&) = delete;
    FlightUIModeController& operator=(const FlightUIModeController&) = delete;

    void Start();                                  // :194 (the mode part), :157 Awake
    FlightUIMode Mode() const { return FlightUIModeControllerSeam::mode; }
    FlightUIMode LastMode() const { return lastMode_; }
    void SetMode(FlightUIMode mode);               // :451
    void SetLastMode() { SetMode(lastMode_); }     // :509
    void OnStagingPress();                         // :307
    void OnDockingPress();                         // :327
    void OnManeuverPress();                        // :367
    void Update();                                 // :424

private:
    void OnMapViewEnter();                         // :387
    void OnMapViewExit();                          // :397
    void OnManNodeSelected();                      // :416

    FlightUIMode lastMode_ = FlightUIMode::STAGING;
    bool changed_ = false;  // OnFlightUIModeChanged is due (:189: after the panels' transition)
    bool started_ = false;
};

}  // namespace ksp
