// WP-UE-02: VesselDeltaV.cs, the flight scene's instance: Start's GameEvents, FixedUpdate / Update / CheckDirtyAndRun and the handlers.
// Not ported: onPartModuleAdjusterAdded / Removed and Mission.onNodeChangedVesselResources (mission adjusters have no flight host).
#include <algorithm>

#include "ksp/core/coroutine_host.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/vessel/delta_v.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {

using GE = events::GameEvents;

// C# VesselDeltaV.cs:187 (Start, the flight branch)
void VesselDeltaV::StartFlight() {
    Start();
    if (flightSubscribed_) return;
    flightSubscribed_ = true;
    GE::onVesselWasModified.Add(this, &VesselDeltaV::OnVesselWasModified);
    GE::onDockingComplete.Add(this, &VesselDeltaV::OnDockingComplete);
    GE::onVesselsUndocking.Add(this, &VesselDeltaV::OnVesselsUndocking);
    GE::onVesselChange.Add(this, &VesselDeltaV::OnVesselChange);
    GE::onVesselGoOffRails.Add(this, &VesselDeltaV::OnVesselGoOffRails);
    GE::onStageActivate.Add(this, &VesselDeltaV::OnStageActivate);
    GE::onEngineThrustPercentageChanged.Add(this, &VesselDeltaV::OnEngineThrustPercentageChanged);
    GE::StageManager::OnGUIStageSequenceModified.Add(this, &VesselDeltaV::OnGUIStageSequenceModified);
    GE::StageManager::OnStagingSeparationIndices.Add(this, &VesselDeltaV::OnStagingSeparationIndices);
    GE::StageManager::OnGUIStageAdded.Add(this, &VesselDeltaV::OnStagesChanged);
    GE::StageManager::OnGUIStageRemoved.Add(this, &VesselDeltaV::OnStagesChanged);
    GE::onMultiModeEngineSwitchActive.Add(this, &VesselDeltaV::OnMultiModeEngineSwitchActive);
    GE::onEngineActiveChange.Add(this, &VesselDeltaV::OnEngineActiveChange);
    GE::onPartResourceFlowStateChange.Add(this, &VesselDeltaV::OnPartResourceFlowStateChange);
    GE::onChangeEngineDVIncludeState.Add(this, &VesselDeltaV::OnChangeEngineDVIncludeState);
    GE::onPartCrossfeedStateChange.Add(this, &VesselDeltaV::OnPartCrossfeedStateChange);
    GE::onVesselSOIChanged.Add(this, &VesselDeltaV::OnSOIChanged);
}

// C# VesselDeltaV.cs:283 (OnDestroy)
void VesselDeltaV::UnsubscribeFlight() {
    if (!flightSubscribed_) return;
    flightSubscribed_ = false;
    GE::onVesselWasModified.Remove(this, &VesselDeltaV::OnVesselWasModified);
    GE::onDockingComplete.Remove(this, &VesselDeltaV::OnDockingComplete);
    GE::onVesselsUndocking.Remove(this, &VesselDeltaV::OnVesselsUndocking);
    GE::onVesselChange.Remove(this, &VesselDeltaV::OnVesselChange);
    GE::onVesselGoOffRails.Remove(this, &VesselDeltaV::OnVesselGoOffRails);
    GE::onStageActivate.Remove(this, &VesselDeltaV::OnStageActivate);
    GE::onEngineThrustPercentageChanged.Remove(this, &VesselDeltaV::OnEngineThrustPercentageChanged);
    GE::StageManager::OnGUIStageSequenceModified.Remove(this, &VesselDeltaV::OnGUIStageSequenceModified);
    GE::StageManager::OnStagingSeparationIndices.Remove(this, &VesselDeltaV::OnStagingSeparationIndices);
    GE::StageManager::OnGUIStageAdded.Remove(this, &VesselDeltaV::OnStagesChanged);
    GE::StageManager::OnGUIStageRemoved.Remove(this, &VesselDeltaV::OnStagesChanged);
    GE::onMultiModeEngineSwitchActive.Remove(this, &VesselDeltaV::OnMultiModeEngineSwitchActive);
    GE::onEngineActiveChange.Remove(this, &VesselDeltaV::OnEngineActiveChange);
    GE::onPartResourceFlowStateChange.Remove(this, &VesselDeltaV::OnPartResourceFlowStateChange);
    GE::onChangeEngineDVIncludeState.Remove(this, &VesselDeltaV::OnChangeEngineDVIncludeState);
    GE::onPartCrossfeedStateChange.Remove(this, &VesselDeltaV::OnPartCrossfeedStateChange);
    GE::onVesselSOIChanged.Remove(this, &VesselDeltaV::OnSOIChanged);
}

// C# VesselDeltaV.cs:234
void VesselDeltaV::FlightFixedUpdate(CoroutineScheduler& scheduler, int owner) { CheckFlightDirtyAndRun(scheduler, owner); }

// C# VesselDeltaV.cs:239
void VesselDeltaV::FlightUpdate(CoroutineScheduler& scheduler, int owner) {
    if (calcsDirty_ && FlightDriver::Pause()) CheckFlightDirtyAndRun(scheduler, owner);
}

// C# VesselDeltaV.cs:247 (CheckDirtyAndRun, the flight branch)
void VesselDeltaV::CheckFlightDirtyAndRun(CoroutineScheduler& scheduler, int owner) {
    if (!_doStockSimulation ||
        (_vessel != nullptr && (FlightGlobals::ActiveVessel == nullptr || FlightGlobals::ActiveVessel != _vessel || !FlightGlobals::ready || !_vessel->loaded)))
        return;
    if (vesselEventDelayTime_ > 0.0) {
        if (static_cast<double>(Time::time) - vesselEventDelayTime_ < static_cast<double>(DeltaVGameSettings::DELTAV_VESSEL_EVENT_DELAY_SECS)) return;
        SetCalcsDirty(true);
        vesselEventDelayTime_ = 0.0;
    }
    if (!SimulationRunning() && (calcsDirty_ || (DeltaVGameSettings::DELTAV_USE_TIMED_VESSELCALCS &&
                                                 static_cast<double>(Time::time) - flightLastFullUpdateTime_ >
                                                     static_cast<double>(DeltaVGameSettings::DELTAV_ALL_STAGES_UPDATE_SECS)))) {
        StartDelayedRun(scheduler, owner);
        return;
    }
    if (!simulationRunning_ && !calcsDirty_ &&
        static_cast<double>(Time::time) - flightLastStageUpdateTime_ > static_cast<double>(DeltaVGameSettings::DELTAV_ACTIVE_STAGE_UPDATE_SECS))
        SimulateFlightScene();
}

// C# VesselDeltaV.cs:264: `simulation = StartCoroutine(CallbackUtil.DelayedCallback(frames, ... RunCalculations))`
void VesselDeltaV::StartDelayedRun(CoroutineScheduler& scheduler, int owner) {
    CoroutineScheduler* sched = &scheduler;
    scheduler.StartCoroutine(
        CallbackUtil::DelayedCallback(frames_, Callback<>::Lambda(this, [this, sched, owner] { sched->StartCoroutine(RunCalculationsCoroutine(), owner); })),
        owner);
    simulationRunning_ = true;
}

bool VesselDeltaV::IsActiveVesselDv() const {
    return _vessel != nullptr && FlightGlobals::ActiveVessel != nullptr && FlightGlobals::ActiveVessel->persistentId == _vessel->persistentId;
}

// C# VesselDeltaV.cs:313
void VesselDeltaV::OnSOIChanged(GE::HostedFromToAction<Vessel*, CelestialBody*> data) {
    if (IsActiveVesselDv() && data.host->persistentId == _vessel->persistentId) SetCalcsDirty(false, true);
}
// VesselDeltaV.cs:321
void VesselDeltaV::OnStagingSeparationIndices() {
    if (IsActiveVesselDv()) SetCalcsDirty(true, true);
}
// VesselDeltaV.cs:333
void VesselDeltaV::OnGUIStageSequenceModified() {
    if (IsActiveVesselDv()) SetCalcsDirty(true, true);
}
// C# VesselDeltaV.cs:345
void VesselDeltaV::OnPartResourceFlowStateChange(GE::HostedFromToAction<PartResource*, bool> data) {
    if (deltav_ext::ContainsPart(_partInfo, data.host->part)) SetCalcsDirty(true, true);
}
// VesselDeltaV.cs:353
void VesselDeltaV::OnStageActivate(int /*stage*/) {
    if (IsActiveVesselDv()) SetCalcsDirty(false, true);
}
// VesselDeltaV.cs:370
void VesselDeltaV::OnEngineThrustPercentageChanged(ModuleEngines* engine) {
    for (const auto& info : WorkingEngineInfo())
        if (info->engine == engine) {
            vesselEventDelayTime_ = Time::time;
            break;
        }
}
// VesselDeltaV.cs:382
void VesselDeltaV::OnVesselGoOffRails(Vessel* vessel) {
    if (_vessel != nullptr && _vessel == vessel) SetCalcsDirty(true, true);
}
// VesselDeltaV.cs:390
void VesselDeltaV::OnEngineActiveChange(ModuleEngines* engine) {
    if (_vessel == nullptr || static_cast<Part*>(engine->part)->vessel->persistentId != _vessel->persistentId) return;
    for (const auto& info : WorkingEngineInfo())
        if (info->engine == engine) {
            info->startBurnStage = engine->EngineIgnited() ? StageManager::LastStage() : static_cast<Part*>(engine->part)->fields.inverseStage;
            break;
        }
    ResetPartInfo(_vessel->parts);
    SetCalcsDirty(true, true);
}
// VesselDeltaV.cs:436
void VesselDeltaV::OnVesselChange(Vessel* vessel) {
    if (_vessel != nullptr && vessel->persistentId == _vessel->persistentId) vesselEventDelayTime_ = Time::time;
}
// VesselDeltaV.cs:444
void VesselDeltaV::OnMultiModeEngineSwitchActive(MultiModeEngine* engine) {
    bool flag = false;
    for (auto* list : {&engineStageSet->engineInfo_InstanceOne, &engineStageSet->engineInfo_InstanceTwo})
        for (const auto& info : *list)
            if (info->multiModeEngine != nullptr && info->multiModeEngine == engine) {
                info->SwitchEngine();
                flag = true;
            }
    if (flag) SetCalcsDirty(true, true);
}
// C# VesselDeltaV.cs:478 (the C# condition as written: the second alternative does not test _vessel)
void VesselDeltaV::OnDockingComplete(GE::FromToAction<Part*, Part*> action) {
    if ((IsActiveVesselDv() && action.from->vessel->persistentId == _vessel->persistentId) || action.to->vessel->persistentId == _vessel->persistentId)
        vesselEventDelayTime_ = Time::time;
}
// VesselDeltaV.cs:486
void VesselDeltaV::OnVesselsUndocking(Vessel* oldVessel, Vessel* newVessel) {
    if ((IsActiveVesselDv() && oldVessel->persistentId == _vessel->persistentId) || newVessel->persistentId == _vessel->persistentId)
        vesselEventDelayTime_ = Time::time;
}
// C# VesselDeltaV.cs:494
void VesselDeltaV::OnStagesChanged(int /*stage*/) {
    if (IsActiveVesselDv()) SetCalcsDirty(true, true);
}
// C# VesselDeltaV.cs:506
void VesselDeltaV::OnPartCrossfeedStateChange(Part* part) {
    if (_vessel != nullptr && std::find(_vessel->parts.begin(), _vessel->parts.end(), part) != _vessel->parts.end()) SetCalcsDirty(true);
}
// C# VesselDeltaV.cs:534
void VesselDeltaV::OnVesselWasModified(Vessel* modified) {
    if (_vessel != nullptr && modified->persistentId == _vessel->persistentId) SetCalcsDirty(false, true);
}
// C# VesselDeltaV.cs:547
void VesselDeltaV::OnChangeEngineDVIncludeState(ModuleEngines* engine) {
    for (const auto& info : _partInfo)
        if (info->part == static_cast<Part*>(engine->part)) {
            SetCalcsDirty(true);
            break;
        }
}

}  // namespace ksp
