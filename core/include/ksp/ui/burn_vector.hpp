// WP-UE-04c: the maneuver burn read-outs of KSP/UI/Screens/Flight/NavBallBurnVector.cs beside the navball marker that
// ksp/ui/flight_hud.hpp holds: burn time, start-burn time with the burn-before percentage, the remaining delta-v bar and its
// stage markers, the accept / delete / warp-to button states. Plain inputs, so the gate can script them; GatherBurnInput
// (src/ui/burn_vector.cpp) fills them from the live flight.
//
// Not ported (prefab values that are not in the repository): the gauges' fill / needle geometry (HelixGauge, RotationalGauge), and
// with it the stage markers' clustering opacity, which compares their animated needle angles (NavBallBurnVector.cs:421-435).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"

namespace ksp {
class Vessel;
}

namespace ksp::ui {

// what the read-outs read of one DeltaVStageInfo of VesselDeltaV.OperatingStageInfo
struct BurnStage {
    int stage = 0;
    float dvVac = 0.0f, dvAsl = 0.0f, dvActual = 0.0f;
    double stageBurnTime = 0.0;
};

struct BurnInput {
    bool ready = true;               // FlightGlobals.ready
    bool hasNode = false;            // solver != null && solver.maneuverNodes.Count != 0
    bool navBallExpanded = true;     // navBallIsExpanded()
    Vector3d burnVector;             // maneuverNodes[0].GetBurnVector(patch)
    double nodeDeltaV = 0.0;         // maneuverNodes[0].DeltaV.magnitude
    double nodeUT = 0.0, now = 0.0;  // maneuverNodes[0].UT, Planetarium.GetUniversalTime()
    bool hasSecondNode = false;
    double secondNodeUT = 0.0;
    bool hasDeltaV = false, deltaVReady = false, simulationRunning = false;  // ActiveVessel.VesselDeltaV
    double totalDvActual = 0.0, totalDvAsl = 0.0, totalDvVac = 0.0;
    int lowestStageWithDeltaV = 0;
    std::vector<BurnStage> stages;   // OperatingStageInfo
    // DeltaVStageInfo.CalculateTimeRequiredDV of stages[index]
    std::function<double(size_t index, bool runningActive, float deltaV)> timeRequired;
    float mainThrottle = 0.0f;
    int currentStage = 0, lastStage = 0;  // StageManager.CurrentStage / LastStage
    double atmDensity = 0.0;
    // GameSettings
    bool extendedBurnTime = false, estimateColors = true, timeColors = true;
    float warpToMargin = 60.0f;
    bool warpToUnlocked = true;      // InputLockManager.GetControlLock("TimeWarpTo") == None
};

// a RotationalGaugeOffsetMarker of the delta-v gauge
struct BurnStageMarker {
    int stage = 0;
    double stageDV = 0.0;    // StageDV (the cumulated delta-v down to this stage)
    double value = 0.0;      // the argument of the last SetValue, on the gauge's 0..maxValue scale (unclamped)
    float maxValue = 0.0f;
    std::string label;       // stage.ToString()
    bool offsetMarker = false;  // ToggleOffsetMarker
};

class BurnReadouts {
public:
    // published state
    bool shown = false;              // the burn UI (deltaVGauge's GameObject)
    float gaugeValue = 0.0f, gaugeMax = 1.0f;         // deltaVGauge.currentValue / MaxValue
    bool redGaugeActive = false;                      // deltaVGaugeRed
    float redGaugeValue = 0.0f, redGaugeMax = 1.0f;
    double estimatedBurnTime = 0.0, startBurnTime = 0.0;
    double startBurnIn = 0.0;        // startBurn, also written to maneuverNodes[0].startBurnIn
    float accuracy = 0.0f;
    bool enoughDeltaV = false;
    std::string ebtText, tdnText, sbtText;
    bool sbtShown = false, burnBeforeShown = false;   // GameSettings.EXTENDED_BURNTIME
    bool percentButtonsInteractable = false;
    bool acceptShown = false, dismissShown = false, dismissInteractable = true;
    bool warpToInteractable = false;
    int burnBeforePercent = 0;
    std::string percentText;         // bbPercentText
    std::vector<BurnStageMarker> markers;

    void Awake(float deltaVBurnPercentage);   // NavBallBurnVector.cs:98 with Start (:120)
    // NavBallBurnVector.cs:173 LateUpdate without the marker vector (NavBallBurnVector::LateUpdate, ksp/ui/flight_hud.hpp).
    // Returns true when AutoStepNodes removes maneuverNodes[0].
    bool LateUpdate(const BurnInput& in);
    // the - / + buttons; `percentage` is GameSettings.DELTAV_BURN_PERCENTAGE
    void PercentMinus(float& percentage);     // :560
    void PercentPlus(float& percentage);      // :571
    void ClearStageMarkers() { markers.clear(); }  // :530; also OnVesselSwitch (:133)

private:
    double CalculateBurnTime(const BurnInput& in);                 // :444
    void UpdateDVStageMarkers(const BurnInput& in);                // :353
    void UpdateBurnUIText(const BurnInput& in);                    // :327

    double dVremaining_ = 0.0;
    bool nodeDeltaVChanged_ = true, vesselDeltaVChanged_ = false;
    double nodeDeltaV_ = 0.0, vesselTotalDeltaV_ = 0.0;
    std::vector<int> stagesProcessed_;
};

// The reads of LateUpdate from the live flight (the active vessel's solver and VesselDeltaV).
void GatherBurnInput(BurnInput& in, bool ready);

}  // namespace ksp::ui
