#pragma once

#include "CoreMinimal.h"
#include "KspMapExtras.h"
#include "KspView.h"
#include "Widgets/SLeafWidget.h"

class FKspHudAssets;
struct FKspHudSprite;

/** The sprite over the rectangle of the widget's local space. */
void KspDrawSprite(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FKspHudSprite& Sprite, const FVector2f& Min,
	const FVector2f& Max, FColor Color);
/** A TextMeshPro string without its tags. */
KSPUI_API FString KspPlainText(const FString& Rich);
/** The same; Color becomes the first colour tag's, and stays when there is none. */
FString KspPlainText(const FString& Rich, FLinearColor& Color);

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
	/** NavWaypoint.cs's marker (WP-UE-71) with the waypoint's icon. */
	void SetWaypoint(const FKspNavWaypoint& InWaypoint, const FKspHudSprite* InSprite);
	/** Where it is drawn, as MarkerOffset. False: not drawn. */
	bool WaypointOffset(FVector2f& Out) const;
	/** Where a marker (KspMarker::*, or KspMarker::Count: the burn vector) is drawn: x right, y down from the centre in ball radii. False: not drawn. */
	bool MarkerOffset(int32 Index, FVector2f& Out) const;

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Diameter, Diameter); }

	/** The ball's diameter: the ring of the sprite NavBall_BG_Baked is 209 px across, core's markers sit at NavBall's 112 units. */
	static constexpr float Diameter = 216.0f;

private:
	const FKspHudAssets* Assets = nullptr;
	FKspNavballView View;
	FKspNavWaypoint Waypoint;
	const FKspHudSprite* WaypointSprite = nullptr;
};

/**
 * A sprite stretched over the widget; draws nothing when the sprite is missing. WholeCell: the widget stands for the sprite's whole cell, as a
 * Unity Image does. Pictures that take turns (lit and dark, pressed and not) are trimmed differently and keep their place and size only so.
 */
class SKspSprite : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspSprite) : _WholeCell(false) {}
		SLATE_ARGUMENT(bool, WholeCell)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudSprite* InSprite)
	{
		Sprite = InSprite;
		bWholeCell = Args._WholeCell;
	}
	/** Where the picture is drawn in a widget of this size. */
	KSPUI_API FBox2f PictureArea(const FVector2f& WidgetSize) const;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	const FKspHudSprite* GetSprite() const { return Sprite; }
	void SetTint(const FColor& InTint)
	{
		Tint = InTint;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	void SetSprite(const FKspHudSprite* InSprite)
	{
		Sprite = InSprite;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

private:
	const FKspHudSprite* Sprite = nullptr;
	bool bWholeCell = false;
	FColor Tint = FColor::White;
};
