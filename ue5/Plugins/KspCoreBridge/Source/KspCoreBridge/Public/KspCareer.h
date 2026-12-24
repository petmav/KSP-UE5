#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/**
 * The career part of core's C ABI (WP-UE-46): new game and load, the space center's building screens (kspcore_space_center.h), the craft
 * list and the launch through the editor's pre-flight checks (kspcore_editor.h), the tracking station (kspcore_tracking.h) and the dialogs
 * of a flight and a recovery (kspcore_career.h). Plain copies of core's structs: core's pointers live only until the next call.
 * The calls run in the order core/tests/capi/capi_career_shell.c runs them (ctest capi.career_shell).
 */

/** Game_Modes (kspcore_game.h). */
namespace KspMode
{
	inline constexpr int32 Sandbox = 0;
	inline constexpr int32 Career = 1;
	inline constexpr int32 Science = 4;
}

/** Command numbers of the space center, the career dialogs and the tracking station (kspcore_*.h). */
namespace KspCareerCommand
{
	inline constexpr int32 RecoverVessel = 16;
	inline constexpr int32 ExitToSpaceCenter = 17;
	inline constexpr int32 RdResearch = 100;
	inline constexpr int32 RdPurchaseAll = 101;
	inline constexpr int32 RdPurchasePart = 102;
	inline constexpr int32 CrewHire = 103;
	inline constexpr int32 CrewDismiss = 104;
	inline constexpr int32 ContractAccept = 105;
	inline constexpr int32 ContractDecline = 106;
	inline constexpr int32 ContractCancel = 107;
	inline constexpr int32 StrategyActivate = 108;
	inline constexpr int32 StrategyDeactivate = 109;
	inline constexpr int32 FacilityUpgrade = 110;
	inline constexpr int32 FacilityRepair = 111;
	inline constexpr int32 ScienceKeep = 112;
	inline constexpr int32 ScienceDiscard = 113;
	inline constexpr int32 ScienceTransmit = 114;
	inline constexpr int32 ScienceLab = 115;
	inline constexpr int32 SciencePage = 116;
	inline constexpr int32 ScienceAnswer = 117;
	inline constexpr int32 ScienceClose = 118;
	inline constexpr int32 RecoveryDismiss = 119;
	inline constexpr int32 TrackingSelect = 150;
	inline constexpr int32 TrackingFly = 157;
	inline constexpr int32 TrackingRecover = 160;
	inline constexpr int32 TrackingEnd = 161;
	inline constexpr int32 TrackingCancel = 162;
	inline constexpr int32 TrackingTrack = 163;
}

struct FKspScStatus
{
	bool bValid = false;
	int32 Mode = 0;
	double Funds = 0.0;
	float Science = 0.0f;
	float Reputation = 0.0f;
	bool bHasFunds = false, bHasScience = false;
};

struct FKspFacility
{
	FString Name;
	/** kspcore_facility_view.has_facility: upgrade levels are known. */
	bool bHasLevels = false;
	bool bUpgradeEnabled = false, bRepairEnabled = false, bEnterEnabled = false;
	int32 Level = 0, MaxLevel = 0;
	float UpgradeCost = 0.0f, RepairCost = 0.0f;
	FString Title, LevelText, NextLevelText, Status, UpgradeText, RepairText;
};

struct FKspRdNode
{
	int32 State = 0;
	FString Id, Title;
	int32 Cost = 0, PartsTotal = 0, PartsNotUnlocked = 0;
};

struct FKspRdPart
{
	bool bPurchased = false;
	FString Name, Title;
	int32 EntryCost = 0;
};

struct FKspRdPanel
{
	bool bShown = false;
	FString Id, Title, Description, Requires, ButtonText;
	/** 0 none, 1 research, 2 purchase all. */
	int32 Button = 0;
	bool bButtonEnabled = false;
	float ScienceLimit = 0.0f;
	TArray<FKspRdPart> Parts;
};

struct FKspCrewRow
{
	/** 0 applicants, 1 available, 2 assigned, 3 lost. */
	int32 List = 0;
	FString Name, Trait, Label;
	int32 Level = 0;
	float Courage = 0.0f, Stupidity = 0.0f;
	/** 0 none, 1 hire, 2 sack, 3 remove. */
	int32 Button = 0;
	bool bButtonEnabled = false;
};

struct FKspCrewView
{
	TArray<FKspCrewRow> Rows;
	FString ActiveText, HireCostText;
};

struct FKspContractRow
{
	FString Guid, Title, Agent, DateCaption, DateText;
	bool bCanAccept = false, bCanDecline = false, bCanCancel = false;
	double FundsAdvance = 0.0, FundsCompletion = 0.0, FundsFailure = 0.0;
	float ScienceCompletion = 0.0f, ReputationCompletion = 0.0f, ReputationFailure = 0.0f;
};

struct FKspContractView
{
	TArray<FKspContractRow> Rows;
	int32 ActiveCount = 0, Limit = 0;
	bool bAcceptEnabled = false;
	FString Stats;
};

struct FKspStrategyRow
{
	bool bActive = false;
	FString Name, Title, Department, Description, Effect, Reason;
	bool bCanActivate = false, bCanDeactivate = false, bHasSlider = false;
	float Factor = 0.0f;
	float CostFunds = 0.0f, CostScience = 0.0f, CostReputation = 0.0f;
};

struct FKspAdminView
{
	TArray<FKspStrategyRow> Strategies;
	FString ActiveText;
	float MaxCommit = 1.0f;
};

struct FKspCraftRow
{
	FString Path, Name, Description, Error;
	int32 Parts = 0, Stages = 0;
	bool bStock = false, bCompatible = false;
	/** The launch dialog: every part known and researched, and its row's message. */
	bool bCanLaunch = false;
	FString LaunchWarning;
	double TotalCost = 0.0, TotalMass = 0.0;
};

/** kspcore_editor_check: the pre-flight check that waits for an answer. */
struct FKspLaunchCheck
{
	FString Type, Title, Description, Proceed, Abort;
	bool bCanProceed = false;
};

/** What a call of the launch did (kspcore_editor_launch / _check_answer). */
enum class EKspLaunchResult : uint8
{
	Failed,
	/** The flight scene load is queued, or the abort was taken. */
	Running,
	/** A check asks: LaunchCheck(). */
	Asks
};

struct FKspSaveInfo
{
	FString Folder;
	/** KspMode, -1 when the file could not be read. */
	int32 Mode = -1;
	/** The universal time of the save's flight state. */
	double Ut = 0.0;
};

struct FKspTrackingRow
{
	uint32 VesselId = 0;
	bool bSelected = false;
	FString Name, Type, Place;
	double MissionTime = 0.0;
	int32 Crew = 0;
};

struct FKspTracking
{
	bool bValid = false;
	TArray<FKspTrackingRow> Rows;
	uint32 Selected = 0;
	/** Refusal reasons of the selected vessel by KSPCORE_TRACKING_ACTION_*; empty = allowed. */
	TArray<FString> Refusals;
	uint32 ConfirmVessel = 0;
	FString ConfirmText, Message;
};

struct FKspScienceDialog
{
	bool bPage = false, bQuestion = false;
	bool bShowReset = false, bHasLab = false, bLabAvailable = false;
	int32 PageIndex = 0, PageCount = 0;
	FString Title, Result, Data, Recovery, Transmit, Warning;
	FString QuestionTitle, QuestionText, ProceedText, CancelText, OptionText;
};

struct FKspRecoverySummary
{
	FString Title, Location, Factor;
	double FundsEarned = 0.0, FundsTotal = 0.0;
	float ScienceEarned = 0.0f, ScienceTotal = 0.0f, ReputationEarned = 0.0f, ReputationTotal = 0.0f;
	/** One line per recovered thing, section headers included. */
	TArray<FString> Lines;
};

struct KSPCOREBRIDGE_API FKspCareer
{
	/** kspcore_sc_set_prefab_data: the text of ue5/GameAssets/career/career_prefab.cfg. */
	static bool SetPrefabData(FKspSim& Sim, const FString& Text, FString& OutError);
	/** A new game saved as <name>/persistent.sfs (from the main menu, see EnsureMainMenu). */
	static bool NewGame(FKspSim& Sim, int32 Mode, const FString& Name);
	static bool LoadGame(FKspSim& Sim, const FString& Name);
	/** A game is made or loaded from core's main menu scene; loads it at once when core is elsewhere. */
	static bool EnsureMainMenu(FKspSim& Sim);
	/** The save folders below SavesDir that hold persistent.sfs, newest first is the caller's business. */
	static FKspSaveInfo ReadSaveInfo(const FString& SavesDir, const FString& Folder);
	/** KSPUtil.PrintDateCompact of UT. */
	static FString Date(double Ut);

	static bool Status(FKspSim& Sim, FKspScStatus& Out);
	static bool Facility(FKspSim& Sim, const FString& Name, FKspFacility& Out);
	static void RdNodes(FKspSim& Sim, TArray<FKspRdNode>& Out);
	static bool RdPanel(FKspSim& Sim, const FString& Tech, FKspRdPanel& Out);
	static bool Crew(FKspSim& Sim, FKspCrewView& Out);
	/** Display: 0 available, 1 active, 2 archive. */
	static bool Contracts(FKspSim& Sim, int32 Display, FKspContractView& Out);
	static FString ContractDetails(FKspSim& Sim, const FString& Guid);
	static bool Administration(FKspSim& Sim, FKspAdminView& Out);
	/** A command of the space center with text and d0; applied in the next frame. */
	static void Submit(FKspSim& Sim, int32 Kind, const FString& Text, int32 I0 = 0, int32 I1 = 0, double D0 = -1.0);
	/** kspcore_sc_last_result: the last command's kind and whether it worked, with KSP's screen message. */
	static int32 LastResult(FKspSim& Sim, bool& bOk, FString& Message);

	/** kspcore_editor_crafts: Facility 1 VAB, 2 SPH. */
	static void Crafts(FKspSim& Sim, int32 Facility, TArray<FKspCraftRow>& Out);
	/** kspcore_editor_open with the file: the hidden editor scene the launch runs through (FacilityFromSite decides VAB / SPH). */
	static bool OpenForLaunch(FKspSim& Sim, int32 Facility, const FString& CraftPath);
	static EKspLaunchResult Launch(FKspSim& Sim, const FString& Site);
	static bool LaunchCheck(FKspSim& Sim, FKspLaunchCheck& Out);
	static EKspLaunchResult AnswerCheck(FKspSim& Sim, bool bProceed);
	/** kspcore_editor_exit, discarding: the space center load is queued. */
	static bool LeaveEditor(FKspSim& Sim);

	static bool Tracking(FKspSim& Sim, FKspTracking& Out);
	/** False: no dialog and no question. */
	static bool ScienceDialog(FKspSim& Sim, FKspScienceDialog& Out);
	static bool RecoverySummary(FKspSim& Sim, FKspRecoverySummary& Out);
};
