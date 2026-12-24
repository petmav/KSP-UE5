#include "KspPanel.h"

#include "KspHudAssets.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr float WindowWidth = 760.0f;
	constexpr float WindowHeight = 600.0f;
	const FLinearColor BoxColour(0.03f, 0.033f, 0.04f, 0.96f);
	const FLinearColor Grey(0.65f, 0.65f, 0.65f);
}

const FKspPanelButton* FKspPanel::Find(const FString& Id) const
{
	const auto Is = [&Id](const FKspPanelButton& B) { return B.Id == Id; };
	if (const FKspPanelButton* Tab = Tabs.FindByPredicate(Is))
	{
		return Tab;
	}
	for (const FKspPanelRow& Row : Rows)
	{
		if (const FKspPanelButton* Button = Row.Buttons.FindByPredicate(Is))
		{
			return Button;
		}
	}
	return Footer.FindByPredicate(Is);
}

TSharedRef<SWidget> SKspPanel::MakeButton(const FKspPanelButton& Button, const FKspHudAssets& Assets)
{
	const FString Id = Button.Id;
	TSharedPtr<SButton> Widget;
	const TSharedRef<SButton> Result = SAssignNew(Widget, SButton).HAlign(HAlign_Center).VAlign(VAlign_Center).IsEnabled(Button.bEnabled).IsFocusable(false)
		.ToolTipText(FText::FromString(Button.Reason))
		.OnClicked_Lambda([this, Id]()
		{
			OnClicked.ExecuteIfBound(Id);
			return FReply::Handled();
		})
	[
		SNew(STextBlock).Text(FText::FromString(Button.Label)).Font(Assets.Font(11.0f))
	];
	Widgets.Add(Id, Widget);
	return Result;
}

void SKspPanel::Construct(const FArguments& InArgs, const FKspPanel& InPanel, const FKspHudAssets& Assets)
{
	Panel = InPanel;
	OnClicked = InArgs._OnClicked;
	OnText = InArgs._OnText;
	const bool bBar = InArgs._Place == EKspPanelPlace::Bar;

	const auto Text = [&Assets](const FString& Value, float Size, bool bBold, const FLinearColor& Colour, float Wrap)
	{
		return SNew(STextBlock).Text(FText::FromString(Value)).Font(Assets.Font(Size, bBold)).ColorAndOpacity(Colour).WrapTextAt(Wrap);
	};
	const TSharedRef<SWrapBox> Tabs = SNew(SWrapBox).UseAllottedSize(true);
	for (const FKspPanelButton& Tab : Panel.Tabs)
	{
		Tabs->AddSlot().Padding(2.0f)[MakeButton(Tab, Assets)];
	}

	if (bBar)
	{
		SetVisibility(EVisibility::SelfHitTestInvisible);
		ChildSlot.HAlign(HAlign_Fill).VAlign(VAlign_Top)
		[
			SAssignNew(Box, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(BoxColour).Padding(8.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(Panel.Title, 15.0f, true, FLinearColor::White, 0.0f)]
				+ SVerticalBox::Slot().AutoHeight()[Text(Panel.Message, 11.0f, false, Grey, 0.0f)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Tabs]
			]
		];
		return;
	}

	SAssignNew(List, SScrollBox);
	List->SetScrollOffset(InArgs._Scroll);
	for (const FKspPanelRow& Row : Panel.Rows)
	{
		const TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
		FString Reasons;
		for (const FKspPanelButton& Button : Row.Buttons)
		{
			Buttons->AddSlot().AutoWidth().Padding(2.0f)[MakeButton(Button, Assets)];
			if (!Button.bEnabled && !Button.Reason.IsEmpty())
			{
				Reasons += (Reasons.IsEmpty() ? TEXT("") : TEXT("\n")) + Button.Reason;
			}
		}
		List->AddSlot().Padding(4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(Row.Text, 12.0f, true, FLinearColor::White, 460.0f)]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row.Detail.IsEmpty() ? SNullWidget::NullWidget : TSharedRef<SWidget>(Text(Row.Detail, 10.0f, false, Grey, 460.0f))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Reasons.IsEmpty() ? SNullWidget::NullWidget : TSharedRef<SWidget>(Text(Reasons, 10.0f, false, FLinearColor(0.9f, 0.6f, 0.2f), 460.0f))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Buttons]
		];
	}

	const TSharedRef<SHorizontalBox> Footer = SNew(SHorizontalBox);
	for (const FKspPanelButton& Button : Panel.Footer)
	{
		Footer->AddSlot().AutoWidth().Padding(4.0f)[MakeButton(Button, Assets)];
	}

	TSharedRef<SWidget> Entry = SNullWidget::NullWidget;
	if (Panel.bTextEntry)
	{
		Entry = SNew(SEditableTextBox).Text(FText::FromString(Panel.Text)).HintText(FText::FromString(Panel.TextHint))
			.OnTextChanged_Lambda([this](const FText& Value) { OnText.ExecuteIfBound(Value.ToString()); });
	}

	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SAssignNew(Box, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(BoxColour).Padding(12.0f)
		[
			SNew(SBox).WidthOverride(WindowWidth).MaxDesiredHeight(WindowHeight)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text(Panel.Title, 18.0f, true, FLinearColor::White, WindowWidth)]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)[Text(Panel.Message, 11.0f, false, FLinearColor::White, WindowWidth - 16.0f)]
				+ SVerticalBox::Slot().AutoHeight()[Entry]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)[Tabs]
				+ SVerticalBox::Slot().FillHeight(1.0f)[List.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Footer]
			]
		]
	];
}

bool SKspPanel::Press(const FString& Id)
{
	const FKspPanelButton* Button = Panel.Find(Id);
	const TSharedPtr<SButton>* Widget = Widgets.Find(Id);
	if (!Button || !Button->bEnabled || !Widget)
	{
		return false;
	}
	// the click may rebuild or close this widget
	const TSharedRef<SWidget> Self = AsShared();
	const TSharedPtr<SButton> Pressed = *Widget;
	Pressed->SimulateClick();
	return true;
}

bool SKspPanel::IsPointerOver() const
{
	return Box && Box->IsHovered();
}

float SKspPanel::GetScroll() const
{
	return List ? List->GetScrollOffset() : 0.0f;
}
