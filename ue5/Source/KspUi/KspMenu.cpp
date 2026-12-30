#include "KspMenu.h"

#include "KspHudAssets.h"
#include "KspStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// PauseMenu.draw's button size (PauseMenu.cs:174: 167 x 32)
	constexpr float ButtonWidth = 167.0f;
	constexpr float ButtonHeight = 32.0f;
	constexpr float WideButtonWidth = 320.0f;
	// this shell's own entries beside the game's menu scene
	constexpr float CornerWidth = 220.0f;
	constexpr float CornerHeight = 24.0f;
}

void SKspMenu::Construct(const FArguments& InArgs, const FKspMenuContent& InContent, const FKspHudAssets& Assets)
{
	Content = InContent;
	OnClicked = InArgs._OnClicked;

	int32 Columns = 1;
	bool bAny = false;
	for (const FKspMenuButton& Button : Content.Buttons)
	{
		Columns = FMath::Max(Columns, Button.Column + 1);
		bAny |= !Button.bInScene;
	}

	const TSharedRef<SVerticalBox> Panel = SNew(SVerticalBox);
	const auto AddText = [&Panel, &Assets](const FString& Text, float Size, bool bBold, const FLinearColor& Colour)
	{
		if (!Text.IsEmpty())
		{
			Panel->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(8.0f, 6.0f)
			[
				SNew(STextBlock).Text(FText::FromString(Text)).Font(Assets.Font(Size, bBold)).ColorAndOpacity(Colour)
					.Justification(ETextJustify::Center).WrapTextAt(430.0f)
			];
		}
	};
	AddText(Content.Title, 20.0f, true, KspStyle::TitleText());
	AddText(Content.SubTitle, 11.0f, false, KspStyle::MutedText());
	AddText(Content.Message, 13.0f, false, KspStyle::Text());

	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
		// the columns end level, as PauseMenu.draw's spacer makes them
		Stack->AddSlot().FillHeight(1.0f)[SNew(SBox)];
		for (const FKspMenuButton& Button : Content.Buttons)
		{
			if (Button.Column != Column || Button.bInScene)
			{
				continue;
			}
			const FName Id = Button.Id;
			TSharedPtr<SButton> Widget;
			Stack->AddSlot().AutoHeight().Padding(2.0f)
			[
				SNew(SBox).WidthOverride(Content.bOverScene ? CornerWidth : Columns > 1 ? ButtonWidth : WideButtonWidth)
					.HeightOverride(Content.bOverScene ? CornerHeight : ButtonHeight)
				[
					SAssignNew(Widget, SButton).ButtonStyle(&KspStyle::Button()).ForegroundColor(FSlateColor::UseForeground()).HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(0.0f)).IsEnabled(Button.bEnabled).IsFocusable(false)
						.OnClicked_Lambda([this, Id]()
						{
							OnClicked.ExecuteIfBound(Id);
							return FReply::Handled();
						})
					[
						SNew(STextBlock).Text(FText::FromString(Button.Label)).Font(Assets.Font(Content.bOverScene ? 11.0f : 13.0f)).ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
			];
			Widgets.Add(Id, Widget);
		}
		Row->AddSlot().AutoWidth().VAlign(VAlign_Fill).Padding(2.0f)[Stack];
	}
	Panel->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(8.0f)[Row];

	if (Content.Screen)
	{
		ChildSlot[Content.Screen.ToSharedRef()];
		return;
	}
	const EVisibility Frame = Content.Title.IsEmpty() && Content.Message.IsEmpty() && !bAny ? EVisibility::Collapsed : EVisibility::Visible;
	if (Content.bOverScene)
	{
		// only the panel takes the mouse; the 3D texts beside it stay reachable
		SetVisibility(EVisibility::SelfHitTestInvisible);
		ChildSlot.HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(16.0f)
		[
			SNew(SBorder).BorderImage(KspStyle::MenuWindow()).Padding(6.0f).Visibility(Frame)
			[
				Panel
			]
		];
		return;
	}
	ChildSlot
	[
		SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Content.bOpaque ? KspStyle::Backdrop() : KspStyle::Dim())
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBorder).BorderImage(KspStyle::MenuWindow())
				.Padding(12.0f).Visibility(Frame)
			[
				Panel
			]
		]
	];
}

bool SKspMenu::Press(FName Id)
{
	const FKspMenuButton* Button = FindButton(Id);
	const TSharedPtr<SButton>* Widget = Widgets.Find(Id);
	if (!Button || !Button->bEnabled || (!Widget && !Button->bInScene))
	{
		return false;
	}
	// keeps this widget alive: the click may close the menu
	const TSharedRef<SWidget> Self = AsShared();
	if (!Widget)
	{
		OnClicked.ExecuteIfBound(Id);
		return true;
	}
	const TSharedPtr<SButton> Pressed = *Widget;
	Pressed->SimulateClick();
	return true;
}

const FKspMenuButton* SKspMenu::FindButton(FName Id) const
{
	return Content.Buttons.FindByPredicate([Id](const FKspMenuButton& B) { return B.Id == Id; });
}
