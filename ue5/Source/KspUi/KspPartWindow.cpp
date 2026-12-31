#include "KspPartWindow.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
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
	OnField = Args._OnField;
	OnFlow = Args._OnFlow;
	OnTransfer = Args._OnTransfer;
	OnClosed = Args._OnClosed;
	OnAmount = Args._OnAmount;
	OnVariant = Args._OnVariant;
	OnColour = Args._OnColour;
	SAssignNew(TitleText, STextBlock).Tag("pw_title").Font(Assets->Font(12, true)).ColorAndOpacity(FSlateColor(FLinearColor::White));
	const TSharedRef<SWidget> Close = TextButton("close", TEXT("X"), [this]() { OnClosed.ExecuteIfBound(); });
	TSharedRef<SWidget> Pin = SNullWidget::NullWidget;
	if (Args._CanPin)
	{
		Pin = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 1.0f)).ToolTipText(INVTEXT("Keep this window open"))
			.OnClicked_Lambda([this]()
			{
				bPinned = !bPinned;
				PinText->SetColorAndOpacity(FSlateColor(bPinned ? FLinearColor(1.0f, 0.75f, 0.2f) : FLinearColor(0.7f, 0.7f, 0.7f)));
				return FReply::Handled();
			})
			[
				SAssignNew(PinText, STextBlock).Text(INVTEXT("PIN")).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.7f, 0.7f)))
			];
		Controls.Add("pin", Pin);
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]()
		{
			const FVector2D At = Corner();
			return FMargin(float(At.X), float(At.Y), 0.0f, 0.0f);
		}))
		[
			SAssignNew(Frame, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FSlateColor(FLinearColor(0.02f, 0.025f, 0.03f, 0.92f))).Padding(6.0f)
			// the whole window is the handle, as in KSP; its buttons and sliders take their own clicks
			.OnMouseButtonDown_Lambda([this](const FGeometry&, const FPointerEvent& Event)
			{
				return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled().CaptureMouse(Frame.ToSharedRef()) : FReply::Unhandled();
			})
			.OnMouseMove_Lambda([this](const FGeometry& Geometry, const FPointerEvent& Event)
			{
				if (!Frame->HasMouseCapture())
				{
					return FReply::Unhandled();
				}
				DragBy(FVector2D(Event.GetCursorDelta()) / FMath::Max(double(Geometry.Scale), 1.0e-3));
				return FReply::Handled();
			})
			.OnMouseButtonUp_Lambda([this](const FGeometry&, const FPointerEvent& Event)
			{
				return Frame->HasMouseCapture() && Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
			})
			[
				SNew(SBox).MinDesiredWidth(230.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[TitleText.ToSharedRef()]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f, 0.0f, 0.0f)[Pin]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4.0f, 0.0f, 0.0f, 0.0f)[Close]
					]
					// the title stays, what is under it scrolls once the window is as tall as KSP lets it get
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)[SNew(SBox).MaxDesiredHeight_Lambda([this]()
						{
							const double Height = GetTickSpaceGeometry().GetLocalSize().Y;
							// UIPartActionWindow.cs:340: the screen's height less 60 at each edge; 40 of it are the title and the frame
							return Height > 0.0 ? FOptionalSize(float(FMath::Max(80.0, Height - 2.0 * 60.0 - 40.0))) : FOptionalSize();
						})
						[
							SNew(SScrollBox).Tag("pw_scroll")
							+ SScrollBox::Slot()[SAssignNew(Rows, SVerticalBox)]
							+ SScrollBox::Slot()[SAssignNew(ExtraBox, SBox)]
						]]
				]
			]
		]
	];
}

void SKspPartWindow::SetExtra(const TSharedPtr<SWidget>& Widget)
{
	if (Extra.Pin() != Widget)
	{
		Extra = Widget;
		ExtraBox->SetContent(Widget ? Widget.ToSharedRef() : SNullWidget::NullWidget);
	}
}

FVector2D SKspPartWindow::Corner() const
{
	const FVector2D Size = GetTickSpaceGeometry().GetLocalSize();
	const FVector2D Window = Frame ? FVector2D(Frame->GetDesiredSize()) : FVector2D::ZeroVector;
	FVector2D At = Position * Size - FVector2D(bRightCorner ? Window.X : 0.0, 0.0);
	double Margin = 0.0;
	if (bBeside)
	{
		// GameSettings.PAW_SCREEN_OFFSET_X 200, the window's own screenEdgeOffset 20 (UIPartActionWindow.cs:96)
		At = Position * Size + FVector2D(bBesideRight ? 200.0 : -200.0 - Window.X, -0.5 * Window.Y);
		Margin = 20.0;
	}
	// all of it stays in the viewport
	return FVector2D::Max(FVector2D::Min(At, Size - Window - FVector2D(Margin)), FVector2D(Margin, FMath::Max(Margin, double(TopKeep))));
}

void SKspPartWindow::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// two ticks: the rows and grids of the first Update have their size then. After that the window stays where it is, as KSP's does
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (bBeside && Size.X > 0.0 && Size.Y > 0.0 && Frame->GetDesiredSize().Y > 0.0f && ++BesideTicks >= 3)
	{
		Position = Corner() / Size;
		bBeside = false;
		bRightCorner = false;
	}
}

void SKspPartWindow::DragBy(const FVector2D& Delta)
{
	const FVector2D Size = GetTickSpaceGeometry().GetLocalSize();
	if (Size.X > 0.0 && Size.Y > 0.0)
	{
		SetPosition((Corner() + Delta) / Size);
		SetPosition(Corner() / Size);   // a drag past the edge does not have to be taken back
	}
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

bool SKspPartWindow::SetAmount(const FString& Resource, double Fraction)
{
	if (!Controls.Contains(FName(*(TEXT("amount_") + Resource))) || !OnAmount.IsBound())
	{
		return false;
	}
	OnAmount.Execute(Resource, Fraction);
	return true;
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
		NewKey += FString::Printf(TEXT("%d.%s.%s.%s.%d.%d|"), Item.Kind, *ItemKey(Item), *Item.GuiName, *Item.GroupTitle,
			int32(Item.GroupName.IsEmpty() || OpenGroups[Item.GroupName]), Item.ControlKind);
	}
	NewKey += Picker + TEXT("|");
	for (const FKspPartResourceRow& Row : Resources)
	{
		NewKey += FString::Printf(TEXT("%s.%s.%s.%d.%d|"), *Row.Name, *Row.Title, *Row.Label, int32(Row.bFlowButton), Row.Transfer);
	}
	for (const FKspEditorVariant& Variant : Variants)
	{
		NewKey += FString::Printf(TEXT("%d.%s.%d|"), Variant.Index, *Variant.Name, int32(Variant.bSelected));
	}
	Fields = Items;
	if (NewKey != Key)
	{
		Key = NewKey;
		Rebuild(Items);
		RebuildResources(Resources);
	}
	// the colour's bytes are the game's gamma values
	auto Shown = [](const FLinearColor& Value) { return FSlateColor(FLinearColor::FromSRGBColor(Value.ToFColor(false))); };
	if (Swatch)
	{
		Swatch->SetBorderBackgroundColor(Shown(Colour));
	}
	for (int32 I = 0; I < Swatches.Num() && I < Fields.Num(); ++I)
	{
		if (Swatches[I])
		{
			Swatches[I]->SetBorderBackgroundColor(Shown(ColourOf(I)));
		}
	}
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		if (ColourSliders[Channel] && Fields.IsValidIndex(PickerItem))
		{
			ColourSliders[Channel]->SetValue(ColourOf(PickerItem).Component(Channel));
		}
	}
	for (int32 I = 0; I < Resources.Num(); ++I)
	{
		const FKspPartResourceRow& Row = Resources[I];
		FResourceWidgets& Widgets = ResourceRows[I];
		Widgets.Amount->SetText(FText::FromString(AmountText(Row.Amount) + TEXT(" / ") + AmountText(Row.MaxAmount)));
		Widgets.Bar->SetPercent(float(Row.Amount / Row.MaxAmount));
		Widgets.bFlow = Row.bFlow;
		if (Widgets.Slider)
		{
			Widgets.Slider->SetValue(float(FMath::Clamp(Row.Amount / Row.MaxAmount, 0.0, 1.0)));
		}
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
		if (Sliders[I])
		{
			// SetSliderValue (UIPartActionFloatRange.cs:94): where core's value lies in the range
			const double Range = Items[I].ControlMax - Items[I].ControlMin;
			Sliders[I]->SetValue(Range > 0.0 ? float(FMath::Clamp((Items[I].ControlValue - Items[I].ControlMin) / Range, 0.0, 1.0)) : 0.0f);
		}
	}
}

void SKspPartWindow::Rebuild(const TArray<FKspPartWindowItem>& Items)
{
	Rows->ClearChildren();
	Values.Reset();
	Values.SetNum(Items.Num());
	Sliders.Reset();
	Sliders.SetNum(Items.Num());
	Swatch.Reset();
	Swatches.Reset();
	Swatches.SetNum(Items.Num());
	Swatch.Reset();
	PickerItem = INDEX_NONE;
	for (TSharedPtr<SSlider>& Slider : ColourSliders)
	{
		Slider.Reset();
	}
	ShownCount = 0;
	const TSharedPtr<SWidget> Close = Controls.FindRef("close"), Pin = Controls.FindRef("pin");
	Controls.Reset();
	Controls.Add("close", Close);
	if (Pin)
	{
		Controls.Add("pin", Pin);
	}

	auto AddItem = [this, &Items](int32 I)
	{
		const FKspPartWindowItem& Item = Items[I];
		// UIPartActionVariantSelector: ModulePartVariants' variantIndex is the list of variants, never a value row
		if (Item.Control == TEXT("UI_VariantSelector"))
		{
			return;
		}
		const FString Id = ItemKey(Item);
		++ShownCount;
		if (Item.Kind == KspPartItem::Event)
		{
			Rows->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[TextButton(FName(*(TEXT("event_") + Id)), KspPlainText(Item.GuiName),
				[this, Module = Item.ModuleIndex, Name = Item.Name]() { OnPressed.ExecuteIfBound(Module, Name); })];
			return;
		}
		if (Item.Name == TEXT("colorChanger"))
		{
			AddColourPicker(Item, Id, I, false);
			return;
		}
		if (Item.ControlKind == KspPartControl::Color)
		{
			AddColourPicker(Item, Id, I, true);
			return;
		}
		SAssignNew(Values[I], STextBlock).Tag(FName(*(TEXT("pw_value_") + Id))).Font(Assets->Font(10));
		TSharedRef<SWidget> Value = Values[I].ToSharedRef();
		if (Item.ControlKind == KspPartControl::Toggle || Item.ControlKind == KspPartControl::Cycle)
		{
			// the button shows the state's text; a switch asks for the other state (OnTap, UIPartActionToggle.cs:64-73), a cycle is
			// one click to the next one (UIPartActionCycle.cs:45-53), which core takes
			const bool bCycle = Item.ControlKind == KspPartControl::Cycle;
			Value = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 0.0f))
				.OnClicked_Lambda([this, I, bCycle]()
				{
					OnField.ExecuteIfBound(Fields[I].ModuleIndex, Fields[I].Name, Fields[I].ControlValue != 0.0 ? 0.0 : 1.0, bCycle);
					return FReply::Handled();
				})[Value];
			Controls.Add(FName(*(FString(bCycle ? TEXT("cycle_") : TEXT("toggle_")) + Id)), Value);
		}
		else if (Item.ControlKind == KspPartControl::Choose)
		{
			// UIPartActionChooseOption's right arrow: the next name, after the last the first; every click counts
			Value = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(6.0f, 0.0f))
				.OnClicked_Lambda([this, I]()
				{
					const FKspPartWindowItem& Field = Fields[I];
					const double Next = Field.ControlValue + 1.0 > Field.ControlMax ? 0.0 : Field.ControlValue + 1.0;
					OnField.ExecuteIfBound(Field.ModuleIndex, Field.Name, Next, true);
					return FReply::Handled();
				})[Value];
			Controls.Add(FName(*(TEXT("choose_") + Id)), Value);
		}
		Rows->AddSlot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(STextBlock).Tag(FName(*(TEXT("pw_name_") + Id))).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.8f, 0.8f)))
				.Text(FText::FromString(KspPlainText(Item.GuiName)))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(10.0f, 0.0f, 0.0f, 0.0f)[Value]
		];
		if (Item.ControlKind == KspPartControl::FloatRange)
		{
			// Mathf.Lerp over the range (OnValueChanged, UIPartActionFloatRange.cs:50); snapping and the one-step rule are core's
			SAssignNew(Sliders[I], SSlider).IsFocusable(false).MouseUsesStep(false)
				.OnValueChanged_Lambda([this, I](float Fraction)
				{
					const FKspPartWindowItem& Field = Fields[I];
					OnField.ExecuteIfBound(Field.ModuleIndex, Field.Name, Field.ControlMin + double(Fraction) * (Field.ControlMax - Field.ControlMin), false);
				});
			Controls.Add(FName(*(TEXT("slider_") + Id)), Sliders[I]);
			Rows->AddSlot().AutoHeight()[Sliders[I].ToSharedRef()];
		}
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

FLinearColor SKspPartWindow::ColourOf(int32 Index) const
{
	if (Fields[Index].ControlKind != KspPartControl::Color)
	{
		return Colour;
	}
	const uint32 Value = uint32(Fields[Index].ControlValue);
	return FLinearColor(((Value >> 16) & 0xFF) / 255.0f, ((Value >> 8) & 0xFF) / 255.0f, (Value & 0xFF) / 255.0f);
}

void SKspPartWindow::Pick(int32 Index, const FLinearColor& New)
{
	FKspPartWindowItem& Field = Fields[Index];
	if (Field.ControlKind != KspPartControl::Color)
	{
		Colour = New;
		OnColour.ExecuteIfBound(Field.ModuleIndex, Colour);
		return;
	}
	const FColor Bytes = New.ToFColor(false);
	// kept until core's next list, so that a second channel moved before it starts from this one
	Field.ControlValue = double((uint32(Bytes.R) << 16) | (uint32(Bytes.G) << 8) | uint32(Bytes.B));
	OnField.ExecuteIfBound(Field.ModuleIndex, Field.Name, Field.ControlValue, false);
}

void SKspPartWindow::AddColourPicker(const FKspPartWindowItem& Item, const FString& Id, int32 Index, bool bControl)
{
	const FName SwatchName(*(TEXT("colour_") + Id));
	TSharedPtr<SBorder> Own;
	const TSharedRef<SWidget> Button = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(2.0f, 1.0f))
		.OnClicked_Lambda([this, Id]()
		{
			Picker = Picker == Id ? FString() : Id;
			return FReply::Handled();
		})
		[
			SNew(SBox).WidthOverride(36.0f).HeightOverride(10.0f)
			[SAssignNew(Own, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))]
		];
	if (bControl)
	{
		Swatches[Index] = Own;
	}
	else
	{
		Swatch = Own;
	}
	Controls.Add(SwatchName, Button);
	Rows->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(STextBlock).Tag(FName(*(TEXT("pw_name_") + Id))).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.8f, 0.8f)))
			.Text(FText::FromString(KspPlainText(Item.GuiName)))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(10.0f, 0.0f, 0.0f, 0.0f)[Button]
	];
	if (Picker != Id)
	{
		return;
	}
	PickerItem = Index;
	static const TCHAR* const Names[3] = { TEXT("r"), TEXT("g"), TEXT("b") };
	static const FLinearColor Tints[3] = { FLinearColor(1.0f, 0.2f, 0.2f), FLinearColor(0.2f, 1.0f, 0.2f), FLinearColor(0.3f, 0.5f, 1.0f) };
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		SAssignNew(ColourSliders[Channel], SSlider).IsFocusable(false).MouseUsesStep(false).SliderHandleColor(Tints[Channel])
			.OnValueChanged_Lambda([this, Channel, Index](float Value)
			{
				FLinearColor New = ColourOf(Index);
				New.Component(Channel) = Value;
				Pick(Index, New);
			});
		Controls.Add(FName(*FString::Printf(TEXT("colour_%s_%s"), Names[Channel], *Id)), ColourSliders[Channel]);
		Rows->AddSlot().AutoHeight()[ColourSliders[Channel].ToSharedRef()];
	}
	if (!bControl || Presets.IsEmpty())
	{
		return;
	}
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 K = 0; K < Presets.Num(); ++K)
	{
		const TSharedRef<SWidget> Preset = SNew(SButton).IsFocusable(false).ContentPadding(FMargin(2.0f, 1.0f))
			.OnClicked_Lambda([this, Index, Value = Presets[K]]()
			{
				Pick(Index, Value);
				return FReply::Handled();
			})
			[
				SNew(SBox).WidthOverride(18.0f).HeightOverride(10.0f)
				[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FSlateColor(FLinearColor::FromSRGBColor(Presets[K].ToFColor(false))))]
			];
		Controls.Add(FName(*FString::Printf(TEXT("preset_%d_%s"), K, *Id)), Preset);
		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 3.0f, 0.0f)[Preset];
	}
	Rows->AddSlot().AutoHeight()[Row];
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
				.Text(FText::FromString(KspPlainText(Resources[I].Label.IsEmpty() ? Resources[I].Title : Resources[I].Label)))
				// the tooltip KSP gives a shortened name (UIPartActionResource.cs:26-31)
				.ToolTipText(Resources[I].Label.IsEmpty() ? FText::GetEmpty() : FText::FromString(Resources[I].Title))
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
		if (Resources[I].Transfer != KspTransfer::Absent)
		{
			// In and Out while nothing flows, else Stop (UIPartActionResourceTransfer.cs:138-182)
			const TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
			auto Add = [this, &Buttons, &Name](const TCHAR* Prefix, const TCHAR* Label, int32 Direction)
			{
				Buttons->AddSlot().FillWidth(1.0f).Padding(1.0f, 0.0f)
					[TextButton(FName(*(Prefix + Name)), Label, [this, Name, Direction]() { OnTransfer.ExecuteIfBound(Name, Direction); })];
			};
			if (Resources[I].Transfer == KspTransfer::None)
			{
				Add(TEXT("in_"), TEXT("In"), KspTransfer::In);
				Add(TEXT("out_"), TEXT("Out"), KspTransfer::Out);
			}
			else
			{
				Add(TEXT("stop_"), Resources[I].Transfer == KspTransfer::In ? TEXT("Stop (in)") : TEXT("Stop (out)"), KspTransfer::None);
			}
			Rows->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)[Buttons];
		}
		if (OnAmount.IsBound())
		{
			SAssignNew(Widgets.Slider, SSlider).IsFocusable(false).MouseUsesStep(false)
				.OnValueChanged_Lambda([this, Name](float Fraction) { OnAmount.ExecuteIfBound(Name, double(Fraction)); });
			Controls.Add(FName(*(TEXT("amount_") + Name)), Widgets.Slider);
			Rows->AddSlot().AutoHeight()[Widgets.Slider.ToSharedRef()];
		}
	}
	for (const FKspEditorVariant& Variant : Variants)
	{
		const TSharedRef<SWidget> Choice = TextButton(FName(*FString::Printf(TEXT("variant_%d"), Variant.Index)),
			(Variant.bSelected ? TEXT("> ") : TEXT("")) + KspPlainText(Variant.Title), [this, Index = Variant.Index]() { OnVariant.ExecuteIfBound(Index); });
		Rows->AddSlot().AutoHeight().Padding(0.0f, Variant.Index == Variants[0].Index ? 5.0f : 1.0f, 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[SNew(SBox).WidthOverride(10.0f)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FSlateColor(Variant.Color))]]
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Choice]
		];
	}
}
