// WP-46a: the logic behind the space centre's building screens, headless (the Unity widgets are the shell's):
//   Research and Development   KSP/UI/Screens/RDController.cs, RDNode.cs, RDTech.cs, RDPartList.cs, RDTechTreeSearchBar.cs
//   Science archive            KSP/UI/Screens/RDArchivesController.cs
//   Astronaut Complex          KSP/UI/Screens/AstronautComplex.cs
//   Mission Control            KSP/UI/Screens/MissionControl.cs (and Contract.cs's mission control rich text)
//   Administration             KSP/UI/Screens/Administration.cs
//   Facility context menu      KSP/UI/Screens/KSCFacilityContextMenu.cs
// Every function reads the live career singletons (ResearchAndDevelopment, Funding, ContractSystem, StrategySystem, the crew roster of
// the current game) and returns a plain value; every action does what the screen's button does, including the refusals. Texts go through
// the ported Localizer. Pictures (node icons, agent logos, strategy icons, kerbal portraits) are named by the asset the config gives.
#pragma once

#include <string>
#include <vector>

#include "ksp/career/currency.hpp"

namespace ksp {
struct AvailablePart;
class ProtoCrewMember;
class SpaceCenterBuilding;
namespace Contracts {
class Contract;
}
}  // namespace ksp

namespace ksp {

// RDTech.cs:13 RDTech.OperationResult (the name the event bus declares)
enum class RDTech_OperationResult : int { Failure, Successful, NotEnoughFunds, ScienceCostLimitExceeded };

// RDTech.cs:8, the members the screens use (the Unity object is rebuilt per call from the TechTree config and R&D's state)
class RDTech {
public:
    std::string techID, title, description;
    int scienceCost = 0;
    bool hideIfNoParts = false;
    bool available = false;  // state == State.Available
    std::vector<const AvailablePart*> partsAssigned, partsPurchased;
};

}  // namespace ksp

namespace ksp::ui::sc {

// What a button did: refusals carry the text the screen shows (empty when KSP shows none)
struct ActionResult {
    bool ok = false;
    std::string message;
};

// ---- Research and Development ---------------------------------------------------------------------------------------------------

enum class RDNodeState : int { Researched, Researchable, Faded, Hidden };  // RDNode.cs:14

struct RDNodeView {
    std::string id, nodeName, title, description, icon;  // icon: the RDNode's iconRef (an icon of the RD screen's IconLoader)
    float x = 0.0f, y = 0.0f, z = 0.0f, scale = 0.6f;    // "pos" and "scale" of the TechTree config
    int scienceCost = 0;
    RDNodeState state = RDNodeState::Faded;
    bool anyParentToUnlock = false;
    std::vector<int> parents;                  // indices into the node list
    std::vector<std::string> lineFrom, lineTo;  // per parent: the anchor sides of the arrow
    int partsTotal = 0, partsNotUnlocked = 0;
    bool searchHit = false;
};

struct RDPartView {
    std::string name, title, label;  // label: the text of the list item (#autoLOC_470883 or the cost line)
    int entryCost = 0;
    bool purchased = false;
    bool searchHit = false;
};

enum class RDButton : int { None, Research, Purchase };

struct RDPanelView {
    bool nodeShown = false;
    std::string id, title, description, requiresCaption;
    std::vector<int> requires_;  // indices of the parent nodes
    RDButton button = RDButton::None;
    bool buttonEnabled = false;
    std::string buttonText;
    std::vector<RDPartView> parts;
};

float RDScienceCostLimit();  // RDController.cs:97
std::vector<RDNodeView> RDNodes(const std::string& search);
RDPanelView RDPanel(const std::string& techID, const std::string& search);
ActionResult RDResearch(const std::string& techID);                                  // RDController.cs:132 ("research") -> RDTech.ResearchTech
ActionResult RDPurchaseAll(const std::string& techID);                               // RDController.cs:139 ("purchase")
ActionResult RDPurchasePart(const std::string& techID, const std::string& partName);  // PartListTooltipController.cs:324

// Science archive (RDArchivesController)
struct RDReport {
    std::string id, title, situation, biome, body;
    float data = 0.0f, value = 0.0f, science = 0.0f;  // ReportData (:452)
};
struct RDArchiveFilter {
    std::string body, experiment, situation, biome;  // empty = no filter
    int sortColumn = 0;                             // 0 title, 1 data, 2 value, 3 science
    bool ascending = true;
};
struct RDArchiveView {
    std::vector<RDReport> reports;
    int total = 0;
    std::string foundText;
};
RDArchiveView RDArchive(const RDArchiveFilter& filter);

// ---- Astronaut Complex ------------------------------------------------------------------------------------------------------------

enum class CrewList : int { Applicants, Available, Assigned, Lost };
enum class CrewButton : int { None, Hire, Sack, Remove };

struct CrewRow {
    CrewList list = CrewList::Applicants;
    std::string name, trait, label;
    int type = 0;  // ProtoCrewMember.KerbalType
    int level = 0;
    float courage = 0.0f, stupidity = 0.0f;
    bool veteran = false, female = false;
    CrewButton button = CrewButton::None;
    bool buttonEnabled = false;
};

struct AstronautComplexView {
    std::vector<CrewRow> rows;
    int activeCrew = 0, crewLimit = 0;
    double hireCost = 0.0;  // funds after modifiers, positive
    bool hireCostShown = false;
    std::string activeText, availableTab, assignedTab, lostTab, hireCostText;
};

void AstronautOpen();  // AstronautComplex.cs:72 InitiateGUI: CrewRoster.Update(UT)
AstronautComplexView AstronautComplex();
ActionResult AstronautHire(const std::string& name);     // AstronautComplex.cs:261
ActionResult AstronautDismiss(const std::string& name);  // AstronautComplex.cs:273 / :282

// ---- Mission Control ---------------------------------------------------------------------------------------------------------------

enum class MissionDisplay : int { Available, Active, Archive };           // MissionControl.cs DisplayMode
enum class MissionArchive : int { All, Completed, Failed, Cancelled };  // ArchiveMode

struct ContractRow {
    std::string guid, title, label, agent, agentLogo, dateText, dateCaption;
    int state = 0;     // Contract.State
    int prestige = 0;  // Contract.ContractPrestige
    double fundsAdvance = 0.0, fundsCompletion = 0.0, fundsFailure = 0.0;
    float scienceCompletion = 0.0f, reputationCompletion = 0.0f, reputationFailure = 0.0f;
    bool canAccept = false, canDecline = false, canCancel = false;
    std::string info;  // the header of the info panel (title and agent)
};

struct MissionControlView {
    std::vector<ContractRow> contracts;
    int activeCount = 0, limit = 0;
    std::string statsText;
    bool acceptEnabled = false;
};

MissionControlView MissionControl(MissionDisplay display, MissionArchive archive);
std::string MissionDetails(const std::string& guid);      // MissionControlTextRich; "" when unknown. Marks the contract Read.
std::string MissionAgentDetails(const std::string& guid);  // Agent.DescriptionRich
ActionResult MissionAccept(const std::string& guid);       // MissionControl.cs OnClickAccept
ActionResult MissionDecline(const std::string& guid);
ActionResult MissionCancel(const std::string& guid);
void InstallContractTexts();  // fills ContractRichText with Contract.cs's Message* texts

// ---- Administration --------------------------------------------------------------------------------------------------------------

struct StrategyRow {
    std::string name, title, department, description, effect, icon, reason;
    bool active = false, canActivate = false, canDeactivate = false;
    bool hasSlider = false;
    float factor = 0.0f;
    float initialCostFunds = 0.0f, initialCostScience = 0.0f, initialCostReputation = 0.0f;
};

struct DepartmentRow {
    std::string name, title, description, headName, avatar, color;
};

struct AdministrationView {
    std::vector<StrategyRow> strategies;
    std::vector<DepartmentRow> departments;
    int activeCount = 0, maxActive = 0;
    float maxCommit = 0.0f;
    std::string activeText;
};

void AdministrationOpen();  // Administration.cs Start: the limits into CareerEnvironment::administration
AdministrationView Administration();
ActionResult AdministrationSelect(const std::string& strategy, float factor, StrategyRow& out);  // SetSelectedStrategy + the slider
ActionResult AdministrationActivate(const std::string& strategy, float factor);                  // factor < 0: keep
ActionResult AdministrationDeactivate(const std::string& strategy);
void AdministrationClose();

// ---- Facility context menu ----------------------------------------------------------------------------------------------------------

struct FacilityView {
    std::string id, name;
    bool hasFacility = false;
    int level = 0, maxLevel = 0;
    bool operational = true;
    float damage = 0.0f;
    float upgradeCost = 0.0f, repairCost = 0.0f;
    bool upgradeEnabled = false, repairEnabled = false, enterEnabled = false;
    std::string levelText, nextLevelText, levelField, statusText, upgradeText, repairText;
};

FacilityView FacilityMenu(const std::string& facilityName, SpaceCenterBuilding* building);
ActionResult FacilityUpgrade(SpaceCenterBuilding& building);
ActionResult FacilityRepair(SpaceCenterBuilding& building);

}  // namespace ksp::ui::sc
