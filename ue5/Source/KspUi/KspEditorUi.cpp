#include "KspEditorUi.h"
#include "KspStyle.h"

#include "Framework/Application/SlateApplication.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor Grey(0.62f, 0.66f, 0.70f);
	const FLinearColor Green(0.55f, 1.0f, 0.45f);
	const FLinearColor Red(1.0f, 0.42f, 0.32f);
	const FLinearColor Yellow(1.0f, 0.82f, 0.25f);
	constexpr float LeftWidth = 304.0f, RightWidth = 230.0f, TopHeight = 46.0f;

	const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

	/** A sprite of the extraction: the atlas is stored bottom row first, KspDrawSprite turns it the right way up. */
	class SKspSpriteImage : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspSpriteImage) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const FKspHudSprite* InSprite, const FVector2D& InSize)
		{
			Sprite = InSprite;
			Size = InSize;
			SetVisibility(EVisibility::HitTestInvisible);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return Size; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
			const FWidgetStyle&, bool bParentEnabled) const override
		{
			if (Sprite)
			{
				KspDrawSprite(Out, Layer, Geometry, *Sprite, FVector2f::ZeroVector, FVector2f(Geometry.GetLocalSize()),
					bParentEnabled ? FColor::White : FColor(110, 110, 110));
			}
			return Layer;
		}

	private:
		const FKspHudSprite* Sprite = nullptr;
		FVector2D Size = FVector2D::ZeroVector;
	};

	/** A button that reports which mouse button went up on it (the symmetry button takes three). */
	class SKspTripleButton : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspTripleButton) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()
		TFunction<void(int32)> OnButton;
		FKey Pressed;
		void Construct(const FArguments& Args) { ChildSlot[Args._Content.Widget]; }
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			Pressed = Event.GetEffectingButton();
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override { return OnMouseButtonDown(Geometry, Event); }
		virtual void OnMouseLeave(const FPointerEvent& Event) override
		{
			SCompoundWidget::OnMouseLeave(Event);
			Pressed = FKey();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			// a drag that began in the hall may end here
			const FKey Key = Event.GetEffectingButton();
			const bool bClick = Key == Pressed;
			Pressed = FKey();
			if (OnButton && bClick)
			{
				OnButton(Key == EKeys::RightMouseButton ? 1 : Key == EKeys::MiddleMouseButton ? 2 : 0);
			}
			return FReply::Handled();
		}
	};

	/** The drag of a stage icon (StageIcon dragged onto a stage). */
	class FKspStageDrag : public FDragDropOperation
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FKspStageDrag, FDragDropOperation)
		int32 PartId = 0;
		static TSharedRef<FKspStageDrag> New(int32 InPartId)
		{
			const TSharedRef<FKspStageDrag> Drag = MakeShared<FKspStageDrag>();
			Drag->PartId = InPartId;
			Drag->Construct();
			return Drag;
		}
	};

	class SKspStageIcon : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspStageIcon) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()
		int32 PartId = 0;
		void Construct(const FArguments& Args) { ChildSlot[Args._Content.Widget]; }
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
		{
			return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
		}
		virtual FReply OnDragDetected(const FGeometry&, const FPointerEvent&) override
		{
			return FReply::Handled().BeginDragDrop(FKspStageDrag::New(PartId));
		}
	};

	class SKspStageBox : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspStageBox) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()
		TFunction<void(int32)> OnDropped;
		void Construct(const FArguments& Args) { ChildSlot[Args._Content.Widget]; }
		virtual FReply OnDrop(const FGeometry&, const FDragDropEvent& Event) override
		{
			const TSharedPtr<FKspStageDrag> Drag = Event.GetOperationAs<FKspStageDrag>();
			if (!Drag || !OnDropped)
			{
				return FReply::Unhandled();
			}
			OnDropped(Drag->PartId);
			return FReply::Handled();
		}
	};

	FString Money(double Value) { return FText::AsNumber(FMath::RoundToInt64(Value)).ToString(); }

	FString Mass(double Tonnes) { return FString::Printf(TEXT("%.3f t"), Tonnes); }
}

TSharedRef<SWidget> SKspEditorUi::Button(FName Name, const FString& Label, TFunction<void()> Click, float Size, bool bSelected, bool bEnabled)
{
	// not focusable: a focused button would take Space and Enter, which are the game's keys
	const TSharedRef<SButton> Widget = SNew(SButton).ButtonStyle(&KspStyle::Button()).ForegroundColor(FSlateColor::UseForeground()).IsFocusable(false).ContentPadding(FMargin(Size <= 10.0f ? 2.0f : 7.0f, 2.0f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		// the button style's own wide padding cuts the labels of the narrow tabs ("Function", "Resource")
		.NormalPaddingOverride(FMargin(2.0f, 1.0f)).PressedPaddingOverride(FMargin(2.0f, 2.0f, 2.0f, 0.0f))
		.IsEnabled(bEnabled).ButtonColorAndOpacity(bSelected ? FSlateColor(FLinearColor(0.35f, 0.75f, 0.3f)) : FSlateColor(FLinearColor::White))
		.OnClicked_Lambda([Click = MoveTemp(Click)]()
		{
			Click();
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(FText::FromString(Label)).Font(Assets->Font(Size)).ColorAndOpacity(FSlateColor::UseForeground())
		];
	Controls.Add(Name, Widget);
	if (!Section.IsEmpty())
	{
		Owned.FindOrAdd(Section).Add(Name);
	}
	return Widget;
}

TSharedRef<SWidget> SKspEditorUi::ListDrop()
{
	// The part list takes a held part (the core command ListClick does nothing while none is held). It is one button under the cells, which
	// take their own clicks; the id is that of the text button it replaces.
	const TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		.ForegroundColor(FSlateColor::UseForeground()).ContentPadding(FMargin(0.0f)).HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		.NormalPaddingOverride(FMargin(0.0f)).PressedPaddingOverride(FMargin(0.0f))
		.ToolTipText(FText::FromString(TEXT("Click the list with a held part to delete it")))
		.OnClicked_Lambda([this]()
		{
			Send("ListClick");
			return FReply::Handled();
		})
		[
			SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar())
			+ SScrollBox::Slot()[SAssignNew(PartGrid, SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(3.0, 3.0))]
		];
	Controls.Add("list_drop", Widget);
	return Widget;
}

float SKspEditorUi::TopKeep()
{
	return TopHeight + 4.0f;
}

float SKspEditorUi::RightKeep(float AreaHeight)
{
	return (RightWidth + 6.0f) * FMath::Clamp(AreaHeight / 900.0f, 1.0f, 2.4f);
}

TSharedRef<SWidget> SKspEditorUi::ArtButton(FName Name, const FString& Sprite, const FVector2D& Size, const FString& Fallback, TFunction<void()> Click,
	bool bEnabled, const FString& ToolTip)
{
	const FKspHudSprite* Art = Assets->Sprite(Sprite);
	const TSharedRef<SWidget> Face = Art ? StaticCastSharedRef<SWidget>(SNew(SKspSpriteImage, Art, Size))
		: StaticCastSharedRef<SWidget>(SNew(SBox).MinDesiredWidth(Size.X).MinDesiredHeight(Size.Y).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[SNew(STextBlock).Text(FText::FromString(Fallback)).Font(Assets->Font(10))]);
	const TSharedRef<SButton> Widget = SNew(SButton).IsFocusable(false).IsEnabled(bEnabled).ContentPadding(FMargin(0.0f))
		.ButtonStyle(Art ? &FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder") : &KspStyle::Button())
		.ToolTipText(FText::FromString(ToolTip))
		.OnClicked_Lambda([Click = MoveTemp(Click)]()
		{
			Click();
			return FReply::Handled();
		})[Face];
	Controls.Add(Name, Widget);
	if (!Section.IsEmpty())
	{
		Owned.FindOrAdd(Section).Add(Name);
	}
	return Widget;
}

void SKspEditorUi::Send(FName Name, int32 A, int32 B, const FString& Text) const
{
	if (Action)
	{
		Action(Name, A, B, Text);
	}
}

void SKspEditorUi::Construct(const FArguments&, TSharedRef<FKspHudAssets> InAssets, FKspEditorAction InAction)
{
	Assets = InAssets;
	Action = MoveTemp(InAction);
	SetVisibility(EVisibility::SelfHitTestInvisible);

	const auto Text = [this](TSharedPtr<STextBlock>& Out, FName Id, float Size, const FLinearColor& Colour, bool bBold = false)
	{
		return SAssignNew(Out, STextBlock).Tag(Id).Font(Assets->Font(Size, bBold)).ColorAndOpacity(Colour);
	};
	const auto Panel = [](TSharedPtr<SBorder>& Out, const TSharedRef<SWidget>& Content, float Pad = 6.0f)
	{
		return SAssignNew(Out, SBorder).BorderImage(KspStyle::Window()).Padding(Pad)[Content];
	};

	// ---- the top bar ----
	const TSharedRef<SHorizontalBox> Top = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 10.0f, 0.0f)[Text(FacilityText, "ed_facility", 15, FLinearColor::White, true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(200.0f)
			[
				SAssignNew(NameBox, SEditableTextBox).Style(&KspStyle::TextField()).Font(Assets->Font(11)).SelectAllTextWhenFocused(true).ClearKeyboardFocusOnCommit(true)
				.OnTextCommitted_Lambda([this](const FText& Value, ETextCommit::Type) { Send("ShipName", 0, 0, Value.ToString()); })
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)[Button("description", TEXT("..."), [this]() { Send("DescriptionToggle"); })]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 2.0f, 0.0f)[Button("new", TEXT("New"), [this]() { Send("New"); }, 11.0f)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)[Button("open", TEXT("Open"), [this]() { Send("Open"); }, 11.0f)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)
			[ArtButton("save", TEXT("EditorButtons_save_0"), FVector2D(40, 34), TEXT("Save"), [this]() { Send("Save"); }, true, TEXT("Save"))]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).HAlign(HAlign_Right).Padding(0.0f, 0.0f, 10.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f)[Text(MassText, "ed_mass", 11, FLinearColor::White)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f)[Text(CostText, "ed_cost", 11, Yellow)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f)[Text(PartsText, "ed_parts", 11, Grey)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f)[Text(SizeText, "ed_size", 11, Grey)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)[Button("site", TEXT("Launch site"), [this]() { Send("LaunchSite"); }, 10.0f)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)[Button("launch", TEXT("LAUNCH"), [this]() { Send("Launch"); }, 15.0f, true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 2.0f, 0.0f)
			[ArtButton("exit", TEXT("EditorButtons_exit_0"), FVector2D(40, 34), TEXT("Exit"), [this]() { Send("Exit"); }, true, TEXT("Exit the editor"))];

	// ---- the left panel: tabs, then the part list, the crew or the report ----
	const TSharedRef<SVerticalBox> PartsPanel = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Categories, SVerticalBox)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SAssignNew(SearchBox, SEditableTextBox).Style(&KspStyle::TextField()).HintText(FText::FromString(TEXT("search"))).Font(Assets->Font(11))
			.OnTextChanged_Lambda([this](const FText& Value)
			{
				if (Value.ToString() != ShownSearch)
				{
					ShownSearch = Value.ToString();
					Send("Search", 0, 0, ShownSearch);
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Button("sort_0", TEXT("Name"), [this]() { Send("Sort", 0); })]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)[Button("sort_1", TEXT("Mass"), [this]() { Send("Sort", 1); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button("sort_2", TEXT("Cost"), [this]() { Send("Sort", 2); })]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f)[Button("descend", TEXT("asc / desc"), [this]() { Send("Descend"); })]
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			ListDrop()
		];
	const TSharedRef<SVerticalBox> Left = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[SAssignNew(TabRow, SHorizontalBox)]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SAssignNew(PartTab, SBox)[PartsPanel]]
			+ SOverlay::Slot()[SAssignNew(CrewTab, SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(CrewBody, SVerticalBox)]]
			+ SOverlay::Slot()[SAssignNew(ReportTab, SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(ReportBody, SVerticalBox)]]
			+ SOverlay::Slot()
			[
				SAssignNew(SubTab, SBox)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(SubName, SEditableTextBox).Style(&KspStyle::TextField()).HintText(FText::FromString(TEXT("name for the held branch"))).Font(Assets->Font(11))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
						[Button("sub_save", TEXT("Save the held branch"), [this]() { Send("SubSave", 0, 0, SubName->GetText().ToString()); })]
					+ SVerticalBox::Slot().FillHeight(1.0f)[SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(SubBody, SVerticalBox)]]
				]
			]
		];
	const TCHAR* TabNames[4] = { TEXT("Parts"), TEXT("Crew"), TEXT("Engineer"), TEXT("Sub") };
	for (int32 I = 0; I < 4; ++I)
	{
		TabRow->AddSlot().FillWidth(1.0f).Padding(1.0f, 0.0f)[Button(FName(*FString::Printf(TEXT("tab_%d"), I)), TabNames[I], [this, I]() { Send("Tab", I); }, 10.0f)];
	}

	// ---- the staging stack on the right ----
	const TSharedRef<SVerticalBox> Right = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Text(DeltaVText, "ed_dv", 12, Green, true)]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(Stages, SVerticalBox)]
		];

	SAssignNew(Tools, SHorizontalBox);

	// the panels are laid out for a 900 pixel high screen and grow with taller ones, so that the text stays readable at 1440p and 4K
	ChildSlot
	[
		SNew(SDPIScaler).Visibility(EVisibility::SelfHitTestInvisible).DPIScale_Lambda([this]()
		{
			return FMath::Clamp(float(GetCachedGeometry().GetLocalSize().Y) / 900.0f, 1.0f, 2.4f);
		})
		[
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().VAlign(VAlign_Top)[SNew(SBox).HeightOverride(TopHeight)[Panel(TopBar, Top, 4.0f)]]
		+ SOverlay::Slot().HAlign(HAlign_Left).Padding(0.0f, TopHeight + 4.0f, 0.0f, 0.0f)[SNew(SBox).WidthOverride(LeftWidth)[Panel(LeftPanel, Left)]]
		+ SOverlay::Slot().HAlign(HAlign_Right).Padding(0.0f, TopHeight + 4.0f, 0.0f, 0.0f)[SNew(SBox).WidthOverride(RightWidth)[Panel(RightPanel, Right)]]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(LeftWidth, 0.0f, RightWidth, 6.0f)[Panel(ToolBar, Tools.ToSharedRef())]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, TopHeight + 8.0f, 0.0f, 0.0f)
			[SAssignNew(MessageText, STextBlock).Tag("ed_message").Font(Assets->Font(13)).ColorAndOpacity(Yellow).Justification(ETextJustify::Center)
				.Visibility(EVisibility::HitTestInvisible)]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.0f, TopHeight + 4.0f, 0.0f, 0.0f)
		[
			SAssignNew(DescriptionBox, SBorder).BorderImage(KspStyle::Window()).Padding(6.0f)
			.Visibility(EVisibility::Collapsed)
			[
				SNew(SBox).WidthOverride(380.0f)
				[
					SAssignNew(DescriptionText, SEditableTextBox).Style(&KspStyle::TextField()).HintText(FText::FromString(TEXT("description"))).Font(Assets->Font(11))
					.OnTextCommitted_Lambda([this](const FText& Value, ETextCommit::Type) { Send("Description", 0, 0, Value.ToString()); })
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(LeftWidth + 6.0f, TopHeight + 4.0f, 0.0f, 0.0f)
		[
			SAssignNew(ActionPanel, SBorder).BorderImage(KspStyle::Window()).Padding(6.0f)
			.Visibility(EVisibility::Collapsed)
			[
				SNew(SBox).WidthOverride(600.0f).HeightOverride(520.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(ActionGroups, SVerticalBox)]]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4.0f, 0.0f)
					[SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(ActionsIn, SVerticalBox)]]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar()) + SScrollBox::Slot()[SAssignNew(ActionsOf, SVerticalBox)]]
				]
			]
		]
		+ SOverlay::Slot()[SAssignNew(WindowLayer, SOverlay).Visibility(EVisibility::SelfHitTestInvisible)]
		+ SOverlay::Slot()
		[
			SAssignNew(DialogLayer, SBorder).BorderImage(White()).BorderBackgroundColor(FSlateColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f)))
			.HAlign(HAlign_Center).VAlign(VAlign_Center).Visibility(EVisibility::Collapsed)
			[
				SNew(SBorder).BorderImage(KspStyle::MenuWindow()).Padding(14.0f)
				[
					SNew(SBox).WidthOverride(520.0f).MaxDesiredHeight(560.0f)[SAssignNew(DialogBody, SVerticalBox)]
				]
			]
		]
		]
	];
}

bool SKspEditorUi::Press(FName Name)
{
	const TSharedPtr<SWidget> Widget = Controls.FindRef(Name);
	if (Widget && Name == "symmetry")
	{
		StaticCastSharedPtr<SKspTripleButton>(Widget)->OnButton(0);
		return true;
	}
	if (!Widget || !Widget->IsEnabled() || Widget->GetType() != FName("SButton"))
	{
		return false;
	}
	StaticCastSharedPtr<SButton>(Widget)->SimulateClick();
	return true;
}

TArray<FString> SKspEditorUi::CutOffLabels() const
{
	TArray<FString> Out;
	TArray<TPair<TSharedRef<const SWidget>, float>> Open;   // widget, the width of the button around it (0: none)
	Open.Emplace(SharedThis(this), 0.0f);
	while (!Open.IsEmpty())
	{
		const TPair<TSharedRef<const SWidget>, float> Item = Open.Pop();
		const TSharedRef<const SWidget>& Widget = Item.Key;
		if (!Widget->GetVisibility().IsVisible())
		{
			continue;
		}
		float Button = Item.Value;
		if (Widget->GetType() == FName("SButton"))
		{
			Button = float(Widget->GetCachedGeometry().GetLocalSize().X);
		}
		else if (Button > 0.0f && Widget->GetType() == FName("STextBlock"))
		{
			// a width of zero: never painted (scrolled out of view)
			const float Given = float(Widget->GetCachedGeometry().GetLocalSize().X), Wanted = float(Widget->GetDesiredSize().X);
			if (Given > 0.0f && (Wanted > Given + 0.5f || Wanted > Button + 0.5f))
			{
				Out.Add(FString::Printf(TEXT("%s (%.0f in %.0f)"), *static_cast<const STextBlock&>(Widget.Get()).GetText().ToString(), Wanted,
					FMath::Min(Given, Button)));
			}
		}
		FChildren* Children = const_cast<SWidget&>(Widget.Get()).GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			Open.Emplace(Children->GetChildAt(I), Button);
		}
	}
	return Out;
}

FString SKspEditorUi::TextOf(FName Id) const
{
	FString Found;
	TArray<TSharedRef<const SWidget>> Open;
	Open.Add(SharedThis(this));
	while (!Open.IsEmpty() && Found.IsEmpty())
	{
		const TSharedRef<const SWidget> Widget = Open.Pop();
		if (Widget->GetTag() == Id && Widget->GetType() == FName("STextBlock"))
		{
			Found = static_cast<const STextBlock&>(Widget.Get()).GetText().ToString();
		}
		FChildren* Children = const_cast<SWidget&>(Widget.Get()).GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			Open.Add(Children->GetChildAt(I));
		}
	}
	return Found;
}

bool SKspEditorUi::IsPointerOverUi() const
{
	if (DialogLayer->GetVisibility() != EVisibility::Collapsed)
	{
		return true;   // a dialog is modal
	}
	for (const TSharedPtr<SBorder>& Panel : { TopBar, LeftPanel, RightPanel, ToolBar })
	{
		if (Panel->IsHovered())
		{
			return true;
		}
	}
	if (ActionPanel->GetVisibility() != EVisibility::Collapsed && ActionPanel->IsHovered())
	{
		return true;
	}
	return DescriptionBox->GetVisibility() != EVisibility::Collapsed && DescriptionBox->IsHovered();
}

bool SKspEditorUi::HasTextFocus() const
{
	return NameBox->HasKeyboardFocus() || NameBox->HasFocusedDescendants() || SearchBox->HasKeyboardFocus() || SearchBox->HasFocusedDescendants() ||
		DescriptionText->HasKeyboardFocus() || DescriptionText->HasFocusedDescendants() || SubName->HasKeyboardFocus() || SubName->HasFocusedDescendants();
}

void SKspEditorUi::Update(const FKspEditorUiData& Data, const FKspEditorUiState& State, const FKspEditorDialog& Dialog)
{
	const FKspEditorView& V = Data.View;
	const auto Changed = [this](FName Kind, const FString& Key)
	{
		if (Keys.FindRef(Kind) == Key && Keys.Contains(Kind))
		{
			return false;
		}
		Keys.Add(Kind, Key);
		Section = Kind.ToString();
		for (const FName& Name : Owned.FindOrAdd(Section))
		{
			Controls.Remove(Name);
		}
		Owned[Section].Reset();
		return true;
	};

	FacilityText->SetText(FText::FromString(V.Facility == 2 ? TEXT("SPH") : TEXT("VAB")));
	if (ShownName != V.ShipName && !NameBox->HasKeyboardFocus() && !NameBox->HasFocusedDescendants())
	{
		ShownName = V.ShipName;
		NameBox->SetText(FText::FromString(ShownName));
	}
	if (ShownDescription != V.Description && !DescriptionText->HasKeyboardFocus())
	{
		ShownDescription = V.Description;
		DescriptionText->SetText(FText::FromString(ShownDescription));
	}
	if (ShownSearch != State.Search)
	{
		// a click on a category ends the search: the field shows it too
		ShownSearch = State.Search;
		SearchBox->SetText(FText::FromString(ShownSearch));
	}
	DescriptionBox->SetVisibility(State.bDescription ? EVisibility::Visible : EVisibility::Collapsed);
	MassText->SetText(FText::FromString(Mass(V.Mass) + (V.MassLimit < 1.0e300 ? TEXT(" / ") + Mass(V.MassLimit) : FString())));
	CostText->SetText(FText::FromString(TEXT("Cost ") + Money(V.Cost) + (V.Funds >= 0.0 ? TEXT(" / ") + Money(V.Funds) : FString())));
	CostText->SetColorAndOpacity(V.Funds >= 0.0 && V.Cost > V.Funds ? Red : Yellow);
	PartsText->SetText(FText::FromString(FString::Printf(TEXT("%d parts"), V.PartCount) +
		(V.PartLimit < MAX_int32 ? FString::Printf(TEXT(" / %d"), V.PartLimit) : FString())));
	PartsText->SetColorAndOpacity(V.bLimitsOk ? Grey : Red);
	SizeText->SetText(V.PartCount > 0 ? FText::FromString(FString::Printf(TEXT("H %.1f  W %.1f  L %.1f m"), V.Size.Y, V.Size.X, V.Size.Z)) : FText());
	Controls["launch"]->SetEnabled(V.bCanLaunch);
	Controls["save"]->SetEnabled(V.bCanSave);
	Controls["new"]->SetEnabled(V.bCanNew);
	Controls["open"]->SetEnabled(V.bCanLoad);
	Controls["exit"]->SetEnabled(V.bCanExit);
	Controls["site"]->SetToolTipText(FText::FromString(TEXT("Launch site: ") + V.LaunchSite + TEXT(" (click: next)")));
	Controls["site"]->SetVisibility(V.LaunchSites.Num() > 1 ? EVisibility::Visible : EVisibility::Collapsed);
	MessageText->SetText(FText::FromString(FString::Join(Data.Messages, TEXT("\n"))));

	for (int32 I = 0; I < 4; ++I)
	{
		const FName Id(*FString::Printf(TEXT("tab_%d"), I));
		StaticCastSharedPtr<SButton>(Controls[Id])->SetBorderBackgroundColor(State.Tab == I ? FSlateColor(Green) : FSlateColor(FLinearColor::White));
	}
	PartTab->SetVisibility(State.Tab == 0 ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	CrewTab->SetVisibility(State.Tab == 1 ? EVisibility::Visible : EVisibility::Collapsed);
	ReportTab->SetVisibility(State.Tab == 2 ? EVisibility::Visible : EVisibility::Collapsed);
	SubTab->SetVisibility(State.Tab == 3 ? EVisibility::Visible : EVisibility::Collapsed);
	Controls["sub_save"]->SetEnabled(V.bHeld);
	ActionPanel->SetVisibility(State.bActions ? EVisibility::Visible : EVisibility::Collapsed);

	FString Key = FString::Printf(TEXT("%d.%d.%d|"), State.Group, State.Category, int32(State.bLesson));
	for (const FKspEditorCategory& C : Data.Categories)
	{
		Key += FString::Printf(TEXT("%d:%d;"), C.Index, C.PartCount);
	}
	if (Changed("categories", Key))
	{
		RebuildCategories(Data, State);
	}
	Key.Reset();
	for (const FKspEditorPartInfo& P : Data.Parts)
	{
		Key += FString::Printf(TEXT("%s%d;"), *P.Name, int32(P.bGreyed));
	}
	if (Changed("parts", Key))
	{
		RebuildParts(Data);
	}
	Key = FString::Printf(TEXT("%d %.0f|"), Data.Staging.Stages.Num(), Data.Staging.TotalDvVac);
	for (const FKspStagingStage& S : Data.Staging.Stages)
	{
		Key += FString::Printf(TEXT("%d %.0f %.0f %.2f:"), S.InverseStage, S.DvVac, S.DvActual, S.TwrAsl);
		for (const FKspStagingIcon& I : S.Icons)
		{
			Key += FString::Printf(TEXT("%u%s%d,"), I.PartId, *I.Icon, int32(I.bGrouped));
		}
	}
	if (Changed("stages", Key))
	{
		RebuildStages(Data);
	}
	if (!Data.Seats.ContainsByPredicate([this](const FKspEditorSeat& S) { return int32(S.PartId) == SelectedSeatPart && S.Seat == SelectedSeat; }))
	{
		SelectedSeatPart = 0;   // its part is gone
		SelectedSeat = -1;
	}
	Key = FString::Printf(TEXT("%d.%d|"), SelectedSeatPart, SelectedSeat);
	for (const FKspEditorSeat& S : Data.Seats)
	{
		Key += FString::Printf(TEXT("%u.%d.%s.%d;"), S.PartId, S.Seat, *S.Kerbal, int32(S.bAttached));
	}
	for (const FKspEditorKerbal& K : Data.Kerbals)
	{
		Key += K.Name + TEXT(";");
	}
	if (Changed("crew", Key))
	{
		RebuildCrew(Data);
	}
	Key.Reset();
	for (const FKspEditorConcern& C : Data.Concerns)
	{
		Key += FString::Printf(TEXT("%s.%s.%d;"), *C.Type, *C.Description, C.PartIds.Num());
	}
	if (Changed("report", Key))
	{
		RebuildReport(Data);
		StaticCastSharedPtr<SButton>(Controls["tab_2"])->SetContent(SNew(STextBlock).Font(Assets->Font(11))
			.Text(FText::FromString(Data.Concerns.IsEmpty() ? FString(TEXT("Engineer")) : FString::Printf(TEXT("Engineer %d"), Data.Concerns.Num()))));
	}
	FString Key2;
	for (const FKspEditorCraft& C : Data.Subassemblies)
	{
		Key2 += FString::Printf(TEXT("%s.%s.%d;"), *C.Path, *C.Name, C.PartCount);
	}
	if (Changed("subs", Key2))
	{
		RebuildSubassemblies(Data);
	}
	Key2.Reset();
	for (const FKspEditorActionGroup& G : Data.Actions.Groups)
	{
		Key2 += FString::Printf(TEXT("%d%d"), int32(G.bUsed), int32(G.bSelected));
	}
	for (const TArray<FKspEditorActionItem>* Column : { &Data.Actions.InGroup, &Data.Actions.OfParts })
	{
		Key2 += TEXT("|");
		for (const FKspEditorActionItem& Item : *Column)
		{
			Key2 += FString::Printf(TEXT("%d.%u.%d.%s;"), Item.Kind, Item.PartId, Item.ModuleIndex, *Item.Name);
		}
	}
	if (Changed("actions", Key2))
	{
		RebuildActions(Data);
	}
	Key = FString::Printf(TEXT("%d%d "), int32(Data.Actions.bUnlocked), int32(State.bActions));
	Key += FString::Printf(TEXT("%d %d %d %d %d %d %d %d %d %d %d"), V.Mode, V.SymmetryCount, V.SymmetryMethod, V.SymmetrySpace, int32(V.bAngleSnap),
		int32(V.bCanUndo), int32(V.bCanRedo), int32(State.bCom), int32(State.bCot), int32(State.bCol), int32(V.PartCount > 0));
	if (Changed("tools", Key))
	{
		RebuildToolbar(Data, State);
	}
	Key = FString::Printf(TEXT("%d %d %s %s %d %d "), int32(Dialog.bOpen), int32(Dialog.bBrowser), *Dialog.Title, *Dialog.Message, Dialog.Crafts.Num(), SelectedCraft);
	for (const TPair<FName, FString>& B : Dialog.Buttons)
	{
		Key += B.Value;
	}
	if (Changed("dialog", Key))
	{
		RebuildDialog(Dialog);
	}
	Section.Reset();
}

void SKspEditorUi::RebuildCategories(const FKspEditorUiData& Data, const FKspEditorUiState& State)
{
	Categories->ClearChildren();
	const TCHAR* Groups[4] = { TEXT("Function"), TEXT("Profile"), TEXT("Resource"), TEXT("Maker") };
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 G = 0; G < 4; ++G)
	{
		Row->AddSlot().FillWidth(1.0f).Padding(1.0f, 0.0f)[Button(FName(*FString::Printf(TEXT("group_%d"), G)), Groups[G], [this, G]() { Send("Group", G); }, 10.0f,
			State.Group == G)];
	}
	Categories->AddSlot().AutoHeight()[Row];
	const TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(2.0, 2.0));
	for (const FKspEditorCategory& C : Data.Categories)
	{
		const FString Label = C.Title.IsEmpty() ? C.Name : C.Title;
		Wrap->AddSlot()[Button(FName(*FString::Printf(TEXT("cat_%d_%d"), C.Group, C.Index)), Label,
			[this, G = C.Group, I = C.Index]() { Send("Category", G, I); }, 10.0f, C.Index == State.Category, C.PartCount > 0 || State.bLesson)];
	}
	Categories->AddSlot().AutoHeight().Padding(0.0f, 3.0f, 0.0f, 0.0f)[Wrap];
}

void SKspEditorUi::RebuildParts(const FKspEditorUiData& Data)
{
	PartGrid->ClearChildren();
	ShownNames.Reset();
	for (const FKspEditorPartInfo& P : Data.Parts)
	{
		ShownNames.Add(P.Name);
		FString Tip = FString::Printf(TEXT("%s\n%s\n\nMass %s (dry %s)\nCost %s\n"), *P.Title, *P.Manufacturer, *Mass(P.Mass), *Mass(P.MassDry), *Money(P.Cost));
		if (P.CrewCapacity > 0)
		{
			Tip += FString::Printf(TEXT("Crew %d\n"), P.CrewCapacity);
		}
		for (const FKspEditorPartResourceInfo& R : P.Resources)
		{
			Tip += FString::Printf(TEXT("%s %.0f / %.0f\n"), *R.Title, R.Amount, R.MaxAmount);
		}
		Tip += FString::Printf(TEXT("Max temp. %.0f K, crash tolerance %.0f m/s\n"), P.MaxTemperature, P.CrashTolerance);
		Tip += KspPlainText(P.ModuleInfo).Left(900).TrimStartAndEnd() + TEXT("\n\n") + KspPlainText(P.Description);
		if (P.bGreyed)
		{
			Tip = P.GreyedReason + TEXT("\n\n") + Tip;
		}
		const TSharedRef<SWidget> Face = SNew(SBox).WidthOverride(64.0f).HeightOverride(64.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image_Lambda([this, Id = P.ModelId]() { const FSlateBrush* Brush = IconFor ? IconFor(Id) : nullptr; return Brush ? Brush : FCoreStyle::Get().GetBrush("NoBrush"); })
			]
			+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(2.0f, 0.0f)
			[
				// a long word ("A.I.R.B.R.A.K.E.S") breaks between letters instead of running out of the tile
				// a fixed wrap width below the tile's 64: wrapping to the allotted width let "EAS-1 External" run over by 2
				SNew(STextBlock).Font(Assets->Font(8)).WrapTextAt(58.0f).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
				.Justification(ETextJustify::Center).Text(FText::FromString(P.Title))
				.Visibility_Lambda([this, Id = P.ModelId]() { return IconFor && IconFor(Id) ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
			]
		];
		const FName Name(*(TEXT("icon_") + P.Name));
		const TSharedRef<SButton> Tile = SNew(SButton).ButtonStyle(&KspStyle::Button()).IsFocusable(false).ContentPadding(FMargin(1.0f)).IsEnabled(!P.bGreyed)
			.ToolTip(SNew(SToolTip)[SNew(SBox).MaxDesiredWidth(340.0f)[SNew(STextBlock).Font(Assets->Font(10)).AutoWrapText(true).Text(FText::FromString(Tip))]])
			.OnClicked_Lambda([this, Part = P.Name]()
			{
				Send("PartIcon", 0, 0, Part);
				return FReply::Handled();
			})[Face];
		Controls.Add(Name, Tile);
		Owned.FindOrAdd(Section).Add(Name);
		PartGrid->AddSlot()[Tile];
	}
}

void SKspEditorUi::RebuildStages(const FKspEditorUiData& Data)
{
	Stages->ClearChildren();
	DeltaVText->SetText(FText::FromString(Data.Staging.Stages.IsEmpty() ? FString(TEXT("Stages"))
		: FString::Printf(TEXT("Stages   dv %.0f m/s"), Data.Staging.TotalDvVac)));
	Stages->AddSlot().AutoHeight()[Button("stage_add_top", TEXT("+ stage"), [this, Top = Data.Staging.Stages.Num()]() { Send("StageAdd", Top); })];
	// the bottom of the stack (stage 0) at the bottom of the list, as in KSP
	for (int32 I = Data.Staging.Stages.Num() - 1; I >= 0; --I)
	{
		const FKspStagingStage& S = Data.Staging.Stages[I];
		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		FString Head = FString::Printf(TEXT("Stage %d"), S.InverseStage);
		if (S.bHasDeltaV && S.DvVac > 0.0f)
		{
			Head += FString::Printf(TEXT("   %.0f m/s   TWR %.2f"), S.DvVac, S.TwrAsl);
		}
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[SNew(STextBlock).Tag(FName(*FString::Printf(TEXT("stage_%d"), S.InverseStage))).Font(Assets->Font(10, true)).Text(FText::FromString(Head))
				.ColorAndOpacity(FLinearColor::White)]
			+ SHorizontalBox::Slot().AutoWidth()[Button(FName(*FString::Printf(TEXT("stage_add_%d"), S.InverseStage)), TEXT("+"),
				[this, N = S.InverseStage]() { Send("StageAdd", N); })];
		if (S.Icons.IsEmpty())
		{
			Line->AddSlot().AutoWidth()[Button(FName(*FString::Printf(TEXT("stage_del_%d"), S.InverseStage)), TEXT("x"),
				[this, N = S.InverseStage]() { Send("StageRemove", N); })];
		}
		Box->AddSlot().AutoHeight()[Line];
		const TSharedRef<SWrapBox> Icons = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(2.0, 2.0));
		for (const FKspStagingIcon& Icon : S.Icons)
		{
			if (Icon.bGrouped)
			{
				continue;
			}
			const FKspHudSprite* Art = Assets->StageIcon(Icon.Icon);
			const TSharedRef<SWidget> Face = Art ? StaticCastSharedRef<SWidget>(SNew(SKspSpriteImage, Art, FVector2D(32, 32)))
				: StaticCastSharedRef<SWidget>(SNew(STextBlock).Font(Assets->Font(8)).Text(FText::FromString(Icon.Icon.Left(6))));
			const TSharedRef<SKspStageIcon> Widget = SNew(SKspStageIcon)
			[
				SNew(SBorder).BorderImage(KspStyle::Box()).Padding(2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Face]
					+ SHorizontalBox::Slot().AutoWidth()
					[SNew(STextBlock).Font(Assets->Font(9)).Text(FText::FromString(Icon.GroupedCount > 0 ? FString::Printf(TEXT("x%u"), Icon.GroupedCount + 1) : FString()))]
				]
			];
			Widget->PartId = int32(Icon.PartId);
			Icons->AddSlot()[Widget];
		}
		Box->AddSlot().AutoHeight()[Icons];
		const TSharedRef<SKspStageBox> Drop = SNew(SKspStageBox)
		[
			SNew(SBorder).BorderImage(KspStyle::Box()).Padding(3.0f)[Box]
		];
		Drop->OnDropped = [this, N = S.InverseStage](int32 PartId) { Send("StageMove", PartId, N); };
		Stages->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[Drop];
	}
}

void SKspEditorUi::RebuildCrew(const FKspEditorUiData& Data)
{
	CrewBody->ClearChildren();
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[Button("crew_fill", TEXT("Fill"), [this]() { Send("CrewAction", 1); })]
		+ SHorizontalBox::Slot().AutoWidth().Padding(3.0f, 0.0f)[Button("crew_clear", TEXT("Clear"), [this]() { Send("CrewAction", 2); })]
		+ SHorizontalBox::Slot().AutoWidth()[Button("crew_reset", TEXT("Reset"), [this]() { Send("CrewAction", 0); })];
	CrewBody->AddSlot().AutoHeight()[Row];
	if (Data.Seats.IsEmpty())
	{
		CrewBody->AddSlot().AutoHeight().Padding(0.0f, 6.0f)[SNew(STextBlock).Font(Assets->Font(10)).ColorAndOpacity(Grey)
			.Text(FText::FromString(TEXT("No seats on this vessel.")))];
	}
	for (const FKspEditorSeat& S : Data.Seats)
	{
		const bool bChosen = SelectedSeatPart == int32(S.PartId) && SelectedSeat == S.Seat;
		const FString Id = FString::Printf(TEXT("%u_%d"), S.PartId, S.Seat);
		CrewBody->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				Button(FName(*(TEXT("seat_") + Id)), FString::Printf(TEXT("%s seat %d: %s%s"), *S.PartTitle, S.Seat + 1,
					S.Kerbal.IsEmpty() ? TEXT("(empty)") : *S.Kerbal, S.bAttached ? TEXT("") : TEXT(" [detached]")),
					[this, Part = int32(S.PartId), Seat = S.Seat]() { SelectedSeatPart = Part; SelectedSeat = Seat; }, 10.0f, bChosen)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				Button(FName(*(TEXT("unseat_") + Id)), TEXT("x"), [this, Part = int32(S.PartId), Seat = S.Seat]() { Send("CrewAssign", Part, Seat, FString()); })
			]
		];
	}
	CrewBody->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 2.0f)[SNew(STextBlock).Font(Assets->Font(10)).ColorAndOpacity(Grey)
		.Text(FText::FromString(TEXT("Available (choose a seat, then a kerbal)")))];
	for (const FKspEditorKerbal& K : Data.Kerbals)
	{
		CrewBody->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Button(FName(*(TEXT("kerbal_") + K.Name)),
			FString::Printf(TEXT("%s, %s, level %d"), *K.Name, *K.Trait, K.Level),
			[this, Name = K.Name]() { Send("CrewAssign", SelectedSeatPart, SelectedSeat, Name); }, 10.0f, false, SelectedSeat >= 0)];
	}
}

void SKspEditorUi::RebuildReport(const FKspEditorUiData& Data)
{
	ReportBody->ClearChildren();
	if (Data.Concerns.IsEmpty())
	{
		ReportBody->AddSlot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(11)).ColorAndOpacity(Green).Text(FText::FromString(TEXT("All checks passed.")))];
		return;
	}
	for (int32 I = 0; I < Data.Concerns.Num(); ++I)
	{
		const FKspEditorConcern& C = Data.Concerns[I];
		const FLinearColor Colour = C.Severity == 2 ? Red : C.Severity == 1 ? Yellow : Grey;
		ReportBody->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SBorder).BorderImage(KspStyle::Box()).Padding(4.0f)
			.OnMouseButtonDown_Lambda([this, I](const FGeometry&, const FPointerEvent&)
			{
				Send("Highlight", I);
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(10, true)).ColorAndOpacity(Colour).Text(FText::FromString(KspPlainText(C.Title)))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(9)).AutoWrapText(true).Text(FText::FromString(KspPlainText(C.Description)))]
			]
		];
	}
}

void SKspEditorUi::RebuildActions(const FKspEditorUiData& Data)
{
	ActionGroups->ClearChildren();
	ActionsIn->ClearChildren();
	ActionsOf->ClearChildren();
	const auto Head = [this](TSharedPtr<SVerticalBox>& Box, const FString& Text)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 3.0f)[SNew(STextBlock).Font(Assets->Font(10, true)).ColorAndOpacity(Grey).AutoWrapText(true)
			.Text(FText::FromString(Text))];
	};
	Head(ActionGroups, TEXT("Groups (* used)"));
	for (const FKspEditorActionGroup& G : Data.Actions.Groups)
	{
		ActionGroups->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Button(FName(*FString::Printf(TEXT("ag_%d_%d"), G.Type, G.Group)),
			KspPlainText(G.Title) + (G.bUsed ? TEXT(" *") : TEXT("")), [this, Type = G.Type, Flag = G.Group]() { Send("ActionGroup", Type, Flag); }, 10.0f, G.bSelected)];
	}
	const auto Column = [&](TSharedPtr<SVerticalBox>& Box, const TArray<FKspEditorActionItem>& Items, const TCHAR* Prefix, FName What)
	{
		for (const FKspEditorActionItem& Item : Items)
		{
			if (Item.Kind == 0)
			{
				Head(Box, KspPlainText(Item.Label));
				continue;
			}
			if (Item.Kind == 3)
			{
				Box->AddSlot().AutoHeight().Padding(0.0f, 3.0f)[Button(FName(*FString::Printf(TEXT("agreset_%u"), Item.PartId)),
					Item.PartId == 0 ? TEXT("Reset all to defaults") : TEXT("Reset part"), [this, Part = Item.PartId]() { Send("ActionReset", int32(Part)); })];
				continue;
			}
			Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Button(FName(*FString::Printf(TEXT("%s_%u_%d_%s"), Prefix, Item.PartId, Item.ModuleIndex, *Item.Name)),
				KspPlainText(Item.Label), [this, What, Item]() { Send(What, int32(Item.PartId), Item.ModuleIndex, Item.Name); })];
		}
	};
	Head(ActionsIn, TEXT("In the group (click: remove)"));
	Column(ActionsIn, Data.Actions.InGroup, TEXT("agr"), "ActionRemove");
	Head(ActionsOf, Data.Actions.Selected.IsEmpty() ? TEXT("Click a part of the ship") : TEXT("Of the parts (click: add)"));
	Column(ActionsOf, Data.Actions.OfParts, TEXT("aga"), "ActionAdd");
}

void SKspEditorUi::RebuildSubassemblies(const FKspEditorUiData& Data)
{
	SubBody->ClearChildren();
	if (Data.Subassemblies.IsEmpty())
	{
		SubBody->AddSlot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(10)).ColorAndOpacity(Grey).AutoWrapText(true)
			.Text(FText::FromString(TEXT("None saved. Pick a branch of the ship up, name it and save it.")))];
	}
	for (int32 I = 0; I < Data.Subassemblies.Num(); ++I)
	{
		const FKspEditorCraft& C = Data.Subassemblies[I];
		SubBody->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(11, true)).AutoWrapText(true).Text(FText::FromString(C.Name))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(9)).ColorAndOpacity(Grey).AutoWrapText(true)
					.Text(FText::FromString(FString::Printf(TEXT("%d parts, %s"), C.PartCount, *Mass(C.TotalMass))))]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(3.0f, 0.0f)[Button(FName(*FString::Printf(TEXT("sub_load_%d"), I)), TEXT("Take"),
				[this, I]() { Send("SubLoad", I); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button(FName(*FString::Printf(TEXT("sub_delete_%d"), I)), TEXT("x"), [this, I]() { Send("SubDelete", I); })]
		];
	}
}

void SKspEditorUi::RebuildToolbar(const FKspEditorUiData& Data, const FKspEditorUiState& State)
{
	const FKspEditorView& V = Data.View;
	Tools->ClearChildren();
	const auto Add = [this](const TSharedRef<SWidget>& Widget, float Gap = 2.0f)
	{
		Tools->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Gap, 0.0f, 0.0f, 0.0f)[Widget];
	};
	Add(Button("actions", TEXT("Groups"), [this]() { Send("Actions"); }, 11.0f, State.bActions, Data.Actions.bUnlocked), 0.0f);
	const TCHAR* Modes[4] = { TEXT("Place [1]"), TEXT("Offset [2]"), TEXT("Rotate [3]"), TEXT("Root [4]") };
	for (int32 I = 0; I < 4; ++I)
	{
		Add(Button(FName(*FString::Printf(TEXT("mode_%d"), I)), Modes[I], [this, I]() { Send("Mode", I); }, 11.0f, V.Mode == I));
	}

	// the symmetry button: KSP's round art; left click next count, right click previous, middle click radial <-> mirror
	const FKspHudSprite* Round = Assets->Sprite(TEXT("EditorButtons_Symmetry_norm_0"));
	const FString Count = V.SymmetryMethod == 1 ? (V.SymmetryCount > 1 ? TEXT("||") : TEXT("|")) : FString::Printf(TEXT("%dx"), V.SymmetryCount);
	const TSharedRef<SOverlay> Face = SNew(SOverlay);
	if (Round)
	{
		Face->AddSlot()[SNew(SKspSpriteImage, Round, FVector2D(42, 42))];
	}
	Face->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(STextBlock).Tag("ed_symmetry").Font(Assets->Font(13, true)).Text(FText::FromString(Count))
		.ColorAndOpacity(V.SymmetryCount > 1 ? Green : FLinearColor::White)];
	const TSharedRef<SKspTripleButton> Symmetry = SNew(SKspTripleButton)
		.ToolTipText(FText::FromString(TEXT("Symmetry: left click more, right click fewer, middle click radial / mirror (X)")))
	[
		SNew(SBox).MinDesiredWidth(42.0f).MinDesiredHeight(42.0f)[Face]
	];
	Symmetry->OnButton = [this](int32 Which) { Send("Symmetry", Which); };
	Controls.Add("symmetry", Symmetry);
	Owned.FindOrAdd(Section).Add("symmetry");
	Add(Symmetry, 12.0f);
	Add(Button("symmetry_space", V.SymmetrySpace == 1 ? TEXT("about part") : TEXT("about vessel"), [this]() { Send("SymmetrySpace"); }, 9.0f));
	// the two state pictures: a hexagon while the snap is on, a circle while it is off
	Add(ArtButton("snap", V.bAngleSnap ? TEXT("angleSnaps_stateMap00") : TEXT("angleSnaps_stateMap01"), FVector2D(38, 38),
		V.bAngleSnap ? TEXT("snap on") : TEXT("snap off"), [this]() { Send("AngleSnap"); }, true, TEXT("Angle snap (C)")), 10.0f);
	Add(Button("undo", TEXT("Undo"), [this]() { Send("Undo"); }, 11.0f, false, V.bCanUndo), 14.0f);
	Add(Button("redo", TEXT("Redo"), [this]() { Send("Redo"); }, 11.0f, false, V.bCanRedo));
	const struct
	{
		const TCHAR* Name;
		const TCHAR* On;
		const TCHAR* Off;
		const TCHAR* Text;
		bool bOn;
	} Overlay[3] = {
		{ TEXT("overlay_0"), TEXT("EditorButtons_viewOptions_CoM02_0"), TEXT("EditorButtons_viewOptions_CoM12_0"), TEXT("CoM"), State.bCom },
		{ TEXT("overlay_1"), TEXT("EditorButtons_viewOptions_CoT02_0"), TEXT("EditorButtons_viewOptions_CoT12_0"), TEXT("CoT"), State.bCot },
		{ TEXT("overlay_2"), TEXT("EditorButtons_viewOptions_CoL02_0"), TEXT("EditorButtons_viewOptions_CoL13_0"), TEXT("CoL"), State.bCol },
	};
	for (int32 I = 0; I < 3; ++I)
	{
		Add(ArtButton(Overlay[I].Name, Overlay[I].bOn ? Overlay[I].On : Overlay[I].Off, FVector2D(34, 34), Overlay[I].Text,
			[this, I]() { Send("Overlay", I); }, true, Overlay[I].Text), I == 0 ? 14.0f : 2.0f);
	}
}

void SKspEditorUi::RebuildDialog(const FKspEditorDialog& Dialog)
{
	DialogLayer->SetVisibility(Dialog.bOpen ? EVisibility::Visible : EVisibility::Collapsed);
	DialogBody->ClearChildren();
	if (!Dialog.bOpen || !Dialog.bBrowser || !Dialog.Crafts.IsValidIndex(SelectedCraft))
	{
		SelectedCraft = -1;
	}
	if (!Dialog.bOpen)
	{
		return;
	}
	DialogBody->AddSlot().AutoHeight()[SNew(STextBlock).Tag("ed_dialog").Font(Assets->Font(16, true)).Text(FText::FromString(Dialog.Title))];
	if (!Dialog.Message.IsEmpty())
	{
		DialogBody->AddSlot().AutoHeight().Padding(0.0f, 8.0f)[SNew(STextBlock).Tag("ed_dialog_message").Font(Assets->Font(12)).AutoWrapText(true)
			.Text(FText::FromString(Dialog.Message))];
	}
	if (Dialog.bBrowser)
	{
		const TSharedRef<SScrollBox> List = SNew(SScrollBox).ScrollBarStyle(&KspStyle::ScrollBar());
		for (int32 I = 0; I < Dialog.Crafts.Num(); ++I)
		{
			const FKspEditorCraft& C = Dialog.Crafts[I];
			List->AddSlot().Padding(0.0f, 2.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
						[Button(FName(*FString::Printf(TEXT("craft_row_%d"), I)), C.Name + (C.bStock ? TEXT("  (stock)") : TEXT("")),
							[this, I]() { SelectedCraft = I; }, 12.0f, SelectedCraft == I)]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(9)).ColorAndOpacity(Grey)
						.Text(FText::FromString(FString::Printf(TEXT("%d parts, %d stages, cost %s, %s"), C.PartCount, C.StageCount, *Money(C.TotalCost), *Mass(C.TotalMass))))]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Assets->Font(9)).ColorAndOpacity(Red).AutoWrapText(true)
						.Visibility(C.Warning.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
						.Text(FText::FromString(KspPlainText(C.Warning)))]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(3.0f, 0.0f)[Button(FName(*FString::Printf(TEXT("craft_load_%d"), I)), TEXT("Load"),
					[this, I]() { Send("CraftLoad", I, 0); }, 11.0f, false, C.bCanLoad)]
				+ SHorizontalBox::Slot().AutoWidth()[Button(FName(*FString::Printf(TEXT("craft_merge_%d"), I)), TEXT("Merge"),
					[this, I]() { Send("CraftLoad", I, 1); }, 11.0f, false, C.bCanLoad)]
			];
		}
		DialogBody->AddSlot().FillHeight(1.0f).Padding(0.0f, 6.0f)[List];
		if (Dialog.Crafts.IsValidIndex(SelectedCraft) && !Dialog.Crafts[SelectedCraft].Details.IsEmpty())
		{
			DialogBody->AddSlot().AutoHeight()[SNew(STextBlock).Tag("ed_craft_details").Font(Assets->Font(10)).ColorAndOpacity(Yellow).AutoWrapText(true)
				.Text(FText::FromString(KspPlainText(Dialog.Crafts[SelectedCraft].Details)))];
		}
	}
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const TPair<FName, FString>& B : Dialog.Buttons)
	{
		Row->AddSlot().AutoWidth().Padding(4.0f, 0.0f)[Button(FName(*(TEXT("dialog_") + B.Key.ToString())), B.Value,
			[this, Id = B.Key]() { Send("Dialog", 0, 0, Id.ToString()); }, 12.0f)];
	}
	DialogBody->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 8.0f, 0.0f, 0.0f)[Row];
}
