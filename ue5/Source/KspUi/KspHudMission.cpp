// The flight HUD's mission panel and dialogs (WP-UE-14d): what core's mission system serves (kspcore_mission_get_state / _objective).
// KSP's objective list is an app of the application launcher and its dialogs are prefabs; neither is extracted, so the places and looks
// are this shell's. Every text is the mission's, from core.
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor MissionPanelColor(0.015f, 0.015f, 0.015f, 0.85f);

	void SetRich(const TSharedPtr<STextBlock>& Block, const FString& Value)
	{
		const FString Plain = KspPlainText(Value);
		if (Block->GetText().ToString() != Plain)
		{
			Block->SetText(FText::AsCultureInvariant(Plain));
		}
	}
}

TSharedRef<SWidget> SKspHud::BuildMission()
{
	MissionTitle = Text("mission_title", 12, FLinearColor::White, true);
	MissionScore = Text("mission_score", 10);
	const TSharedRef<SWidget> Box = Panel("MissionPanel", FString(), MissionPanelColor, 6.0f,
		SNew(SBox).WidthOverride(240.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[MissionTitle.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight()[MissionScore.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[SAssignNew(ObjectiveBox, SVerticalBox)]
		]);
	Box->SetVisibility(EVisibility::Collapsed);
	return Box;
}

TSharedRef<SWidget> SKspHud::BuildMissionDialog()
{
	DialogHeading = Text("mission_heading", 13, FLinearColor::White, true);
	DialogMessage = Text("mission_message", 11);
	DialogMessage->SetAutoWrapText(true);
	DialogButtonText = Text("mission_button", 11);
	EndMessage = Text("mission_end_message", 12);
	EndMessage->SetAutoWrapText(true);
	EndScore = Text("mission_end_score", 11);
	EndScore->SetAutoWrapText(true);

	// not focusable: a focused button would take Space, which is KSP's stage key
	const TSharedRef<SButton> Press = SNew(SButton).IsFocusable(false).HAlign(HAlign_Center).OnClicked_Lambda([this]()
	{
		OnMissionDialog.ExecuteIfBound();
		return FReply::Handled();
	})[DialogButtonText.ToSharedRef()];
	Controls.Add("mission_dialog_button", Press);
	const TSharedRef<SButton> Close = SNew(SButton).IsFocusable(false).HAlign(HAlign_Center).OnClicked_Lambda([this]()
	{
		EndSerialClosed = EndSerialShown;
		return FReply::Handled();
	})[SNew(STextBlock).Text(FText::AsCultureInvariant(TEXT("Close"))).Font(Assets->Font(11))];
	Controls.Add("mission_end_close", Close);

	const TSharedRef<SWidget> Dialog = Panel("MissionDialog", FString(), MissionPanelColor, 10.0f,
		SNew(SBox).WidthOverride(380.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[DialogHeading.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)[DialogMessage.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Press]
		]);
	const TSharedRef<SWidget> End = Panel("MissionEndDialog", FString(), MissionPanelColor, 10.0f,
		SNew(SBox).WidthOverride(380.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[EndMessage.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)[EndScore.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Close]
		]);
	Dialog->SetVisibility(EVisibility::Collapsed);
	End->SetVisibility(EVisibility::Collapsed);
	return SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
		+ SVerticalBox::Slot().AutoHeight()[Dialog]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[End];
}

void SKspHud::UpdateMission(const FKspMissionView& Mission)
{
	const bool bDialog = Mission.bValid && Mission.DialogCount > 0;
	// the end dialog is shown once per asking and stays until it is closed
	const bool bEnd = Mission.bValid && Mission.EndSerial > 0 && Mission.EndSerial != EndSerialClosed;
	EndSerialShown = Mission.bValid ? Mission.EndSerial : 0;
	Controls["MissionPanel"]->SetVisibility(Mission.bValid ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["MissionDialog"]->SetVisibility(bDialog ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["MissionEndDialog"]->SetVisibility(bEnd ? EVisibility::Visible : EVisibility::Collapsed);
	if (!Mission.bValid)
	{
		return;
	}
	if (bDialog)
	{
		SetRich(DialogHeading, Mission.DialogHeading);
		SetRich(DialogMessage, Mission.DialogMessage);
		SetRich(DialogButtonText, Mission.DialogButton);
	}
	if (bEnd)
	{
		SetRich(EndMessage, Mission.EndMessage);
		SetRich(EndScore, Mission.EndScoreText);
	}
	SetRich(MissionTitle, Mission.Title);
	SetRich(MissionScore, Mission.bScoreEnabled ? FString::Printf(TEXT("Score %g / %g"), Mission.Score, Mission.MaxScore) : FString());

	FString Key;
	for (const FKspMissionObjective& Objective : Mission.Objectives)
	{
		Key += FString::Printf(TEXT("%s.%s.%d%d%d|"), *Objective.Title, *Objective.Description, int32(Objective.bReached),
			int32(Objective.bActive), int32(Objective.bNext));
	}
	if (Key == MissionKey)
	{
		return;
	}
	MissionKey = Key;
	ObjectiveBox->ClearChildren();
	for (int32 I = 0; I < Mission.Objectives.Num(); ++I)
	{
		const FKspMissionObjective& Objective = Mission.Objectives[I];
		const TSharedRef<STextBlock> Line = Text(FName(*FString::Printf(TEXT("mission_objective_%d"), I)), 11,
			Objective.bReached ? FLinearColor(0.6f, 1.0f, 0.6f) : Objective.bNext || Objective.bActive ? FLinearColor::White
			: FLinearColor(0.55f, 0.55f, 0.55f));
		Line->SetAutoWrapText(true);
		Line->SetText(FText::AsCultureInvariant((Objective.bReached ? TEXT("[x] ") : TEXT("[ ] ")) + KspPlainText(Objective.Title) +
			(Objective.Description.IsEmpty() ? FString() : TEXT("\n") + KspPlainText(Objective.Description))));
		ObjectiveBox->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[Line];
	}
}
