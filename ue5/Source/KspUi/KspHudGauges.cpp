#include "KspHudGauges.h"

#include "KspHudAssets.h"
#include "KspNavball.h"
#include "KspSceneFlow.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** UIModeStage's and UIModeDocking's scale. */
	constexpr float Quadrant = 0.85f;
	/** UIModeDocking stands 30 pixels below the bottom of the screen. */
	constexpr float DockSunk = 30.0f;
	/** LinearGauge.sharpness of the control pointers and of the atmosphere's. */
	constexpr float ControlSharpness = 10.0f, AtmosphereSharpness = 6.0f;
	/** GaugeAtmosphere's LinearGauge.exponential. */
	constexpr float AtmosphereExponent = 0.25f;

	/** The pointers as the prefab has them, XKCDColors.Orange and XKCDColors.BrightCyan (LinearControlGauges.cs:39). */
	const FColor PrefabOrange(255, 150, 0), Orange(249, 115, 6), BrightCyan(65, 253, 254);
	const FLinearColor LabelColour = FLinearColor::FromSRGBColor(FColor(212, 212, 212));

	void Put(const TSharedRef<SConstraintCanvas>& Canvas, float Scale, float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget)
	{
		Canvas->AddSlot().Anchors(FAnchors(0.0f)).Alignment(FVector2D::ZeroVector).Offset(FMargin(X * Scale, Y * Scale, W * Scale, H * Scale))[Widget];
	}

	void Label(const TSharedRef<SConstraintCanvas>& Canvas, FKspHudAssets& Assets, const TCHAR* Key, float Size, float CentreX, float CentreY,
		float W, float H, bool bUpright = false)
	{
		FLinearColor Ignored = LabelColour;
		FString Text = KspPlainText(FKspSceneFlow::Localize(Key, nullptr), Ignored);
		if (bUpright)
		{
			// the box is one letter wide: the prefab's text runs down it
			FString Down;
			for (const TCHAR Letter : Text)
			{
				if (Letter != TEXT('\n') && Letter != TEXT(' '))
				{
					Down += Down.IsEmpty() ? FString::Chr(Letter) : TEXT("\n") + FString::Chr(Letter);
				}
			}
			Text = Down;
		}
		// TextMeshPro's size is in pixels, Slate's in points
		Put(Canvas, Quadrant, CentreX - 40.0f, CentreY - 0.5f * H, 80.0f, H,
			SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Visibility(EVisibility::HitTestInvisible)
			[
				SNew(STextBlock).Text(FText::FromString(Text)).Justification(ETextJustify::Center)
					.Font(Assets.Font(0.75f * Size * Quadrant, true)).ColorAndOpacity(FSlateColor(LabelColour))
			]);
	}

	/** A pointer whose picture is W x H, at its least value's centre; Step() moves it. */
	void Needle(const TSharedRef<SConstraintCanvas>& Canvas, FKspHudAssets& Assets, FKspLinearPointer& Out, const TCHAR* Sprite, float Scale,
		const FVector2f& AtMin, const FVector2f& AtMax, float W, float H, float Degrees, const FColor& Tint)
	{
		SAssignNew(Out.Sprite, SKspSprite, Assets.Sprite(Sprite)).Visibility(EVisibility::HitTestInvisible);
		Out.Sprite->SetTint(Tint);
		Out.Sprite->SetRenderTransformPivot(FVector2D(0.5, 0.5));
		Out.AtMin = AtMin * Scale;
		Out.AtMax = AtMax * Scale;
		Out.Degrees = Degrees;
		Put(Canvas, Scale, AtMin.X - 0.5f * W, AtMin.Y - 0.5f * H, W, H, Out.Sprite.ToSharedRef());
		Out.Step(Out.Current, 0.0f, 0.0f);
	}
}

void FKspLinearPointer::Step(float Value, float Sharpness, float Dt)
{
	// LinearGauge.cs:90
	Current = FMath::Lerp(Current, FMath::Clamp(Value, Min, Max), FMath::Clamp(Dt * Sharpness, 0.0f, 1.0f));
	if (Sprite)
	{
		const FVector2f Offset = (AtMax - AtMin) * Fraction();
		Sprite->SetRenderTransform(FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(Degrees)), FVector2D(Offset)));
	}
}

TSharedRef<SWidget> SKspControlGauges::Build(bool bForDocking, FKspLinearPointer (&Pointers)[Count])
{
	const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas).Visibility(EVisibility::HitTestInvisible);
	const float Height = bForDocking ? 189.0f : 154.0f;
	Put(Canvas, Quadrant, 0.0f, 0.0f, 173.0f, Height,
		SNew(SKspSprite, Assets->Sprite(bForDocking ? TEXT("FlightUIRotQuadrant_bg") : TEXT("FlightUIStagingQuadrant_bg"))));
	// The masks of the three rotation gauges stand at the same height below the top in both quadrants. Pitch: a needle on a scale
	// standing upright, nose down at the bottom; yaw and roll: needles turned to point down on level scales (53 pixels either side).
	const float PitchX = bForDocking ? 147.5f : 147.9f, PitchMiddle = 32.15f + 55.7f;
	Needle(Canvas, *Assets, Pointers[Pitch], TEXT("GaugeNeedle"), Quadrant, FVector2f(PitchX, PitchMiddle - (bForDocking ? 51.6f : 52.0f)),
		FVector2f(PitchX, PitchMiddle + (bForDocking ? 54.0f : 55.5f)), 20.0f, 11.0f, 0.0f, PrefabOrange);
	const float Level = bForDocking ? 63.8f : 64.0f;
	Needle(Canvas, *Assets, Pointers[Yaw], TEXT("GaugeNeedle"), Quadrant, FVector2f(Level - 53.0f, 112.2f + 11.8f), FVector2f(Level + 53.0f, 112.2f + 11.8f),
		20.0f, 11.0f, -90.0f, PrefabOrange);
	Needle(Canvas, *Assets, Pointers[Roll], TEXT("GaugeNeedle"), Quadrant, FVector2f(Level - 53.0f, 73.85f + 11.35f),
		FVector2f(Level + 53.0f, 73.85f + 11.35f), 20.0f, 11.0f, -90.0f, PrefabOrange);
	const float Raise = bForDocking ? 17.5f : 0.0f;   // the docking quadrant's labels, from its own middle
	Label(Canvas, *Assets, TEXT("#autoLOC_6003070"), 15.0f, 63.4f, 82.7f + (bForDocking ? -0.3f : 0.0f), 80.0f, 20.0f);
	Label(Canvas, *Assets, TEXT("#autoLOC_6003069"), 15.0f, 63.4f, 122.0f + (bForDocking ? -0.3f : 0.0f), 80.0f, 20.0f);
	Label(Canvas, *Assets, TEXT("#autoLOC_6003068"), 13.0f, 152.5f, 88.9f - (bForDocking ? 0.3f : 0.0f), 12.0f, 100.0f, true);
	if (bForDocking)
	{
		Label(Canvas, *Assets, TEXT("#autoLOC_6003077"), 13.0f, 24.7f, 94.5f - 46.1f, 42.2f, 30.0f);
	}
	else
	{
		Label(Canvas, *Assets, TEXT("#autoLOC_6003066"), 15.0f, 29.7f, 77.0f - 38.7f, 50.0f, 20.0f);
	}
	return Canvas;
}

void SKspControlGauges::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	// the translation quadrant (UIModeLinear) stands at (160, -1) in UIModeDocking: its top is 20 pixels below the rotation quadrant's
	const TSharedRef<SConstraintCanvas> Linear = SNew(SConstraintCanvas).Visibility(EVisibility::HitTestInvisible);
	Put(Linear, Quadrant, 0.0f, 0.0f, 173.0f, 170.0f, SNew(SKspSprite, Assets->Sprite(TEXT("FlightUILinearQuadrant_bg"))));
	// GaugeLinY: forward / back on the upright scale at the right, forward at the top (minValuePosition -110, maxValuePosition -4)
	Needle(Linear, *Assets, Dock[LinearZ], TEXT("GaugeNeedle"), Quadrant, FVector2f(132.8f + 31.6f - 11.4f, 10.0f + 110.0f),
		FVector2f(132.8f + 31.6f - 11.4f, 10.0f + 4.0f), 20.0f, 11.0f, 0.0f, PrefabOrange);
	// GaugeLinAxisH (55 either side) inside GaugeLinAxisV (56 down for the greatest value), in the middle of GaugeLinXZ
	Needle(Linear, *Assets, Dock[CrossX], TEXT("GaugeCross"), Quadrant, FVector2f(72.0f - 55.0f, 67.0f), FVector2f(72.0f + 55.0f, 67.0f),
		22.0f, 22.0f, 0.0f, PrefabOrange);
	Label(Linear, *Assets, TEXT("#autoLOC_6003071"), 9.0f, 47.4f, 85.0f - 60.4f, 43.3f, 10.0f);
	Label(Linear, *Assets, TEXT("#autoLOC_6003073"), 9.0f, 103.7f, 85.0f - 22.9f, 40.9f, 10.0f);
	Label(Linear, *Assets, TEXT("#autoLOC_6003072"), 9.0f, 47.6f, 85.0f - 22.9f, 47.8f, 10.0f);
	Label(Linear, *Assets, TEXT("#autoLOC_6003074"), 9.0f, 98.7f, 85.0f + 33.6f, 48.8f, 10.0f);
	Label(Linear, *Assets, TEXT("#autoLOC_6003075"), 9.0f, 148.6f, 85.0f - 63.4f, 12.0f, 20.0f, true);
	Label(Linear, *Assets, TEXT("#autoLOC_6003076"), 9.0f, 148.6f, 85.0f + 19.5f, 12.0f, 39.0f, true);
	ChildSlot
	[
		SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)
		[
			SAssignNew(StageQuadrant, SBox).WidthOverride(173.0f * Quadrant).HeightOverride(154.0f * Quadrant)[Build(false, Stage)]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)
		[
			SAssignNew(DockQuadrant, SBox).WidthOverride((160.0f + 173.0f) * Quadrant).HeightOverride(189.0f * Quadrant - DockSunk).Clipping(EWidgetClipping::ClipToBounds)
			[
				SNew(SConstraintCanvas)
				+ SConstraintCanvas::Slot().Anchors(FAnchors(0.0f)).Alignment(FVector2D::ZeroVector)
					.Offset(FMargin(0.0f, 0.0f, 173.0f * Quadrant, 189.0f * Quadrant))[Build(true, Dock)]
				+ SConstraintCanvas::Slot().Anchors(FAnchors(0.0f)).Alignment(FVector2D::ZeroVector)
					.Offset(FMargin(160.0f * Quadrant, 20.0f * Quadrant, 173.0f * Quadrant, 170.0f * Quadrant))[Linear]
			]
		]
	];
	DockQuadrant->SetVisibility(EVisibility::Collapsed);
}

void SKspControlGauges::SetDocking(bool bIn)
{
	if (bIn == bDocking)
	{
		return;
	}
	bDocking = bIn;
	StageQuadrant->SetVisibility(bIn ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
	DockQuadrant->SetVisibility(bIn ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
}

FVector2f SKspControlGauges::Cross() const
{
	return FVector2f(Dock[CrossX].Current, CrossV);
}

void SKspControlGauges::Update(const FKspFlightView& Flight, float Dt)
{
	if (!Flight.bValid)
	{
		return;
	}
	// LinearControlGauges.cs:48: the pitch and all three translation gauges are read the other way round
	const float Values[Count] = { -Flight.ControlPitch, Flight.ControlYaw, Flight.ControlRoll, -Flight.ControlZ, -Flight.ControlX };
	for (FKspLinearPointer(*Set)[Count] : { &Stage, &Dock })
	{
		for (int32 I = 0; I < Count; ++I)
		{
			(*Set)[I].Step(Values[I], ControlSharpness, Dt);
		}
	}
	CrossV = FMath::Lerp(CrossV, FMath::Clamp(-Flight.ControlY, -1.0f, 1.0f), FMath::Clamp(Dt * ControlSharpness, 0.0f, 1.0f));
	if (const TSharedPtr<SKspSprite> Sprite = Dock[CrossX].Sprite)
	{
		// the least value stands 56 pixels above the middle, the greatest 56 below
		const FVector2f Offset = (Dock[CrossX].AtMax - Dock[CrossX].AtMin) * Dock[CrossX].Fraction() + FVector2f(0.0f, 56.0f * Quadrant * CrossV);
		Sprite->SetRenderTransform(FSlateRenderTransform(FVector2D(Offset)));
	}
	// the colour changes when precision mode is switched (LinearControlGauges.cs:39); before that it is the prefab's
	if (Flight.bPrecision != bPrecision)
	{
		bPrecision = Flight.bPrecision;
		bColoured = true;
	}
	if (bColoured)
	{
		const FColor Tint = bPrecision ? BrightCyan : Orange;
		for (int32 I = 0; I < Count; ++I)
		{
			for (const TSharedPtr<SKspSprite>& Sprite : { Stage[I].Sprite, Dock[I].Sprite })
			{
				if (Sprite)
				{
					Sprite->SetTint(Tint);
				}
			}
		}
	}
}

void SKspAtmosphereGauge::Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets)
{
	Assets = InAssets;
	Pointer.Min = 0.0f;
	const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas).Visibility(EVisibility::HitTestInvisible);
	// GaugeAtmosphere in the altimeter's 277 x 153 frame; the pointer's centre from -166 to -8 of the gauge's right edge
	Put(Canvas, 1.0f, 11.0f, 118.4f, 179.1f, 31.7f, SNew(SKspSprite, Assets->Sprite(TEXT("GaugeAtmos"))));
	Needle(Canvas, *Assets, Pointer, TEXT("GaugeNeedle"), 1.0f, FVector2f(11.0f + 179.1f - 166.0f, 134.2f), FVector2f(11.0f + 179.1f - 8.0f, 134.2f),
		20.0f, 10.0f, 90.0f, FColor::White);
	FLinearColor Ignored = FLinearColor::White;
	Put(Canvas, 1.0f, 11.0f, 130.0f, 179.1f, 14.0f,
		SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(FText::FromString(KspPlainText(FKspSceneFlow::Localize(TEXT("#autoLOC_6003065"), nullptr), Ignored)))
				.Font(Assets->Font(7.5f, true))
		]);
	ChildSlot[Canvas];
}

void SKspAtmosphereGauge::Update(const FKspFlightView& Flight, float Dt)
{
	if (Flight.bValid)
	{
		// LinearAtmosphereGauge.cs:18 through LinearGauge.cs:56
		Pointer.Step(FMath::Pow(FMath::Clamp(Flight.Atmosphere, 0.0f, 1.0f), AtmosphereExponent), AtmosphereSharpness, Dt);
	}
}
