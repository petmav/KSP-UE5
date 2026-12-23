#include "KspCareer.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_career.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_space_center.h"
#include "kspcore/kspcore_tracking.h"
#include "Misc/Paths.h"

namespace
{
	FString Utf8(const char* Text)
	{
		return Text ? FString(UTF8_TO_TCHAR(Text)) : FString();
	}

	/** One frame outside the subsystem's tick: a scene load of the menu that nothing presents. */
	bool RunFrame(FKspSim& Sim)
	{
		return Sim.Frame(0.02);
	}
}

static_assert(KspCareerCommand::RecoverVessel == KSPCORE_CMD_RECOVER_VESSEL && KspCareerCommand::ExitToSpaceCenter == KSPCORE_CMD_EXIT_TO_SPACE_CENTER);
static_assert(KspCareerCommand::RdResearch == KSPCORE_CMD_RD_RESEARCH && KspCareerCommand::FacilityRepair == KSPCORE_CMD_FACILITY_REPAIR);
static_assert(KspCareerCommand::ScienceKeep == KSPCORE_CMD_SCIENCE_KEEP && KspCareerCommand::RecoveryDismiss == KSPCORE_CMD_RECOVERY_DISMISS);
static_assert(KspCareerCommand::TrackingSelect == KSPCORE_CMD_TRACKING_SELECT && KspCareerCommand::TrackingTrack == KSPCORE_CMD_TRACKING_TRACK);
static_assert(KspMode::Career == KSPCORE_MODE_CAREER && KspMode::Science == KSPCORE_MODE_SCIENCE_SANDBOX);

bool FKspCareer::SetPrefabData(FKspSim& Sim, const FString& Text, FString& OutError)
{
	FKspFpGuard Guard;
	if (!Sim.Handle || kspcore_sc_set_prefab_data(Sim.Handle, TCHAR_TO_UTF8(*Text)) != 0)
	{
		OutError = FKspSim::LastError();
		return false;
	}
	return true;
}

bool FKspCareer::NewGame(FKspSim& Sim, int32 Mode, const FString& Name)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_new(Sim.Handle, Mode, TCHAR_TO_UTF8(*Name)) == 1;
}

bool FKspCareer::LoadGame(FKspSim& Sim, const FString& Name)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_load(Sim.Handle, TCHAR_TO_UTF8(*Name), "persistent") == 1;
}

bool FKspCareer::EnsureMainMenu(FKspSim& Sim)
{
	if (!Sim.Handle)
	{
		return false;
	}
	if (Sim.CurrentScene() == KSPCORE_SCENE_MAINMENU)
	{
		return true;
	}
	{
		FKspFpGuard Guard;
		if (kspcore_game_load_scene(Sim.Handle, KSPCORE_SCENE_MAINMENU) != 1)
		{
			return false;
		}
	}
	return RunFrame(Sim) && Sim.SceneLoaded(KSPCORE_SCENE_MAINMENU);
}

FKspSaveInfo FKspCareer::ReadSaveInfo(const FString& SavesDir, const FString& Folder)
{
	FKspSaveInfo Info;
	Info.Folder = Folder;
	FKspFpGuard Guard;
	kspcore_confignode* Root = kspcore_confignode_load(TCHAR_TO_UTF8(*FPaths::Combine(SavesDir, Folder, TEXT("persistent.sfs"))));
	if (!Root)
	{
		return Info;
	}
	// Game.cs: GAME { Mode = <Game.Modes name>  FLIGHTSTATE { UT = } }
	kspcore_confignode* Game = kspcore_confignode_get_node(Root, "GAME", 0);
	if (Game)
	{
		const FString Mode = Utf8(kspcore_confignode_get_value(Game, "Mode", 0));
		Info.Mode = Mode == TEXT("CAREER") ? KspMode::Career : Mode == TEXT("SCIENCE_SANDBOX") ? KspMode::Science
			: Mode == TEXT("SANDBOX") ? KspMode::Sandbox : -1;
		if (kspcore_confignode* State = kspcore_confignode_get_node(Game, "FLIGHTSTATE", 0))
		{
			Info.Ut = FCString::Atod(*Utf8(kspcore_confignode_get_value(State, "UT", 0)));
		}
	}
	kspcore_confignode_release(Root);
	return Info;
}

FString FKspCareer::Date(double Ut)
{
	FKspFpGuard Guard;
	return Utf8(kspcore_game_date(Ut));
}

bool FKspCareer::Status(FKspSim& Sim, FKspScStatus& Out)
{
	FKspFpGuard Guard;
	const kspcore_sc_status* S = Sim.Handle ? kspcore_sc_get_status(Sim.Handle) : nullptr;
	Out = FKspScStatus();
	if (!S)
	{
		return false;
	}
	Out.bValid = true;
	Out.Mode = S->mode;
	Out.Funds = S->funds;
	Out.Science = S->science;
	Out.Reputation = S->reputation;
	Out.bHasFunds = S->has_funds != 0;
	Out.bHasScience = S->has_science != 0;
	return true;
}

bool FKspCareer::Facility(FKspSim& Sim, const FString& Name, FKspFacility& Out)
{
	FKspFpGuard Guard;
	const kspcore_facility_view* F = Sim.Handle ? kspcore_sc_facility(Sim.Handle, TCHAR_TO_UTF8(*Name)) : nullptr;
	Out = FKspFacility();
	Out.Name = Name;
	if (!F)
	{
		return false;
	}
	Out.bHasLevels = F->has_facility != 0;
	Out.bUpgradeEnabled = F->upgrade_enabled != 0;
	Out.bRepairEnabled = F->repair_enabled != 0;
	Out.bEnterEnabled = F->enter_enabled != 0;
	Out.Level = F->level;
	Out.MaxLevel = F->max_level;
	Out.UpgradeCost = F->upgrade_cost;
	Out.RepairCost = F->repair_cost;
	Out.Title = Utf8(F->name);
	Out.LevelText = Utf8(F->level_text);
	Out.NextLevelText = Utf8(F->next_level_text);
	Out.Status = Utf8(F->status_text);
	Out.UpgradeText = Utf8(F->upgrade_text);
	Out.RepairText = Utf8(F->repair_text);
	return true;
}

void FKspCareer::RdNodes(FKspSim& Sim, TArray<FKspRdNode>& Out)
{
	Out.Reset();
	FKspFpGuard Guard;
	const kspcore_rd_node* Nodes = nullptr;
	const uint32 Count = Sim.Handle ? kspcore_sc_rd_nodes(Sim.Handle, nullptr, &Nodes) : 0;
	for (uint32 I = 0; I < Count; ++I)
	{
		FKspRdNode& N = Out.AddDefaulted_GetRef();
		N.State = Nodes[I].state;
		N.Id = Utf8(Nodes[I].id);
		N.Title = Utf8(Nodes[I].title);
		N.Cost = Nodes[I].science_cost;
		N.PartsTotal = Nodes[I].parts_total;
		N.PartsNotUnlocked = Nodes[I].parts_not_unlocked;
	}
}

bool FKspCareer::RdPanel(FKspSim& Sim, const FString& Tech, FKspRdPanel& Out)
{
	FKspFpGuard Guard;
	Out = FKspRdPanel();
	const kspcore_rd_panel* P = Sim.Handle ? kspcore_sc_rd_panel(Sim.Handle, TCHAR_TO_UTF8(*Tech), nullptr) : nullptr;
	if (!P || !P->node_shown)
	{
		return false;
	}
	Out.bShown = true;
	Out.Id = Utf8(P->id);
	Out.Title = Utf8(P->title);
	Out.Description = Utf8(P->description);
	Out.Requires = Utf8(P->requires_caption);
	Out.ButtonText = Utf8(P->button_text);
	Out.Button = P->button;
	Out.bButtonEnabled = P->button_enabled != 0;
	Out.ScienceLimit = P->science_cost_limit;
	for (uint32 I = 0; I < P->part_count; ++I)
	{
		FKspRdPart& Part = Out.Parts.AddDefaulted_GetRef();
		Part.bPurchased = P->parts[I].purchased != 0;
		Part.Name = Utf8(P->parts[I].name);
		Part.Title = Utf8(P->parts[I].title);
		Part.EntryCost = P->parts[I].entry_cost;
	}
	return true;
}

bool FKspCareer::Crew(FKspSim& Sim, FKspCrewView& Out)
{
	FKspFpGuard Guard;
	Out = FKspCrewView();
	const kspcore_crew_view* V = Sim.Handle ? kspcore_sc_astronauts(Sim.Handle) : nullptr;
	if (!V)
	{
		return false;
	}
	Out.ActiveText = Utf8(V->active_text);
	Out.HireCostText = V->hire_cost_shown ? Utf8(V->hire_cost_text) : FString();
	for (uint32 I = 0; I < V->count; ++I)
	{
		const kspcore_crew_row& R = V->rows[I];
		FKspCrewRow& Row = Out.Rows.AddDefaulted_GetRef();
		Row.List = R.list;
		Row.Name = Utf8(R.name);
		Row.Trait = Utf8(R.trait);
		Row.Label = Utf8(R.label);
		Row.Level = R.level;
		Row.Courage = R.courage;
		Row.Stupidity = R.stupidity;
		Row.Button = R.button;
		Row.bButtonEnabled = R.button_enabled != 0;
	}
	return true;
}

bool FKspCareer::Contracts(FKspSim& Sim, int32 Display, FKspContractView& Out)
{
	FKspFpGuard Guard;
	Out = FKspContractView();
	const kspcore_contract_view* V = Sim.Handle ? kspcore_sc_contracts(Sim.Handle, Display, KSPCORE_MC_ARCHIVE_ALL) : nullptr;
	if (!V)
	{
		return false;
	}
	Out.ActiveCount = V->active_count;
	Out.Limit = V->limit;
	Out.bAcceptEnabled = V->accept_enabled != 0;
	Out.Stats = Utf8(V->stats_text);
	for (uint32 I = 0; I < V->count; ++I)
	{
		const kspcore_contract_row& R = V->rows[I];
		FKspContractRow& Row = Out.Rows.AddDefaulted_GetRef();
		Row.Guid = Utf8(R.guid);
		Row.Title = Utf8(R.title);
		Row.Agent = Utf8(R.agent);
		Row.DateCaption = Utf8(R.date_caption);
		Row.DateText = Utf8(R.date_text);
		Row.bCanAccept = R.can_accept != 0;
		Row.bCanDecline = R.can_decline != 0;
		Row.bCanCancel = R.can_cancel != 0;
		Row.FundsAdvance = R.funds_advance;
		Row.FundsCompletion = R.funds_completion;
		Row.FundsFailure = R.funds_failure;
		Row.ScienceCompletion = R.science_completion;
		Row.ReputationCompletion = R.reputation_completion;
		Row.ReputationFailure = R.reputation_failure;
	}
	return true;
}

FString FKspCareer::ContractDetails(FKspSim& Sim, const FString& Guid)
{
	FKspFpGuard Guard;
	return Sim.Handle ? Utf8(kspcore_sc_contract_details(Sim.Handle, TCHAR_TO_UTF8(*Guid))) : FString();
}

bool FKspCareer::Administration(FKspSim& Sim, FKspAdminView& Out)
{
	FKspFpGuard Guard;
	Out = FKspAdminView();
	const kspcore_administration_view* V = Sim.Handle ? kspcore_sc_administration(Sim.Handle) : nullptr;
	if (!V)
	{
		return false;
	}
	Out.ActiveText = Utf8(V->active_text);
	Out.MaxCommit = V->max_commit;
	for (uint32 I = 0; I < V->strategy_count; ++I)
	{
		const kspcore_strategy_row& S = V->strategies[I];
		FKspStrategyRow& Row = Out.Strategies.AddDefaulted_GetRef();
		Row.bActive = S.active != 0;
		Row.Name = Utf8(S.name);
		Row.Title = Utf8(S.title);
		Row.Department = Utf8(S.department);
		Row.Description = Utf8(S.description);
		Row.Effect = Utf8(S.effect);
		Row.Reason = Utf8(S.reason);
		Row.bCanActivate = S.can_activate != 0;
		Row.bCanDeactivate = S.can_deactivate != 0;
		Row.bHasSlider = S.has_slider != 0;
		Row.Factor = S.factor;
		Row.CostFunds = S.initial_cost_funds;
		Row.CostScience = S.initial_cost_science;
		Row.CostReputation = S.initial_cost_reputation;
	}
	return true;
}

void FKspCareer::Submit(FKspSim& Sim, int32 Kind, const FString& Text, int32 I0, int32 I1, double D0)
{
	if (!Sim.Handle)
	{
		return;
	}
	const FTCHARToUTF8 Utf(*Text);
	kspcore_command Command;
	FMemory::Memzero(Command);
	Command.struct_size = sizeof(Command);
	Command.kind = Kind;
	Command.i0 = I0;
	Command.i1 = I1;
	Command.d0 = D0;
	Command.text = Text.IsEmpty() ? nullptr : Utf.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Sim.Handle, &Command, 1);
}

int32 FKspCareer::LastResult(FKspSim& Sim, bool& bOk, FString& Message)
{
	FKspFpGuard Guard;
	int32_t Ok = 0;
	const char* Text = nullptr;
	const int32 Kind = Sim.Handle ? kspcore_sc_last_result(Sim.Handle, &Ok, &Text) : 0;
	bOk = Ok != 0;
	Message = Utf8(Text);
	return Kind;
}

void FKspCareer::Crafts(FKspSim& Sim, int32 Facility, TArray<FKspCraftRow>& Out)
{
	Out.Reset();
	FKspFpGuard Guard;
	const kspcore_craft_file* Files = nullptr;
	const size_t Count = Sim.Handle ? kspcore_editor_crafts(Sim.Handle, Facility, &Files) : 0;
	for (size_t I = 0; I < Count; ++I)
	{
		FKspCraftRow& Row = Out.AddDefaulted_GetRef();
		Row.Path = Utf8(Files[I].path);
		Row.Name = Utf8(Files[I].name);
		Row.Description = Utf8(Files[I].description);
		Row.Error = Utf8(Files[I].error);
		Row.Parts = Files[I].part_count;
		Row.Stages = Files[I].stage_count;
		Row.bStock = Files[I].stock != 0;
		Row.bCompatible = Files[I].compatible != 0;
	}
}

bool FKspCareer::OpenForLaunch(FKspSim& Sim, int32 Facility, const FString& CraftPath)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_editor_open(Sim.Handle, Facility, KSPCORE_EDITOR_START_FILE, TCHAR_TO_UTF8(*CraftPath)) == 1;
}

namespace
{
	EKspLaunchResult LaunchResult(int32 Result)
	{
		return Result == 1 ? EKspLaunchResult::Running : Result == 2 ? EKspLaunchResult::Asks : EKspLaunchResult::Failed;
	}
}

EKspLaunchResult FKspCareer::Launch(FKspSim& Sim, const FString& Site)
{
	FKspFpGuard Guard;
	return LaunchResult(Sim.Handle ? kspcore_editor_launch(Sim.Handle, TCHAR_TO_UTF8(*Site)) : 0);
}

bool FKspCareer::LaunchCheck(FKspSim& Sim, FKspLaunchCheck& Out)
{
	FKspFpGuard Guard;
	kspcore_editor_check Check;
	FMemory::Memzero(Check);
	Check.struct_size = sizeof(Check);
	if (!Sim.Handle || kspcore_editor_check_get(Sim.Handle, &Check) != 1)
	{
		return false;
	}
	Out.Type = Utf8(Check.type);
	Out.Title = Utf8(Check.title);
	Out.Description = Utf8(Check.description);
	Out.bCanProceed = Check.proceed != nullptr;
	Out.Proceed = Utf8(Check.proceed);
	Out.Abort = Utf8(Check.abort);
	return true;
}

EKspLaunchResult FKspCareer::AnswerCheck(FKspSim& Sim, bool bProceed)
{
	FKspFpGuard Guard;
	return LaunchResult(Sim.Handle ? kspcore_editor_check_answer(Sim.Handle, bProceed ? 1 : 0) : 0);
}

bool FKspCareer::LeaveEditor(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_editor_exit(Sim.Handle, 1) == 1;
}

bool FKspCareer::Tracking(FKspSim& Sim, FKspTracking& Out)
{
	FKspFpGuard Guard;
	Out = FKspTracking();
	const kspcore_tracking_view* V = Sim.Handle ? kspcore_tracking_get(Sim.Handle) : nullptr;
	if (!V || !V->valid)
	{
		return false;
	}
	Out.bValid = true;
	Out.Selected = V->selected_vessel;
	Out.ConfirmVessel = V->confirm_vessel;
	Out.ConfirmText = Utf8(V->confirm_text);
	Out.Message = Utf8(V->message);
	for (uint32 I = 0; I < V->row_count; ++I)
	{
		const kspcore_tracking_row& R = V->rows[I];
		FKspTrackingRow& Row = Out.Rows.AddDefaulted_GetRef();
		Row.VesselId = R.vessel_id;
		Row.bSelected = R.vessel_id == V->selected_vessel;
		Row.Name = Utf8(R.name);
		Row.Type = Utf8(R.type_text);
		Row.Place = Utf8(R.place_text);
		Row.MissionTime = R.mission_time;
		Row.Crew = R.crew_count;
	}
	const kspcore_tracking_vessel* Selected = kspcore_tracking_selected(Sim.Handle);
	if (Selected && Selected->valid)
	{
		for (int32 I = 0; I < KSPCORE_TRACKING_ACTION_COUNT; ++I)
		{
			Out.Refusals.Add(Utf8(Selected->refusal[I]));
		}
	}
	return true;
}

bool FKspCareer::ScienceDialog(FKspSim& Sim, FKspScienceDialog& Out)
{
	FKspFpGuard Guard;
	Out = FKspScienceDialog();
	const kspcore_science_dialog* D = Sim.Handle ? kspcore_science_dialog_get(Sim.Handle) : nullptr;
	if (!D)
	{
		return false;
	}
	Out.bPage = D->open != 0;
	Out.bQuestion = D->question != KSPCORE_SCIENCE_QUESTION_NONE;
	Out.bShowReset = D->show_reset != 0;
	Out.bHasLab = D->has_lab != 0;
	Out.bLabAvailable = D->lab_available != 0;
	Out.PageIndex = D->page_index;
	Out.PageCount = D->page_count;
	Out.Title = Utf8(D->title);
	Out.Result = Utf8(D->result_text);
	Out.Data = Utf8(D->data_text);
	Out.Recovery = Utf8(D->recovery_text);
	Out.Transmit = Utf8(D->transmit_text);
	Out.Warning = Utf8(D->warning);
	Out.QuestionTitle = Utf8(D->question_title);
	Out.QuestionText = Utf8(D->question_text);
	Out.ProceedText = Utf8(D->proceed_text);
	Out.CancelText = Utf8(D->cancel_text);
	Out.OptionText = Utf8(D->option_text);
	return Out.bPage || Out.bQuestion;
}

bool FKspCareer::RecoverySummary(FKspSim& Sim, FKspRecoverySummary& Out)
{
	FKspFpGuard Guard;
	Out = FKspRecoverySummary();
	const kspcore_recovery_dialog* D = Sim.Handle ? kspcore_recovery_dialog_get(Sim.Handle) : nullptr;
	if (!D)
	{
		return false;
	}
	Out.Title = Utf8(D->window_title);
	Out.Location = Utf8(D->recovery_location);
	Out.Factor = Utf8(D->recovery_factor);
	Out.FundsEarned = D->funds_earned;
	Out.FundsTotal = D->funds_total;
	Out.ScienceEarned = D->science_earned;
	Out.ScienceTotal = D->science_total;
	Out.ReputationEarned = D->reputation_earned;
	Out.ReputationTotal = D->reputation_total;
	for (uint32 I = 0; I < D->science_count; ++I)
	{
		Out.Lines.Add(FString::Printf(TEXT("%s: %.1f science"), *Utf8(D->science[I].title), D->science[I].science));
	}
	for (uint32 I = 0; I < D->part_count; ++I)
	{
		Out.Lines.Add(FString::Printf(TEXT("%d x %s: %.0f funds"), D->parts[I].count, *Utf8(D->parts[I].title), D->parts[I].total_value));
	}
	for (uint32 I = 0; I < D->resource_count; ++I)
	{
		Out.Lines.Add(FString::Printf(TEXT("%.1f %s: %.0f funds"), D->resources[I].amount, *Utf8(D->resources[I].title), D->resources[I].total_value));
	}
	for (uint32 I = 0; I < D->crew_count; ++I)
	{
		Out.Lines.Add(FString::Printf(TEXT("%s (%s): +%.1f experience"), *Utf8(D->crew[I].name), *Utf8(D->crew[I].trait), D->crew[I].xp_gained));
	}
	return true;
}
