#include "KspHud.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSim.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor DarkPanel(0.015f, 0.015f, 0.015f, 0.8f);
	const FLinearColor LightPanel(0.45f, 0.45f, 0.45f, 0.9f);

	/** A TextMeshPro string as core sends it ("<color=#RRGGBB>...</color>"): the text without tags, the colour of the first tag. */
	FString PlainText(const FString& Rich, FLinearColor& Color)
	{
		const int32 At = Rich.Find(TEXT("<color=#"));
		if (At != INDEX_NONE && Rich.Len() >= At + 14)
		{
			Color = FLinearColor(FColor::FromHex(Rich.Mid(At + 8, 6)));
		}
		FString Out;
		Out.Reserve(Rich.Len());
		for (int32 I = 0; I < Rich.Len(); ++I)
		{
			if (Rich[I] == TEXT('<'))
			{
				const int32 End = Rich.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I);
				if (End != INDEX_NONE)
				{
					I = End;
					continue;
				}
			}
			Out.AppendChar(Rich[I]);
		}
		return Out;
	}

	void Set(const TSharedPtr<STextBlock>& Block, const FString& Value)
	{
		if (Block->GetText().ToString() != Value)
		{
			Block->SetText(FText::FromString(Value));
		}
	}

	void SetRich(const TSharedPtr<STextBlock>& Block, const FString& Rich)
	{
		FLinearColor Color = FLinearColor::Black;
		Set(Block, PlainText(Rich, Color));
		Block->SetColorAndOpacity(FSlateColor(Color));
	}
}

TSharedRef<STextBlock> SKspHud::Text(FName InTag, float Size, const FLinearColor& Color, bool bBold)
{
	return SNew(STextBlock).Tag(InTag).Font(Assets->Font(Size, bBold)).ColorAndOpacity(FSlateColor(Color));
}

TSharedRef<SWidget> SKspHud::Panel(const FString& Role, const FLinearColor& Fallback, TSharedRef<SWidget> Content)
{
	const FKspHudSprite* Sprite = Assets->Sprite(Role);
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
	FLinearColor Tint = Fallback;
	if (Sprite && Sprite->Atlas)
	{
		TSharedPtr<FSlateBrush> Own = MakeShared<FSlateBrush>(*Sprite->Atlas);
		// the atlas keeps Unity's row order (first row = bottom): the region is turned over
		Own->SetUVRegion(FBox2f(FVector2f(Sprite->Uv.Min.X, Sprite->Uv.Max.Y), FVector2f(Sprite->Uv.Max.X, Sprite->Uv.Min.Y)));
		PanelBrushes.Add(Own);
		Brush = Own.Get();
		Tint = FLinearColor::White;
	}
	TSharedRef<SBorder> Border = SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(FSlateColor(Tint)).Padding(6.0f)[Content];
	Panels.Add(Border);
	Controls.FindOrAdd(FName(*Role), Border);
	return Border;
}

TSharedRef<SWidget> SKspHud::Button(FName Name, int32 Command, int32 I0, TSharedRef<SWidget> Content)
{
	// not focusable: a focused button would take Space, which is KSP's stage key
	TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).OnClicked_Lambda([this, Command, I0]()
	{
		OnCommand.ExecuteIfBound(Command, I0);
		return FReply::Handled();
	})[Content];
	Controls.Add(Name, Widget);
	return Widget;
}

void SKspHud::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnCommand = Args._OnCommand;

	SAssignNew(AltMode, STextBlock).Tag("alt_mode").Font(Assets->Font(12, true));
	AltDrums = Text("alt_drums", 24, FLinearColor::White, true);
	AltUnit = Text("alt_unit", 12);
	VerticalSpeed = Text("vs_text", 16);
	SpeedTitle = Text("speed_title", 12, FLinearColor(0.2f, 0.9f, 0.2f));
	SpeedValue = Text("speed_text", 18, FLinearColor(0.2f, 0.9f, 0.2f), true);
	Heading = Text("heading", 14);
	Maneuver = Text("maneuver_readout", 12);
	SinkLed = SNew(SBox).WidthOverride(10.0f).HeightOverride(10.0f)
		[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FSlateColor(FLinearColor::Red))];

	const TSharedRef<SWidget> Altimeter = Panel(TEXT("AltimeterPanel"), DarkPanel,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Button("altimeter", KspCommand::AltimeterMode, 0, AltMode.ToSharedRef())]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)[AltDrums.ToSharedRef()]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[AltUnit.ToSharedRef()]);
	const TSharedRef<SWidget> Sink = Panel(TEXT("VerticalSpeedPanel"), DarkPanel,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[VerticalSpeed.ToSharedRef()]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)[SinkLed.ToSharedRef()]);

	const TSharedRef<SWidget> Speed = Panel(TEXT("SpeedPanel"), DarkPanel,
		Button("speed", KspCommand::CycleSpeedMode, 0,
			SNew(SBox).WidthOverride(140.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SpeedTitle.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SpeedValue.ToSharedRef()]
			]));
	const TSharedRef<SWidget> Ball = Panel(TEXT("NavballFrame"), FLinearColor(0.015f, 0.015f, 0.015f, 0.35f),
		SAssignNew(Navball, SKspNavball, &Assets.ToSharedRef().Get()));
	// RCS 8, SAS 16: KSPActionGroup (KSPActionGroup.cs); core has no view of their state, so the buttons show none
	const TSharedRef<SWidget> Toggles = Panel(TEXT("NavballFrame"), DarkPanel,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Button("sas", KspCommand::ActionGroup, 16, SNew(STextBlock).Text(FText::FromString(TEXT("SAS"))).Font(Assets->Font(12)))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[Button("rcs", KspCommand::ActionGroup, 8, SNew(STextBlock).Text(FText::FromString(TEXT("RCS"))).Font(Assets->Font(12)))]);

	const TSharedRef<SWidget> Staging = Panel(TEXT("StagingPanel"), DarkPanel, SNew(SBox).MinDesiredWidth(150.0f)[SAssignNew(StagingBox, SVerticalBox)]);
	const TSharedRef<SWidget> Resources = Panel(TEXT("ResourcePanel"), LightPanel,
		SNew(SBox).WidthOverride(230.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
				[Button("resource_mode", KspCommand::ResourceMode, 0, SNew(STextBlock).Text(FText::FromString(TEXT("Vessel / Stage"))).Font(Assets->Font(10)))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(ResourceBox, SVerticalBox)]
		]);

	TSharedRef<SOverlay> Root = SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
		[
			SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SHorizontalBox::Slot().AutoWidth()[Altimeter]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f, 0.0f, 0.0f)[Sink]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom)
		[
			SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Toggles]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Maneuver.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Speed]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Ball]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Heading.ToSharedRef()]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)[Staging]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)[Resources];

	// ScreenMessageStyle: upper centre, upper left, upper right, lower centre, kerbal EVA (placed with the upper centre)
	const EHorizontalAlignment Horizontal[5] = { HAlign_Center, HAlign_Left, HAlign_Right, HAlign_Center, HAlign_Center };
	const EVerticalAlignment Vertical[5] = { VAlign_Top, VAlign_Top, VAlign_Top, VAlign_Bottom, VAlign_Top };
	const float Inset[5] = { 80.0f, 80.0f, 320.0f, 300.0f, 110.0f };
	for (int32 I = 0; I < 5; ++I)
	{
		SAssignNew(MessageBoxes[I], SVerticalBox).Visibility(EVisibility::HitTestInvisible);
		Root->AddSlot().HAlign(Horizontal[I]).VAlign(Vertical[I])
			.Padding(FMargin(10.0f, Vertical[I] == VAlign_Top ? Inset[I] : 0.0f, 10.0f, Vertical[I] == VAlign_Bottom ? Inset[I] : 0.0f))
			[MessageBoxes[I].ToSharedRef()];
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot[Root];
}

bool SKspHud::IsPointerOverUi() const
{
	for (const TSharedPtr<SWidget>& Widget : Panels)
	{
		if (Widget->GetVisibility().IsVisible() && Widget->IsHovered())
		{
			return true;
		}
	}
	return false;
}

void SKspHud::Update(const FKspHudData& Data)
{
	const FKspReadoutsView& R = Data.Readouts;
	const FKspNavballView& N = Data.Navball;
	Navball->SetView(N);
	Set(Heading, N.Heading);
	Set(Maneuver, N.bManeuver ? N.ManeuverReadout : FString());

	Set(SpeedTitle, R.SpeedTitle);
	Set(SpeedValue, R.SpeedText);
	SpeedTitle->SetJustification(R.SpeedAlignment == 0 ? ETextJustify::Left : R.SpeedAlignment == 2 ? ETextJustify::Right : ETextJustify::Center);

	Set(AltMode, !R.bValid ? FString() : R.AltimeterMode == 2 ? TEXT("AGL") : TEXT("ASL"));
	FString Drums;
	if (R.bValid)
	{
		for (int32 I = R.DrumDigits.Num() - 1; I >= 0; --I)
		{
			Drums.AppendInt(int32(R.DrumDigits[I]));
		}
		if (R.bNegative)
		{
			Drums.InsertAt(0, TEXT('-'));
		}
	}
	Set(AltDrums, Drums);
	Set(AltUnit, R.bValid && R.bHasUnitDrum && R.UnitDigit != 0.0 ? FString::Printf(TEXT("unit %d"), int32(R.UnitDigit)) : FString());
	Set(VerticalSpeed, R.bValid ? FString::Printf(TEXT("%.1f"), R.VerticalSpeed) : FString());
	SinkLed->SetVisibility(R.bValid && R.bSinkRateLed ? EVisibility::HitTestInvisible : EVisibility::Hidden);

	RebuildStaging(Data.Staging);
	RebuildResources(Data.Resources);
	RebuildMessages(Data.Messages);
}

void SKspHud::RebuildStaging(const FKspStagingView& Staging)
{
	FString Key = FString::Printf(TEXT("%d:%d"), int32(Staging.bValid), Staging.CurrentStage);
	for (const FKspStagingStage& Stage : Staging.Stages)
	{
		Key += FString::Printf(TEXT("|%d"), Stage.InverseStage);
		for (const FKspStagingIcon& Icon : Stage.Icons)
		{
			Key += FString::Printf(TEXT(",%u.%d.%d.%u.%s"), Icon.PartId, int32(Icon.bActive), int32(Icon.bGrouped), Icon.GroupedCount, *Icon.Icon);
		}
	}
	if (Key == StagingKey)
	{
		return;
	}
	StagingKey = Key;
	StagingBox->ClearChildren();
	if (!Staging.bValid)
	{
		return;
	}
	auto Line = [this](FName InTag, const FString& Value, float Size, float Indent, bool bBold)
	{
		TSharedRef<STextBlock> Block = Text(InTag, Size, FLinearColor::White, bBold);
		Block->SetText(FText::FromString(Value));
		StagingBox->AddSlot().AutoHeight().Padding(Indent, 0.0f, 0.0f, 0.0f)[Block];
	};
	Line("stage_current", FString::Printf(TEXT("STAGE %d"), Staging.CurrentStage), 14, 0.0f, true);
	// stage 0 is the bottom of the stack
	for (int32 S = Staging.Stages.Num() - 1; S >= 0; --S)
	{
		const FKspStagingStage& Stage = Staging.Stages[S];
		Line(FName(*FString::Printf(TEXT("stage_%d"), S)), FString::FromInt(Stage.InverseStage), 12, 0.0f, true);
		for (const FKspStagingIcon& Icon : Stage.Icons)
		{
			if (Icon.bActive && !Icon.bGrouped)
			{
				const FString Value = Icon.GroupedCount > 0 ? FString::Printf(TEXT("%s +%u"), *Icon.Icon, Icon.GroupedCount) : Icon.Icon;
				Line(FName(*FString::Printf(TEXT("icon_%u"), Icon.PartId)), Value, 10, 14.0f, false);
			}
		}
	}
}

void SKspHud::RebuildResources(const TArray<FKspResourceRow>& Rows)
{
	FString Key;
	for (const FKspResourceRow& Row : Rows)
	{
		Key += FString::Printf(TEXT("%d.%s|"), Row.ResourceId, *Row.Name);
	}
	if (Key != ResourceKey)
	{
		ResourceKey = Key;
		ResourceBox->ClearChildren();
		ResourceAmounts.Reset();
		ResourceMaxes.Reset();
		ResourceRates.Reset();
		ResourceBars.Reset();
		for (const FKspResourceRow& Row : Rows)
		{
			auto Block = [this, &Row](const TCHAR* Prefix, bool bBold)
			{
				return Text(FName(*FString::Printf(TEXT("%s_%d"), Prefix, Row.ResourceId)), 10, FLinearColor::Black, bBold);
			};
			TSharedRef<STextBlock> Name = Block(TEXT("res_name"), true);
			Name->SetText(FText::FromString(Row.Name));
			ResourceAmounts.Add(Block(TEXT("res_amount"), false));
			ResourceMaxes.Add(Block(TEXT("res_max"), false));
			ResourceRates.Add(Block(TEXT("res_rate"), false));
			TSharedPtr<SProgressBar> Bar;
			ResourceBox->AddSlot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Name]
				+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(6.0f)[SAssignNew(Bar, SProgressBar)]]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)[ResourceAmounts.Last().ToSharedRef()]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center)[ResourceRates.Last().ToSharedRef()]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)[ResourceMaxes.Last().ToSharedRef()]
				]
			];
			ResourceBars.Add(Bar);
		}
	}
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		SetRich(ResourceAmounts[I], Rows[I].AmountText);
		SetRich(ResourceMaxes[I], Rows[I].MaxText);
		SetRich(ResourceRates[I], Rows[I].RateText);
		ResourceBars[I]->SetPercent(Rows[I].Bar);
	}
}

void SKspHud::RebuildMessages(const TArray<FKspScreenMessage>& Messages)
{
	FString Key;
	for (const FKspScreenMessage& Message : Messages)
	{
		Key += FString::Printf(TEXT("%d.%s|"), Message.Style, *Message.Text);
	}
	if (Key == MessageKey)
	{
		return;
	}
	MessageKey = Key;
	for (const TSharedPtr<SVerticalBox>& Box : MessageBoxes)
	{
		Box->ClearChildren();
	}
	for (int32 I = 0; I < Messages.Num(); ++I)
	{
		FLinearColor Color = FLinearColor(1.0f, 0.85f, 0.2f);
		TSharedRef<STextBlock> Block = Text(FName(*FString::Printf(TEXT("msg_%d"), I)), 14, FLinearColor::White, true);
		Block->SetText(FText::FromString(PlainText(Messages[I].Text, Color)));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowOffset(FVector2D(1.0, 1.0));
		MessageBoxes[FMath::Clamp(Messages[I].Style, 0, 4)]->AddSlot().AutoHeight().HAlign(HAlign_Center)[Block];
	}
}
