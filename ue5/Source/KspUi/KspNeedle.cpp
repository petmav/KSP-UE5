#include "KspNeedle.h"

#include "KspHudAssets.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// RotationalGauge.cs:48
void FKspRotationalGauge::Awake()
{
	if (Logarithmic > 0.0f)
	{
		const auto Limit = [this](float Value)
		{
			return Value < 0.0f ? -FMath::LogX(Logarithmic, FMath::Abs(Value)) : FMath::LogX(Logarithmic, Value);
		};
		MaxValue = Limit(MaxValue);
		MinValue = Limit(MinValue);
	}
	SetValue(0.0f);
}

// RotationalGauge.cs:91
void FKspRotationalGauge::SetValue(float Value)
{
	if (Logarithmic != 0.0f)
	{
		if (Value > 0.0f)
		{
			TargetValue = FMath::Max(0.0f, FMath::LogX(Logarithmic, Value));
		}
		else if (Value < 0.0f)
		{
			TargetValue = -FMath::Max(0.0f, FMath::LogX(Logarithmic, FMath::Abs(Value)));
		}
		else
		{
			TargetValue = 0.0f;
		}
	}
	else
	{
		TargetValue = Value;
	}
	TargetValue = FMath::Clamp(TargetValue, MinValue, MaxValue);
}

// RotationalGauge.cs:72
void FKspRotationalGauge::LateUpdate(float DeltaTime)
{
	// Mathf.Lerp clamps its factor, Mathf.InverseLerp its result
	CurrentValue = Responsiveness > 100.0f ? TargetValue : FMath::Lerp(CurrentValue, TargetValue, FMath::Clamp(Responsiveness * DeltaTime, 0.0f, 1.0f));
	const float Fraction = MaxValue == MinValue ? 0.0f : FMath::Clamp((CurrentValue - MinValue) / (MaxValue - MinValue), 0.0f, 1.0f);
	CurrentAngle = FMath::Lerp(MinRot, MaxRot, Fraction);
}

TMap<FString, FKspRotationalGauge> LoadKspRotationalGauges(const FString& Root)
{
	TMap<FString, FKspRotationalGauge> Out;
	FString Text;
	TSharedPtr<FJsonObject> Json;
	const TArray<TSharedPtr<FJsonValue>>* Components = nullptr;
	if (Root.IsEmpty() || !FFileHelper::LoadFileToString(Text, *FPaths::Combine(Root, TEXT("ui"), TEXT("map_values.json")), FFileHelper::EHashOptions::None, FILEREAD_Silent) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json || !Json->TryGetArrayField(TEXT("components"), Components))
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Components)
	{
		const TSharedPtr<FJsonObject>* Component = nullptr;
		const TSharedPtr<FJsonObject>* Fields = nullptr;
		FString Class, Name;
		if (!Value->TryGetObject(Component) || !(*Component)->TryGetStringField(TEXT("class"), Class) || Class != TEXT("RotationalGauge") ||
			!(*Component)->TryGetStringField(TEXT("gameObject"), Name) || !(*Component)->TryGetObjectField(TEXT("fields"), Fields))
		{
			continue;
		}
		FKspRotationalGauge Gauge;
		const auto Read = [Fields](const TCHAR* Field, float& Into)
		{
			double Number = 0.0;
			const bool bRead = (*Fields)->TryGetNumberField(Field, Number);
			if (bRead)
			{
				Into = float(Number);
			}
			return bRead;
		};
		if (Read(TEXT("minValue"), Gauge.MinValue) && Read(TEXT("maxValue"), Gauge.MaxValue) && Read(TEXT("minRot"), Gauge.MinRot) &&
			Read(TEXT("maxRot"), Gauge.MaxRot) && Read(TEXT("responsiveness"), Gauge.Responsiveness) && Read(TEXT("logarithmic"), Gauge.Logarithmic))
		{
			Gauge.Awake();
			Out.Add(Name, Gauge);
		}
	}
	return Out;
}

void SKspNeedle::Construct(const FArguments& Args, const FKspRotationalGauge& InGauge)
{
	Gauge = InGauge;
	RestAngle = Args._RestAngle;
	Inner = Args._Inner;
	Outer = Args._Outer;
	Thickness = Args._Thickness;
	Sprite = Args._Sprite;
	Width = Args._Width;
	Tint = Args._Tint;
	SetCanTick(true);
}

FVector2f SKspNeedle::Direction() const
{
	const float Radians = FMath::DegreesToRadians(RestAngle + Gauge.CurrentAngle);
	return FVector2f(FMath::Cos(Radians), -FMath::Sin(Radians));
}

int32 SKspNeedle::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2f Centre = FVector2f(Geometry.GetLocalSize()) * 0.5f;
	const FVector2f Way = Direction();
	if (Sprite && Sprite->Texture)
	{
		// the picture points left as it is: turned by the angle of the way less half a turn, about its own middle
		const FVector2f Size(Outer - Inner, Width);
		const FVector2f Middle = Centre + Way * (0.5f * (Inner + Outer));
		FSlateDrawElement::MakeRotatedBox(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Middle - Size * 0.5f)), Sprite->Texture,
			ESlateDrawEffect::None, FMath::Atan2(Way.Y, Way.X) - UE_PI, TOptional<FVector2D>(), FSlateDrawElement::RelativeToElement, Tint);
		return Layer;
	}
	const TArray<FVector2f> Line = { Centre + Way * Inner, Centre + Way * Outer };
	// a dark line below the light one, so that the pointer shows on light and dark backgrounds
	FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Line, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.8f), true, Thickness + 2.0f);
	FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), Line, ESlateDrawEffect::None, FLinearColor(0.95f, 0.95f, 0.9f, 1.0f), true, Thickness);
	return Layer + 1;
}
