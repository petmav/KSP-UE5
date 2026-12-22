#include "KspPartWindow.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FString ItemKey(const FKspPartWindowItem& Item)
	{
		return FString::Printf(TEXT("%d_%s"), Item.ModuleIndex, *Item.Name);
	}

	/** Two decimals below 100, else none (UIPartActionResource.cs:75-90). */
	FString AmountText(double Amount)
	{
		return Amount < 100.0 ? FString::Printf(TEXT("%.2f"), Amount) : FString::Printf(TEXT("%.0f"), Amount);
	}
}

void SKspPartWindow::Construct(const FArguments& Args, const FKspHudAssets* InAssets)
{
	Assets = InAssets;
	OnPressed = Args._OnPressed;
	OnFlow = Args._OnFlow;
	OnClosed = Args._OnClosed;
	SAssignNew(TitleText, STextBlock).Tag("pw_title").Font(Assets->Font(12, true)).ColorAndOpacity(FSlateColor(FLinearColor::White));
	const TSharedRef<SWidget> Close = TextButton("close", TEXT("X"), [this]() { OnClosed.ExecuteIfBound(); });
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]()
		{
			const FVector2D Size = GetTickSpaceGeometry().GetLocalSize();
			const FVector2D Window = Frame ? FVector2D(Frame->GetDesiredSize()) : FVector2D::ZeroVector;
			// all of it stays in the viewport
			const FVector2D At = FVector2D::Max(FVector2D::Min(Position * Size, Size - Window), FVector2D::ZeroVector);
			return FMargin(float(At.X), float(At.Y), 0.0f, 0.0f);
		}))
		[
			SAssignNew(Frame, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FSlateColor(FLinearColor(0.02f, 0.025f, 0.03f, 0.92f))).Padding(6.0f)
			[
				SNew(SBox).MinDesiredWidth(230.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[TitleText.ToSharedRef()]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f, 0.0f, 0.0f)[Close]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[SAssignNew(Rows, SVerticalBox)]
				]
			]
		]
	];
}

TSharedRef<SWidget> SKspPartWindow::TextButton(FName Name, const FString& Label, TFunction<void()> Click)
{
	// not focusable: a focused button would take Space, which is KSP's stage key
	const TSharedRef<SWidget> Widget = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 1.0f)).HAlign(HAlign_Center)
		.OnClicked_Lambda([Click = MoveTemp(Click)]()
		{
			Click();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(FText::FromString(Label)).Font(Assets->Font(10))
		];
	Controls.Add(Name, Widget);
	return Widget;
}

bool SKspPartWindow::IsPointerOver() const
{
	return Frame->IsHovered();
}

void SKspPartWindow::Update(const FString& Title, const TArray<FKspPartWindowItem>& Items, const TArray<FKspPartResourceRow>& Resources)
{
	TitleText->SetText(FText::FromString(Title));
	FString NewKey;
	for (const FKspPartWindowItem& Item : Items)
	{
		if (!Item.GroupName.IsEmpty() && !OpenGroups.Contains(Item.GroupName))
		{
			OpenGroups.Add(Item.GroupName, !Item.bGroupCollapsed);
		}
		NewKey += FString::Printf(TEXT("%d.%s.%s.%s.%d|"), Item.Kind, *ItemKey(Item), *Item.GuiName, *Item.GroupTitle,
			int32(Item.GroupName.IsEmpty() || OpenGroups[Item.GroupName]));
	}
	for (const FKspPartResourceRow& Row : Resources)
	{
		NewKey += FString::Printf(TEXT("%s.%s.%d|"), *Row.Name, *Row.Title, int32(Row.bFlowButton));
	}
	if (NewKey != Key)
	{
		Key = NewKey;
		Rebuild(Items);
		RebuildResources(Resources);
	}
	for (int32 I = 0; I < Resources.Num(); ++I)
	{
		const FKspPartResourceRow& Row = Resources[I];
		FResourceWidgets& Widgets = ResourceRows[I];
		Widgets.Amount->SetText(FText::FromString(AmountText(Row.Amount) + TEXT(" / ") + AmountText(Row.MaxAmount)));
		Widgets.Bar->SetPercent(float(Row.Amount / Row.MaxAmount));
		Widgets.bFlow = Row.bFlow;
		if (Widgets.Flow)
		{
			Widgets.Flow->SetText(FText::FromString(Row.bFlow ? TEXT("open") : TEXT("closed")));
			Widgets.Flow->SetColorAndOpacity(FSlateColor(Row.bFlow ? FLinearColor(0.6f, 1.0f, 0.6f) : FLinearColor(1.0f, 0.5f, 0.4f)));
		}
	}
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		if (Values[I])
		{
			FLinearColor Color(0.75f, 0.9f, 0.75f);
			Values[I]->SetText(FText::FromString(KspPlainText(Items[I].ValueText, Color)));
			Values[I]->SetColorAndOpacity(FSlateColor(Color));
		}
	}
}

void SKspPartWindow::Rebuild(const TArray<FKspPartWindowItem>& Items)
{
	Rows->ClearChildren();
	Values.Reset();
	Values.SetNum(Items.Num());
	ShownCount = 0;
	const TSharedPtr<SWidget> Close = Controls.FindRef("close");
	Controls.Reset();
	Controls.Add("close", Close);

	auto AddItem = [this, &Items](int32 I)
	{
		const FKspPartWindowItem& Item = Items[I];
		const FString Id = ItemKey(Item);
		++ShownCount;
		if (Item.Kind == KspPartItem::Event)
		{
			Rows->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[TextButton(FName(*(TEXT("event_") + Id)), KspPlainText(Item.GuiName),
				[this, Module = Item.ModuleIndex, Name = Item.Name]() { OnPressed.ExecuteIfBound(Module, Name); })];
			return;
		}
		SAssignNew(Values[I], STextBlock).Tag(FName(*(TEXT("pw_value_") + Id))).Font(Assets->Font(10));
		Rows->AddSlot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(STextBlock).Tag(FName(*(TEXT("pw_name_") + Id))).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.8f, 0.8f)))
				.Text(FText::FromString(KspPlainText(Item.GuiName)))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(10.0f, 0.0f, 0.0f, 0.0f)[Values[I].ToSharedRef()]
		];
	};
	TSet<FString> Done;
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		const FString Group = Items[I].GroupName;
		if (Group.IsEmpty())
		{
			AddItem(I);
			continue;
		}
		if (Done.Contains(Group))
		{
			continue;
		}
		// the group where its first item is, with all of its items
		Done.Add(Group);
		const bool bOpen = OpenGroups[Group];
		const FString& Title = Items[I].GroupTitle.IsEmpty() ? Group : Items[I].GroupTitle;
		Rows->AddSlot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 1.0f)[TextButton(FName(*(TEXT("group_") + Group)),
			(bOpen ? TEXT("- ") : TEXT("+ ")) + KspPlainText(Title), [this, Group]() { OpenGroups[Group] = !OpenGroups[Group]; })];
		for (int32 K = I; bOpen && K < Items.Num(); ++K)
		{
			if (Items[K].GroupName == Group)
			{
				AddItem(K);
			}
		}
	}
}

void SKspPartWindow::RebuildResources(const TArray<FKspPartResourceRow>& Resources)
{
	ResourceRows.Reset();
	ResourceRows.SetNum(Resources.Num());
	for (int32 I = 0; I < Resources.Num(); ++I)
	{
		const FString& Name = Resources[I].Name;
		FResourceWidgets& Widgets = ResourceRows[I];
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Tag(FName(*(TEXT("pr_name_") + Name))).Font(Assets->Font(10, true)).ColorAndOpacity(FSlateColor(FLinearColor::White))
				.Text(FText::FromString(KspPlainText(Resources[I].Title)))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(Widgets.Amount, STextBlock).Tag(FName(*(TEXT("pr_amount_") + Name))).Font(Assets->Font(10))
			];
		if (Resources[I].bFlowButton)
		{
			SAssignNew(Widgets.Flow, STextBlock).Tag(FName(*(TEXT("pr_flow_") + Name))).Font(Assets->Font(10));
			const TSharedRef<SButton> Toggle = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(4.0f, 0.0f))
				.OnClicked_Lambda([this, I, Name]()
				{
					OnFlow.ExecuteIfBound(Name, !ResourceRows[I].bFlow);
					return FReply::Handled();
				})[Widgets.Flow.ToSharedRef()];
			Controls.Add(FName(*(TEXT("flow_") + Name)), Toggle);
			Line->AddSlot().AutoWidth().Padding(6.0f, 0.0f, 0.0f, 0.0f)[Toggle];
		}
		Rows->AddSlot().AutoHeight().Padding(0.0f, I == 0 ? 5.0f : 2.0f, 0.0f, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Line]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(5.0f)[SAssignNew(Widgets.Bar, SProgressBar)]]
		];
	}
}
