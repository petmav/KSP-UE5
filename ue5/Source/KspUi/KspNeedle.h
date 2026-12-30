#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

/**
 * The value side of KSP/UI/Screens/RotationalGauge.cs:5: the pointer's angle in degrees (counter-clockwise on screen) for a value. The
 * limits are the prefab's, from ui/map_values.json of the user's extraction; no number of it is kept in the code.
 */
struct KSPUI_API FKspRotationalGauge
{
	float MinValue = 0.0f;
	float MaxValue = 1.0f;
	float MinRot = 0.0f;
	float MaxRot = 90.0f;
	float Responsiveness = 10.0f;
	float Logarithmic = 0.0f;
	float CurrentAngle = 0.0f;
	float CurrentValue = 0.0f;
	float TargetValue = 0.0f;

	/** Turns the limits of a logarithmic gauge into logarithms, once, after they are set. */
	void Awake();
	void SetValue(float Value);
	void LateUpdate(float DeltaTime);
};

/** The gauges of ui/map_values.json by game object name. Empty: no extraction. */
KSPUI_API TMap<FString, FKspRotationalGauge> LoadKspRotationalGauges(const FString& Root);

/**
 * A gauge's pointer: a plain line of this shell's own shape about the widget's centre, between two radii. RestAngle is where the angle 0
 * points (degrees, counter-clockwise from "right"), which the prefab gives by where the pointer's picture sits.
 */
class KSPUI_API SKspNeedle : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspNeedle) : _RestAngle(0.0f), _Inner(0.0f), _Outer(10.0f), _Thickness(3.0f) {}
		SLATE_ARGUMENT(float, RestAngle)
		SLATE_ARGUMENT(float, Inner)
		SLATE_ARGUMENT(float, Outer)
		SLATE_ARGUMENT(float, Thickness)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspRotationalGauge& InGauge);

	void SetValue(float Value) { Gauge.SetValue(Value); }
	const FKspRotationalGauge& GetGauge() const { return Gauge; }
	/** The pointer's direction on screen as it is drawn now (x right, y down), unit length. */
	FVector2f Direction() const;

	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override { Gauge.LateUpdate(DeltaTime); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(2.0 * Outer, 2.0 * Outer); }

private:
	FKspRotationalGauge Gauge;
	float RestAngle = 0.0f;
	float Inner = 0.0f;
	float Outer = 10.0f;
	float Thickness = 3.0f;
};
