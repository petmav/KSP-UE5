#pragma once

#include "CoreMinimal.h"
#include "KspView.h"
#include "Widgets/SLeafWidget.h"

class FKspHudAssets;

/** A stage's tick on the burn gauge: Fraction of the bar's height, 0 at the bottom. */
struct FKspBurnMark
{
	int32 Stage = 0;
	float Fraction = 0.0f;
	/** Empty: the tick only (kspcore_burn_stage_marker.offset_marker is 0). */
	FString Label;
};

/**
 * The burn gauge (WP-UE-14b): the maneuver's remaining delta-v as a bar that empties, the part the vessel cannot fly in red from the
 * bottom, and a tick per stage. All values are core's burn view. KSP draws the same values on an arc beside the navball; where that arc
 * sits and how it fills are prefab values that are not extracted, so this is a plain straight bar.
 */
class KSPUI_API SKspBurnBar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspBurnBar) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudAssets* InAssets) { Assets = InAssets; }
	void SetView(const FKspBurnView& View);

	/** What is drawn: fractions of the bar's height. */
	float Fill() const { return FillFraction; }
	float RedFill() const { return RedFraction; }
	/** The stages whose tick is on the bar (core's positions are unclamped). */
	const TArray<FKspBurnMark>& Marks() const { return MarkList; }

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(BarWidth + LabelWidth, BarHeight); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bEnabled) const override;

	static constexpr float BarWidth = 14.0f;
	static constexpr float LabelWidth = 26.0f;
	static constexpr float BarHeight = 150.0f;

private:
	const FKspHudAssets* Assets = nullptr;
	float FillFraction = 0.0f;
	float RedFraction = 0.0f;
	TArray<FKspBurnMark> MarkList;
};
