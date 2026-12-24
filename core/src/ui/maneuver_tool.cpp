// ManeuverTool.cs, TransferTypeSimple.cs, TransferTypeBase.cs, KSP/UI/ManeuverToolUIFrame.cs (see ksp/ui/maneuver_tool.hpp).
#include "ksp/ui/maneuver_tool.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::ui {

using transfer::CalculationState;

namespace {

constexpr double kTopFrameUpdateInterval = 60.0;  // TransferTypeSimple.cs:93

std::string Loc(const char* tag) { return Localizer::Format(tag); }

// LingoonaGrammarExtensions.cs:34 LocalizeRemoveGender: cut at the last '^'
std::string RemoveGender(const std::string& s) {
    const size_t pos = s.rfind('^');
    return pos == std::string::npos ? s : s.substr(0, pos);
}

const Orbit* TargetOrbit(const transfer::Data& d) { return d.targetBody != nullptr ? BodyOrbit(d.targetBody) : nullptr; }

}  // namespace

ManeuverTool::ManeuverTool() = default;
ManeuverTool::~ManeuverTool() = default;

// SetCalculationState, ManeuverToolUIFrame.cs:545 (TransferDataBase.cs:36 calls it on every assignment of CalculationState)
void ManeuverTool::ApplyStateCallback() {
    if (!data_ || data_->stateRevision == seenStateRevision_) return;
    seenStateRevision_ = data_->stateRevision;
    createEnabled_ = data_->calculationState == CalculationState::complete;
}

std::vector<const ManeuverNode*> ManeuverTool::NodeList() const {
    std::vector<const ManeuverNode*> r;
    if (vessel_.exists && vessel_.solver != nullptr)
        for (const auto& n : vessel_.solver->maneuverNodes) r.push_back(n.get());
    return r;
}

// OnVesselSwitching, ManeuverTool.cs:260 and :248 OnManeuverChanged, found by comparing instead of by GameEvents
void ManeuverTool::PollVesselAndNodes() {
    const ToolVessel now = activeVessel ? activeVessel() : ToolVessel{};
    const bool switched = now.exists != hadVessel_ || now.id != lastVesselId_ || now.solver != lastSolver_;
    vessel_ = now;
    if (switched) {
        hadVessel_ = now.exists;
        lastVesselId_ = now.id;
        lastSolver_ = now.solver;
        createdNode_.reset();
        question_ = ToolQuestion::none;
        creatingManNode_ = false;
        if (search_) {  // the worker would read a vessel that is gone
            AbortSearch();
            ProcessCompleted(true);
        }
        if (data_) {
            data_->startingOrbit.reset();
            data_->solver = now.solver;
            data_->hasVessel = now.exists;
        }
        if (initialised_) {
            PopulatePositionList();
            DrawTypeControls(DrawReason::VesselChanged);
        }
        return;
    }
    if (initialised_ && !creatingManNode_ && NodeList() != nodes_) {
        PopulatePositionList();
        DrawTypeControls(DrawReason::ManeuverChanged);
    }
}

// DisplayApp, ManeuverTool.cs:151 (and, the first time, :78 OnAppInitialized)
void ManeuverTool::Open() {
    if (open_) return;
    open_ = true;
    PollVesselAndNodes();
    if (!initialised_) {
        initialised_ = true;
        DrawTypeControls(DrawReason::TransferTypeChanged);
        dvText_.clear();
        PopulatePositionList();
    }
    DrawTypeControls(DrawReason::AppShown);
}

// HideApp, ManeuverTool.cs:176, TransferTypeSimple.cs:900
void ManeuverTool::Close() {
    if (!open_) return;
    open_ = false;
    if (search_) {
        data_->SetState(CalculationState::waiting);
        AbortSearch();
        ProcessCompleted(true);
    }
    abortPending_ = false;
}

void ManeuverTool::AbortSearch() {
    if (!search_) return;
    lastUnits_ = search_->UnitsUsed();
    lastTicks_ = search_->Steps();
    search_.reset();
}

// ManeuverTool.cs:59 Update
void ManeuverTool::Update(double realDelta) {
    if (!open_) return;
    PollVesselAndNodes();
    if (abortPending_) {  // RunWorkerCompleted of an aborted worker arrives on the next frame
        abortPending_ = false;
        ProcessCompleted(true);
    }
    if (completeDrawDelay_ >= 0 && completeDrawDelay_-- == 0) {
        CompleteDrawControls();
        completeDrawRequired_ = false;
    }
    if (refreshDelay_ >= 0 && refreshDelay_-- == 0) controlsSetup_ = true;  // RefreshUIControls (TransferTypeSimple.cs:1283)
    if (data_) OnTransferUpdate(realDelta);
    if (search_) {
        const bool done = search_->Step(unitsPerTick);
        ApplyStateCallback();
        if (done) {
            const bool cancelled = search_->Cancelled();
            if (!cancelled) foundIntercept_ = search_->FoundIntercept();
            AbortSearch();  // the finished task
            ProcessCompleted(cancelled);
        }
    }
}

// TransferTypeSimple.cs:181
void ManeuverTool::DrawTypeControls(DrawReason reason) {
    const bool flag = !prefabsSetup_;
    prefabsSetup_ = true;
    if (!data_) {
        data_ = std::make_unique<transfer::Data>();
        seenStateRevision_ = data_->stateRevision;
    }
    data_->hasVessel = vessel_.exists;
    data_->solver = vessel_.solver;
    std::shared_ptr<ManeuverNode> node = data_->currentPositionNode;
    if (node != nullptr && node->nextPatch != nullptr && vessel_.solver != nullptr) {
        data_->startUT = node->nextPatch->StartUT;
        data_->positionNodeIdx = vessel_.solver->FindManeuverIndex(*node);
    } else {
        data_->startUT = 0.0;
        data_->positionNodeIdx = 0;
    }
    earliestStartUT_ = (data_->startUT <= 0.0) ? Planetarium::GetUniversalTime() : data_->startUT;
    if (node != nullptr)
        data_->startingOrbit = node->nextPatch;
    else
        data_->startingOrbit = vessel_.solver != nullptr ? vessel_.solver->FindPatchContainingUT(earliestStartUT_) : nullptr;
    if (reason == DrawReason::TransferTypeChanged || reason == DrawReason::VesselChanged || targets_.empty()) {
        SetupCBNames();
        previousSourceBody_ = nullptr;
    }
    if (!(reason == DrawReason::AppShown || flag)) {
        if (running_) {
            restartCalcs_ = true;
            completeDrawRequired_ = true;
        } else {
            UpdateTransferData();
            lastTopFrameUpdate_ = -1.0;
            UpdateTopData();
        }
    }
}

// TransferTypeSimple.cs:248
void ManeuverTool::CompleteDrawControls() {
    workerRunningTime_ = 0.0;
    running_ = false;
    UpdateTransferData();
    lastTopFrameUpdate_ = -1.0;
    UpdateTopData();
}

// TransferTypeSimple.cs:257
void ManeuverTool::UpdateTransferData() {
    if (!data_) return;
    const double now = Planetarium::GetUniversalTime();
    if (previousSourceBody_ != nullptr && data_->sourceBody != nullptr && previousSourceBody_->name() == data_->sourceBody->name() &&
        previousTargetBody_ != nullptr && data_->targetBody != nullptr && previousTargetBody_->name() == data_->targetBody->name() &&
        now - lastCalcTime_ < 5.0)
        return;
    previousSourceBody_ = data_->sourceBody;
    previousTargetBody_ = data_->targetBody;
    lastCalcTime_ = now;
    std::string errorString;
    currentSituationValid_ = ValidSituation(errorString);
    ApplyStateCallback();
    if (currentSituationValid_) {
        SetSourceBody(false);
        if (data_->targetBody != nullptr && controlsSetup_)
            data_->transferPe = transfer::SafeOrbitRadius(*data_->targetBody) * 2.0 - data_->targetBody->Radius;
        DoMathCalcs();
    }
}

// TransferTypeSimple.cs:289
void ManeuverTool::DoMathCalcs() {
    std::string errorString;
    const bool valid = ValidSituation(errorString);
    ApplyStateCallback();
    if (valid && !errorState_ && !search_ && !running_ && vessel_.exists && vessel_.solver != nullptr &&
        data_->calculationState != CalculationState::calculating) {
        data_->hasVessel = true;
        data_->solver = vessel_.solver;
        earliestStartUT_ = (data_->startUT <= 0.0) ? Planetarium::GetUniversalTime() : data_->startUT;
        if (data_->currentPositionNode != nullptr)
            data_->startingOrbit = data_->currentPositionNode->nextPatch;
        else
            data_->startingOrbit = data_->solver->FindPatchContainingUT(earliestStartUT_);
        running_ = true;
        data_->calculationPercentage = 0;
        data_->SetState(CalculationState::waiting);
        ApplyStateCallback();
        workerRunningTime_ = Planetarium::GetUniversalTime();
        createEnabled_ = false;
        ++searches_;
        search_ = std::make_unique<transfer::Search>(*data_, earliestStartUT_);
    }
}

// bw_ProcessCompleted, TransferTypeSimple.cs:320 bw_ProcessCompleted
void ManeuverTool::ProcessCompleted(bool cancelled) {
    if (!data_) return;
    if (!cancelled) {
        data_->calculationPercentage = 100;
        data_->SetState(CalculationState::complete);
        ApplyStateCallback();
        CalculationComplete();
    } else {
        data_->SetState(CalculationState::failed);
        ApplyStateCallback();
        createEnabled_ = false;
        helpTag_ = "#autoLOC_6002697";
    }
    running_ = false;
    workerRunningTime_ = 0.0;
    lastCalcTime_ = Planetarium::GetUniversalTime();
}

// TransferTypeSimple.cs:601
void ManeuverTool::CalculationComplete() {
    dvText_ = career::FormatNumber(DepartureDeltaV(), "N0") + Loc("#autoLOC_7001415");
    lowCircDv_ = transfer::CalcCircularizeDV(*data_, data_->transferPe);
    lowCircAlt_ = data_->transferPe;
    lowCircText_ = Localizer::Format("#autoLOC_6002667", std::vector<std::string>{career::FormatNumber(lowCircDv_, "N2"),
                                                                                    career::FormatNumber(lowCircAlt_ / 1000.0, "N0")});
    double num2 = transfer::SafeOrbitRadius(*data_->targetBody) * 100.0;
    if (num2 > data_->targetBody->sphereOfInfluence) num2 = data_->targetBody->sphereOfInfluence / 2.0;
    highCircDv_ = transfer::CalcCircularizeDV(*data_, num2);
    highCircAlt_ = num2;
    highCircText_ = Localizer::Format("#autoLOC_6002667", std::vector<std::string>{career::FormatNumber(highCircDv_, "N2"),
                                                                                     career::FormatNumber(num2 / 1000.0, "N0")});
    createEnabled_ = true;
    helpTag_ = foundIntercept_ ? "" : "#autoLOC_6002698";
    data_->SetState(CalculationState::complete);
    ApplyStateCallback();
    refreshDelay_ = 2;
}

// OnUpdate, TransferTypeSimple.cs:694
void ManeuverTool::OnTransferUpdate(double realDelta) {
    static_cast<void>(realDelta);
    std::string errorString;
    bool flag = false;
    if (restartCalcs_) {
        if (search_) {
            const bool started = search_->Steps() > 0;  // SafeAbortBackgroundWorker.Abort: false before the thread runs
            AbortSearch();
            if (started) {
                abortPending_ = true;
            } else {
                workerRunningTime_ = 0.0;
                running_ = false;
                data_->SetState(CalculationState::failed);
                ApplyStateCallback();
            }
        }
        if (completeDrawRequired_) completeDrawDelay_ = 2;
        restartCalcs_ = false;
        return;
    }
    if (workerRunningTime_ > 0.0 && search_ && search_->UnitsUsed() > static_cast<std::int64_t>(GameSettings::MANEUVER_TOOL_CALC_TIMEOUT) * transfer::kUnitsPerSecond &&
        !completeDrawRequired_) {
        data_->SetState(CalculationState::failed);
        ApplyStateCallback();
        createEnabled_ = false;
        helpTag_ = "#autoLOC_6002697";
        AbortSearch();
        abortPending_ = true;
        return;
    }
    currentSituationValid_ = ValidSituation(errorString);
    ApplyStateCallback();
    // TransferTypeSimple.cs:747-763 restarts a worker that has not reported for 3 s; with the sliced search only when none runs
    if (currentSituationValid_ && !search_ &&
        (data_->calculationState == CalculationState::waiting || data_->calculationState == CalculationState::calculating)) {
        const double now = Planetarium::GetUniversalTime();
        if (workerStalledTime_ <= 0.0) {
            workerStalledTime_ = now;
        } else if (now - workerStalledTime_ > 3.0) {
            workerStalledTime_ = 0.0;
            running_ = false;
            data_->SetState(CalculationState::waiting);
            ApplyStateCallback();
            DoMathCalcs();
        }
    } else {
        workerStalledTime_ = 0.0;
    }
    if (!currentSituationValid_)
        flag = true;
    else if (!running_)
        SetSourceBody(true);
    UpdateTopData();
    if (nodeEditLocked && nodeEditLocked()) {
        flag = true;
        errorString = "#autoLOC_465476";
    }
    errorState_ = flag;  // ManeuverToolUIFrame.cs:503 SetErrorState
    errorTag_ = flag ? errorString : "";
}

// TransferTypeSimple.cs:986
bool ManeuverTool::ValidSituation(std::string& errorString) {
    data_->startUT = 0.0;
    errorString.clear();
    const auto refuse = [&](const char* tag) {
        errorString = tag;
        data_->SetSourceBody(nullptr);
        return false;
    };
    if (!vessel_.exists) return refuse("#autoLOC_6002663");
    const auto situation = static_cast<Vessel::Situations>(vessel_.situation);
    if (situation == Vessel::Situations::FLYING || situation == Vessel::Situations::LANDED || situation == Vessel::Situations::PRELAUNCH ||
        situation == Vessel::Situations::SPLASHED || situation == Vessel::Situations::SUB_ORBITAL)
        return refuse("#autoLOC_6002663");
    const ManeuverNode* node = data_->currentPositionNode.get();
    if (node == nullptr) {
        if (vessel_.orbit != nullptr) {
            if (vessel_.orbit->eccentricity > 1.0) return refuse("#autoLOC_6002664");
            if (InclinationTooBig()) return refuse("#autoLOC_6002684");
            if (std::fabs(vessel_.orbit->eccentricity) > 0.2) return refuse("#autoLOC_6002685");
        }
    } else {
        if (node->nextPatch != nullptr && node->nextPatch->eccentricity > 1.0) return refuse("#autoLOC_6002664");
        if (InclinationTooBig()) return refuse("#autoLOC_6002684");
        if (node->nextPatch != nullptr && node->nextPatch->eccentricity > 0.2) return refuse("#autoLOC_6002685");
        if (node->nextPatch != nullptr) data_->startUT = node->nextPatch->StartUT;
    }
    return true;
}

// TransferTypeSimple.cs:1054
bool ManeuverTool::InclinationTooBig() {
    if (vessel_.orbit == nullptr) return false;
    const Orbit* target = TargetOrbit(*data_);
    if (data_->startingOrbit != nullptr && target != nullptr) {
        if (std::fabs(data_->startingOrbit->GetRelativeInclination(*target)) > 5.0 && std::fabs(vessel_.orbit->inclination) > 5.0)
            return std::fabs(vessel_.orbit->inclination - 180.0) > 5.0;
        return false;
    }
    if (std::fabs(vessel_.orbit->inclination) > 5.0) return std::fabs(vessel_.orbit->inclination - 180.0) > 5.0;
    return false;
}

// TransferTypeSimple.cs:1116
std::vector<CelestialBody*> ManeuverTool::ValidCelestialBodies() const {
    std::vector<CelestialBody*> list;
    if (data_ && data_->hasVessel && data_->startingOrbit != nullptr) {
        CelestialBody* reference = data_->startingOrbit->referenceBody;
        for (CelestialBody* b : reference->orbitingBodies) list.push_back(b);
        CelestialBody* parent = reference->referenceBody();  // the Sun is its own: its planets are then listed twice, as in KSP
        if (parent != nullptr) {
            if (!parent->isStar) list.push_back(parent);
            for (CelestialBody* b : parent->orbitingBodies)
                if (b != reference) list.push_back(b);
        }
    } else {
        list = FlightGlobals::Bodies();
    }
    return list;
}

// TransferTypeSimple.cs:1071
void ManeuverTool::SetupCBNames() {
    targets_.clear();
    for (CelestialBody* b : ValidCelestialBodies()) {
        ToolTarget t;
        t.body = b;
        const bool child = data_->startingOrbit != nullptr && data_->startingOrbit->referenceBody != nullptr &&
                           data_->startingOrbit->referenceBody->HasChild(b);
        t.label = (child ? "* " : "") + RemoveGender(b->displayName());
        targets_.push_back(std::move(t));
    }
    lastTopFrameUpdate_ = -1.0;
    if (targets_.empty()) return;
    const bool listed = data_->targetBody != nullptr &&
                        std::any_of(targets_.begin(), targets_.end(), [&](const ToolTarget& t) { return t.body == data_->targetBody; });
    if (!listed) {
        data_->SetTargetBody(targets_[0].body);
        ApplyStateCallback();
    }
}

// TransferTypeSimple.cs:1147
void ManeuverTool::SetSourceBody(bool updateData) {
    if (!data_) return;
    std::string errorString;
    const bool valid = ValidSituation(errorString);
    ApplyStateCallback();
    if (valid && data_->startingOrbit != nullptr && data_->startingOrbit->referenceBody != nullptr &&
        data_->sourceBody != data_->startingOrbit->referenceBody) {
        data_->SetSourceBody(data_->startingOrbit->referenceBody);
        ApplyStateCallback();
        SetupCBNames();
        if (updateData) UpdateTransferData();
        lastTopFrameUpdate_ = -1.0;
        UpdateTopData();
    }
}

// TransferTypeSimple.cs:918
void ManeuverTool::UpdateTopData() {
    if (!data_) return;
    const double universalTime = Planetarium::GetUniversalTime();
    if (!(lastTopFrameUpdate_ < 0.0) && !(universalTime > lastTopFrameUpdate_ + kTopFrameUpdateInterval)) return;
    if (data_->sourceBody == nullptr && data_->hasVessel && vessel_.orbit != nullptr) {
        data_->SetSourceBody(vessel_.orbit->referenceBody);
        ApplyStateCallback();
    }
    CelestialBody* source = data_->sourceBody;
    if (source != nullptr && data_->hasVessel) {
        const double afterUT = (data_->startUT <= 0.0) ? universalTime : data_->startUT;
        for (ToolTarget& t : targets_) {
            transfer::CalculateStartEndXferTimes(*source, *t.body, afterUT,
                                                 static_cast<double>(GameSettings::MANEUVER_TOOL_TRANSFER_DEGREES), t.windowStart,
                                                 t.windowEnd);
            t.windowStartText = KSPUtil::PrintDateDeltaCompact(t.windowStart, true, false, 2);
            t.windowEndText = KSPUtil::PrintDateDeltaCompact(t.windowEnd, true, false, 2);
        }
    }
    lastTopFrameUpdate_ = universalTime;
}

const std::vector<ToolTarget>& ManeuverTool::Targets() {
    UpdateTopData();
    return targets_;
}

// TransferTypeSimple.cs:148
bool ManeuverTool::ChangePosition(const std::shared_ptr<ManeuverNode>& node, std::string& errorString) {
    errorString.clear();
    if (!data_) return false;
    if (data_->currentPositionNode == node) return true;
    data_->currentPositionNode = node;
    if (!ValidSituation(errorString)) {
        ApplyStateCallback();
        return false;
    }
    if (data_->hasVessel && data_->startingOrbit != nullptr) {
        DrawTypeControls(DrawReason::TransferTypeChanged);
        controlsSetup_ = true;  // RefreshUIControls
    }
    return true;
}

// ManeuverTool.cs:352
void ManeuverTool::OnPositionChanged(int index) {
    std::shared_ptr<ManeuverNode> node;
    if (index > 0) {
        if (vessel_.solver != nullptr && index <= static_cast<int>(vessel_.solver->maneuverNodes.size()))
            node = vessel_.solver->maneuverNodes[static_cast<size_t>(index - 1)];
    }
    errorState_ = false;
    errorTag_.clear();
    std::string errorString;
    if (ChangePosition(node, errorString)) {
        createEnabled_ = true;
    } else {
        createEnabled_ = false;
        errorState_ = true;
        errorTag_ = errorString;
    }
}

// ManeuverTool.cs:315
void ManeuverTool::PopulatePositionList() {
    if (!vessel_.exists || vessel_.solver == nullptr) {
        nodes_.clear();
        positionIndex_ = 0;
        if (data_) data_->currentPositionNode.reset();
        return;
    }
    nodes_ = NodeList();
    positionIndex_ = 0;
    OnPositionChanged(0);
}

int ManeuverTool::PositionCount() const { return 1 + static_cast<int>(nodes_.size()); }

std::string ManeuverTool::PositionLabel(int index) const {
    if (index == 0) return Loc("#autoLOC_6002647");
    std::string s = Localizer::Format("#autoLOC_6100053", std::vector<std::string>{Loc("#autoLOC_198614"), std::to_string(index)});
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

void ManeuverTool::SelectPosition(int index) {
    if (!data_ || index < 0 || index >= PositionCount()) return;
    positionIndex_ = index;
    OnPositionChanged(index);
}

// targetBodyName, TransferDataSimple.cs:71 targetBodyName (and TransferTypeSimple.cs:1311 OnTargetClicked)
void ManeuverTool::SelectTarget(CelestialBody& body) {
    if (!data_) return;
    if (std::none_of(targets_.begin(), targets_.end(), [&](const ToolTarget& t) { return t.body == &body; })) return;
    if (data_->targetBody == &body) {
        Recalculate();
        return;
    }
    if (search_) {
        AbortSearch();
        running_ = false;
        workerRunningTime_ = 0.0;
    }
    abortPending_ = false;
    data_->SetTargetBody(&body);
    ApplyStateCallback();
    UpdateTransferData();
}

void ManeuverTool::Recalculate() {
    if (!data_) return;
    previousTargetBody_ = nullptr;
    UpdateTransferData();
}

void ManeuverTool::Cancel() {
    if (!search_) return;
    AbortSearch();
    ProcessCompleted(true);
}

double ManeuverTool::DepartureDeltaV() const {
    return data_ ? data_->correctiondV.magnitude() + data_->transferdV.magnitude() : 0.0;
}

std::string ManeuverTool::ErrorText() const { return errorTag_.empty() ? std::string() : Loc(errorTag_.c_str()); }
std::string ManeuverTool::HelpText() const { return helpTag_.empty() ? std::string() : Loc(helpTag_.c_str()); }

std::string ManeuverTool::StateText() const {
    if (!data_ || data_->calculationState != CalculationState::calculating) return {};
    return Localizer::Format("#autoLOC_6002695", std::vector<std::string>{std::to_string(data_->calculationPercentage)});
}

std::string ManeuverTool::DeltaVText() const {
    if (!data_) return {};
    if (data_->calculationState == CalculationState::complete) return dvText_;
    return StateText();
}

// CreateManeuver, TransferTypeSimple.cs:648 CreateManeuver (the vector it sets, :665-681)
Vector3d ManeuverTool::NodeDeltaV() const {
    if (!data_ || data_->sourceBody == nullptr || data_->targetBody == nullptr || data_->calculationState != CalculationState::complete)
        return Vector3d::zero();
    if (!transfer::SameSOITransfer(*data_)) return data_->transferdV;
    const Orbit* target = TargetOrbit(*data_);
    if (data_->startingOrbit == nullptr || target == nullptr) return Vector3d::zero();
    const double m = data_->transferdV.magnitude();
    return Vector3d(0.0, 0.0, transfer::ChangingPeriapsis(*data_->startingOrbit, *target, data_->startBurnTime) ? 0.0 - m : m);
}

// PriorManeuversCheck, TransferTypeBase.cs:42
bool ManeuverTool::PriorManeuversQuestion() const {
    if (vessel_.solver == nullptr || vessel_.solver->maneuverNodes.empty()) return false;
    const auto& nodes = vessel_.solver->maneuverNodes;
    for (int num = (data_->startUT == 0.0) ? data_->positionNodeIdx : data_->positionNodeIdx + 1; num < static_cast<int>(nodes.size()); ++num)
        if (!(nodes[static_cast<size_t>(num)]->UT >= data_->startBurnTime)) return true;
    return false;
}

// FollowingManeuversCheck, TransferTypeBase.cs:74
bool ManeuverTool::FollowingManeuversQuestion() const {
    if (vessel_.solver == nullptr) return false;
    for (const auto& n : vessel_.solver->maneuverNodes)
        if (!(n->UT <= data_->startBurnTime)) return true;
    return false;
}

std::array<std::string, 5> ManeuverTool::QuestionTexts() const {
    if (question_ == ToolQuestion::priorManeuvers)
        return {Loc("#autoLOC_6002678"), Loc("#autoLOC_6002677"), Loc("#autoLOC_900536"), std::string(), Loc("#autoLOC_900535")};
    if (question_ == ToolQuestion::followingManeuvers)
        return {Loc("#autoLOC_6002680"), Loc("#autoLOC_6002679"), Loc("#autoLOC_900536"), Loc("#autoLOC_6002676"), Loc("#autoLOC_900535")};
    return {};
}

// ManeuverTool.cs:382
void ManeuverTool::CreateManeuver() {
    if (!data_ || !createEnabled_ || question_ != ToolQuestion::none) return;
    if (nodeEditLocked && nodeEditLocked()) return;  // the screen message of KSP is the error line here
    priorManeuversDeleteReq_ = false;
    creatingManNode_ = true;
    createEnabled_ = false;
    if (PriorManeuversQuestion())
        question_ = ToolQuestion::priorManeuvers;
    else
        FollowingManeuversCheck();
}

// OnPriorCheckOk, ManeuverTool.cs:402 (the other answers follow it, to :453)
void ManeuverTool::Answer(ToolAnswer answer) {
    const ToolQuestion question = question_;
    question_ = ToolQuestion::none;
    if (question == ToolQuestion::priorManeuvers && answer == ToolAnswer::ok) {
        priorManeuversDeleteReq_ = true;
        FollowingManeuversCheck();
        return;
    }
    if (question == ToolQuestion::followingManeuvers && answer == ToolAnswer::ok) {
        if (priorManeuversDeleteReq_) DeletePriorManeuvers();
        int count = static_cast<int>(vessel_.solver->maneuverNodes.size());
        while (count-- > 0) {
            if (count < static_cast<int>(vessel_.solver->maneuverNodes.size()) &&
                vessel_.solver->maneuverNodes[static_cast<size_t>(count)]->UT > data_->startBurnTime) {
                const std::shared_ptr<ManeuverNode> node = vessel_.solver->maneuverNodes[static_cast<size_t>(count)];
                node->RemoveSelf();
            }
            vessel_.solver->UpdateFlightPlan();
        }
        CreateManeuverChecksComplete();
        return;
    }
    if (question == ToolQuestion::followingManeuvers && answer == ToolAnswer::leave) {
        CreateManeuverChecksComplete();  // KSP quirk: a confirmed deletion of prior maneuvers is forgotten here
        return;
    }
    if (question != ToolQuestion::none) {
        creatingManNode_ = false;
        createEnabled_ = true;
    }
}

// ManeuverTool.cs:416 FollowingManevuersCheck
void ManeuverTool::FollowingManeuversCheck() {
    if (FollowingManeuversQuestion()) {
        question_ = ToolQuestion::followingManeuvers;
        return;
    }
    if (priorManeuversDeleteReq_) DeletePriorManeuvers();
    CreateManeuverChecksComplete();
}

// ManeuverTool.cs:489
void ManeuverTool::DeletePriorManeuvers() {
    int count = static_cast<int>(vessel_.solver->maneuverNodes.size());
    while (count-- > 0) {
        if (count < static_cast<int>(vessel_.solver->maneuverNodes.size()) && count >= data_->positionNodeIdx &&
            vessel_.solver->maneuverNodes[static_cast<size_t>(count)]->UT < data_->startBurnTime) {
            const std::shared_ptr<ManeuverNode> node = vessel_.solver->maneuverNodes[static_cast<size_t>(count)];
            node->RemoveSelf();
        }
        vessel_.solver->UpdateFlightPlan();
    }
}

// ManeuverTool.cs:455 (without the alarm)
void ManeuverTool::CreateManeuverChecksComplete() {
    createdNode_ = CreateNode();
    createEnabled_ = true;
    creatingManNode_ = false;
    nodes_ = NodeList();  // KSP does not repopulate the dropdown for its own nodes
    std::string errorString;
    errorState_ = false;
    errorTag_.clear();
    if (!ChangePosition(data_->currentPositionNode, errorString)) {
        createEnabled_ = false;
        errorState_ = true;
        errorTag_ = errorString;
    }
}

// CreateManeuver, TransferTypeSimple.cs:648 CreateManeuver
std::shared_ptr<ManeuverNode> ManeuverTool::CreateNode() {
    if (!vessel_.exists || vessel_.solver == nullptr || data_->calculationState != CalculationState::complete) return nullptr;
    PatchedConicSolver& solver = *vessel_.solver;
    const std::shared_ptr<ManeuverNode> node = solver.AddManeuverNode(data_->startBurnTime);
    if (node == nullptr) return nullptr;
    if (transfer::SameSOITransfer(*data_)) {
        const Orbit* target = TargetOrbit(*data_);
        const double m = data_->transferdV.magnitude();
        const bool periapsis = data_->startingOrbit != nullptr && target != nullptr &&
                               transfer::ChangingPeriapsis(*data_->startingOrbit, *target, node->UT);
        node->DeltaV = Vector3d(0.0, 0.0, periapsis ? 0.0 - m : m);
    } else {
        node->DeltaV = data_->transferdV;
    }
    solver.UpdateFlightPlan();
    if (data_->correctionBurnRequired) {
        solver.AddManeuverNode(data_->correctionBurnTime)->DeltaV = data_->correctiondV;
        solver.UpdateFlightPlan();
    }
    return node;
}

bool ManeuverTool::NodeCreated() const {
    if (createdNode_ == nullptr || vessel_.solver == nullptr) return false;
    const auto& nodes = vessel_.solver->maneuverNodes;
    return std::find(nodes.begin(), nodes.end(), createdNode_) != nodes.end();
}

std::string ManeuverTool::CreateRefusal() const {
    if (errorState_) return ErrorText();
    if (data_ && createEnabled_ && data_->calculationState == CalculationState::complete) return {};
    if (data_ && data_->calculationState == CalculationState::calculating) return StateText();
    return HelpText();
}

bool ManeuverTool::WarpToDeparture() {
    if (!data_ || TimeWarp::fetch == nullptr) return false;
    const bool node = NodeCreated();
    if (!node && data_->calculationState != CalculationState::complete) return false;
    const double now = Planetarium::GetUniversalTime();
    double departure = node ? createdNode_->UT : data_->startBurnTime;
    // the HUD's warp button (NavBallBurnVector) aims at the start of the burn of the first node
    if (node && vessel_.solver->maneuverNodes.front() == createdNode_ && createdNode_->startBurnIn > 0.0)
        departure = createdNode_->startBurnIn + now;
    const double to = departure - static_cast<double>(GameSettings::WARP_TO_MANNODE_MARGIN);
    if (!(to > now)) return false;
    TimeWarp::fetch->WarpTo(to);
    return true;
}

}  // namespace ksp::ui
