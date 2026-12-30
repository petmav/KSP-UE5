#include "KspEvaHud.h"

#include "KspHudAssets.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace KspEvaHudLocal
{
	const FLinearColor Dark(0.02f, 0.025f, 0.03f, 0.92f);
	const FLinearColor Pale(0.75f, 0.78f, 0.8f);

	TSharedRef<SBorder> Frame(const FLinearColor& Back)
	{
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FSlateColor(Back)).Padding(6.0f);
	}
}
using namespace KspEvaHudLocal;

void SKspEvaHud::Construct(const FArguments& Args, const FKspHudAssets* InAssets)
{
	Assets = InAssets;
	OnLeave = Args._OnLeave;
	OnTransfer = Args._OnTransfer;
	OnAnswer = Args._OnAnswer;
	CrewFrame = Frame(FLinearColor(0.02f, 0.025f, 0.03f, 0.75f));
	TipFrame = Frame(Dark);
	MenuFrame = Frame(Dark);
	QuestionFrame = Frame(Dark);
	for (const TSharedPtr<SBorder>& Box : { CrewFrame, TipFrame, MenuFrame, QuestionFrame })
	{
		Box->SetVisibility(EVisibility::Collapsed);
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 10.0f, 10.0f)[CrewFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
			.Padding(TAttribute<FMargin>::CreateLambda([this]() { return Beside(Shown.Pointer, TipFrame); }))[TipFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
			.Padding(TAttribute<FMargin>::CreateLambda([this]() { return Beside(Shown.MenuAt, MenuFrame); }))[MenuFrame.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[QuestionFrame.ToSharedRef()]
	];
}

FMargin SKspEvaHud::Beside(const FVector2D& Fraction, const TSharedPtr<SBorder>& Box) const
{
	const FVector2D Size = GetTickSpaceGeometry().GetLocalSize();
	const FVector2D Own = Box ? FVector2D(Box->GetDesiredSize()) : FVector2D::ZeroVector;
	const FVector2D At = FVector2D::Max(FVector2D::Min(Fraction * Size + FVector2D(14.0, 10.0), Size - Own), FVector2D::ZeroVector);
	return FMargin(float(At.X), float(At.Y), 0.0f, 0.0f);
}

TSharedRef<SWidget> SKspEvaHud::Text(FName Name, const FString& Label, float Size, bool bBold, const FLinearColor& Color)
{
	return SNew(STextBlock).Tag(Name).Text(FText::FromString(Label)).Font(Assets->Font(Size, bBold)).ColorAndOpacity(FSlateColor(Color));
}

TSharedRef<SWidget> SKspEvaHud::Button(FName Name, const FString& Label, bool bEnabled, TFunction<void()> Click)
{
	// not focusable: a focused button would take Space, which is KSP's stage key and a kerbal's jump
	const TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).IsEnabled(bEnabled).ContentPadding(FMargin(8.0f, 1.0f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnClicked_Lambda([Click = MoveTemp(Click)]()
		{
			Click();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(FText::FromString(Label)).Font(Assets->Font(10)).Justification(ETextJustify::Center)
		];
	Controls.Add(Name, Widget);
	return Widget;
}

bool SKspEvaHud::Press(FName Name)
{
	const TSharedPtr<SButton> Found = Controls.FindRef(Name);
	if (!Found || !Found->IsEnabled())
	{
		return false;
	}
	Found->SimulateClick();
	return true;
}

bool SKspEvaHud::IsPointerOver() const
{
	auto Over = [](const TSharedPtr<SBorder>& Box) { return Box && Box->GetVisibility().IsVisible() && Box->IsHovered(); };
	return Over(CrewFrame) || Over(MenuFrame) || Over(QuestionFrame);
}

bool SKspEvaHud::IsPointerOverMenu() const
{
	return MenuFrame && MenuFrame->GetVisibility().IsVisible() && MenuFrame->IsHovered();
}

void SKspEvaHud::Drop(const TCHAR* Prefix)
{
	for (auto It = Controls.CreateIterator(); It; ++It)
	{
		if (It.Key().ToString().StartsWith(Prefix))
		{
			It.RemoveCurrent();
		}
	}
}

bool SKspEvaHud::Open(const TSharedPtr<SBorder>& Box, bool bOpen)
{
	Box->SetVisibility(bOpen ? EVisibility::Visible : EVisibility::Collapsed);
	if (!bOpen)
	{
		Box->SetContent(SNullWidget::NullWidget);
	}
	return bOpen;
}

TSharedRef<SWidget> SKspEvaHud::CrewRow(const FKspEvaCrewRow& Row, FName ButtonName, FName TextName, bool bMenu)
{
	const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Text(TextName, Row.Name, 11, false, FLinearColor::White)]
			+ SVerticalBox::Slot().AutoHeight()[Text(NAME_None, Row.Detail, 9, false, Pale)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			Button(ButtonName, TEXT("EVA"), Row.bCanLeave, [this, Part = Row.PartId, Index = Row.Index, bMenu]() { OnLeave.ExecuteIfBound(Part, Index, bMenu); })
		];
	if (bMenu)
	{
		// never grey, for a tourist too (CrewHatchDialog.cs:135)
		Line->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			Button(FName(*FString::Printf(TEXT("menu_move_%d"), Row.Index)), TEXT("Transfer"), true,
				[this, Part = Row.PartId, Name = Row.Name]() { OnTransfer.ExecuteIfBound(Part, Name); })
		];
	}
	return Line;
}

void SKspEvaHud::BuildCrew()
{
	Drop(TEXT("eva_"));
	Drop(TEXT("crew_"));
	if (!Open(CrewFrame, !Shown.Crew.Rows.IsEmpty()))
	{
		return;
	}
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Text("eva_title", Shown.Crew.Title, 11, true, FLinearColor::White)]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Button("crew_fold", bFolded ? TEXT("+") : TEXT("-"), true, [this]()
				{
					bFolded = !bFolded;
					BuildCrew();
				})
			]
		];
	if (!bFolded)
	{
		if (!Shown.Crew.Note.IsEmpty())
		{
			Box->AddSlot().AutoHeight()[Text("eva_note", Shown.Crew.Note, 9, false, Pale)];
		}
		const TSharedRef<SScrollBox> Rows = SNew(SScrollBox);
		for (const FKspEvaCrewRow& Row : Shown.Crew.Rows)
		{
			const FString Id = FString::Printf(TEXT("%u_%d"), Row.PartId, Row.Index);
			Rows->AddSlot().Padding(0.0f, 2.0f)[CrewRow(Row, FName(*(TEXT("eva_") + Id)), FName(*(TEXT("eva_name_") + Id)), false)];
		}
		Box->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(240.0f)[Rows]];
	}
	CrewFrame->SetContent(SNew(SBox).MinDesiredWidth(210.0f)[Box]);
}

void SKspEvaHud::BuildMenu()
{
	Drop(TEXT("menu_"));
	if (!Open(MenuFrame, Shown.bMenu))
	{
		return;
	}
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Text("menu_title", Shown.Menu.Title, 12, true, FLinearColor::White)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[Text("menu_note", Shown.Menu.Note, 10, false, Pale)];
	for (const FKspEvaCrewRow& Row : Shown.Menu.Rows)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
			[CrewRow(Row, FName(*FString::Printf(TEXT("menu_%d"), Row.Index)), FName(*FString::Printf(TEXT("menu_name_%d"), Row.Index)), true)];
	}
	MenuFrame->SetContent(SNew(SBox).MinDesiredWidth(220.0f)[Box]);
}

void SKspEvaHud::BuildQuestion()
{
	Drop(TEXT("board_"));
	if (!Open(QuestionFrame, Shown.bQuestion))
	{
		return;
	}
	QuestionFrame->SetContent(SNew(SBox).WidthOverride(380.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text("board_title", Shown.QuestionTitle, 13, true, FLinearColor::White)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
		[
			SNew(STextBlock).Tag("board_text").Text(FText::FromString(Shown.QuestionText)).Font(Assets->Font(11)).AutoWrapText(true)
				.ColorAndOpacity(FSlateColor(FLinearColor::White))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)[Button("board_yes", Shown.QuestionYes, true, [this]() { OnAnswer.ExecuteIfBound(true); })]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)[Button("board_no", Shown.QuestionNo, true, [this]() { OnAnswer.ExecuteIfBound(false); })]
	]);
}

void SKspEvaHud::Update(const FKspEvaHudData& Data)
{
	// rebuilt only when it says something else: a button must survive between the press and the release of the mouse
	const bool bCrew = !(Data.Crew == Shown.Crew);
	const bool bMenu = Data.bMenu != Shown.bMenu || !(Data.Menu == Shown.Menu);
	const bool bTip = Data.Tooltip != Shown.Tooltip;
	const bool bQuestion = Data.bQuestion != Shown.bQuestion || Data.QuestionTitle != Shown.QuestionTitle || Data.QuestionText != Shown.QuestionText ||
		Data.QuestionYes != Shown.QuestionYes || Data.QuestionNo != Shown.QuestionNo;
	Shown = Data;
	if (bCrew)
	{
		BuildCrew();
	}
	if (bMenu)
	{
		BuildMenu();
	}
	if (bTip)
	{
		TipFrame->SetVisibility(Shown.Tooltip.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		TipFrame->SetContent(Text("eva_tooltip", Shown.Tooltip, 11, false, FLinearColor::White));
	}
	if (bQuestion)
	{
		BuildQuestion();
	}
}
