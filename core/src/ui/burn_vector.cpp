// WP-UE-04c: see ksp/ui/burn_vector.hpp.
#include "ksp/ui/burn_vector.hpp"

#include <cmath>
#include <limits>

#include "ksp/career/format.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/ui/hud_host.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/delta_v.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

namespace {

constexpr double kEpsilon = 1E-10;  // NavBallBurnVector.cs:78

// the delta-v of a stage as the class picks it (NavBallBurnVector.cs:387, :469); `runningActive` as :469 sets it
double StageDeltaV(const BurnInput& in, const BurnStage& s, bool& runningActive) {
    runningActive = in.mainThrottle > 0.0f && in.currentStage <= s.stage;
    return static_cast<double>(runningActive ? s.dvActual : (in.atmDensity > 0.0 ? s.dvAsl : s.dvVac));
}

// NavBallBurnVector.cs:117 (Format of burnBeforePercent's label
std::string PercentText(int percent) { return Localizer::Format("#autoLOC_8002209", {std::to_string(percent)}); }

}  // namespace

// NavBallBurnVector.cs:108 Awake, :128 Start
void BurnReadouts::Awake(float deltaVBurnPercentage) {
    *this = BurnReadouts{};
    // (int)Math.Round((double)(percentage * 100f) / 10.0) * 10
    burnBeforePercent = static_cast<int>(dotnet::Math::Round(fx(f32store(fx(deltaVBurnPercentage) * 100.0)) / 10.0)) * 10;
    percentText = PercentText(burnBeforePercent);
    nodeDeltaV_ = std::numeric_limits<double>::max();
}

// NavBallBurnVector.cs:173
bool BurnReadouts::LateUpdate(const BurnInput& in) {
    if (!in.ready) return false;
    if (!(in.hasNode && in.navBallExpanded)) {  // :262
        shown = false;
        sbtShown = burnBeforeShown = false;
        redGaugeActive = false;
        ClearStageMarkers();
        startBurnIn = 0.0;
        nodeDeltaV_ = std::numeric_limits<double>::max();
        return false;
    }
    if (!shown) {  // :181
        shown = true;
        sbtShown = burnBeforeShown = in.extendedBurnTime;
        percentButtonsInteractable = in.extendedBurnTime;
    } else {  // onGameSettingsApplied (:139), applied here every frame
        sbtShown = burnBeforeShown = percentButtonsInteractable = in.extendedBurnTime;
    }
    dVremaining_ = static_cast<double>(in.burnVector.ToVector3f().magnitude());  // :196-197
    gaugeValue = f32store(dVremaining_);
    if (std::abs(nodeDeltaV_ - in.nodeDeltaV) > kEpsilon) {  // :199
        nodeDeltaVChanged_ = true;
        nodeDeltaV_ = in.nodeDeltaV;
        gaugeMax = f32store(nodeDeltaV_);
        if (in.hasDeltaV && in.deltaVReady) {
            for (BurnStageMarker& m : markers) {
                m.maxValue = gaugeMax;
                m.value = fx(m.maxValue) - (fx(m.maxValue) - nodeDeltaV_) - m.stageDV;
            }
        }
    }
    if (in.hasDeltaV) {
        const double num = (in.mainThrottle > 0.0f && in.currentStage <= in.lastStage)
                               ? in.totalDvActual
                               : (in.atmDensity > 0.0 ? in.totalDvAsl : in.totalDvVac);  // :218
        if (std::abs(vesselTotalDeltaV_ - num) > kEpsilon) {
            vesselDeltaVChanged_ = true;
            vesselTotalDeltaV_ = num;
        }
        if (!in.simulationRunning && in.deltaVReady) {  // :224
            estimatedBurnTime = CalculateBurnTime(in);
            UpdateDVStageMarkers(in);
        }
    }
    accuracy = f32store(1.0 - fx(gaugeValue) / fx(gaugeMax));  // :230
    acceptShown = accuracy > 0.99f;
    dismissShown = !acceptShown;
    dismissInteractable = true;
    UpdateBurnUIText(in);
    // AutoStepNodes' test, NavBallBurnVector.cs:548
    const bool autoStep = in.hasSecondNode && std::abs(in.now - in.nodeUT) > std::abs(in.now - in.secondNodeUT);
    warpToInteractable = startBurnIn > static_cast<double>(in.warpToMargin) && in.warpToUnlocked;  // :261
    return autoStep;
}

// NavBallBurnVector.cs:487
double BurnReadouts::CalculateBurnTime(const BurnInput& in) {
    float num = 0.0f;
    double num2 = 0.0;
    startBurnTime = 0.0;
    float num3 = 0.0f;
    enoughDeltaV = false;
    bool flag = false;
    float num4 = 0.0f;
    if (burnBeforePercent != 0 && burnBeforePercent != 100) {
        num4 = f32store(fx(f32store(dVremaining_)) * fx(static_cast<float>(burnBeforePercent)) / 100.0);
    } else {
        flag = true;
    }
    for (size_t i = 0; i < in.stages.size(); i++) {
        const BurnStage& stage = in.stages[i];
        bool runningActive = false;
        const double num5 = StageDeltaV(in, stage, runningActive);
        if (!enoughDeltaV) {
            if (fx(num) + num5 > dVremaining_) {
                num2 += in.timeRequired(i, runningActive, f32store(fx(f32store(dVremaining_)) - fx(num)));
                enoughDeltaV = true;
            } else {
                num = f32store(fx(num) + fx(f32store(num5)));
                num2 += stage.stageBurnTime;
            }
        }
        if (!flag) {
            if (fx(num3) + fx(f32store(num5)) > fx(num4)) {
                startBurnTime += in.timeRequired(i, runningActive, f32store(fx(num4) - fx(num3)));
                flag = true;
            } else {
                num3 = f32store(fx(num3) + fx(f32store(num5)));
                startBurnTime += stage.stageBurnTime;
            }
        }
        if (enoughDeltaV && flag) break;
    }
    return num2;
}

// NavBallBurnVector.cs:388
void BurnReadouts::UpdateDVStageMarkers(const BurnInput& in) {
    if (nodeDeltaVChanged_ || vesselDeltaVChanged_) {
        if (vesselTotalDeltaV_ < nodeDeltaV_) {
            redGaugeActive = true;
            redGaugeMax = f32store(nodeDeltaV_);
            redGaugeValue = f32store(fx(redGaugeMax) - (fx(redGaugeMax) - fx(gaugeValue)) - fx(f32store(vesselTotalDeltaV_)));
        } else {
            redGaugeActive = false;
        }
        nodeDeltaVChanged_ = false;
        vesselDeltaVChanged_ = false;
    }
    if (in.stages.empty()) {
        ClearStageMarkers();
        return;
    }
    double num = dVremaining_;
    double num2 = 0.0;
    size_t num3 = 0;
    stagesProcessed_.clear();
    while (!(num <= 0.0) && num3 < in.stages.size()) {
        const BurnStage& stage = in.stages[num3];
        bool runningActive = false;
        const double num5 = StageDeltaV(in, stage, runningActive);
        if (num5 <= 0.0) {
            num3++;
            continue;
        }
        num -= num5;
        BurnStageMarker* val = nullptr;
        for (BurnStageMarker& m : markers)
            if (m.stage == stage.stage) val = &m;
        if (val == nullptr) {
            markers.push_back({});
            val = &markers.back();
            val->stage = stage.stage;
        }
        val->maxValue = gaugeMax;
        num2 += num5;
        if (std::abs(num2 - val->stageDV) > kEpsilon) {
            val->stageDV = num2;
            val->value = fx(f32store(fx(val->maxValue) - (fx(val->maxValue) - fx(gaugeValue)))) - num2;
        }
        val->label = std::to_string(stage.stage);
        val->offsetMarker = stage.stage != in.lowestStageWithDeltaV && num > 0.0;
        stagesProcessed_.push_back(stage.stage);
        num3++;
    }
    // RemoveRemainingStageMarkers, NavBallBurnVector.cs:563
    std::erase_if(markers, [this](const BurnStageMarker& m) {
        for (int s : stagesProcessed_)
            if (s == m.stage) return false;
        return true;
    });
}

// NavBallBurnVector.cs:326 (readoutText is NavBallBurnVector::LateUpdate's)
void BurnReadouts::UpdateBurnUIText(const BurnInput& in) {
    ebtText = in.estimateColors && !enoughDeltaV ? "<color=#FF0000>" : "<color=#98EE00>";
    std::string text2;
    if (std::isinf(estimatedBurnTime)) {
        text2 = Localizer::Format("#autoLOC_258912");
    } else if (estimatedBurnTime > 1.0) {
        text2 = KSPUtil::PrintTime(estimatedBurnTime, 2, false);
    } else if (estimatedBurnTime < 1.0 && estimatedBurnTime > 0.0) {
        text2 = !(estimatedBurnTime < 0.10000000149011612)
                    ? career::FormatNumber(estimatedBurnTime, "0.0") + Localizer::Format("#autoLOC_6002317")
                    : "0.1" + Localizer::Format("#autoLOC_6002317");
    }
    ebtText += Localizer::Format("#autoLOC_460808", {text2});
    ebtText += "</color>";
    tdnText = Localizer::Format("#autoLOC_460809", {KSPUtil::PrintTime(in.now - in.nodeUT, 3, true)});
    if (burnBeforePercent == 0) {
        startBurnIn = in.nodeUT - in.now;
    } else if (burnBeforePercent == 100) {
        startBurnIn = in.nodeUT - in.now - estimatedBurnTime;
    } else {
        startBurnIn = in.nodeUT - in.now - startBurnTime;
    }
    if (!in.timeColors) {
        sbtText = "<color=#98EE00>";
    } else if (startBurnIn <= 0.0 && in.mainThrottle <= 0.0f) {
        sbtText = "<color=#FF0000>";
    } else if (startBurnIn > 0.0 && startBurnIn < 10.0) {
        sbtText = "<color=#FF9600>";
    } else {
        sbtText = "<color=#98EE00>";
    }
    sbtText += Localizer::Format("#autoLOC_8002210", {KSPUtil::PrintTime(startBurnIn, 2, false)}) + "</color>";
}

// NavBallBurnVector.cs:577 btnPercentMinusClick (GameSettings.SaveGameSettingsOnly is the host's)
void BurnReadouts::PercentMinus(float& percentage) {
    if (burnBeforePercent <= 0) return;
    burnBeforePercent -= 10;
    percentage = f32store(fx(static_cast<float>(burnBeforePercent)) / 100.0);
    percentText = PercentText(burnBeforePercent);
}

// NavBallBurnVector.cs:588 btnPercentPlusClick
void BurnReadouts::PercentPlus(float& percentage) {
    if (burnBeforePercent > 90) return;
    burnBeforePercent += 10;
    percentage = f32store(fx(static_cast<float>(burnBeforePercent)) / 100.0);
    percentText = PercentText(burnBeforePercent);
}

// NavBallBurnVector.cs:173-260
void GatherBurnInput(BurnInput& in, bool ready) {
    in.ready = ready;
    in.hasNode = in.hasSecondNode = in.hasDeltaV = false;
    in.stages.clear();
    in.timeRequired = nullptr;
    Vessel* v = FlightGlobals::ActiveVessel;
    if (!ready || v == nullptr || v->patchedConicSolver == nullptr || v->patchedConicSolver->maneuverNodes.empty()) return;
    const std::vector<std::shared_ptr<ManeuverNode>>& nodes = v->patchedConicSolver->maneuverNodes;
    const ManeuverNode& node = *nodes[0];
    in.hasNode = true;
    in.burnVector = nodes[0]->GetBurnVector(node.patch.get());
    in.nodeDeltaV = node.DeltaV.magnitude();
    in.nodeUT = node.UT;
    in.now = Planetarium::GetUniversalTime();
    if (nodes.size() > 1) {
        in.hasSecondNode = true;
        in.secondNodeUT = nodes[1]->UT;
    }
    in.mainThrottle = v->ctrlState.mainThrottle;
    in.currentStage = StageManager::CurrentStage();
    in.lastStage = StageManager::LastStage();
    in.atmDensity = v->atmDensity;
    in.extendedBurnTime = GameSettings::EXTENDED_BURNTIME;
    in.estimateColors = GameSettings::DELTAV_BURN_ESTIMATE_COLORS;
    in.timeColors = GameSettings::DELTAV_BURN_TIME_COLORS;
    in.warpToMargin = GameSettings::WARP_TO_MANNODE_MARGIN;
    in.warpToUnlocked = InputLockManager::GetControlLock("TimeWarpTo") == ControlTypes::None;
    VesselDeltaV* dv = Sources().deltaV;
    if (dv == nullptr) return;
    in.hasDeltaV = true;
    in.deltaVReady = dv->IsReady();
    in.simulationRunning = dv->SimulationRunning();
    in.totalDvActual = dv->TotalDeltaVActual();
    in.totalDvAsl = dv->TotalDeltaVASL();
    in.totalDvVac = dv->TotalDeltaVVac();
    in.lowestStageWithDeltaV = dv->lowestStageWithDeltaV;
    if (in.simulationRunning || !in.deltaVReady) return;
    auto infos = dv->OperatingStageInfo();
    in.stages.reserve(infos.size());
    for (const auto& i : infos) in.stages.push_back({i->stage, i->deltaVinVac, i->deltaVatASL, i->deltaVActual, i->stageBurnTime});
    in.timeRequired = [infos = std::move(infos)](size_t index, bool runningActive, float deltaV) {
        return infos[index]->CalculateTimeRequiredDV(runningActive, deltaV);
    };
}

}  // namespace ksp::ui
