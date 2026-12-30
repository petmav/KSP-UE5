#include "KspCareerPanels.h"

namespace KspCareerPanels
{
namespace
{
	FKspPanelButton Button(const FString& Id, const FString& Label, const FString& Refusal = FString())
	{
		return FKspPanelButton{ Id, Label, Refusal.IsEmpty(), Refusal };
	}

	/** A button that core has already judged: disabled with a reason of ours when core says no. */
	FKspPanelButton Judged(const FString& Id, const FString& Label, bool bAllowed, const FString& Why)
	{
		return Button(Id, Label, bAllowed ? FString() : Why);
	}

	FKspPanelButton Close()
	{
		return Button(TEXT("close"), TEXT("Close"));
	}
}

const TCHAR* FacilityName(EBuilding Building)
{
	static const TCHAR* const Names[] = { TEXT("Administration"), TEXT("AstronautComplex"), TEXT("LaunchPad"), TEXT("MissionControl"),
		TEXT("ResearchAndDevelopment"), TEXT("Runway"), TEXT("TrackingStation"), TEXT("SpaceplaneHangar"), TEXT("VehicleAssemblyBuilding") };
	static_assert(UE_ARRAY_COUNT(Names) == int32(EBuilding::Count));
	return Names[int32(Building)];
}

FString BuildingLabel(EBuilding Building)
{
	static const TCHAR* const Labels[] = { TEXT("Administration"), TEXT("Astronaut Complex"), TEXT("Launch Pad"), TEXT("Mission Control"),
		TEXT("Research and Development"), TEXT("Runway"), TEXT("Tracking Station"), TEXT("Spaceplane Hangar"), TEXT("Vehicle Assembly Building") };
	static_assert(UE_ARRAY_COUNT(Labels) == int32(EBuilding::Count));
	return Labels[int32(Building)];
}

FString BuildingRefusal(EBuilding Building, int32 Mode, const FKspFacility* Facility)
{
	switch (Building)
	{
	case EBuilding::ResearchAndDevelopment:
		if (Mode == KspMode::Sandbox)
		{
			return TEXT("A sandbox game has no research");
		}
		break;
	case EBuilding::MissionControl:
	case EBuilding::Administration:
		if (Mode != KspMode::Career)
		{
			return TEXT("Career games only");
		}
		break;
	default:
		break;
	}
	if (Facility && Facility->bHasLevels && !Facility->bEnterEnabled)
	{
		return Facility->Status.IsEmpty() ? FString(TEXT("Closed")) : StripRichText(Facility->Status);
	}
	return FString();
}

FString CommandId(int32 Kind, const FString& Text, int32 I0, int32 I1)
{
	return FString::Printf(TEXT("cmd:%d:%d:%d:%s"), Kind, I0, I1, *Text);
}

bool ParseCommandId(const FString& Id, int32& OutKind, int32& OutI0, int32& OutI1, FString& OutText)
{
	FString Rest = Id;
	if (!Rest.RemoveFromStart(TEXT("cmd:")))
	{
		return false;
	}
	int32* const Numbers[] = { &OutKind, &OutI0, &OutI1 };
	for (int32* Number : Numbers)
	{
		FString Head, Tail;
		if (!Rest.Split(TEXT(":"), &Head, &Tail) || !Head.IsNumeric())
		{
			return false;
		}
		*Number = FCString::Atoi(*Head);
		Rest = Tail;
	}
	// the text is the rest, colons and all (names may hold them)
	OutText = Rest;
	return true;
}

FString ModeLabel(int32 Mode)
{
	return Mode == KspMode::Career ? TEXT("Career") : Mode == KspMode::Science ? TEXT("Science") : Mode == KspMode::Sandbox ? TEXT("Sandbox")
		: TEXT("unreadable");
}

FString ModeRefusal(int32 Mode, const FString& PrefabProblem)
{
	if (Mode == KspMode::Sandbox)
	{
		return FString();
	}
	if (Mode != KspMode::Career && Mode != KspMode::Science)
	{
		return TEXT("The save cannot be read");
	}
	return PrefabProblem;
}

FString SaveNameRefusal(const FString& Name, const TArray<FString>& Existing)
{
	if (Name.TrimStartAndEnd().IsEmpty())
	{
		return TEXT("Type a name");
	}
	if (Name != Name.TrimStartAndEnd())
	{
		return TEXT("No spaces at the ends");
	}
	for (const TCHAR C : Name)
	{
		// a save name is a folder name
		if (C < 32 || FString(TEXT("/\\?%*:|\"<>.")).Contains(FString::Chr(C)))
		{
			return TEXT("No characters such as / \\ : * ? \" < > | % or a full stop");
		}
	}
	for (const FString& Folder : Existing)
	{
		if (Folder.Equals(Name, ESearchCase::IgnoreCase))
		{
			return TEXT("A save of this name exists");
		}
	}
	return FString();
}

FString StripRichText(const FString& Text)
{
	FString Out;
	Out.Reserve(Text.Len());
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		if (Text[I] == TEXT('<'))
		{
			// a tag: <b>, </color>, <color=#fff>, <size=12>
			int32 End = Text.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I + 1);
			if (End != INDEX_NONE && I + 1 < Text.Len() && (FChar::IsAlpha(Text[I + 1]) || Text[I + 1] == TEXT('/')))
			{
				I = End;
				continue;
			}
		}
		Out.AppendChar(Text[I]);
	}
	return Out;
}

bool CanRecover(uint32 VesselFlags, int32 DominantBodyId)
{
	// flightGlobalsIndex 1 is Kerbin, the home world
	return (VesselFlags & (KspVesselFlag::Landed | KspVesselFlag::Splashed)) != 0 && DominantBodyId == 1;
}

void SortSaves(TArray<FKspSaveInfo>& Saves)
{
	Saves.Sort([](const FKspSaveInfo& A, const FKspSaveInfo& B) { return A.Ut != B.Ut ? A.Ut > B.Ut : A.Folder < B.Folder; });
}

FKspPanel NewGame(const FString& Name, int32 Mode, const FString& PrefabProblem, const TArray<FString>& Existing)
{
	FKspPanel Panel;
	Panel.Title = TEXT("New Game");
	Panel.bTextEntry = true;
	Panel.TextHint = TEXT("Name of the space program");
	Panel.Text = Name;
	for (const int32 M : { KspMode::Sandbox, KspMode::Science, KspMode::Career })
	{
		FKspPanelButton Tab = Button(FString::Printf(TEXT("mode:%d"), M), ModeLabel(M), ModeRefusal(M, PrefabProblem));
		if (M == Mode)
		{
			Tab.Label = TEXT("> ") + Tab.Label + TEXT(" <");
		}
		Panel.Tabs.Add(Tab);
	}
	Panel.Message = PrefabProblem.IsEmpty() ? FString() : TEXT("Science and career are not available: ") + PrefabProblem;
	// the text entry does not rebuild the panel, so "Start" stays enabled and refuses on the click (KspCareerShell)
	const FString Refusal = ModeRefusal(Mode, PrefabProblem);
	Panel.Footer.Add(Button(TEXT("create"), TEXT("Start"), Refusal));
	Panel.Footer.Add(Button(TEXT("back"), TEXT("Back")));
	return Panel;
}

FKspPanel LoadList(const TArray<FKspSaveInfo>& Saves, const FString& PrefabProblem)
{
	FKspPanel Panel;
	Panel.Title = TEXT("Load Game");
	for (const FKspSaveInfo& Save : Saves)
	{
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = Save.Folder;
		Row.Detail = ModeLabel(Save.Mode);
		Row.Buttons.Add(Button(TEXT("loadsave:") + Save.Folder, TEXT("Load"), ModeRefusal(Save.Mode, PrefabProblem)));
	}
	if (Saves.IsEmpty())
	{
		Panel.Message = TEXT("No saved games yet.");
	}
	Panel.Footer.Add(Button(TEXT("back"), TEXT("Back")));
	return Panel;
}

FKspPanel Bar(const FKspScStatus& Status, const FString& Date, const TArray<FKspFacility>& Facilities, const FString& Message)
{
	FKspPanel Panel;
	FString Line;
	if (Status.bHasFunds)
	{
		Line += FString::Printf(TEXT("Funds %.0f    "), Status.Funds);
	}
	if (Status.bHasScience)
	{
		Line += FString::Printf(TEXT("Science %.1f    "), Status.Science);
	}
	if (Status.bHasFunds)
	{
		Line += FString::Printf(TEXT("Reputation %.0f    "), Status.Reputation);
	}
	Panel.Title = Line + Date;
	Panel.Message = Message;
	const EBuilding Order[] = { EBuilding::LaunchPad, EBuilding::Runway, EBuilding::VehicleAssemblyBuilding, EBuilding::SpaceplaneHangar,
		EBuilding::TrackingStation, EBuilding::ResearchAndDevelopment, EBuilding::MissionControl, EBuilding::AstronautComplex,
		EBuilding::Administration };
	for (const EBuilding Building : Order)
	{
		const FKspFacility* Facility = Facilities.FindByPredicate([Building](const FKspFacility& F) { return F.Name == FacilityName(Building); });
		Panel.Tabs.Add(Button(FString::Printf(TEXT("open:%d"), int32(Building)), BuildingLabel(Building), BuildingRefusal(Building, Status.Mode, Facility)));
	}
	if (Status.Mode == KspMode::Career)
	{
		Panel.Tabs.Add(Button(TEXT("upgrades"), TEXT("Upgrade facilities")));
	}
	Panel.Tabs.Add(Button(TEXT("menu"), TEXT("Main menu")));
	return Panel;
}

FKspPanel Crafts(const FString& Site, const TArray<FKspCraftRow>& List)
{
	FKspPanel Panel;
	Panel.Title = Site == TEXT("Runway") ? TEXT("Runway") : TEXT("Launch Pad");
	for (const FKspCraftRow& Craft : List)
	{
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = Craft.Name;
		Row.Detail = FString::Printf(TEXT("%d parts, %d stages, %.0f funds, %.2f t%s"), Craft.Parts, Craft.Stages, Craft.TotalCost, Craft.TotalMass,
			Craft.bStock ? TEXT(", stock craft") : TEXT(""));
		const FString& Message = Craft.LaunchWarning.IsEmpty() ? Craft.Error : Craft.LaunchWarning;
		const FString Why = Craft.bCanLaunch ? FString() : Message.IsEmpty() ? FString(TEXT("Cannot be launched")) : StripRichText(Message);
		Row.Buttons.Add(Button(TEXT("launch:") + Craft.Path, TEXT("Launch"), Why));
	}
	if (List.IsEmpty())
	{
		Panel.Message = TEXT("No craft yet. Build one in the Vehicle Assembly Building or the Spaceplane Hangar.");
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel LaunchCheck(const FKspLaunchCheck& Check)
{
	FKspPanel Panel;
	Panel.Title = StripRichText(Check.Title);
	Panel.Message = StripRichText(Check.Description);
	// an occupied site: KSP recovers the vessel there before it launches (LaunchSiteFacility.ClearSite). Core's editor launch has no such
	// step that a test has shown, so the ship there has to be recovered first
	const bool bSiteOccupied = Check.Type == TEXT("LaunchSiteClear");
	if (bSiteOccupied)
	{
		Panel.Message += TEXT("\n\nRecover the vessel there in the Tracking Station first.");
	}
	else if (Check.bCanProceed)
	{
		Panel.Footer.Add(Button(TEXT("proceed"), StripRichText(Check.Proceed)));
	}
	Panel.Footer.Add(Button(TEXT("abort"), StripRichText(Check.Abort.IsEmpty() ? FString(TEXT("Cancel")) : Check.Abort)));
	return Panel;
}

FKspPanel Facilities(const TArray<FKspFacility>& List)
{
	FKspPanel Panel;
	Panel.Title = TEXT("Facilities");
	for (const FKspFacility& Facility : List)
	{
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = Facility.Title.IsEmpty() ? Facility.Name : StripRichText(Facility.Title);
		if (!Facility.bHasLevels)
		{
			Row.Detail = TEXT("No upgrade levels in the extracted data");
			continue;
		}
		Row.Detail = FString::Printf(TEXT("Level %d of %d. %s\n%s"), Facility.Level + 1, Facility.MaxLevel + 1, *StripRichText(Facility.Status),
			*StripRichText(Facility.NextLevelText));
		const bool bTop = Facility.Level >= Facility.MaxLevel;
		Row.Buttons.Add(Judged(CommandId(KspCareerCommand::FacilityUpgrade, Facility.Name),
			bTop ? FString(TEXT("Highest level")) : FString::Printf(TEXT("Upgrade (%.0f)"), Facility.UpgradeCost), Facility.bUpgradeEnabled,
			bTop ? TEXT("At the highest level") : TEXT("Not enough funds")));
		if (Facility.bRepairEnabled)
		{
			Row.Buttons.Add(Button(CommandId(KspCareerCommand::FacilityRepair, Facility.Name), FString::Printf(TEXT("Repair (%.0f)"), Facility.RepairCost)));
		}
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel Research(const TArray<FKspRdNode>& Nodes, const FKspRdPanel* Selected, float Science)
{
	// KSPCORE_RD_RESEARCHED / _RESEARCHABLE / _FADED / _HIDDEN
	static const TCHAR* const States[] = { TEXT("researched"), TEXT("can be researched"), TEXT("needs an earlier node"), TEXT("hidden") };
	FKspPanel Panel;
	Panel.Title = TEXT("Research and Development");
	Panel.Message = FString::Printf(TEXT("Science %.1f"), Science);
	if (Selected && Selected->bShown)
	{
		FKspPanelRow& Head = Panel.Rows.AddDefaulted_GetRef();
		Head.Text = StripRichText(Selected->Title);
		Head.Detail = StripRichText(Selected->Description + (Selected->Requires.IsEmpty() ? FString() : TEXT("\n") + Selected->Requires));
		// the button of the R&D screen: research, or purchase of the node's remaining parts (RDController.ActionButtonClick)
		if (Selected->Button != 0)
		{
			const int32 Kind = Selected->Button == 1 ? KspCareerCommand::RdResearch : KspCareerCommand::RdPurchaseAll;
			Head.Buttons.Add(Judged(CommandId(Kind, Selected->Id), StripRichText(Selected->ButtonText), Selected->bButtonEnabled,
				Selected->Button == 1 ? TEXT("Not enough science, or the building's level is too low") : TEXT("Not enough funds")));
		}
		for (const FKspRdPart& Part : Selected->Parts)
		{
			FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
			Row.Text = TEXT("    ") + Part.Title;
			Row.Detail = Part.bPurchased ? TEXT("    bought") : FString::Printf(TEXT("    entry cost %d"), Part.EntryCost);
		}
	}
	TArray<const FKspRdNode*> Sorted;
	for (const FKspRdNode& Node : Nodes)
	{
		if (Node.State >= 0 && Node.State < 3)
		{
			Sorted.Add(&Node);
		}
	}
	// what can be done first, then by cost
	Sorted.Sort([](const FKspRdNode& A, const FKspRdNode& B)
	{
		const int32 RankA = A.State == 1 ? 0 : A.State == 0 ? 1 : 2, RankB = B.State == 1 ? 0 : B.State == 0 ? 1 : 2;
		return RankA != RankB ? RankA < RankB : A.Cost != B.Cost ? A.Cost < B.Cost : A.Id < B.Id;
	});
	for (const FKspRdNode* Node : Sorted)
	{
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = StripRichText(Node->Title);
		Row.Detail = FString::Printf(TEXT("%d science, %s, %d parts"), Node->Cost, States[Node->State], Node->PartsTotal);
		Row.Buttons.Add(Button(TEXT("tech:") + Node->Id, TEXT("Show")));
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel Contracts(const FKspContractView& View, int32 Display, const FString& DetailsGuid, const FString& Details)
{
	FKspPanel Panel;
	Panel.Title = TEXT("Mission Control");
	Panel.Message = StripRichText(View.Stats);
	static const TCHAR* const Tabs[] = { TEXT("Offered"), TEXT("Active"), TEXT("Archive") };
	for (int32 I = 0; I < 3; ++I)
	{
		Panel.Tabs.Add(Button(FString::Printf(TEXT("tab:%d"), I), I == Display ? FString::Printf(TEXT("> %s <"), Tabs[I]) : FString(Tabs[I])));
	}
	for (const FKspContractRow& Contract : View.Rows)
	{
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = StripRichText(Contract.Title);
		Row.Detail = FString::Printf(TEXT("%s. Advance %.0f, on completion %.0f funds, %.1f science, %.0f reputation; on failure %.0f funds, %.0f reputation"),
			*StripRichText(Contract.Agent), Contract.FundsAdvance, Contract.FundsCompletion, Contract.ScienceCompletion, Contract.ReputationCompletion,
			Contract.FundsFailure, Contract.ReputationFailure);
		if (!Contract.DateCaption.IsEmpty())
		{
			Row.Detail += TEXT("\n") + StripRichText(Contract.DateCaption + TEXT(" ") + Contract.DateText);
		}
		if (Contract.Guid == DetailsGuid)
		{
			Row.Detail += TEXT("\n\n") + StripRichText(Details);
		}
		Row.Buttons.Add(Button(TEXT("details:") + Contract.Guid, TEXT("Details")));
		if (Display == 0)
		{
			Row.Buttons.Add(Judged(CommandId(KspCareerCommand::ContractAccept, Contract.Guid), TEXT("Accept"),
				Contract.bCanAccept && View.bAcceptEnabled, TEXT("No more contracts can be taken at this level of Mission Control")));
			if (Contract.bCanDecline)
			{
				Row.Buttons.Add(Button(CommandId(KspCareerCommand::ContractDecline, Contract.Guid), TEXT("Decline")));
			}
		}
		else if (Display == 1 && Contract.bCanCancel)
		{
			Row.Buttons.Add(Button(CommandId(KspCareerCommand::ContractCancel, Contract.Guid), TEXT("Cancel contract")));
		}
	}
	if (View.Rows.IsEmpty())
	{
		Panel.Rows.AddDefaulted_GetRef().Text = Display == 0 ? TEXT("No contracts are offered yet.") : TEXT("None.");
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel Crew(const FKspCrewView& View)
{
	static const TCHAR* const Lists[] = { TEXT("Applicant"), TEXT("Available"), TEXT("Assigned"), TEXT("Lost") };
	static const TCHAR* const Buttons[] = { TEXT(""), TEXT("Hire"), TEXT("Sack"), TEXT("Remove") };
	FKspPanel Panel;
	Panel.Title = TEXT("Astronaut Complex");
	Panel.Message = StripRichText(View.ActiveText + (View.HireCostText.IsEmpty() ? FString() : TEXT("\n") + View.HireCostText));
	for (const FKspCrewRow& Kerbal : View.Rows)
	{
		if (Kerbal.List < 0 || Kerbal.List > 3 || Kerbal.Button < 0 || Kerbal.Button > 3)
		{
			continue;
		}
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = Kerbal.Name;
		Row.Detail = FString::Printf(TEXT("%s: %s, level %d, courage %.0f%%, stupidity %.0f%%"), Lists[Kerbal.List], *Kerbal.Trait, Kerbal.Level,
			100.0f * Kerbal.Courage, 100.0f * Kerbal.Stupidity);
		if (Kerbal.Button != 0)
		{
			const int32 Kind = Kerbal.Button == 1 ? KspCareerCommand::CrewHire : KspCareerCommand::CrewDismiss;
			Row.Buttons.Add(Judged(CommandId(Kind, Kerbal.Name), Buttons[Kerbal.Button], Kerbal.bButtonEnabled,
				Kerbal.Button == 1 ? TEXT("Not enough funds, or no room at this level of the building") : TEXT("Not possible now")));
		}
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel Administration(const FKspAdminView& View, const TMap<FString, float>& Commitments)
{
	FKspPanel Panel;
	Panel.Title = TEXT("Administration");
	Panel.Message = StripRichText(View.ActiveText);
	for (const FKspStrategyRow& Strategy : View.Strategies)
	{
		const float* Chosen = Commitments.Find(Strategy.Name);
		const float Factor = Chosen ? *Chosen : Strategy.Factor;
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = StripRichText(Strategy.Title) + (Strategy.bActive ? TEXT(" (active)") : TEXT(""));
		Row.Detail = StripRichText(Strategy.Department + TEXT(". ") + Strategy.Description + TEXT("\n") + Strategy.Effect);
		if (!Strategy.bActive)
		{
			Row.Detail += FString::Printf(TEXT("\nCommitment %.0f%%; setup: %.0f funds, %.0f science, %.0f reputation"), 100.0f * Factor, Strategy.CostFunds,
				Strategy.CostScience, Strategy.CostReputation);
			if (Strategy.bHasSlider)
			{
				Row.Buttons.Add(Button(TEXT("less:") + Strategy.Name, TEXT("-")));
				Row.Buttons.Add(Button(TEXT("more:") + Strategy.Name, TEXT("+")));
			}
			Row.Buttons.Add(Judged(CommandId(KspCareerCommand::StrategyActivate, Strategy.Name, FMath::RoundToInt(100.0f * Factor)), TEXT("Activate"),
				Strategy.bCanActivate, StripRichText(Strategy.Reason)));
		}
		else
		{
			Row.Buttons.Add(Judged(CommandId(KspCareerCommand::StrategyDeactivate, Strategy.Name), TEXT("Deactivate"), Strategy.bCanDeactivate,
				StripRichText(Strategy.Reason)));
		}
	}
	Panel.Footer.Add(Close());
	return Panel;
}

FKspPanel Tracking(const FKspTracking& Tracking)
{
	FKspPanel Panel;
	Panel.Title = TEXT("Tracking Station");
	Panel.Message = Tracking.Message;
	const auto Refusal = [&Tracking](int32 Action) { return Tracking.Refusals.IsValidIndex(Action) ? Tracking.Refusals[Action] : FString(); };
	if (Tracking.ConfirmVessel != 0)
	{
		Panel.Message = StripRichText(Tracking.ConfirmText);
		Panel.Footer.Add(Button(CommandId(KspCareerCommand::TrackingEnd, FString(), int32(Tracking.ConfirmVessel), 1), TEXT("End mission")));
		Panel.Footer.Add(Button(CommandId(KspCareerCommand::TrackingCancel, FString()), TEXT("Cancel")));
		return Panel;
	}
	for (const FKspTrackingRow& Vessel : Tracking.Rows)
	{
		const int32 Id = int32(Vessel.VesselId);
		FKspPanelRow& Row = Panel.Rows.AddDefaulted_GetRef();
		Row.Text = (Vessel.bSelected ? TEXT("> ") : TEXT("")) + Vessel.Name;
		Row.Detail = FString::Printf(TEXT("%s, %s, crew %d"), *Vessel.Type, *Vessel.Place, Vessel.Crew);
		if (!Vessel.bSelected)
		{
			Row.Buttons.Add(Button(CommandId(KspCareerCommand::TrackingSelect, FString(), Id), TEXT("Select")));
			continue;
		}
		// KSPCORE_TRACKING_ACTION_FLY 0, _RECOVER 3, _END 4, _TRACK 5
		Row.Buttons.Add(Button(CommandId(KspCareerCommand::TrackingFly, FString(), Id), TEXT("Fly"), Refusal(0)));
		Row.Buttons.Add(Button(CommandId(KspCareerCommand::TrackingRecover, FString(), Id), TEXT("Recover"), Refusal(3)));
		Row.Buttons.Add(Button(CommandId(KspCareerCommand::TrackingEnd, FString(), Id, 0), TEXT("End mission"), Refusal(4)));
		if (Refusal(5).IsEmpty() && Tracking.Refusals.IsValidIndex(5))
		{
			Row.Buttons.Add(Button(CommandId(KspCareerCommand::TrackingTrack, FString(), Id, 1), TEXT("Track")));
		}
	}
	if (Tracking.Rows.IsEmpty())
	{
		Panel.Rows.AddDefaulted_GetRef().Text = TEXT("No vessels.");
	}
	Panel.Footer.Add(Button(TEXT("leave"), TEXT("Back to the Space Center")));
	return Panel;
}

FKspPanel Science(const FKspScienceDialog& Dialog, bool bOption)
{
	FKspPanel Panel;
	if (Dialog.bQuestion)
	{
		Panel.Title = StripRichText(Dialog.QuestionTitle);
		Panel.Message = StripRichText(Dialog.QuestionText);
		if (!Dialog.OptionText.IsEmpty())
		{
			Panel.Tabs.Add(Button(TEXT("option"), (bOption ? TEXT("[x] ") : TEXT("[ ] ")) + StripRichText(Dialog.OptionText)));
		}
		Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceAnswer, FString(), 1, bOption ? 1 : 0), StripRichText(Dialog.ProceedText)));
		Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceAnswer, FString(), 0, bOption ? 1 : 0), StripRichText(Dialog.CancelText)));
		return Panel;
	}
	Panel.Title = StripRichText(Dialog.Title);
	Panel.Message = StripRichText(Dialog.Result);
	for (const FString* Line : { &Dialog.Data, &Dialog.Recovery, &Dialog.Transmit, &Dialog.Warning })
	{
		if (!Line->IsEmpty())
		{
			Panel.Rows.AddDefaulted_GetRef().Text = StripRichText(*Line);
		}
	}
	if (Dialog.PageCount > 1)
	{
		Panel.Tabs.Add(Button(CommandId(KspCareerCommand::SciencePage, FString(), -1), TEXT("Previous")));
		Panel.Tabs.Add(Button(CommandId(KspCareerCommand::SciencePage, FString(), 1), TEXT("Next")));
	}
	Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceKeep, FString()), TEXT("Keep")));
	Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceDiscard, FString()), Dialog.bShowReset ? TEXT("Reset") : TEXT("Discard")));
	Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceTransmit, FString()), TEXT("Transmit")));
	if (Dialog.bHasLab)
	{
		Panel.Footer.Add(Judged(CommandId(KspCareerCommand::ScienceLab, FString()), TEXT("Send to lab"), Dialog.bLabAvailable,
			TEXT("The lab cannot take it now")));
	}
	Panel.Footer.Add(Button(CommandId(KspCareerCommand::ScienceClose, FString()), TEXT("Close")));
	return Panel;
}

FKspPanel Recovery(const FKspRecoverySummary& Summary)
{
	FKspPanel Panel;
	Panel.Title = StripRichText(Summary.Title);
	Panel.Message = FString::Printf(TEXT("%s %s\nFunds +%.0f (%.0f)   Science +%.1f (%.1f)   Reputation +%.1f (%.1f)"),
		*StripRichText(Summary.Location), *StripRichText(Summary.Factor), Summary.FundsEarned, Summary.FundsTotal, Summary.ScienceEarned,
		Summary.ScienceTotal, Summary.ReputationEarned, Summary.ReputationTotal);
	for (const FString& Line : Summary.Lines)
	{
		Panel.Rows.AddDefaulted_GetRef().Text = StripRichText(Line);
	}
	Panel.Footer.Add(Button(CommandId(KspCareerCommand::RecoveryDismiss, FString()), TEXT("Continue")));
	return Panel;
}
}
