// The maneuver tool as a window without its widgets: ManeuverTool.cs, TransferTypeSimple.cs, TransferTypeBase.cs and the state of
// KSP/UI/ManeuverToolUIFrame.cs that decides anything (error state, help line, the Create button). The numbers are
// ksp/orbit/transfer_math.hpp, the search ksp/orbit/transfer_search.hpp.
//
// Not ported: the drawing of the side panel (planet thumbnails ManeuverToolCBContainer, ellipses, text boxes), the dropdown
// widgets, and the alarm the window can make (AlarmTypeManeuver: the alarm clock is on hold).
//
// Deviations from KSP (core/STATUS.md, WP-07b):
//   * the search runs in slices of units_per_tick on the game thread instead of on a worker thread;
//   * the window computes only while it is open (KSP's hidden app keeps calculating in the background);
//   * MANEUVER_TOOL_CALC_TIMEOUT (10 s) is counted in real seconds (KSP: universal time, which its worker spends far faster);
//   * choosing another target during a search stops it and starts over (KSP's worker reads the new target in mid-scan).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ksp/math/vector3d.hpp"
#include "ksp/orbit/transfer_math.hpp"
#include "ksp/orbit/transfer_search.hpp"

namespace ksp {

class CelestialBody;
class ManeuverNode;
class Orbit;
class PatchedConicSolver;

namespace ui {

// What the window reads of FlightGlobals.ActiveVessel.
struct ToolVessel {
    bool exists = false;
    std::uint32_t id = 0;               // persistentId
    int situation = 0;                  // Vessel.Situations
    Orbit* orbit = nullptr;             // vessel.orbit
    PatchedConicSolver* solver = nullptr;
    std::string displayName;
};

struct ToolTarget {
    CelestialBody* body = nullptr;
    std::string label;                   // AppUIDropdownItem.text ("* " before a child of the source)
    double windowStart = 0.0, windowEnd = 0.0;       // seconds from now (CalculateStartEndXferTimes)
    std::string windowStartText, windowEndText;      // the top panel's two columns
};

enum class ToolQuestion { none = 0, priorManeuvers = 1, followingManeuvers = 2 };
enum class ToolAnswer { cancel = 0, ok = 1, leave = 2 };

class ManeuverTool {
public:
    std::function<ToolVessel()> activeVessel;
    std::function<bool()> nodeEditLocked;  // !InputLockManager.IsUnlocked(ControlTypes.MANNODE_ADDEDIT)
    int unitsPerTick = transfer::kUnitsPerTick;

    ManeuverTool();
    ManeuverTool(const ManeuverTool&) = delete;
    ManeuverTool& operator=(const ManeuverTool&) = delete;
    ~ManeuverTool();

    void Open();   // ManeuverTool.DisplayApp
    void Close();  // ManeuverTool.HideApp
    bool IsOpen() const { return open_; }
    // one frame: ManeuverTool.Update; realDelta in seconds (unscaled)
    void Update(double realDelta);

    void SelectTarget(CelestialBody& body);  // the targetBodyName dropdown
    void SelectPosition(int index);          // the position dropdown: 0 current position, n: maneuver node n-1
    void Cancel();                           // stops a running search (state failed, KSP's "calculation failed" help line)
    void Recalculate();                      // OnTargetClicked on the selected target
    void CreateManeuver();                   // the Create button
    void Answer(ToolAnswer answer);          // the button of the question's dialog
    // TimeWarp.WarpTo the departure (not a button of KSP's window). False when there is nothing to warp to.
    bool WarpToDeparture();

    // ---- what the window shows -----------------------------------------------------------------------------------------------
    const transfer::Data* Data() const { return data_.get(); }
    const std::vector<ToolTarget>& Targets();   // refreshes the window columns every 60 s of universal time
    int PositionIndex() const { return positionIndex_; }
    int PositionCount() const;                  // 1 + the vessel's maneuver nodes
    std::string PositionLabel(int index) const;
    bool ErrorState() const { return errorState_; }
    std::string ErrorText() const;
    std::string HelpText() const;
    const std::string& ErrorTag() const { return errorTag_; }  // the localization tags of the two lines ("" none)
    const std::string& HelpTag() const { return helpTag_; }
    bool CreateEnabled() const { return createEnabled_; }
    bool FoundIntercept() const { return foundIntercept_; }
    bool Running() const { return search_ != nullptr; }
    int ProgressPercent() const { return data_ ? data_->calculationPercentage : 0; }
    double DepartureDeltaV() const;             // |correctiondV| + |transferdV|
    std::string DeltaVText() const;
    std::string StateText() const;              // "#autoLOC_6002695" while calculating
    // the vector CreateManeuver gives the departure node (radial, normal, prograde)
    Vector3d NodeDeltaV() const;
    double LowCircularizationDv() const { return lowCircDv_; }
    double LowCircularizationAltitude() const { return lowCircAlt_; }
    double HighCircularizationDv() const { return highCircDv_; }
    double HighCircularizationAltitude() const { return highCircAlt_; }
    const std::string& LowCircularizationText() const { return lowCircText_; }
    const std::string& HighCircularizationText() const { return highCircText_; }
    ToolQuestion Question() const { return question_; }
    std::array<std::string, 5> QuestionTexts() const;  // title, message, ok, leave (empty for the first question), cancel
    std::string CreateRefusal() const;          // why CreateManeuver does nothing now ("" when it would)
    bool NodeCreated() const;
    int Searches() const { return searches_; }  // how many searches have started (tests)
    std::int64_t LastSearchUnits() const { return lastUnits_; }
    int LastSearchTicks() const { return lastTicks_; }

private:
    enum class DrawReason { ManeuverChanged, VesselChanged, TransferTypeChanged, AppShown };  // TransferTypeBase.cs:10

    void DrawTypeControls(DrawReason reason);
    void UpdateTransferData();
    void DoMathCalcs();
    void OnUpdate(double realDelta);
    bool ValidSituation(std::string& errorString);
    bool InclinationTooBig();
    void SetupCBNames();
    std::vector<CelestialBody*> ValidCelestialBodies() const;
    void SetSourceBody(bool updateData);
    void UpdateTopData();
    bool ChangePosition(const std::shared_ptr<ManeuverNode>& node, std::string& errorString);
    void OnPositionChanged(int index);
    void PopulatePositionList();
    void CalculationComplete();
    void CompleteDrawControls();
    void ProcessCompleted(bool cancelled);
    void AbortSearch();
    bool PriorManeuversQuestion() const;
    bool FollowingManeuversQuestion() const;
    void FollowingManeuversCheck();
    void CreateManeuverChecksComplete();
    void DeletePriorManeuvers();
    std::shared_ptr<ManeuverNode> CreateNode();
    std::vector<const ManeuverNode*> NodeList() const;
    void PollVesselAndNodes();

    bool open_ = false;
    bool initialised_ = false;     // OnAppInitialized
    ToolVessel vessel_;
    std::unique_ptr<transfer::Data> data_;
    std::unique_ptr<transfer::Search> search_;
    std::vector<ToolTarget> targets_;
    std::vector<const ManeuverNode*> nodes_;  // the node list the position dropdown was built from
    int positionIndex_ = 0;
    std::uint32_t lastVesselId_ = 0;
    PatchedConicSolver* lastSolver_ = nullptr;
    bool hadVessel_ = false;

    bool controlsSetup_ = false;
    bool prefabsSetup_ = false;
    bool currentSituationValid_ = false;
    bool running_ = false;
    bool restartCalcs_ = false;
    bool completeDrawRequired_ = false;
    int completeDrawDelay_ = -1;
    int refreshDelay_ = -1;
    bool abortPending_ = false;
    double workerRunningTime_ = 0.0;  // > 0 while a search counts against the timeout: its universal start time
    double workerElapsed_ = 0.0;      // real seconds of it
    double workerStalledTime_ = 0.0;
    double lastCalcTime_ = 0.0;
    double earliestStartUT_ = 0.0;
    double lastTopFrameUpdate_ = -1.0;
    CelestialBody* previousSourceBody_ = nullptr;
    CelestialBody* previousTargetBody_ = nullptr;
    bool foundIntercept_ = false;

    bool errorState_ = false;
    std::string errorTag_;
    std::string helpTag_;
    bool createEnabled_ = false;
    unsigned seenStateRevision_ = 0;
    std::string dvText_;
    double lowCircDv_ = 0.0, lowCircAlt_ = 0.0, highCircDv_ = 0.0, highCircAlt_ = 0.0;
    std::string lowCircText_, highCircText_;

    ToolQuestion question_ = ToolQuestion::none;
    bool priorManeuversDeleteReq_ = false;
    bool creatingManNode_ = false;
    std::shared_ptr<ManeuverNode> createdNode_;
    int searches_ = 0;
    std::int64_t lastUnits_ = 0;
    int lastTicks_ = 0;

    void ApplyStateCallback();  // ManeuverToolUIFrame.SetCalculationState
};

}  // namespace ui
}  // namespace ksp
