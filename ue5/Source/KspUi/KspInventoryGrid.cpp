#include "KspInventoryGrid.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSceneFlow.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// UIPartActionInventory's grid (sharedassets6.assets MonoBehaviour 3251): cell 70 x 70, spacing 4, 3 columns; the bar colours are its
	// colorImageVolume, colorImageMass and colorImageError
	constexpr float Cell = 70.0f, Spacing = 4.0f;
	constexpr int32 Columns = 3;
	const FLinearColor VolumeColour = FLinearColor::FromSRGBColor(FColor(154, 255, 0));
	const FLinearColor MassColour = FLinearColor::FromSRGBColor(FColor(0, 175, 255));
	const FLinearColor ErrorColour = FLinearColor::FromSRGBColor(FColor(255, 35, 0));

	/** One slot's mouse: no capture, so a release over another slot reaches that one (drag and drop). */
	class SKspSlot : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKspSlot) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
			SLATE_EVENT(FKspSlotAction, OnSlot)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args, const FKspSlotRef& InRef)
		{
			Ref = InRef;
			OnSlot = Args._OnSlot;
			ChildSlot[Args._Content.Widget];
		}
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override { return Button(Event, KspSlotEvent::Down); }
		virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent& Event) override { return Button(Event, KspSlotEvent::Down); }
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override { return Button(Event, KspSlotEvent::Up); }
		virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			SCompoundWidget::OnMouseEnter(Geometry, Event);
			OnSlot.ExecuteIfBound(Ref, KspSlotEvent::Enter, Event.IsAltDown());
		}
		virtual void OnMouseLeave(const FPointerEvent& Event) override
		{
			SCompoundWidget::OnMouseLeave(Event);
			OnSlot.ExecuteIfBound(Ref, KspSlotEvent::Leave, Event.IsAltDown());
		}

	private:
		FReply Button(const FPointerEvent& Event, int32 Kind)
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Unhandled();
			}
			OnSlot.ExecuteIfBound(Ref, Kind, Event.IsAltDown());
			return FReply::Handled();
		}

		FKspSlotRef Ref;
		FKspSlotAction OnSlot;
	};
}

bool FKspInventoryGridData::SameAs(const FKspInventoryGridData& O) const
{
	return Containers == O.Containers && PlacerPartId == O.PlacerPartId && Hovered == O.Hovered && bPreview == O.bPreview &&
		Preview.bVolumeOver == O.Preview.bVolumeOver && Preview.bMassOver == O.Preview.bMassOver && Preview.Volume == O.Preview.Volume &&
		Preview.Mass == O.Preview.Mass;
}

FName SKspInventoryGrid::SlotName(const TCHAR* Prefix, const FKspSlotRef& Ref)
{
	return FName(*FString::Printf(TEXT("%s_%u_%s_%d"), Prefix, Ref.PartId, *Ref.Kerbal, Ref.Slot));
}

void SKspInventoryGrid::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	OnSlot = Args._OnSlot;
	PictureFor = Args._PictureFor;
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot[SAssignNew(Rows, SVerticalBox)];
}

void SKspInventoryGrid::Update(const FKspInventoryGridData& Data)
{
	// rebuilt only when something of it changed: a slot must live between the frames for the pointer over it
	if (bBuilt && Data.SameAs(Shown))
	{
		return;
	}
	Shown = Data;
	bBuilt = true;
	Rebuild();
}

TSharedRef<SWidget> SKspInventoryGrid::Bar(const FString& Text, double Fraction, const FLinearColor& Colour, FName TextTag) const
{
	const float Width = 3.0f * Cell + 2.0f * Spacing;
	return SNew(SBox).WidthOverride(Width).HeightOverride(18.0f)
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.21f, 0.21f, 0.21f, 0.9f))]
		+ SOverlay::Slot().HAlign(HAlign_Left)
		[
			SNew(SBox).WidthOverride(Width * float(FMath::Clamp(Fraction, 0.0, 1.0)))
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Colour.CopyWithNewOpacity(0.55f))
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Tag(TextTag).Text(FText::FromString(Text)).Font(Assets->Font(10)).ColorAndOpacity(FSlateColor(FLinearColor::White))
				.ShadowOffset(FVector2D(1.0, 1.0))
		]
	];
}

TSharedRef<SWidget> SKspInventoryGrid::SlotWidget(const FKspInventory& Container, const FKspInventorySlot& Part)
{
	const FKspSlotRef Ref{ Container.PartId, Container.Kerbal, Part.Slot };
	const bool bReach = (Container.Flags & KspInventory::InReach) != 0;
	const TSharedRef<SOverlay> Content = SNew(SOverlay);
	const TCHAR* Frame = bReach ? (Shown.Hovered == Ref ? TEXT("PartItem_Over") : TEXT("PartItem_Normal")) : TEXT("PartItem_Disabled");
	if (Assets->Sprite(Frame))
	{
		Content->AddSlot()[SNew(SKspSprite, Assets->Sprite(Frame)).Visibility(EVisibility::HitTestInvisible)];
	}
	else
	{
		Content->AddSlot()[SNew(SBorder).Visibility(EVisibility::HitTestInvisible).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.1f, 0.11f, 0.13f, bReach ? 1.0f : 0.5f))];
	}
	if (!Part.PartName.IsEmpty())
	{
		const FString Name = Part.PartName, Title = Part.Title;
		// the picture is rendered some frames after it is first asked for; until then (and without models) the title
		Content->AddSlot().Padding(3.0f)
		[
			SNew(SImage).Visibility_Lambda([this, Name]() { return PictureFor.IsBound() && PictureFor.Execute(Name) ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
				.Image_Lambda([this, Name]() -> const FSlateBrush*
				{
					const FSlateBrush* Brush = PictureFor.IsBound() ? PictureFor.Execute(Name) : nullptr;
					return Brush ? Brush : FCoreStyle::Get().GetBrush("NoBorder");
				})
		];
		Content->AddSlot().Padding(3.0f).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Tag(SlotName(TEXT("name"), Ref)).Text(FText::FromString(Title)).Font(Assets->Font(9)).AutoWrapText(true)
				.Justification(ETextJustify::Center).ColorAndOpacity(FSlateColor(FLinearColor::White))
				.Visibility_Lambda([this, Name]() { return PictureFor.IsBound() && PictureFor.Execute(Name) ? EVisibility::Hidden : EVisibility::HitTestInvisible; })
		];
		if (Part.Quantity > 1 || Part.StackCapacity > 1)
		{
			Content->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.0f, 2.0f, 9.0f, 0.0f)
			[
				SNew(STextBlock).Tag(SlotName(TEXT("qty"), Ref)).Text(FText::AsNumber(Part.Quantity)).Font(Assets->Font(12, true))
					.ColorAndOpacity(FSlateColor(FLinearColor::White)).ShadowOffset(FVector2D(1.0, 1.0)).Visibility(EVisibility::HitTestInvisible)
			];
		}
		if (Part.StackCapacity > 1)
		{
			// StackSlider: a 6 wide vertical bar at the right edge
			const float Fill = float(Part.Quantity) / float(Part.StackCapacity);
			Content->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.0f, 3.0f, 3.0f, 3.0f)
			[
				SNew(SBox).WidthOverride(6.0f).HeightOverride((Cell - 6.0f) * Fill).Visibility(EVisibility::HitTestInvisible)
				[
					SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(VolumeColour)
				]
			];
		}
		// a kerbal outside is named by its part alone
		if (Part.bDeployable && Shown.PlacerPartId == Container.PartId && Container.Kerbal.IsEmpty())
		{
			const TSharedRef<SWidget> Icon = Assets->Sprite(TEXT("Icon_Place_Part"))
				? TSharedRef<SWidget>(SNew(SKspSprite, Assets->Sprite(TEXT("Icon_Place_Part"))))
				: TSharedRef<SWidget>(SNew(STextBlock).Text(INVTEXT("P")).Font(Assets->Font(10, true)));
			const TSharedRef<SWidget> Place = SNew(SButton).IsFocusable(false).ContentPadding(0.0f)
				.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
				.OnClicked_Lambda([this, Ref]()
				{
					OnSlot.ExecuteIfBound(Ref, KspSlotEvent::Place, false);
					return FReply::Handled();
				})
				[
					SNew(SBox).WidthOverride(16.0f).HeightOverride(16.0f)[Icon]
				];
			Controls.Add(SlotName(TEXT("place"), Ref), Place);
			Content->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.0f, 0.0f, 10.0f, 2.0f)[Place];
		}
	}
	const TSharedRef<SWidget> Widget = SNew(SKspSlot, Ref).OnSlot(OnSlot)
	[
		SNew(SBox).WidthOverride(Cell).HeightOverride(Cell)[Content]
	];
	Controls.Add(SlotName(TEXT("slot"), Ref), Widget);
	return Widget;
}

void SKspInventoryGrid::Rebuild()
{
	Rows->ClearChildren();
	Controls.Reset();
	for (const FKspInventory& C : Shown.Containers)
	{
		const FString Id = FString::Printf(TEXT("%u_%s"), C.PartId, *C.Kerbal);
		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock).Tag(FName(*(TEXT("inv_title_") + Id))).Text(FText::FromString(C.Title)).Font(Assets->Font(12, true))
				.ColorAndOpacity(FSlateColor(FLinearColor::White))
		];
		for (int32 First = 0; First < C.Slots.Num(); First += Columns)
		{
			const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
			for (int32 I = First; I < FMath::Min(First + Columns, C.Slots.Num()); ++I)
			{
				Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, Spacing, Spacing)[SlotWidget(C, C.Slots[I])];
			}
			Box->AddSlot().AutoHeight()[Row];
		}
		const bool bPreview = Shown.bPreview && Shown.Hovered.PartId == C.PartId && Shown.Hovered.Kerbal == C.Kerbal;
		if ((C.Flags & KspInventory::VolumeLimit) != 0)
		{
			// #autoLOC_8003412: Volume: <<1>>L / <<2>>L
			FString Text = FKspSceneFlow::Localize(TEXT("#autoLOC_8003412"));
			const float Volume = bPreview ? Shown.Preview.Volume : C.VolumeOccupied;
			Text.ReplaceInline(TEXT("<<1>>"), *FString::Printf(TEXT("%.1f"), Volume));
			Text.ReplaceInline(TEXT("<<2>>"), *FString::Printf(TEXT("%.1f"), C.VolumeLimit));
			Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Bar(Text, C.VolumeLimit > 0.0f ? Volume / C.VolumeLimit : 0.0f,
				bPreview && Shown.Preview.bVolumeOver ? ErrorColour : VolumeColour, FName(*(TEXT("inv_volume_") + Id)))];
		}
		if ((C.Flags & KspInventory::MassLimit) != 0)
		{
			FString Text = FKspSceneFlow::Localize(TEXT("#autoLOC_8003413"));
			const float Mass = bPreview ? Shown.Preview.Mass : C.MassOccupied;
			Text.ReplaceInline(TEXT("<<1>>"), *FString::Printf(TEXT("%.3f"), Mass));
			Text.ReplaceInline(TEXT("<<2>>"), *FString::Printf(TEXT("%.3f"), C.MassLimit));
			Box->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[Bar(Text, C.MassLimit > 0.0f ? Mass / C.MassLimit : 0.0f,
				bPreview && Shown.Preview.bMassOver ? ErrorColour : MassColour, FName(*(TEXT("inv_mass_") + Id)))];
		}
		Controls.Add(FName(*(TEXT("inv_") + Id)), Box);
		Rows->AddSlot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 4.0f)[Box];
	}
}
