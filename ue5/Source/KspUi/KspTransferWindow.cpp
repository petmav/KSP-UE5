#include "KspTransferWindow.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSceneFlow.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr float Width = 250.0f;   // ManeuverToolAppFrame

	FString Localized(const TCHAR* Tag)
	{
		return FKspSceneFlow::Localize(Tag);
	}
}

void SKspTransferWindow::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnAction = Args._OnAction;
	SetVisibility(EVisibility::SelfHitTestInvisible);
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Rows = Box;
	const TSharedRef<SWidget> Frame = SNew(SBox).WidthOverride(Width)
	[
		SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.035f, 0.039f, 0.047f, 0.97f)).Padding(0.0f)
		[
			Box
		]
	];
	Controls.Add("TransferPanel", Frame);
	ChildSlot[Frame];
}

TSharedRef<SWidget> SKspTransferWindow::Label(const FString& Value, float Size, FName TextTag, const FLinearColor& Colour) const
{
	FLinearColor Tinted = Colour;
	const FString Plain = KspPlainText(Value, Tinted);
	return SNew(STextBlock).Tag(TextTag).Text(FText::FromString(Plain)).Font(Assets->Font(Size)).ColorAndOpacity(FSlateColor(Tinted)).AutoWrapText(true);
}

TSharedRef<SWidget> SKspTransferWindow::Panel(const TCHAR* Sprite, TSharedRef<SWidget> Content, float Padding) const
{
	const TSharedRef<SOverlay> Over = SNew(SOverlay);
	if (Assets->Sprite(Sprite))
	{
		Over->AddSlot()[SNew(SKspSprite, Assets->Sprite(Sprite)).Visibility(EVisibility::HitTestInvisible)];
	}
	Over->AddSlot().Padding(Padding)[Content];
	return Over;
}

TSharedRef<SWidget> SKspTransferWindow::Section(const FString& Value) const
{
	return SNew(SBox).HeightOverride(22.0f)[Panel(TEXT("app_divider_pulldown_header"), Label(Value, 11), 3.0f)];
}

TSharedRef<SWidget> SKspTransferWindow::Row(const FString& Name, TSharedRef<SWidget> Value) const
{
	// nameLabel 70 wide, the value beside it
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)[SNew(SBox).WidthOverride(70.0f)[Label(Name, 10)]]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 1.0f, 4.0f, 1.0f)[Value];
}

TSharedRef<SWidget> SKspTransferWindow::Button(FName Name, const FString& Text, TFunction<void()> Click, bool bEnabled, bool bSelected)
{
	FLinearColor Tinted = bSelected ? FLinearColor(0.75f, 1.0f, 0.4f) : FLinearColor::White;
	const FString Plain = KspPlainText(Text, Tinted);
	const TSharedRef<SWidget> Widget = SNew(SButton).IsFocusable(false).IsEnabled(bEnabled).ContentPadding(FMargin(5.0f, 1.0f)).HAlign(HAlign_Center)
		.OnClicked_Lambda([this, Name]()
		{
			Press(Name);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(FText::FromString(Plain)).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(Tinted))
		];
	Controls.Add(Name, Widget);
	Clicks.Add(Name, MoveTemp(Click));
	return Widget;
}

bool SKspTransferWindow::Press(FName Name)
{
	const TFunction<void()>* Click = Clicks.Find(Name);
	const TSharedPtr<SWidget> Widget = Controls.FindRef(Name);
	if (!Click || !Widget || !Widget->IsEnabled())
	{
		return false;
	}
	// a copy: the click may rebuild the rows
	const TFunction<void()> Run = *Click;
	Run();
	return true;
}

void SKspTransferWindow::Toggle(bool& bFlag)
{
	bFlag = !bFlag;
	bDirty = true;
}

void SKspTransferWindow::Update(const FKspTransferView& View)
{
	if (bBuilt && !bDirty && View == Shown && View.Progress == Shown.Progress)
	{
		return;
	}
	Shown = View;
	bBuilt = true;
	bDirty = false;
	Rebuild();
}

void SKspTransferWindow::Rebuild()
{
	Rows->ClearChildren();
	const TSharedPtr<SWidget> Frame = Controls.FindRef("TransferPanel");
	Controls.Reset();
	Clicks.Reset();
	Controls.Add("TransferPanel", Frame);
	const FKspTransferView& V = Shown;
	const auto Add = [this](TSharedRef<SWidget> Widget, float Top = 0.0f) { Rows->AddSlot().AutoHeight().Padding(0.0f, Top, 0.0f, 0.0f)[Widget]; };

	// the header of the app frame
	Add(SNew(SBox).HeightOverride(22.0f)
	[
		Panel(TEXT("app_divider_pulldown_header_over"), SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Label(Localized(TEXT("#autoLOC_6002646")), 11, "tm_title")]
			+ SHorizontalBox::Slot().AutoWidth()[Button("close", TEXT("X"), [this]() { OnAction.ExecuteIfBound("close", 0); })], 3.0f)
	]);

	// ManeuverToolTopList, the pull down list of launch windows
	Add(Button("windows_tab", TEXT("Transfer Window Timing"), [this]() { Toggle(bWindows); }, true, bWindows), 2.0f);
	if (bWindows)
	{
		const auto Columns = [](TSharedRef<SWidget> A, TSharedRef<SWidget> B, TSharedRef<SWidget> C)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(90.0f)[A]]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(74.0f)[B]]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(74.0f)[C]];
		};
		Add(Columns(Label(V.HeaderTarget, 10), Label(V.HeaderWindowStart, 10), Label(V.HeaderWindowEnd, 10)));
		const TSharedRef<SScrollBox> Scroll = SNew(SScrollBox);
		for (const FKspTransferTarget& T : V.Targets)
		{
			const int32 Body = T.BodyId;
			const FName Name(*FString::Printf(TEXT("window_%d"), Body));
			Scroll->AddSlot()
			[
				Columns(Button(Name, T.Label, [this, Body]() { OnAction.ExecuteIfBound("target", Body); }, true, T.bSelected),
					Label(T.WindowStart, 9, FName(*FString::Printf(TEXT("tm_window_%d"), Body))), Label(T.WindowEnd, 9))
			];
		}
		Add(SNew(SBox).MaxDesiredHeight(130.0f)[Scroll]);
	}
	if (V.bErrorState)
	{
		Add(Label(V.ErrorText, 11, "tm_error", FLinearColor(1.0f, 0.6f, 0.2f)), 6.0f);
		return;
	}

	Add(Row(Localized(TEXT("#autoLOC_6002649")), Label(Localized(TEXT("#autoLOC_6002648")), 10, "tm_type")), 3.0f);
	const FString Position = V.Positions.IsValidIndex(V.PositionIndex) ? V.Positions[V.PositionIndex] : FString();
	Add(Row(Localized(TEXT("#autoLOC_6002650")), Button("position_dropdown", Position + TEXT("  v"), [this]() { Toggle(bPositions); })), 1.0f);
	if (bPositions)
	{
		for (int32 I = 0; I < V.Positions.Num(); ++I)
		{
			Add(Row(FString(), Button(FName(*FString::Printf(TEXT("position_%d"), I)), V.Positions[I], [this, I]()
			{
				bPositions = false;
				bDirty = true;
				OnAction.ExecuteIfBound("position", I);
			}, true, I == V.PositionIndex)));
		}
	}
	// TimeToggles: universal time or from now; date or seconds
	Add(Row(Localized(TEXT("#autoLOC_6002651")), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(40.0f)[Button("time_ut", TEXT("UT"), [this]() { if (bTimeOffset) { Toggle(bTimeOffset); } }, true, !bTimeOffset)]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(40.0f)[Button("time_offset", TEXT("T+"), [this]() { if (!bTimeOffset) { Toggle(bTimeOffset); } }, true, bTimeOffset)]]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f, 0.0f, 0.0f)[SNew(SBox).WidthOverride(40.0f)[Button("time_long", TEXT("y/d"), [this]() { if (bSeconds) { Toggle(bSeconds); } }, true, !bSeconds)]]
		+ SHorizontalBox::Slot().AutoWidth()[Button("time_secs", TEXT("s"), [this]() { if (!bSeconds) { Toggle(bSeconds); } }, true, bSeconds)]), 1.0f);

	// the input panel: the target
	Add(Section(Localized(TEXT("#autoLOC_6002648"))), 4.0f);
	const FKspTransferTarget* Target = V.Targets.FindByPredicate([](const FKspTransferTarget& T) { return T.bSelected; });
	Add(Row(Localized(TEXT("#autoLOC_6002665")), Button("target_dropdown", (Target ? Target->Label : FString(TEXT("-"))) + TEXT("  v"),
		[this]() { Toggle(bTargets); })), 2.0f);
	if (bTargets)
	{
		const TSharedRef<SScrollBox> Scroll = SNew(SScrollBox);
		for (const FKspTransferTarget& T : V.Targets)
		{
			const int32 Body = T.BodyId;
			Scroll->AddSlot()[Button(FName(*FString::Printf(TEXT("target_%d"), Body)), T.Label, [this, Body]()
			{
				bTargets = false;
				bDirty = true;
				OnAction.ExecuteIfBound("target", Body);
			}, true, T.bSelected)];
		}
		Add(SNew(SBox).MaxDesiredHeight(160.0f)[Scroll]);
	}
	if (!V.HelpText.IsEmpty())
	{
		Add(Label(V.HelpText, 9, "tm_help", FLinearColor(0.75f, 0.78f, 0.82f)), 3.0f);
	}
	if (V.State == KspTransferState::Calculating)
	{
		Add(Label(V.StateText, 11, "tm_state", FLinearColor(0.75f, 1.0f, 0.4f)), 3.0f);
		Add(Button("cancel", Localized(TEXT("#autoLOC_190768")), [this]() { OnAction.ExecuteIfBound("cancel", 0); }), 2.0f);
	}
	const bool bResult = V.State == KspTransferState::Complete;
	const auto Time = [this](double Seconds, const FString& Date, const FString& Offset)
	{
		if (bSeconds)
		{
			return FString::Printf(TEXT("%.0f"), Seconds) + Localized(TEXT("#autoLOC_6002317"));
		}
		return bTimeOffset ? Offset : Date;
	};
	if (bResult)
	{
		const auto Value = [this, &Add](const FString& Name, const FString& Text, const TCHAR* TextTag) { Add(Row(Name, Label(Text, 10, TextTag))); };
		Value(V.LabelDeparture, Time(V.DepartureUt, V.DepartureText, V.DepartureOffsetText), TEXT("tm_departure"));
		Value(V.LabelDepartureDv, V.DepartureDvText, TEXT("tm_departure_dv"));
		Value(V.LabelArrival, Time(V.ArrivalUt, V.ArrivalText, V.ArrivalOffsetText), TEXT("tm_arrival"));
		Value(V.LabelDuration, bSeconds ? FString::Printf(TEXT("%.0f"), V.TransferTime) + Localized(TEXT("#autoLOC_6002317")) : V.DurationText, TEXT("tm_duration"));
		if (!V.LowOrbitText.IsEmpty())
		{
			Add(Label(V.LowOrbitText, 9, "tm_low"));
		}
		if (!V.HighOrbitText.IsEmpty())
		{
			Add(Label(V.HighOrbitText, 9, "tm_high"));
		}
	}

	if (V.Question != 0)
	{
		Add(Label(V.QuestionTitle, 11, NAME_None, FLinearColor(1.0f, 0.75f, 0.2f)), 6.0f);
		Add(Label(V.QuestionMessage, 10, "tm_question"));
		const TSharedRef<SHorizontalBox> Answers = SNew(SHorizontalBox);
		const auto Answer = [this, &Answers](const TCHAR* Name, const FString& Text, int32 A)
		{
			if (!Text.IsEmpty())
			{
				Answers->AddSlot().AutoWidth().Padding(2.0f)[Button(Name, Text, [this, A]() { OnAction.ExecuteIfBound("answer", A); })];
			}
		};
		Answer(TEXT("question_ok"), V.QuestionOk, 1);
		Answer(TEXT("question_leave"), V.QuestionLeave, 2);
		Answer(TEXT("question_cancel"), V.QuestionCancel, 0);
		Add(Answers);
		return;
	}

	// BottomSection
	Add(Section(Localized(TEXT("#autoLOC_6002652"))), 6.0f);
	Add(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(5.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(130.0f).HeightOverride(28.0f)
			[
				Button("create", Localized(TEXT("#autoLOC_6002653")), [this]() { OnAction.ExecuteIfBound("create", 0); }, V.bCreateEnabled)
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(bResult ? Time(V.DepartureUt, V.DepartureText, V.DepartureOffsetText) : FString(), 10, "tm_time")]
			+ SVerticalBox::Slot().AutoHeight()[Label(bResult ? V.DepartureDvText : FString(), 10, "tm_dv")]
		], 4.0f);
	Add(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(5.0f, 2.0f)[Button("warp", TEXT("Warp to departure"), [this]() { OnAction.ExecuteIfBound("warp", 0); }, bResult)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)[Button("recalculate", TEXT("Recalculate"),
			[this]() { OnAction.ExecuteIfBound("recalculate", 0); }, V.TargetBody >= 0)], 2.0f);
}
