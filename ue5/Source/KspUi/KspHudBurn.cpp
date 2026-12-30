// The burn gauge and the map's vessel type filter of the flight HUD (WP-UE-14b).
#include "KspBurnBar.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSim.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** A gauge's fill: value over maximum on 0 .. 1; an empty gauge for a node without delta-v. */
	float GaugeFraction(double Value, double Max)
	{
		return Max > 0.0 && FMath::IsFinite(Value) ? float(FMath::Clamp(Value / Max, 0.0, 1.0)) : 0.0f;
	}

	/** The filter bar: a KSPCORE_FILTER_* bit, the extracted picture's name (without _0 dark / _1 glowing) and the text without the art. */
	struct FFilterButton
	{
		int32 Bit;
		const TCHAR* Sprite;
		const TCHAR* Text;
	};
	const FFilterButton FilterButtons[] = {
		{ KspMapFilter::Debris, TEXT("TrackingStation_ButtonMapDebris"), TEXT("Debris") },
		{ KspMapFilter::Unknown, TEXT("TrackingStation_ButtonMapUnknown"), TEXT("Unknown") },
		{ KspMapFilter::SpaceObjects, TEXT("TrackingStation_ButtonMapSpaceObj"), TEXT("Objects") },
		{ KspMapFilter::Probes, TEXT("TrackingStation_ButtonMapProbe"), TEXT("Probes") },
		{ KspMapFilter::Rovers, TEXT("TrackingStation_ButtonMapRover"), TEXT("Rovers") },
		{ KspMapFilter::Landers, TEXT("TrackingStation_ButtonMapLander"), TEXT("Landers") },
		{ KspMapFilter::Ships, TEXT("TrackingStation_ButtonMapShips"), TEXT("Ships") },
		{ KspMapFilter::Stations, TEXT("TrackingStation_ButtonMapStation"), TEXT("Stations") },
		{ KspMapFilter::Bases, TEXT("TrackingStation_ButtonMapBase"), TEXT("Bases") },
		{ KspMapFilter::Evas, TEXT("TrackingStation_ButtonMapEVA"), TEXT("EVA") },
		{ KspMapFilter::Flags, TEXT("TrackingStation_ButtonMapFlag"), TEXT("Flags") },
		{ KspMapFilter::Planes, TEXT("TrackingStation_ButtonMapAircraft"), TEXT("Planes") },
		{ KspMapFilter::Relays, TEXT("TrackingStation_ButtonMapCommunicationsRelay"), TEXT("Relays") },
		{ KspMapFilter::DeployedScience, TEXT("TrackingStation_ButtonMapDeployedScience"), TEXT("Science") },
		{ KspMapFilter::Sites, TEXT("TrackingStation_ButtonMapLaunchSite"), TEXT("Sites") },
	};
}

// ---- the bar --------------------------------------------------------------------------------------------------------------

void SKspBurnBar::SetView(const FKspBurnView& View)
{
	FillFraction = GaugeFraction(View.GaugeValue, View.GaugeMax);
	RedFraction = View.bRedGauge ? GaugeFraction(View.RedGaugeValue, View.RedGaugeMax) : 0.0f;
	MarkList.Reset();
	for (const FKspBurnStageMarker& Marker : View.Markers)
	{
		if (Marker.MaxValue > 0.0f && Marker.Value >= 0.0 && Marker.Value <= double(Marker.MaxValue))
		{
			MarkList.Add({ Marker.Stage, float(Marker.Value / double(Marker.MaxValue)), Marker.bLabel ? Marker.Label : FString() });
		}
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SKspBurnBar::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bEnabled) const
{
	const float Height = float(Geometry.GetLocalSize().Y);
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto Box = [&](float X, float Bottom, float W, float H, const FLinearColor& Color, int32 AtLayer)
	{
		if (H > 0.0f)
		{
			FSlateDrawElement::MakeBox(Out, AtLayer, Geometry.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Height - Bottom - H))),
				White, ESlateDrawEffect::None, Color);
		}
	};
	Box(0.0f, 0.0f, BarWidth, Height, FLinearColor(0.02f, 0.02f, 0.02f, 0.9f), Layer);
	Box(2.0f, 0.0f, BarWidth - 4.0f, FillFraction * Height, FLinearColor(0.25f, 0.8f, 0.1f), Layer + 1);
	Box(2.0f, 0.0f, BarWidth - 4.0f, FMath::Min(RedFraction, FillFraction) * Height, FLinearColor(0.8f, 0.05f, 0.02f), Layer + 2);
	for (const FKspBurnMark& Mark : MarkList)
	{
		const float At = Mark.Fraction * Height;
		Box(0.0f, FMath::Clamp(At - 1.0f, 0.0f, Height - 2.0f), BarWidth + 4.0f, 2.0f, FLinearColor::White, Layer + 3);
		if (!Mark.Label.IsEmpty())
		{
			FSlateDrawElement::MakeText(Out, Layer + 3, Geometry.ToPaintGeometry(FVector2f(LabelWidth, 12.0f),
				FSlateLayoutTransform(FVector2f(BarWidth + 6.0f, FMath::Clamp(Height - At - 6.0f, 0.0f, Height - 12.0f)))), KspPlainText(Mark.Label),
				Assets ? Assets->Font(8, true) : FCoreStyle::GetDefaultFontStyle("Bold", 8), ESlateDrawEffect::None, FLinearColor::White);
		}
	}
	return Layer + 4;
}

// ---- the panel beside the navball -----------------------------------------------------------------------------------------

TSharedRef<SWidget> SKspHud::BuildBurn()
{
	auto Caption = [this](const TCHAR* Value)
	{
		return SNew(STextBlock).Margin(FMargin(6.0f, 2.0f)).Text(FText::FromString(Value)).Font(Assets->Font(10));
	};
	// a button shows KSP's picture at its own size, or a caption without the art
	auto Picture = [this, &Caption](const TCHAR* SpriteName, const TCHAR* Value) -> TSharedRef<SWidget>
	{
		return Assets->Sprite(SpriteName) ? Sprite(SpriteName) : TSharedRef<SWidget>(Caption(Value));
	};
	BurnTime = Text("burn_time", 11);
	BurnNodeTime = Text("burn_node_time", 11);
	BurnStart = Text("burn_start", 11);
	BurnPercent = Text("burn_percent", 11);
	SAssignNew(BurnPercentRow, SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Button("burn_minus", KspCommand::BurnPercent, -1,
			Picture(TEXT("deltaVgaugeBurnPercentMinusUp"), TEXT("-")))]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)[BurnPercent.ToSharedRef()]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Button("burn_plus", KspCommand::BurnPercent, 1,
			Picture(TEXT("deltaVgaugeBurnPercentPlusUp"), TEXT("+")))];
	// GameSettings.EXTENDED_BURNTIME is an entry of KSP's settings screen, which the shell does not have: a button here instead
	const TSharedRef<SWidget> On = Button("burn_extended_on", KspCommand::BurnExtended, 1, Caption(TEXT("Start burn: show")));
	const TSharedRef<SWidget> Off = Button("burn_extended_off", KspCommand::BurnExtended, 0, Caption(TEXT("Start burn: hide")));

	const TSharedRef<SWidget> Panel_ = Panel("BurnPanel", FString(), FLinearColor(0.015f, 0.015f, 0.015f, 0.8f), 6.0f,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SAssignNew(BurnBar, SKspBurnBar, Assets.Get())]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[BurnNodeTime.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight()[BurnTime.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight()[BurnStart.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)[BurnPercentRow.ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[On]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[Off]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Button("burn_warp", KspCommand::WarpToManeuver, 0, Caption(TEXT("Warp to")))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Button("burn_accept", KspCommand::BurnDismiss, 0, Caption(TEXT("Done")))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Button("burn_dismiss", KspCommand::BurnDismiss, 0, Caption(TEXT("Delete")))]
			]
		]);
	Panel_->SetVisibility(EVisibility::Collapsed);
	return Panel_;
}

void SKspHud::UpdateBurn(const FKspBurnView& Burn)
{
	const bool bShow = Burn.bValid && Burn.bShown;
	Controls["BurnPanel"]->SetVisibility(bShow ? EVisibility::Visible : EVisibility::Collapsed);
	if (!bShow)
	{
		return;
	}
	auto Rich = [](const TSharedPtr<STextBlock>& Block, const FString& Value)
	{
		FLinearColor Color = FLinearColor::White;
		const FString Plain = KspPlainText(Value, Color);
		if (Block->GetText().ToString() != Plain)
		{
			Block->SetText(FText::FromString(Plain));
		}
		Block->SetColorAndOpacity(FSlateColor(Color));
	};
	auto Show = [this](FName Name, bool bShown, bool bEnabled)
	{
		const TSharedPtr<SWidget>& Widget = Controls[Name];
		Widget->SetVisibility(bShown ? EVisibility::Visible : EVisibility::Collapsed);
		Widget->SetEnabled(bEnabled);
	};
	BurnBar->SetView(Burn);
	Rich(BurnTime, Burn.BurnTimeText);
	Rich(BurnNodeTime, Burn.NodeTimeText);
	Rich(BurnStart, Burn.StartBurnText);
	Rich(BurnPercent, Burn.PercentText);
	BurnStart->SetVisibility(Burn.bStartBurnShown ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	BurnPercentRow->SetVisibility(Burn.bBurnBeforeShown ? EVisibility::Visible : EVisibility::Collapsed);
	Show("burn_minus", true, Burn.bPercentButtonsEnabled);
	Show("burn_plus", true, Burn.bPercentButtonsEnabled);
	Show("burn_extended_on", !Burn.bBurnBeforeShown, true);
	Show("burn_extended_off", Burn.bBurnBeforeShown, true);
	Show("burn_warp", true, Burn.bWarpToEnabled);
	Show("burn_accept", Burn.bAcceptShown, true);
	Show("burn_dismiss", Burn.bDismissShown, Burn.bDismissEnabled);
}

// ---- the map's vessel type filter -----------------------------------------------------------------------------------------

TSharedRef<SWidget> SKspHud::BuildFilter()
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const FFilterButton& Entry : FilterButtons)
	{
		const FKspHudSprite* Lit = Assets->Sprite(FString(Entry.Sprite) + TEXT("_1"));
		const TSharedRef<SWidget> Picture = Lit ? StaticCastSharedRef<SWidget>(SNew(SKspSprite, Lit).WholeCell(true))
			: StaticCastSharedRef<SWidget>(SNew(STextBlock).Text(FText::FromString(Entry.Text)).Font(Assets->Font(8)));
		// left click toggles the type, right click shows it alone; an SButton knows the left button only
		// the number of vessels of this type (TrackingStationObjectButton.SetCount, shown by MapViewFiltering.showObjectCounts, :87, :293)
		TSharedPtr<STextBlock> Count = Text(FName(*FString::Printf(TEXT("filter_count_%x"), Entry.Bit)), 9, FLinearColor::White, true);
		FilterCountTexts.Add(Entry.Bit, Count);
		const TSharedRef<SWidget> Widget = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("NoBorder")).Padding(1.0f)
			.ToolTipText(FText::FromString(Entry.Text))
			.OnMouseButtonDown_Lambda([this, Bit = Entry.Bit](const FGeometry&, const FPointerEvent& Event)
			{
				const bool bLeft = Event.GetEffectingButton() == EKeys::LeftMouseButton;
				if (!bLeft && Event.GetEffectingButton() != EKeys::RightMouseButton)
				{
					return FReply::Unhandled();
				}
				OnCommand.ExecuteIfBound(bLeft ? KspCommand::MapFilterToggle : KspCommand::MapFilterSolo, Bit);
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).WidthOverride(28.0f).HeightOverride(28.0f)[Picture]]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Count.ToSharedRef()]
			];
		Controls.Add(FName(*FString::Printf(TEXT("filter_%x"), Entry.Bit)), Widget);
		FilterPictures.Add(Entry.Bit, Picture);
		Row->AddSlot().AutoWidth()[Widget];
	}
	const TSharedRef<SWidget> Bar = Panel("FilterPanel", FString(), FLinearColor(0.015f, 0.015f, 0.015f, 0.8f), 3.0f, Row);
	Bar->SetVisibility(EVisibility::Collapsed);
	return Bar;
}

void SKspHud::UpdateFilter(bool bMapView, int32 Filter, const TMap<int32, int32>& Counts)
{
	Controls["FilterPanel"]->SetVisibility(bMapView ? EVisibility::Visible : EVisibility::Collapsed);
	for (const TPair<int32, TSharedPtr<STextBlock>>& Count : FilterCountTexts)
	{
		if (const int32* Value = Counts.Find(Count.Key))
		{
			Count.Value->SetText(FText::AsCultureInvariant(FString::FromInt(*Value)));
		}
	}
	if (!bMapView || Filter == ShownFilter)
	{
		return;
	}
	ShownFilter = Filter;
	for (const FFilterButton& Entry : FilterButtons)
	{
		const bool bOn = (Filter & Entry.Bit) != 0;
		const TSharedPtr<SWidget>& Picture = FilterPictures[Entry.Bit];
		if (Assets->Sprite(FString(Entry.Sprite) + TEXT("_1")))
		{
			StaticCastSharedPtr<SKspSprite>(Picture)->SetSprite(Assets->Sprite(FString(Entry.Sprite) + (bOn ? TEXT("_1") : TEXT("_0"))));
		}
		else
		{
			Picture->SetRenderOpacity(bOn ? 1.0f : 0.5f);
		}
	}
}

bool SKspHud::IsFilterLit(int32 Bit) const
{
	const TSharedPtr<SWidget>* Picture = FilterPictures.Find(Bit);
	for (const FFilterButton& Entry : FilterButtons)
	{
		if (Picture && Entry.Bit == Bit)
		{
			const FKspHudSprite* Glowing = Assets->Sprite(FString(Entry.Sprite) + TEXT("_1"));
			return Glowing ? StaticCastSharedPtr<SKspSprite>(*Picture)->GetSprite() == Glowing : (*Picture)->GetRenderOpacity() == 1.0f;
		}
	}
	return false;
}
