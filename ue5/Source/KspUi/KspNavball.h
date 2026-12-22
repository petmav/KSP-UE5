#pragma once

#include "CoreMinimal.h"
#include "KspView.h"
#include "Widgets/SLeafWidget.h"

class FKspHudAssets;

/**
 * The navball: core's navball view drawn with KSP's sphere mesh and texture when the extraction has them, else a plain disc with the
 * markers as labelled squares. Screen x is the navball's x, screen up its y, the viewer looks at its +z side (NavBall.cs:144, where a
 * marker is active for localPosition.z >= the cutoff). Core decides every marker's presence and opacity.
 */
class SKspNavball : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspNavball) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudAssets* InAssets) { Assets = InAssets; }
	void SetView(const FKspNavballView& InView);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Diameter, Diameter); }

	static constexpr float Diameter = 220.0f;

private:
	const FKspHudAssets* Assets = nullptr;
	FKspNavballView View;
};
