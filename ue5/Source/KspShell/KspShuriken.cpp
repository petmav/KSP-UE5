// Unity's ParticleSystem for the 23 prefabs of the older engine effects (WP-UE-16d). See KspShuriken.h: none of this is in the
// decompile; each rule is an assumption about the engine and is listed in ue5/STATUS.md "Effects: legacy plumes".
#include "KspShuriken.h"

#include "Dom/JsonObject.h"
#include "KspSim.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

// ---- curves and gradients --------------------------------------------------

float FKspPsCurve::Evaluate(float Time) const
{
	if (Keys.IsEmpty())
	{
		return 0.0f;
	}
	if (Time <= Keys[0].Time)
	{
		return Keys[0].Value;
	}
	if (Time >= Keys.Last().Time)
	{
		return Keys.Last().Value;
	}
	int32 I = 0;
	while (Time >= Keys[I + 1].Time)
	{
		++I;
	}
	const FKspPsCurveKey& A = Keys[I];
	const FKspPsCurveKey& B = Keys[I + 1];
	if (!FMath::IsFinite(A.OutSlope) || !FMath::IsFinite(B.InSlope))
	{
		return A.Value;
	}
	const float Span = B.Time - A.Time, U = (Time - A.Time) / Span, U2 = U * U, U3 = U2 * U;
	return (2.0f * U3 - 3.0f * U2 + 1.0f) * A.Value + (U3 - 2.0f * U2 + U) * Span * A.OutSlope + (-2.0f * U3 + 3.0f * U2) * B.Value +
		(U3 - U2) * Span * B.InSlope;
}

float FKspPsMinMaxCurve::Evaluate(float Time, float Random) const
{
	switch (Mode)
	{
	case 1:
		return Max.Evaluate(Time) * Scalar;
	case 2:
		return FMath::Lerp(Min.Evaluate(Time) * Scalar, Max.Evaluate(Time) * Scalar, Random);
	case 3:
		return FMath::Lerp(MinScalar, Scalar, Random);
	default:
		return Scalar;
	}
}

namespace
{
	template <class T>
	T Blend(const TArray<TPair<float, T>>& Keys, float Time, int32 Mode, const T& Empty)
	{
		if (Keys.IsEmpty())
		{
			return Empty;
		}
		if (Time <= Keys[0].Key)
		{
			return Keys[0].Value;
		}
		for (int32 I = 1; I < Keys.Num(); ++I)
		{
			if (Time <= Keys[I].Key)
			{
				if (Mode == 1)   // fixed: the key's value holds up to it
				{
					return Keys[I].Value;
				}
				const float Span = Keys[I].Key - Keys[I - 1].Key;
				return FMath::Lerp(Keys[I - 1].Value, Keys[I].Value, Span > 0.0f ? (Time - Keys[I - 1].Key) / Span : 1.0f);
			}
		}
		return Keys.Last().Value;
	}
}

FLinearColor FKspPsGradient::Evaluate(float Time) const
{
	FLinearColor Color = Blend(Colors, Time, Mode, FLinearColor::White);
	Color.A = Blend(Alphas, Time, Mode, 1.0f);
	return Color;
}

FLinearColor FKspPsMinMaxGradient::Evaluate(float Time, float Random) const
{
	switch (Mode)
	{
	case 1:
		return Max.Evaluate(Time);
	case 2:
		return FMath::Lerp(ColorMin, ColorMax, Random);
	case 3:
		return FMath::Lerp(Min.Evaluate(Time), Max.Evaluate(Time), Random);
	case 4:
		return Max.Evaluate(Random);
	default:
		return ColorMax;
	}
}

// ---- reading particles.json ------------------------------------------------

namespace
{
	using FObject = TSharedPtr<FJsonObject>;

	FObject Child(const FObject& Of, const TCHAR* Name)
	{
		const TSharedPtr<FJsonValue> Value = Of ? Of->TryGetField(Name) : nullptr;
		return Value && Value->Type == EJson::Object ? Value->AsObject() : FObject();
	}

	/** A number; the extraction writes infinities as strings. */
	float Number(const TSharedPtr<FJsonValue>& Value, float Default = 0.0f)
	{
		if (!Value)
		{
			return Default;
		}
		if (Value->Type == EJson::String)
		{
			const FString Text = Value->AsString();
			if (Text == TEXT("Infinity"))
			{
				return std::numeric_limits<float>::infinity();
			}
			if (Text == TEXT("-Infinity"))
			{
				return -std::numeric_limits<float>::infinity();
			}
			return Default;
		}
		double Out = Default;
		if (Value->Type == EJson::Boolean)
		{
			return Value->AsBool() ? 1.0f : 0.0f;
		}
		return Value->TryGetNumber(Out) ? float(Out) : Default;
	}

	float Number(const FObject& Of, const TCHAR* Name, float Default = 0.0f)
	{
		return Of ? Number(Of->TryGetField(Name), Default) : Default;
	}

	FString Text(const FObject& Of, const TCHAR* Name)
	{
		FString Out;
		if (Of)
		{
			Of->TryGetStringField(Name, Out);
		}
		return Out;
	}

	FVector Vector(const FObject& Of, const FVector& Default)
	{
		return Of ? FVector(Number(Of, TEXT("x")), Number(Of, TEXT("y")), Number(Of, TEXT("z"))) : Default;
	}

	FLinearColor Colour(const FObject& Of, const FLinearColor& Default = FLinearColor::White)
	{
		return Of ? FLinearColor(Number(Of, TEXT("r")), Number(Of, TEXT("g")), Number(Of, TEXT("b")), Number(Of, TEXT("a"))) : Default;
	}

	void ReadCurve(const FObject& Of, FKspPsCurve& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (Of && Of->TryGetArrayField(TEXT("m_Curve"), Keys))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Keys)
			{
				const FObject Key = Value->AsObject();
				Out.Keys.Add({ Number(Key, TEXT("time")), Number(Key, TEXT("value")), Number(Key, TEXT("inSlope")), Number(Key, TEXT("outSlope")) });
			}
		}
	}

	FKspPsMinMaxCurve MinMax(const FObject& Of, const TCHAR* Name)
	{
		FKspPsMinMaxCurve Out;
		if (const FObject Curve = Child(Of, Name))
		{
			Out.Mode = int32(Number(Curve, TEXT("minMaxState")));
			Out.Scalar = Number(Curve, TEXT("scalar"));
			Out.MinScalar = Number(Curve, TEXT("minScalar"));
			ReadCurve(Child(Curve, TEXT("maxCurve")), Out.Max);
			ReadCurve(Child(Curve, TEXT("minCurve")), Out.Min);
		}
		return Out;
	}

	FKspPsGradient ReadGradient(const FObject& Of)
	{
		FKspPsGradient Out;
		if (!Of)
		{
			return Out;
		}
		Out.Mode = int32(Number(Of, TEXT("m_Mode")));
		const int32 Colors = int32(Number(Of, TEXT("m_NumColorKeys"))), Alphas = int32(Number(Of, TEXT("m_NumAlphaKeys")));
		for (int32 I = 0; I < FMath::Min(Colors, 8); ++I)
		{
			Out.Colors.Emplace(Number(Of, *FString::Printf(TEXT("ctime%d"), I)) / 65535.0f, Colour(Child(Of, *FString::Printf(TEXT("key%d"), I))));
		}
		for (int32 I = 0; I < FMath::Min(Alphas, 8); ++I)
		{
			Out.Alphas.Emplace(Number(Of, *FString::Printf(TEXT("atime%d"), I)) / 65535.0f, Colour(Child(Of, *FString::Printf(TEXT("key%d"), I))).A);
		}
		return Out;
	}

	FKspPsMinMaxGradient ReadMinMaxGradient(const FObject& Of, const TCHAR* Name)
	{
		FKspPsMinMaxGradient Out;
		if (const FObject Gradient = Child(Of, Name))
		{
			Out.Mode = int32(Number(Gradient, TEXT("minMaxState")));
			Out.ColorMin = Colour(Child(Gradient, TEXT("minColor")));
			Out.ColorMax = Colour(Child(Gradient, TEXT("maxColor")));
			Out.Max = ReadGradient(Child(Gradient, TEXT("maxGradient")));
			Out.Min = ReadGradient(Child(Gradient, TEXT("minGradient")));
		}
		return Out;
	}

	bool Enabled(const FObject& Module)
	{
		return Module && Number(Module, TEXT("enabled")) != 0.0f;
	}

	bool IsZero(const FKspPsMinMaxCurve& Curve, float Value = 0.0f)
	{
		return (Curve.Mode == 0 && Curve.Scalar == Value) || (Curve.Mode == 3 && Curve.Scalar == Value && Curve.MinScalar == Value);
	}

	void ReadSystem(const FObject& Data, FKspParticleDef& D)
	{
		D.bSystem = true;
		D.bLooping = Number(Data, TEXT("looping")) != 0.0f;
		D.bPlayOnAwake = Number(Data, TEXT("playOnAwake")) != 0.0f;
		D.Duration = Number(Data, TEXT("lengthInSec"), 1.0f);
		D.SimulationSpeed = Number(Data, TEXT("simulationSpeed"), 1.0f);
		const int32 Space = int32(Number(Data, TEXT("moveWithTransform")));
		D.bWorldSpace = Space == 1;
		if (Space > 1)
		{
			D.Ignored.Add(TEXT("custom simulation space"));
		}
		if (int32(Number(Data, TEXT("scalingMode"), 1.0f)) != 1)
		{
			D.Ignored.Add(TEXT("scaling mode other than Local"));
		}
		if (Number(Data, TEXT("prewarm")) != 0.0f)
		{
			D.Ignored.Add(TEXT("prewarm"));
		}
		if (!IsZero(MinMax(Data, TEXT("startDelay"))))
		{
			D.Ignored.Add(TEXT("startDelay"));
		}
		const FObject Initial = Child(Data, TEXT("InitialModule"));
		D.MaxParticles = int32(Number(Initial, TEXT("maxNumParticles"), 1000.0f));
		D.StartLifetime = MinMax(Initial, TEXT("startLifetime"));
		D.StartSpeed = MinMax(Initial, TEXT("startSpeed"));
		D.StartSize = MinMax(Initial, TEXT("startSize"));
		D.StartSizeY = MinMax(Initial, TEXT("startSizeY"));
		D.StartRotation = MinMax(Initial, TEXT("startRotation"));
		D.Gravity = MinMax(Initial, TEXT("gravityModifier"));
		D.StartColor = ReadMinMaxGradient(Initial, TEXT("startColor"));
		D.bSize3D = Number(Initial, TEXT("size3D")) != 0.0f;
		D.FlipRotation = Number(Initial, TEXT("randomizeRotationDirection"));
		if (Number(Initial, TEXT("rotation3D")) != 0.0f)
		{
			D.Ignored.Add(TEXT("3D start rotation"));
		}

		const FObject Emission = Child(Data, TEXT("EmissionModule"));
		if (Enabled(Emission))
		{
			D.Rate = MinMax(Emission, TEXT("rateOverTime"));
			if (!IsZero(MinMax(Emission, TEXT("rateOverDistance"))))
			{
				D.Ignored.Add(TEXT("rateOverDistance"));
			}
			const TArray<TSharedPtr<FJsonValue>>* Bursts = nullptr;
			if (Emission->TryGetArrayField(TEXT("m_Bursts"), Bursts))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Bursts)
				{
					const FObject Burst = Value->AsObject();
					FKspPsBurst& B = D.Bursts.AddDefaulted_GetRef();
					B.Time = Number(Burst, TEXT("time"));
					B.Count = MinMax(Burst, TEXT("countCurve"));
					B.Cycles = int32(Number(Burst, TEXT("cycleCount"), 1.0f));
					B.Interval = Number(Burst, TEXT("repeatInterval"), 0.01f);
					B.Probability = Number(Burst, TEXT("probability"), 1.0f);
				}
			}
		}

		const FObject Shape = Child(Data, TEXT("ShapeModule"));
		if (Enabled(Shape))
		{
			D.Shape = int32(Number(Shape, TEXT("type")));
			const FObject Radius = Child(Shape, TEXT("radius"));
			D.Radius = Number(Radius, TEXT("value"));
			D.RadiusThickness = Number(Shape, TEXT("radiusThickness"), 1.0f);
			D.Angle = FMath::DegreesToRadians(Number(Shape, TEXT("angle")));
			D.Length = Number(Shape, TEXT("length"));
			D.Arc = Number(Child(Shape, TEXT("arc")), TEXT("value"), 360.0f);
			D.ShapePosition = Vector(Child(Shape, TEXT("m_Position")), FVector::ZeroVector);
			D.ShapeScale = Vector(Child(Shape, TEXT("m_Scale")), FVector::OneVector);
			const FVector Euler = Vector(Child(Shape, TEXT("m_Rotation")), FVector::ZeroVector);
			// Quaternion.Euler: z, then x, then y
			D.ShapeRotation = FQuat(FVector(0, 1, 0), FMath::DegreesToRadians(Euler.Y)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Euler.X)) *
				FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Euler.Z));
			if (D.Shape != 0 && D.Shape != 4 && D.Shape != 8)
			{
				D.Ignored.Add(FString::Printf(TEXT("shape type %d (treated as a point)"), D.Shape));
			}
			for (const TCHAR* Name : { TEXT("randomDirectionAmount"), TEXT("sphericalDirectionAmount"), TEXT("randomPositionAmount"), TEXT("alignToDirection") })
			{
				if (Number(Shape, Name) != 0.0f)
				{
					D.Ignored.Add(FString(TEXT("shape ")) + Name);
				}
			}
		}

		const FObject Color = Child(Data, TEXT("ColorModule"));
		D.bColor = Enabled(Color);
		if (D.bColor)
		{
			D.Color = ReadMinMaxGradient(Color, TEXT("gradient"));
		}
		const FObject Size = Child(Data, TEXT("SizeModule"));
		D.bSize = Enabled(Size);
		if (D.bSize)
		{
			D.Size = MinMax(Size, TEXT("curve"));
			if (Number(Size, TEXT("separateAxes")) != 0.0f)
			{
				D.Ignored.Add(TEXT("size over lifetime: separate axes"));
			}
		}
		const FObject Rotation = Child(Data, TEXT("RotationModule"));
		D.bRotation = Enabled(Rotation);
		if (D.bRotation)
		{
			D.Rotation = MinMax(Rotation, TEXT("curve"));
			if (Number(Rotation, TEXT("separateAxes")) != 0.0f)
			{
				D.Ignored.Add(TEXT("rotation over lifetime: separate axes"));
			}
		}
		const FObject Velocity = Child(Data, TEXT("VelocityModule"));
		D.bVelocity = Enabled(Velocity);
		if (D.bVelocity)
		{
			D.VelocityX = MinMax(Velocity, TEXT("x"));
			D.VelocityY = MinMax(Velocity, TEXT("y"));
			D.VelocityZ = MinMax(Velocity, TEXT("z"));
			if (Number(Velocity, TEXT("inWorldSpace")) != 0.0f)
			{
				D.Ignored.Add(TEXT("velocity over lifetime in world space"));
			}
			for (const TCHAR* Name : { TEXT("orbitalX"), TEXT("orbitalY"), TEXT("orbitalZ"), TEXT("radial") })
			{
				if (!IsZero(MinMax(Velocity, Name)))
				{
					D.Ignored.Add(FString(TEXT("velocity over lifetime: ")) + Name);
				}
			}
			if (!IsZero(MinMax(Velocity, TEXT("speedModifier")), 1.0f))
			{
				D.Ignored.Add(TEXT("velocity over lifetime: speedModifier"));
			}
		}
		const FObject Force = Child(Data, TEXT("ForceModule"));
		D.bForce = Enabled(Force);
		if (D.bForce)
		{
			D.ForceX = MinMax(Force, TEXT("x"));
			D.ForceY = MinMax(Force, TEXT("y"));
			D.ForceZ = MinMax(Force, TEXT("z"));
			if (Number(Force, TEXT("inWorldSpace")) != 0.0f || Number(Force, TEXT("randomizePerFrame")) != 0.0f)
			{
				D.Ignored.Add(TEXT("force over lifetime in world space / randomized per frame"));
			}
		}
		const FObject Clamp = Child(Data, TEXT("ClampVelocityModule"));
		D.bClamp = Enabled(Clamp);
		if (D.bClamp)
		{
			D.Limit = MinMax(Clamp, TEXT("magnitude"));
			D.Dampen = Number(Clamp, TEXT("dampen"));
			if (Number(Clamp, TEXT("separateAxis")) != 0.0f || Number(Clamp, TEXT("inWorldSpace")) != 0.0f)
			{
				D.Ignored.Add(TEXT("limit velocity: separate axes / world space"));
			}
			if (!IsZero(MinMax(Clamp, TEXT("drag"))))
			{
				D.Ignored.Add(TEXT("limit velocity: drag"));
			}
		}
		const FObject Inherit = Child(Data, TEXT("InheritVelocityModule"));
		D.bInherit = Enabled(Inherit);
		if (D.bInherit)
		{
			D.Inherit = MinMax(Inherit, TEXT("m_Curve"));
			if (Number(Inherit, TEXT("m_Mode")) != 0.0f)
			{
				D.Ignored.Add(TEXT("inherit velocity: current"));
			}
		}
		const FObject Uv = Child(Data, TEXT("UVModule"));
		D.bUv = Enabled(Uv);
		if (D.bUv)
		{
			D.TilesX = FMath::Max(1, int32(Number(Uv, TEXT("tilesX"), 1.0f)));
			D.TilesY = FMath::Max(1, int32(Number(Uv, TEXT("tilesY"), 1.0f)));
			D.FrameOverTime = MinMax(Uv, TEXT("frameOverTime"));
			D.StartFrame = MinMax(Uv, TEXT("startFrame"));
			if (Number(Uv, TEXT("mode")) != 0.0f || Number(Uv, TEXT("animationType")) != 0.0f || Number(Uv, TEXT("timeMode")) != 0.0f ||
				Number(Uv, TEXT("cycles"), 1.0f) != 1.0f)
			{
				D.Ignored.Add(TEXT("texture sheet: mode / single row / time mode / cycles"));
			}
		}
		const FObject BySpeed = Child(Data, TEXT("RotationBySpeedModule"));
		D.bRotationBySpeed = Enabled(BySpeed);
		if (D.bRotationBySpeed)
		{
			D.RotationBySpeed = MinMax(BySpeed, TEXT("curve"));
			if (D.RotationBySpeed.Mode != 0)
			{
				D.Ignored.Add(TEXT("rotation by speed: a curve over speed"));
			}
		}
		// every other module the engine serializes
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Data->Values)
		{
			const FString Name(Field.Key);
			if (Field.Value->Type != EJson::Object || !Name.EndsWith(TEXT("Module")) || !Enabled(Field.Value->AsObject()))
			{
				continue;
			}
			static const TCHAR* Known[] = { TEXT("InitialModule"), TEXT("EmissionModule"), TEXT("ShapeModule"), TEXT("ColorModule"), TEXT("SizeModule"),
				TEXT("RotationModule"), TEXT("VelocityModule"), TEXT("ForceModule"), TEXT("ClampVelocityModule"), TEXT("InheritVelocityModule"),
				TEXT("UVModule"), TEXT("RotationBySpeedModule") };
			bool bKnown = false;
			for (const TCHAR* K : Known)
			{
				bKnown = bKnown || Name == K;
			}
			if (!bKnown)
			{
				D.Ignored.Add(Name);
			}
		}
	}

	bool ReadMaterial(const FString& File, FKspParticleMaterial& Out)
	{
		FString Json;
		FObject Root;
		if (!FFileHelper::LoadFileToString(Json, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
		{
			return false;
		}
		Out.Shader = Text(Root, TEXT("shader"));
		int32 Queue = -1;   // -1: the shader's
		if (Root->TryGetNumberField(TEXT("customRenderQueue"), Queue) && Queue >= 0)
		{
			Out.Queue = Queue;
		}
		double Fade = 0.0;
		const FObject Floats = Child(Root, TEXT("floats"));
		if (Floats && Floats->TryGetNumberField(TEXT("_InvFade"), Fade))
		{
			Out.InvFade = float(Fade);
		}
		const FObject Colors = Child(Root, TEXT("colors"));
		auto Read = [&Colors](const TCHAR* Name, FLinearColor& Value)
		{
			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			if (!Colors || !Colors->TryGetArrayField(Name, Items) || Items->Num() < 4)
			{
				return false;
			}
			Value = FLinearColor(Number((*Items)[0]), Number((*Items)[1]), Number((*Items)[2]), Number((*Items)[3]));
			return true;
		};
		if (!Read(TEXT("_TintColor"), Out.Tint))
		{
			// Particles/Standard Unlit has no _TintColor: _Color, without the legacy shaders' factor of two
			FLinearColor Color = FLinearColor::White;
			Read(TEXT("_Color"), Color);
			Out.Tint = Color * 0.5f;
		}
		// Unity's built-in soft additive shader has no tint: the _TintColor a material stores for it does nothing
		if (Out.Shader.StartsWith(TEXT("Legacy Shaders/Particles/Additive (Soft)")))
		{
			Out.Tint = FLinearColor::White;
		}
		const FObject Main = Child(Child(Root, TEXT("textures")), TEXT("_MainTex"));
		Out.Texture = Text(Main, TEXT("texture"));
		const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
		if (Main && Main->TryGetArrayField(TEXT("scale"), Pair) && Pair->Num() == 2)
		{
			Out.Scale = FVector2D(Number((*Pair)[0]), Number((*Pair)[1]));
		}
		if (Main && Main->TryGetArrayField(TEXT("offset"), Pair) && Pair->Num() == 2)
		{
			Out.Offset = FVector2D(Number((*Pair)[0]), Number((*Pair)[1]));
		}
		return true;
	}

	FVector Triple(const FObject& Of, const TCHAR* Name, const FVector& Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Of || !Of->TryGetArrayField(Name, Items) || Items->Num() < 3)
		{
			return Default;
		}
		return FVector(Number((*Items)[0]), Number((*Items)[1]), Number((*Items)[2]));
	}
}

bool FKspParticleLibrary::Load(const FString& File, FString& OutError)
{
	Defs.Reset();
	ByKey.Reset();
	Directory = FPaths::GetPath(File);
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *File))
	{
		OutError = TEXT("cannot be read");
		return false;
	}
	FObject Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || Text(Root, TEXT("schema")) != TEXT("ksp-ue5-fx/1"))
	{
		OutError = TEXT("not a ksp-ue5-fx/1 file");
		return false;
	}
	const FObject Prefabs = Child(Root, TEXT("prefabs"));
	if (!Prefabs)
	{
		OutError = TEXT("no prefabs");
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Prefab : Prefabs->Values)
	{
		const FString PrefabName(Prefab.Key);
		const TArray<TSharedPtr<FJsonValue>>* Objects = nullptr;
		if (!Prefab.Value->AsObject()->TryGetArrayField(TEXT("objects"), Objects))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Objects)
		{
			const FObject Object = Value->AsObject();
			const FObject System = Child(Object, TEXT("particleSystem"));
			const FObject Light = Child(Object, TEXT("light"));
			if (!System && !Light)
			{
				continue;
			}
			TUniquePtr<FKspParticleDef> D = MakeUnique<FKspParticleDef>();
			D->Prefab = PrefabName;
			D->Path = Text(Object, TEXT("path"));
			D->Scale = Triple(Object, TEXT("scale"), FVector::OneVector);
			if (const FObject Data = Child(System, TEXT("data")))
			{
				ReadSystem(Data, *D);
			}
			if (const FObject Renderer = Child(Object, TEXT("renderer")))
			{
				const FObject Data = Child(Renderer, TEXT("data"));
				D->RenderMode = int32(Number(Data, TEXT("m_RenderMode")));
				D->SortMode = int32(Number(Data, TEXT("m_SortMode")));
				D->MaxParticleSize = Number(Data, TEXT("m_MaxParticleSize"));
				if (D->RenderMode != 0)
				{
					D->Ignored.Add(FString::Printf(TEXT("render mode %d (drawn as billboards)"), D->RenderMode));
				}
				const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
				FString Material;
				if (Renderer->TryGetArrayField(TEXT("materials"), Materials) && !Materials->IsEmpty() && (*Materials)[0]->TryGetString(Material))
				{
					if (!ReadMaterial(FPaths::Combine(Directory, Material), D->Material))
					{
						D->Ignored.Add(TEXT("unreadable material ") + Material);
					}
				}
			}
			if (const FObject Data = Child(Light, TEXT("data")))
			{
				D->bLight = true;
				D->LightColor = Colour(Child(Data, TEXT("m_Color")));
				D->LightRange = Number(Data, TEXT("m_Range"));
				D->LightIntensity = Number(Data, TEXT("m_Intensity"));
			}
			const TArray<TSharedPtr<FJsonValue>>* Scripts = nullptr;
			if (Object->TryGetArrayField(TEXT("scripts"), Scripts))
			{
				for (const TSharedPtr<FJsonValue>& Script : *Scripts)
				{
					const FString Class = Text(Script->AsObject(), TEXT("class"));
					const FObject S = Child(Script->AsObject(), TEXT("data"));
					if (Class == TEXT("FXPrefab"))
					{
						D->bFxPrefab = true;
					}
					else if (Class == TEXT("SmokeTrailControl") || Class == TEXT("FXFadeByPressure"))
					{
						D->bSmokeTrail = Class == TEXT("SmokeTrailControl");
						D->bFadeByPressure = !D->bSmokeTrail;
						D->MaxAlpha = Number(S, TEXT("maxAlpha"), 0.9f);
						D->FadeStartDensity = Number(S, TEXT("fadeStartDns"));
						D->FadeEndDensity = Number(S, TEXT("fadeEndDns"));
						D->bFadeToColor = Number(S, TEXT("fadeToColor")) != 0.0f;
						D->FadedColor = Colour(Child(S, TEXT("fadedColor")), D->FadedColor);
					}
					else
					{
						D->Ignored.Add(TEXT("script ") + Class);
					}
				}
			}
			ByKey.Add(PrefabName + TEXT("|") + D->Path, D.Get());
			Defs.Add(MoveTemp(D));
		}
	}
	return true;
}

const FKspParticleDef* FKspParticleLibrary::Find(const FString& Prefab, const FString& Path) const
{
	const FKspParticleDef* const* Found = ByKey.Find(Prefab + TEXT("|") + Path);
	return Found ? *Found : nullptr;
}

const FKspParticleDef* FKspParticleLibrary::FindFirstSystem(const FString& Prefab) const
{
	for (const TUniquePtr<FKspParticleDef>& D : Defs)
	{
		if (D->bSystem && D->Prefab == Prefab)
		{
			return D.Get();
		}
	}
	return nullptr;
}

// ---- the simulation --------------------------------------------------------

void FKspShurikenSystem::Init(const FKspParticleDef* InDef, uint32 Seed)
{
	Def = InDef;
	Random.Initialize(int32(Seed));
}

void FKspShurikenSystem::Restart()
{
	Time = 0.0f;
	Accumulator = 0.0f;
}

FVector FKspShurikenSystem::PositionOf(const FKspShurikenParticle& P, const FKspShurikenStep& In) const
{
	return Def->bWorldSpace ? P.Position : In.Location + In.Rotation.RotateVector(FKspAxis::PositionToUe(P.Position * In.Scale));
}

FVector2D FKspShurikenSystem::SizeOf(const FKspShurikenParticle& P, const FVector& Scale) const
{
	const float T = FMath::Clamp(P.Age / P.Life, 0.0f, 1.0f);
	const float Over = Def->bSize ? Def->Size.Evaluate(T, P.SizeRandom) : 1.0f;
	const double Width = P.Size * Over * Scale.X;
	return FVector2D(Width, Def->bSize3D ? P.SizeY * Over * Scale.Y : Width);
}

FLinearColor FKspShurikenSystem::ColorOf(const FKspShurikenParticle& P) const
{
	const float T = FMath::Clamp(P.Age / P.Life, 0.0f, 1.0f);
	return Def->bColor ? P.Color * Def->Color.Evaluate(T, P.ColorRandom) : P.Color;
}

int32 FKspShurikenSystem::FrameOf(const FKspShurikenParticle& P) const
{
	const int32 Tiles = Def->TilesX * Def->TilesY;
	if (!Def->bUv || Tiles <= 1)
	{
		return 0;
	}
	const float T = FMath::Clamp(P.Age / P.Life, 0.0f, 1.0f);
	const float Frame = Def->StartFrame.Evaluate(T, P.FrameRandom) + Def->FrameOverTime.Evaluate(T, P.FrameRandom);
	return FMath::Clamp(int32(FMath::Frac(FMath::Min(Frame, 0.99999f)) * Tiles), 0, Tiles - 1);
}

void FKspShurikenSystem::Move(FKspShurikenParticle& P, const FKspShurikenStep& In, float Dt) const
{
	const FKspParticleDef& D = *Def;
	const float T = FMath::Clamp(P.Age / P.Life, 0.0f, 1.0f);
	const FVector Scale = In.Scale;
	// a vector of the system's frame (Unity axes, its own units) in the simulation's frame
	auto ToSimulation = [&D, &In, &Scale](const FVector& Local)
	{
		return D.bWorldSpace ? In.Rotation.RotateVector(FKspAxis::PositionToUe(Local * Scale)) : Local;
	};
	if (D.bForce)
	{
		const FVector Force(D.ForceX.Evaluate(T, P.ForceRandomX), D.ForceY.Evaluate(T, P.ForceRandomY), D.ForceZ.Evaluate(T, P.ForceRandomZ));
		P.Velocity += ToSimulation(Force) * Dt;
	}
	const float Gravity = D.Gravity.Evaluate(T, 0.0f);
	if (Gravity != 0.0f)
	{
		const FVector World = In.Up * (-double(In.GravityMs2) * Gravity * FKspAxis::CmPerMetre);
		P.Velocity += (D.bWorldSpace ? World : FKspAxis::PositionToUnity(In.Rotation.UnrotateVector(World)) / Scale.ComponentMax(FVector(1e-4))) * Dt;
	}
	if (D.bClamp)
	{
		const double Units = D.bWorldSpace ? FKspAxis::CmPerMetre * FMath::Max(1e-4, FMath::Abs(Scale.X)) : 1.0;
		const double Speed = P.Velocity.Size() / Units;
		const float Limit = D.Limit.Evaluate(T, 0.0f);
		if (Speed > Limit)
		{
			// the module's dampen is taken as the share removed per 1/30 s
			const float Share = 1.0f - FMath::Pow(1.0f - FMath::Clamp(D.Dampen, 0.0f, 1.0f), Dt * 30.0f);
			P.Velocity *= FMath::Lerp(Speed, double(Limit), double(Share)) / Speed;
		}
	}
	FVector Animated = FVector::ZeroVector;
	if (In.bVelocity)
	{
		Animated = ToSimulation(In.VelocityOverride);
	}
	else if (D.bVelocity)
	{
		Animated = ToSimulation(FVector(D.VelocityX.Evaluate(T, P.VelocityRandom), D.VelocityY.Evaluate(T, P.VelocityRandom),
			D.VelocityZ.Evaluate(T, P.VelocityRandom)));
	}
	P.Position += (P.Velocity + Animated) * Dt;
	float Spin = D.bRotation ? D.Rotation.Evaluate(T, P.RotationRandom) : 0.0f;
	if (D.bRotationBySpeed)
	{
		Spin += D.RotationBySpeed.Evaluate(0.0f, P.RotationRandom);
	}
	P.Rotation += Spin * P.Direction * Dt;
}

void FKspShurikenSystem::Emit(const FKspShurikenStep& In, float AgeInFrame, float Fraction, float SystemTime)
{
	const FKspParticleDef& D = *Def;
	if (Particles.Num() >= D.MaxParticles)
	{
		return;
	}
	++Born;
	const float At = D.Duration > 0.0f ? FMath::Clamp(FMath::Fmod(SystemTime, D.Duration) / D.Duration, 0.0f, 1.0f) : 0.0f;
	FKspShurikenParticle P;
	P.Life = In.bLifetime || In.bSizes ? FMath::Lerp(In.LifetimeMin, In.LifetimeMax, Random.FRand()) : D.StartLifetime.Evaluate(At, Random.FRand());
	P.Size = In.bSizes ? FMath::Lerp(In.SizeMin, In.SizeMax, Random.FRand()) : D.StartSize.Evaluate(At, Random.FRand());
	P.SizeY = D.bSize3D ? D.StartSizeY.Evaluate(At, Random.FRand()) : P.Size;
	P.Direction = Random.FRand() < D.FlipRotation ? -1.0f : 1.0f;
	P.Rotation = D.StartRotation.Evaluate(At, Random.FRand()) * P.Direction;
	P.Color = D.StartColor.Evaluate(At, Random.FRand());
	if (In.StartAlpha >= 0.0f)
	{
		P.Color = FLinearColor(D.StartColor.ColorMax.R, D.StartColor.ColorMax.G, D.StartColor.ColorMax.B, In.StartAlpha);
	}
	P.SizeRandom = Random.FRand();
	P.RotationRandom = Random.FRand();
	P.ColorRandom = Random.FRand();
	P.VelocityRandom = Random.FRand();
	P.ForceRandomX = Random.FRand();
	P.ForceRandomY = Random.FRand();
	P.ForceRandomZ = Random.FRand();
	P.FrameRandom = Random.FRand();
	const float Speed = D.StartSpeed.Evaluate(At, Random.FRand());

	// the shape, in its own frame: +z is its axis
	FVector Point = FVector::ZeroVector, Heading(0, 0, 1);
	const float Inner = 1.0f - FMath::Clamp(D.RadiusThickness, 0.0f, 1.0f);
	if (D.Shape == 0)
	{
		Heading = FVector(Random.VRand());
		const float R = FMath::Pow(FMath::Lerp(Inner * Inner * Inner, 1.0f, Random.FRand()), 1.0f / 3.0f);
		Point = Heading * (D.Radius * R);
	}
	else if (D.Shape == 4 || D.Shape == 8)
	{
		const float Phi = Random.FRand() * FMath::DegreesToRadians(D.Arc);
		const float Rho = FMath::Sqrt(FMath::Lerp(Inner * Inner, 1.0f, Random.FRand()));
		const float Theta = D.Angle * Rho;
		Heading = FVector(FMath::Cos(Phi) * FMath::Sin(Theta), FMath::Sin(Phi) * FMath::Sin(Theta), FMath::Cos(Theta));
		Point = FVector(FMath::Cos(Phi), FMath::Sin(Phi), 0.0) * (D.Radius * Rho);
		if (D.Shape == 8)
		{
			Point += Heading * (Random.FRand() * D.Length / FMath::Max(1e-3f, FMath::Cos(Theta)));
		}
	}
	else if (D.Shape == 2)
	{
		// hemisphere (+z), as the sphere (WP-UE-72, the fireworks' palms)
		Heading = FVector(Random.VRand());
		Heading.Z = FMath::Abs(Heading.Z);
		const float R = FMath::Pow(FMath::Lerp(Inner * Inner * Inner, 1.0f, Random.FRand()), 1.0f / 3.0f);
		Point = Heading * (D.Radius * R);
	}
	else if (D.Shape == 10)
	{
		// circle in the xy plane, outwards (the ring burst)
		const float Phi = Random.FRand() * FMath::DegreesToRadians(D.Arc);
		const float Rho = FMath::Sqrt(FMath::Lerp(Inner * Inner, 1.0f, Random.FRand()));
		Heading = FVector(FMath::Cos(Phi), FMath::Sin(Phi), 0.0);
		Point = Heading * (D.Radius * Rho);
	}
	if (D.Shape >= 0)
	{
		Point = D.ShapePosition + D.ShapeRotation.RotateVector(Point * D.ShapeScale);
		Heading = D.ShapeRotation.RotateVector(Heading);
	}
	const FVector Velocity = Heading * Speed;

	if (D.bWorldSpace)
	{
		const FVector Origin = FMath::Lerp(In.PreviousLocation, In.Location, double(Fraction));
		P.Position = Origin + In.Rotation.RotateVector(FKspAxis::PositionToUe(Point * In.Scale));
		P.Velocity = In.Rotation.RotateVector(FKspAxis::PositionToUe(Velocity * In.Scale));
		if (D.bInherit)
		{
			P.Velocity += In.Velocity * D.Inherit.Evaluate(At, 0.0f);
		}
	}
	else
	{
		P.Position = Point;
		P.Velocity = Velocity;
	}
	if (!(P.Life > 0.0f) || AgeInFrame >= P.Life)
	{
		return;
	}
	P.Age = AgeInFrame;
	Move(P, In, AgeInFrame);
	Particles.Add(P);
}

void FKspShurikenSystem::EmitAt(const FKspShurikenStep& In, const FVector& Where, int32 Count)
{
	if (!Def)
	{
		return;
	}
	FKspShurikenStep At = In;
	At.Location = At.PreviousLocation = Where;
	for (int32 I = 0; I < Count; ++I)
	{
		Emit(At, 0.0f, 1.0f, 0.0f);
	}
}

void FKspShurikenSystem::Push(const FVector& UnityVelocity, float Threshold)
{
	if (!Def)
	{
		return;
	}
	const float Start = Def->StartLifetime.Scalar;
	const FVector Add = Def->bWorldSpace ? FKspAxis::PositionToUe(UnityVelocity) : UnityVelocity;
	for (FKspShurikenParticle& P : Particles)
	{
		if (Start > 0.0f)
		{
			P.Velocity += Add * FMath::Pow(FMath::Max(0.0f, P.Life - P.Age) / Start, Threshold);
		}
	}
}

void FKspShurikenSystem::Step(const FKspShurikenStep& In)
{
	if (!Def || In.Dt <= 0.0f)
	{
		return;
	}
	const FKspParticleDef& D = *Def;
	const float Dt = In.Dt * D.SimulationSpeed;
	for (int32 I = Particles.Num() - 1; I >= 0; --I)
	{
		FKspShurikenParticle& P = Particles[I];
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			Particles.RemoveAtSwap(I, EAllowShrinking::No);
			continue;
		}
		Move(P, In, Dt);
	}
	bWasEmitting = In.bEmit;
	if (!In.bEmit)
	{
		return;
	}
	const float Start = Time;
	Time += Dt;
	const float Active = D.bLooping ? Dt : FMath::Clamp(D.Duration - Start, 0.0f, Dt);
	if (Active <= 0.0f)
	{
		return;
	}
	EmittingSeconds += Active;

	const float Rate = In.bRate ? In.Rate : D.Rate.Evaluate(0.0f, 0.0f);
	if (Rate > 0.0f)
	{
		Accumulator += Rate * Active;
		const int32 Count = FMath::FloorToInt(Accumulator);
		Accumulator -= float(Count);
		for (int32 I = 0; I < Count; ++I)
		{
			// spread over the frame: the newest at the emitter, the oldest where it was a frame ago
			const float Fraction = (float(I) + 1.0f) / float(Count);
			Emit(In, (1.0f - Fraction) * Dt, Fraction, Start + Fraction * Active);
		}
	}

	auto Burst = [this, &D, &In, Start, Dt, Active](float At, float Min, float Max, int32 Cycles, float Interval, float Probability)
	{
		const float End = Start + Active;
		const float Period = D.bLooping && D.Duration > 0.0f ? D.Duration : 0.0f;
		for (int32 Loop = Period > 0.0f ? FMath::FloorToInt(Start / Period) : 0; Period <= 0.0f ? Loop == 0 : Loop * Period < End; ++Loop)
		{
			for (int32 Cycle = 0; Cycles <= 0 || Cycle < Cycles; ++Cycle)
			{
				const float When = Loop * Period + At + Cycle * Interval;
				if (When >= End || (Period > 0.0f && At + Cycle * Interval >= Period) || (Interval <= 0.0f && Cycle > 0))
				{
					break;
				}
				if (When < Start || Random.FRand() > Probability)
				{
					continue;
				}
				const int32 Count = FMath::RoundToInt(FMath::Lerp(Min, Max, Random.FRand()));
				const float Fraction = Dt > 0.0f ? (When - Start) / Dt : 1.0f;
				for (int32 I = 0; I < Count; ++I)
				{
					Emit(In, (1.0f - Fraction) * Dt, Fraction, When);
				}
			}
		}
	};
	if (In.bBurstCounts)
	{
		Burst(0.0f, In.BurstMin, In.BurstMax, 1, 0.01f, 1.0f);
	}
	else
	{
		for (const FKspPsBurst& B : D.Bursts)
		{
			const bool bTwo = B.Count.Mode == 3;
			Burst(B.Time, bTwo ? B.Count.MinScalar : B.Count.Scalar, B.Count.Scalar, B.Cycles, B.Interval, B.Probability);
		}
	}
}
