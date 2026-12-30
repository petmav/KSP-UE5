// WP-UE-72: the control gauges at the lower left of the flight screen (LinearControlGauges.cs:7) and the atmosphere gauge under the
// altimeter (LinearAtmosphereGauge.cs:6), with the pointers of LinearGauge (LinearGauge.cs:6). Places, pointer ranges and colours are
// the prefabs' of sharedassets7.assets (RectTransforms under UIModeStage, UIModeDocking and GaugeAtmosphere); the values are core's.
#pragma once

#include "CoreMinimal.h"
#include "KspView.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SKspSprite;
class SConstraintCanvas;

/** One pointer: where it stands for the least and the greatest value, in its canvas's pixels. */
struct FKspLinearPointer
{
	TSharedPtr<SKspSprite> Sprite;
	FVector2f AtMin = FVector2f::ZeroVector, AtMax = FVector2f::ZeroVector;
	float Min = -1.0f, Max = 1.0f;
	/** LinearGauge.cs:23 currentValue. */
	float Current = 0.0f;
	/** Clockwise on screen. */
	float Degrees = 0.0f;
	void Step(float Value, float Sharpness, float Dt);
	/** 0 at AtMin, 1 at AtMax. */
	float Fraction() const { return (Current - Min) / (Max - Min); }
};

class KSPUI_API SKspControlGauges : public SCompoundWidget
{
public:
	enum EPointer { Pitch, Yaw, Roll, LinearZ, CrossX, Count };

	SLATE_BEGIN_ARGS(SKspControlGauges) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	/** The docking mode has the rotation and the translation quadrant, every other mode the staging one (FlightUIModeController.cs:8). */
	void SetDocking(bool bIn);
	void Update(const FKspFlightView& Flight, float Dt);

	// what is shown (tests)
	bool IsDocking() const { return bDocking; }
	const FKspLinearPointer& Pointer(EPointer Which) const { return (bDocking ? Dock : Stage)[Which]; }
	/** The translation cross's place, -1 .. 1 on either axis. */
	FVector2f Cross() const;
	bool IsPrecision() const { return bPrecision; }

private:
	TSharedRef<SWidget> Build(bool bForDocking, FKspLinearPointer (&Pointers)[Count]);

	TSharedPtr<FKspHudAssets> Assets;
	TSharedPtr<SWidget> StageQuadrant, DockQuadrant;
	FKspLinearPointer Stage[Count], Dock[Count];
	/** LinearGauge GaugeLinAxisV: the cross's height. */
	float CrossV = 0.0f;
	bool bDocking = false;
	bool bPrecision = false;
	bool bColoured = false;
};

class KSPUI_API SKspAtmosphereGauge : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspAtmosphereGauge) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	void Update(const FKspFlightView& Flight, float Dt);
	/** The pointer's place along the scale, 0 (vacuum) .. 1 (the surface's density). */
	float Shown() const { return Pointer.Current; }

private:
	TSharedPtr<FKspHudAssets> Assets;
	FKspLinearPointer Pointer;
};
