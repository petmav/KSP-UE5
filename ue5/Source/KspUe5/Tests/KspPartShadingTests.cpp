// WP-UE-10d: the part masters against the formulas of KSP's part shaders. A sphere with known textures and parameters is drawn under one
// sun and every pixel is compared with the value the formulas give for the point of the sphere the pixel looks at, worked out here from
// the ray and the sphere (nothing of the material is reused). Values are compared as the game would show them: 0 to 255 in gamma space.
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "KspPartModel.h"
#include "KspSceneLight.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspTestMaterials.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr double SunLux = 10.0;                  // UKspSkyView's sun
	constexpr double SunUnit = SunLux / UE_DOUBLE_PI;   // radiance of the game's colour value 1
	constexpr double AmbientRadiance = 0.1;          // MPC_Ksp's Ambient
	/** The light of a run: the shell's plain one (white sun of 10 lux, linear) or the game's (UKspSceneLight::Apply, WP-UE-11f). */
	struct FShadeLight
	{
		const TCHAR* Name;
		bool bGame;
		double Ambient, Sun, Keep;   // display values; Keep: the part of the sun that a shadow leaves
		/** A drawn value (scene colour) as the game's display value, 0 to 255. */
		double Shown(double Linear) const
		{
			if (!bGame)
			{
				return 255.0 * FMath::Pow(FMath::Clamp(Linear / SunUnit, 0.0, 1.0), 1.0 / 2.2);
			}
			const double C = FMath::Clamp(Linear, 0.0, 1.0);
			return 255.0 * (C <= 0.0031308 ? C * 12.92 : 1.055 * FMath::Pow(C, 1.0 / 2.4) - 0.055);
		}
	};
	const FShadeLight Lights[] = { { TEXT("plain light"), false, FMath::Pow(AmbientRadiance / SunUnit, 1.0 / 2.2), 1.0, 0.0 },
		{ TEXT("game light"), true, 0.25, 0.9, 0.25 } };
	constexpr double Radius = 50.0;                  // of the drawn ball
	constexpr double Distance = 160.0, Fov = 45.0;

	struct FShadeCase
	{
		const TCHAR* Name;
		const TCHAR* Master = TEXT("M_KspOpaque");
		/** The way to the sun in the camera's frame: x away from the camera, y right, z up. */
		FVector Sun = FVector(-0.7, -0.5, 0.5);
		FColor Main = FColor(200, 150, 100, 200);   // the texture's bytes, gamma values as the game samples them
		FLinearColor Color = FLinearColor(0.9f, 0.9f, 0.9f, 1.0f);
		FLinearColor SpecColor = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);
		double Shininess = 0.4;
		FLinearColor Temperature = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		FLinearColor Rim = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		float RimFalloff = 0.0f;                    // of a highlight; 0: the material's 0.1
		FLinearColor Emissive = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		FColor EmissiveTexel = FColor(0, 0, 0, 255);
		bool bCheckSpecular = false;
	};

	struct FRegion
	{
		int32 Count = 0, Over = 0;
		double Sum = 0.0, Max = 0.0;
		TArray<double> All;
		double Signed = 0.0;
		FString Worst;
		void Add(double E, double S, const FString& Where)
		{
			Signed += S;
			if (E > Max)
			{
				Worst = Where;
			}
			++Count;
			Sum += E;
			Max = FMath::Max(Max, E);
			All.Add(E);
		}
		double Mean() const { return Count ? Sum / Count : 0.0; }
		double P99()
		{
			All.Sort();
			return All.IsEmpty() ? 0.0 : All[FMath::Min(All.Num() - 1, int32(All.Num() * 0.99))];
		}
	};

	UTexture2D* Texel(const FColor& Value, bool bSrgb)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8);
		Texture->SRGB = bSrgb;
		Texture->Filter = TF_Nearest;
		FColor* Pixels = static_cast<FColor*>(Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
		for (int32 I = 0; I < 16; ++I)
		{
			Pixels[I] = Value;
		}
		Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}

	/** KSP's part shaders (forward base pass, one sun) in gamma space, at a point with normal N seen along V. */
	FVector Game(const FShadeCase& Case, const FShadeLight& Light, const FVector& N, const FVector& V, const FVector& L, double& OutSpec, double Shadow = 1.0)
	{
		const FVector4 C(Case.Main.R / 255.0 * Case.Color.R, Case.Main.G / 255.0 * Case.Color.G, Case.Main.B / 255.0 * Case.Color.B, Case.Main.A / 255.0 * Case.Color.A);
		const double NdotL = FVector::DotProduct(N, L), NdotV = FMath::Clamp(FVector::DotProduct(N, V), 0.0, 1.0);
		const bool bMasked = FString(Case.Master) == TEXT("M_KspMasked");
		const double Gloss = C.W;
		const double Highlight = bMasked ? 0.0 : FMath::Pow(FMath::Max(FVector::DotProduct(N, (V + L).GetSafeNormal()), 0.0), Case.Shininess * 128.0) * Gloss;
		const double Falloff = Case.RimFalloff > 0.0f ? Case.RimFalloff : 0.1;
		const double Rim = FMath::Pow(FMath::Max(1.0 - NdotV, 0.0), Falloff) * Case.Rim.A;
		const double Ambient = Light.Ambient, FromSun = Light.Sun * Shadow;
		const double Cover = bMasked ? C.W : 1.0;   // the emission is scaled by the final opacity
		FVector Out;
		OutSpec = 0.0;
		for (int32 K = 0; K < 3; ++K)
		{
			const double Diffuse = C[K];
			const double Emission = (Rim * Case.Rim.Component(K) + Case.Temperature.Component(K) * Case.Temperature.A
				+ (K == 0 ? Case.EmissiveTexel.R : K == 1 ? Case.EmissiveTexel.G : Case.EmissiveTexel.B) / 255.0 * Case.Emissive.Component(K) * Case.Emissive.A) * Cover;
			// the game lets a highlight through only where the sun is not shadowed: a surface turned away is in its own shadow
			const double Spec = NdotL > 0.0 ? Highlight * Case.SpecColor.Component(K) : 0.0;
			OutSpec = FMath::Max(OutSpec, Spec);
			Out[K] = FMath::Min(Diffuse * Ambient + FromSun * (Diffuse * FMath::Max(NdotL, 0.0) + Spec) + Emission, 1.0);
		}
		return Out;
	}

	struct FShadeWorld
	{
		FKspTestWorld Test;
		AStaticMeshActor* Ball = nullptr;
		ADirectionalLight* Sun = nullptr;
		TUniquePtr<FKspShot> Shot;
		UMaterialParameterCollection* Collection = nullptr;

		FShadeWorld()
		{
			Ball = Test.World->SpawnActor<AStaticMeshActor>();
			Ball->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			// the reference below is that of a true sphere: the finest sphere the engine ships (the basic shape's outline is
			// coarse enough to move N.V by several hundredths near the silhouette)
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/EditorMeshes/EditorSphere.EditorSphere"));
			Ball->GetStaticMeshComponent()->SetStaticMesh(Mesh);
			Ball->SetActorScale3D(FVector(Radius / Mesh->GetBounds().BoxExtent.X));
			Sun = Test.World->SpawnActor<ADirectionalLight>();
			Sun->SetMobility(EComponentMobility::Movable);
			Sun->GetLightComponent()->SetIntensity(float(SunLux));
			CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent())->SetDynamicShadowDistanceMovableLight(600.0f);
			Sun->GetLightComponent()->SetCastShadows(false);
			Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
			Shot = MakeUnique<FKspShot>(Test.World);
		}

		void SetSun(const FVector& ToSun, const FShadeLight& Light)
		{
			const FVector L = ToSun.GetSafeNormal();
			Sun->SetActorRotation((-L).Rotation());
			UMaterialParameterCollectionInstance* Values = Test.World->GetParameterCollectionInstance(Collection);
			float White = float(SunUnit);
			const float A = float(Light.Ambient), I = float(Light.Sun);
			if (Light.bGame)
			{
				FKspSceneLight Scene;
				Scene.Ambient = FVector3f(A, A, A);
				Scene.SunColour = FVector3f(1.0f, 1.0f, 1.0f);
				Scene.SunIntensity = I;
				Scene.ShadowStrength = float(1.0 - Light.Keep);
				White = UKspSceneLight::SetSun(*CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent()), Scene);
			}
			else
			{
				Sun->GetLightComponent()->SetIntensity(float(SunLux));
			}
			Values->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(A, A, A, Light.bGame ? 1.0f : 0.0f));
			Values->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(I, I, I, float(Light.Keep)));
			Values->SetVectorParameterValue(TEXT("Sun"), FLinearColor(float(L.X), float(L.Y), float(L.Z), White));
		}

		UMaterialInstanceDynamic* Material(const FShadeCase& Case)
		{
			UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Case.Master, Case.Master));
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Master, Test.World);
			M->SetTextureParameterValue(TEXT("MainTex"), Texel(Case.Main, true));
			M->SetTextureParameterValue(TEXT("Emissive"), Texel(Case.EmissiveTexel, true));
			M->SetVectorParameterValue(TEXT("Color"), Case.Color);
			M->SetVectorParameterValue(TEXT("SpecColor"), Case.SpecColor);
			M->SetVectorParameterValue(TEXT("EmissiveColor"), Case.Emissive);
			M->SetScalarParameterValue(TEXT("Shininess"), float(Case.Shininess));
			M->SetScalarParameterValue(TEXT("Cutoff"), 0.3f);
			return M;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartsShaderFormulaTest, "KspUe5.Parts.ShaderFormula",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartsShaderFormulaTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FShadeWorld World;
	TArray<FShadeCase> Cases;
	{
		FShadeCase& Lit = Cases.AddDefaulted_GetRef();
		Lit.Name = TEXT("lit");
		Lit.bCheckSpecular = true;
		FShadeCase& Grazing = Cases.AddDefaulted_GetRef();
		Grazing.Name = TEXT("grazing");
		Grazing.Sun = FVector(0.5, -0.8, 0.3);
		FShadeCase& Sharp = Cases.AddDefaulted_GetRef();
		Sharp.Name = TEXT("specular 0.078");
		Sharp.Shininess = 0.078;
		Sharp.SpecColor = FLinearColor(0.8f, 0.6f, 0.4f, 1.0f);
		Sharp.bCheckSpecular = true;
		FShadeCase& Matt = Cases.AddDefaulted_GetRef();
		Matt.Name = TEXT("no highlight");
		Matt.SpecColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		FShadeCase& Heat = Cases.AddDefaulted_GetRef();
		Heat.Name = TEXT("heat glow");
		Heat.Temperature = FLinearColor(1.0f, 0.4f, 0.0f, 0.4f);
		FShadeCase& Rim = Cases.AddDefaulted_GetRef();
		Rim.Name = TEXT("highlight rim");
		Rim.Rim = FLinearColor(0.9f, 0.6f, 0.0f, 0.8f);
		Rim.RimFalloff = 2.0f;
		FShadeCase& Glow = Cases.AddDefaulted_GetRef();
		Glow.Name = TEXT("emissive");
		Glow.Emissive = FLinearColor(0.9f, 0.9f, 0.5f, 1.0f);
		Glow.EmissiveTexel = FColor(120, 200, 200, 255);
		FShadeCase& Cutoff = Cases.AddDefaulted_GetRef();
		Cutoff.Name = TEXT("cutoff");
		Cutoff.Master = TEXT("M_KspMasked");
		Cutoff.SpecColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		Cutoff.Temperature = FLinearColor(1.0f, 0.4f, 0.0f, 0.4f);
	}

	const FString PictureDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue10d"));
	for (const FShadeLight& Light : Lights)
	for (const FShadeCase& Case : Cases)
	{
		auto Shown = [&Light](double Linear) { return Light.Shown(Linear); };
		World.SetSun(Case.Sun, Light);
		UStaticMeshComponent* Ball = World.Ball->GetStaticMeshComponent();
		Ball->SetMaterial(0, World.Material(Case));
		// the shell's own writer of the custom primitive data
		FKspPartInstance Instance;
		Instance.Nodes.Add(Ball);
		Instance.TemperatureColor = FLinearColor(-1.0f, 0.0f, 0.0f, 0.0f);   // so that zeros are written too
		KspPartModel::SetColours(Instance, Case.Temperature, Case.Rim, Case.RimFalloff);
		const TArray<FLinearColor> Pixels = World.Shot->Take(World.Test.World, FVector(-Distance, 0.0, 0.0), FRotator::ZeroRotator, Fov);
		const FString Errors = CompileErrors(Ball->GetMaterial(0));
		TestTrue(FString::Printf(TEXT("%s: the material compiles %s"), Case.Name, *Errors), Errors.IsEmpty());
		World.Shot->SavePng(FPaths::Combine(PictureDir, FString(Case.Name).Replace(TEXT(" "), TEXT("_")) + (Light.bGame ? TEXT("_game.png") : TEXT(".png"))));

		const FVector L = Case.Sun.GetSafeNormal(), Eye(-Distance, 0.0, 0.0);
		const double TanV = FMath::Tan(FMath::DegreesToRadians(Fov) * 0.5), TanH = TanV * FKspShot::Width / FKspShot::Height;
		FRegion Lit, Grazing, Unlit, Centre, Edge;
		for (int32 Y = 0; Y < FKspShot::Height; ++Y)
		{
			for (int32 X = 0; X < FKspShot::Width; ++X)
			{
				const double Sx = (X + 0.5) / FKspShot::Width * 2.0 - 1.0, Sy = 1.0 - (Y + 0.5) / FKspShot::Height * 2.0;
				const FVector Ray = FVector(1.0, Sx * TanH, Sy * TanV).GetSafeNormal();
				const double B = FVector::DotProduct(Eye, Ray), Disc = B * B - (Eye.SizeSquared() - Radius * Radius);
				if (Disc <= 0.0)
				{
					continue;
				}
				const FVector N = (Eye + Ray * (-B - FMath::Sqrt(Disc))) / Radius, V = -Ray;
				if (FVector::DotProduct(N, V) < 0.2)
				{
					continue;   // at the silhouette the mesh is not the sphere
				}
				double Spec = 0.0;
				const FVector Want = Game(Case, Light, N, V, L, Spec);
				const FLinearColor& Got = Pixels[Y * FKspShot::Width + X];
				const double Error = FMath::Max3(FMath::Abs(Shown(Got.R) - 255.0 * Want.X), FMath::Abs(Shown(Got.G) - 255.0 * Want.Y),
					FMath::Abs(Shown(Got.B) - 255.0 * Want.Z));
				const double NdotL = FVector::DotProduct(N, L);
				const double Signed = (Shown(Got.R) - 255.0 * Want.X + Shown(Got.G) - 255.0 * Want.Y + Shown(Got.B) - 255.0 * Want.Z) / 3.0;
				const FString Where = FString::Printf(TEXT("N.L %.3f N.V %.3f drawn %.1f %.1f %.1f want %.1f %.1f %.1f"), NdotL, FVector::DotProduct(N, V),
					Shown(Got.R), Shown(Got.G), Shown(Got.B), 255.0 * Want.X, 255.0 * Want.Y, 255.0 * Want.Z);
				if (NdotL > 0.2)
				{
					Lit.Add(Error, Signed, Where);
				}
				else if (NdotL > 0.03)
				{
					Grazing.Add(Error, Signed, Where);
				}
				else if (NdotL < -0.05)
				{
					Unlit.Add(Error, Signed, Where);
				}
				if (Case.bCheckSpecular && Spec > 0.2)
				{
					Centre.Add(Error, Signed, Where);
				}
				else if (Case.bCheckSpecular && Spec > 0.02)
				{
					Edge.Add(Error, Signed, Where);
				}
			}
		}
		// {region, mean and 99th percentile allowed, in display units of 255}
		auto Check = [this, &Case, &Light](const TCHAR* Name, FRegion& Region, double MeanLimit, double P99Limit)
		{
			if (Region.Count == 0)
			{
				return;
			}
			const double P99 = Region.P99();
			AddInfo(FString::Printf(TEXT("%s, %s, %s: %d pixels, mean %.2f, p99 %.2f, max %.2f (of 255), signed %.2f; worst: %s"), Light.Name, Case.Name, Name, Region.Count, Region.Mean(), P99, Region.Max,
				Region.Signed / Region.Count, *Region.Worst));
			TestTrue(FString::Printf(TEXT("%s, %s, %s: mean %.2f <= %.1f"), Light.Name, Case.Name, Name, Region.Mean(), MeanLimit), Region.Mean() <= MeanLimit);
			TestTrue(FString::Printf(TEXT("%s, %s, %s: p99 %.2f <= %.1f"), Light.Name, Case.Name, Name, P99, P99Limit), P99 <= P99Limit);
		};
		// Set from measurement on the development machine (worst case of all nine: mean 1.6, 99th percentile 4.2), with room for another
		// renderer's dither and precision.  The rim on the unlit side is apart: there it is the whole of the picture's change,
		// and it rises by about 5 of 255 per degree of normal at the edge of the measured region, so the flat normal map's
		// 128/255 and the interpolated mesh normals show (measured mean 2.5, 99th percentile 4.3).
		const bool bRim = Case.Rim.A > 0.0f;
		Check(TEXT("lit"), Lit, 2.0, 5.0);
		Check(TEXT("grazing"), Grazing, 2.5, 4.0);
		Check(TEXT("unlit"), Unlit, bRim ? 3.5 : 1.0, bRim ? 6.0 : 1.0);
		Check(TEXT("highlight centre"), Centre, 2.5, 5.5);
		Check(TEXT("highlight edge"), Edge, 2.5, 5.5);
		TestTrue(FString::Printf(TEXT("%s: the sphere is drawn"), Case.Name), Lit.Count > 10000);
		if (Case.bCheckSpecular)
		{
			TestTrue(FString::Printf(TEXT("%s: there is a highlight to look at"), Case.Name), Centre.Count > 100 && Edge.Count > 100);
		}
	}

	// the sun's shadows still fall on the parts: a small ball between the sun and the big one
	AStaticMeshActor* Blocker = World.Test.World->SpawnActor<AStaticMeshActor>();
	for (const FShadeLight& Light : Lights)
	{
		const FShadeCase& Case = Cases[0];
		const FVector L = Case.Sun.GetSafeNormal();
		World.SetSun(Case.Sun, Light);
		World.Ball->GetStaticMeshComponent()->SetMaterial(0, World.Material(Case));
		World.Sun->GetLightComponent()->SetCastShadows(true);
		// the last case above left its colours on the ball
		FKspPartInstance Instance;
		Instance.Nodes.Add(World.Ball->GetStaticMeshComponent());
		Instance.TemperatureColor = FLinearColor(-1.0f, 0.0f, 0.0f, 0.0f);
		KspPartModel::SetColours(Instance, Case.Temperature, Case.Rim, Case.RimFalloff);
		Blocker->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Blocker->GetStaticMeshComponent()->SetStaticMesh(World.Ball->GetStaticMeshComponent()->GetStaticMesh());
		Blocker->SetActorScale3D(World.Ball->GetActorScale3D() * 0.3);
		Blocker->SetActorLocation(L * (Radius + 45.0));
		const TArray<FLinearColor> Pixels = World.Shot->Take(World.Test.World, FVector(-Distance, 0.0, 0.0), FRotator::ZeroRotator, Fov);
		// the point of the big ball straight below the blocker, projected into the picture
		World.Shot->SavePng(FPaths::Combine(PictureDir, Light.bGame ? TEXT("shadow_game.png") : TEXT("shadow.png")));
		const FVector P = L * Radius, D = P - FVector(-Distance, 0.0, 0.0);
		const double TanV = FMath::Tan(FMath::DegreesToRadians(Fov) * 0.5), TanH = TanV * FKspShot::Width / FKspShot::Height;
		const int32 X = int32((D.Y / D.X / TanH + 1.0) * 0.5 * FKspShot::Width), Y = int32((1.0 - D.Z / D.X / TanV) * 0.5 * FKspShot::Height);
		const FLinearColor& Got = Pixels[Y * FKspShot::Width + X];
		// the ambient light, and what a shadow leaves of the sun
		double Spec = 0.0;
		const double Want = 255.0 * Game(Case, Light, L, -D.GetSafeNormal(), L, Spec, Light.Keep).X;
		AddInfo(FString::Printf(TEXT("%s, shadowed pixel: red %.1f, the game's %.1f (of 255)"), Light.Name, Light.Shown(Got.R), Want));
		TestTrue(FString::Printf(TEXT("%s: a shadowed point shows what the shadow leaves"), Light.Name), FMath::Abs(Light.Shown(Got.R) - Want) <= 3.0);
	}
	return true;
}

#endif
