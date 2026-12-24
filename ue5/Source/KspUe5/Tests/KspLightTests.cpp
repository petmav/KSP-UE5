// The scene's light as in KSP (WP-UE-11e). Surfaces: grey planes of the part master in full shadow, half lit, fully lit and under a
// cast shadow, measured in screen pixels against the game's gamma-space sum albedo * (ambient + light * N.L). Flight: the values that
// reach the shell on the pad, at night, in orbit, on the Mun and in the map, and pictures of each with and without (ksp.Light 0).
// Needs a renderer and ue5/GameAssets/scene_light.json: Scripts\test.ps1 -Filter KspUe5.Light -Render
// Pictures go to Saved/ksp/light/shots and stay on this machine.
// NOT FINISHED (ue5/STATUS.md, "Scene light"): the light is off by default and Surfaces failed in every run before the part masters became
// the game's formulas (WP-UE-10d); the DIAG block there prints what the light material sees. The cast shadow is expected to miss the
// game's value on the part masters: this engine takes a part of the light away in linear light, not on the screen.
#include "EngineUtils.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "HAL/IConsoleManager.h"
#include "KspSceneFlow.h"
#include "KspSceneLight.h"
#include "KspScatterView.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTestMaterials.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspLightTest
{
	/** CelestialBody.atmosphericAmbientColor of Kerbin: harness/golden/serialized/celestial_bodies.serialized.json. */
	const FVector3f KerbinAmbient(0.24313725531101227f, 0.250980406999588f, 0.2549019753932953f);

	FString ExtractionRoot()
	{
		return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
	}

	bool Extracted(FAutomationTestBase& Test)
	{
		if (FPaths::FileExists(FPaths::Combine(ExtractionRoot(), TEXT("scene_light.json"))))
		{
			return true;
		}
		Test.AddInfo(TEXT("skipped: the light was not extracted (ue5/Tools/extract_scene_light.py)"));
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLightSurfacesTest, "KspUe5.Light.Surfaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLightSurfacesTest::RunTest(const FString& Parameters)
{
	using namespace KspLightTest;
	if (!NeedsRenderer(*this) || !Extracted(*this))
	{
		return true;
	}
	FKspTestWorld TestWorld;
	UKspSceneLight* SceneLight = NewObject<UKspSceneLight>();
	SceneLight->AddToRoot();
	SceneLight->Init(TestWorld.World, ExtractionRoot());
	ON_SCOPE_EXIT
	{
		SceneLight->Clear();
		SceneLight->RemoveFromRoot();
	};
	if (!TestTrue(TEXT("the values and the materials are there"), SceneLight->HasValues()))
	{
		return false;
	}
	const FKspLightConfig& Config = SceneLight->Config();
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspOpaque.M_KspOpaque"));
	UMaterialInterface* Gamma = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspGammaLight.M_KspGammaLight"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!TestNotNull(TEXT("the part master"), Master) || !TestNotNull(TEXT("the light material"), Gamma) || !TestNotNull(TEXT("the plane"), Plane))
	{
		return false;
	}
	TestEqual(TEXT("M_KspGammaLight compiles"), CompileErrors(Gamma), FString());

	const float Albedo = 0.5f;   // as on the screen
	UMaterialInstanceDynamic* Grey = UMaterialInstanceDynamic::Create(Master, TestWorld.World);
	const float Linear = UKspSceneLight::ToLinear(Albedo);
	Grey->SetVectorParameterValue(TEXT("Color"), FLinearColor(Albedo, Albedo, Albedo, 1.0f));   // a display value since WP-UE-10d

	// the sun 60 degrees from the zenith, seen from straight above: planes turned by it have N.L = 1, 0.5 and -0.5
	const FVector ToSun(FMath::Sin(UE_PI / 3.0), 0.0, FMath::Cos(UE_PI / 3.0));
	auto Add = [&](const FVector& At, double Tilt, double Scale)
	{
		AStaticMeshActor* Actor = TestWorld.World->SpawnActor<AStaticMeshActor>();
		UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(Plane);
		Mesh->SetMaterial(0, Grey);
		const FVector Normal(FMath::Sin(Tilt), 0.0, FMath::Cos(Tilt));
		Actor->SetActorTransform(FTransform(FRotationMatrix::MakeFromZX(Normal, FVector::RightVector).ToQuat(), At, FVector(Scale)));
	};
	const double Offsets[] = { -500.0, -200.0, 100.0, 400.0 };
	Add(FVector(0, Offsets[0], 0), -UE_PI / 3.0, 2.0);   // turned away: full shadow
	Add(FVector(0, Offsets[1], 0), 0.0, 2.0);            // half lit
	Add(FVector(0, Offsets[2], 0), UE_PI / 3.0, 2.0);    // fully lit
	Add(FVector(0, Offsets[3], 0), UE_PI / 3.0, 2.0);    // fully lit, but for the plate between it and the sun
	Add(FVector(0, Offsets[3], 0) + ToSun * 700.0, UE_PI / 3.0, 2.6);

	ADirectionalLight* Sun = TestWorld.World->SpawnActor<ADirectionalLight>();
	Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* SunComponent = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	Sun->SetActorRotation((-ToSun).Rotation());

	struct FCase
	{
		const TCHAR* Name;
		FVector3f Ambient;
		float Intensity;
	};
	const FCase Cases[] = {
		{ TEXT("ground, day"), KerbinAmbient, Config.SunIntensity },
		{ TEXT("ground, night"), KerbinAmbient, 0.0f },
		{ TEXT("vacuum"), Config.VacuumAmbient, Config.SunIntensity },
	};
	const double X[] = { 0.0, 0.5, 1.0, 1.0 - Config.ShadowStrength };
	const TCHAR* Where[] = { TEXT("full shadow"), TEXT("half lit"), TEXT("fully lit"), TEXT("cast shadow") };

	const FVector Camera(0, 0, 1500);
	const double HalfWidth = 1500.0 * FMath::Tan(FMath::DegreesToRadians(30.0)) * FKspShot::Width / FKspShot::Height;
	FKspShot Shot(TestWorld.World);
	double Worst = 0.0, WorstLinear = 0.0;
	for (const FCase& Case : Cases)
	{
		FKspSceneLight Light;
		Light.Ambient = Case.Ambient;
		Light.SunColour = Config.SunColour;
		Light.SunIntensity = Case.Intensity;
		Light.SunScaledIntensity = Config.SunIntensity;
		Light.ShadowStrength = Config.ShadowStrength;
		SceneLight->Apply(Light, FVector::UpVector);
		UKspSceneLight::SetSun(*SunComponent, Light);
		Shot.Take(TestWorld.World, Camera, FRotator(-90.0, 0.0, 0.0), 60.0);
		const TArray<FColor> Pixels = Shot.TakeFinal();
		for (int32 I = 0; I < 4; ++I)
		{
			const int32 Column = FMath::RoundToInt(FKspShot::Width * 0.5 * (1.0 + Offsets[I] / HalfWidth));
			const FColor Seen = Pixels[FKspShot::Height / 2 * FKspShot::Width + Column];
			const uint8 Channel[] = { Seen.R, Seen.G, Seen.B };
			FString Line;
			for (int32 C = 0; C < 3; ++C)
			{
				const double A = Case.Ambient[C], L = Config.SunColour[C] * Case.Intensity;
				const double Want = 255.0 * FMath::Clamp(Albedo * (A + L * X[I]), 0.0, 1.0);
				Worst = FMath::Max(Worst, FMath::Abs(Channel[C] - Want));
				TestTrue(FString::Printf(TEXT("%s, %s, channel %d: %d, the game's %.1f"), Case.Name, Where[I], C, Channel[C], Want),
					FMath::Abs(Channel[C] - Want) <= 2.5);
				Line += FString::Printf(TEXT(" %3d/%5.1f"), Channel[C], Want);
				// what the engine's linear sum alone would show (no M_KspGammaLight)
				const double Al = UKspSceneLight::ToLinear(float(A)), E = UKspSceneLight::ToLinear(float(A + L)) - Al;
				const double Plain = Linear * (Al + E * X[I]);
				const double Screen = Plain <= 0.0031308 ? Plain * 12.92 : 1.055 * FMath::Pow(Plain, 1.0 / 2.4) - 0.055;
				WorstLinear = FMath::Max(WorstLinear, FMath::Abs(255.0 * FMath::Min(Screen, 1.0) - Want));
			}
			AddInfo(FString::Printf(TEXT("%s, %s: screen / the game%s"), Case.Name, Where[I], *Line));
		}
		{   // DIAG
			UMaterial* M = Cast<UMaterial>(Gamma);
			UMaterialExpressionCustom* Code = nullptr;
			for (const TObjectPtr<UMaterialExpression>& E : M->GetExpressionCollection().Expressions) { if (auto* C = Cast<UMaterialExpressionCustom>(E)) { Code = C; } }
			const FString Old = Code->Code;
			const TCHAR* Variants[] = { TEXT("return Scene.rgb;"), TEXT("return Base.rgb;"), TEXT("return Ambient.rgb;"), TEXT("return float3(Model.r, abs(Model.r - 1) > 0.5 ? 1 : 0, Sun.r);"), TEXT("return float3(0.2, 0.01, 0.001);") };
			for (const TCHAR* V : Variants)
			{
				Code->Code = V;
				M->PostEditChange();
				if (GShaderCompilingManager) { GShaderCompilingManager->FinishAllCompilation(); }
				Shot.Take(TestWorld.World, Camera, FRotator(-90.0, 0.0, 0.0), 60.0);
				const TArray<FColor> P = Shot.TakeFinal();
				FString L;
				for (int32 K : { 432, 556, 683, 808 }) { const FColor C = P[360 * FKspShot::Width + K]; L += FString::Printf(TEXT(" %d,%d,%d"), C.R, C.G, C.B); }
				UE_LOG(LogTemp, Display, TEXT("DIAG %s [%s]:%s"), Case.Name, V, *L);
			}
			Code->Code = Old;
			M->PostEditChange();
		}
		const FString Picture = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), TEXT("ksp"), TEXT("light"),
			TEXT("shots"), FString::Printf(TEXT("planes_%s.png"), *FString(Case.Name).Replace(TEXT(", "), TEXT("_"))));
		Shot.SavePng(Picture);
	}
	AddInfo(FString::Printf(TEXT("worst difference to the game's sum: %.1f of 255; without M_KspGammaLight it would be %.1f"), Worst, WorstLinear));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLightFlightTest, "KspUe5.Light.Flight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLightFlightTest::RunTest(const FString& Parameters)
{
	using namespace KspLightTest;
	if (!NeedsRenderer(*this) || !Extracted(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("light"));
	Config.ExtractionRoot = ExtractionRoot();
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IConsoleVariable* Scatter = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Scatter"));
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Light"));
	IConsoleVariable* SkyGround = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Light.SkyGround"));
	if (!TestNotNull(TEXT("ksp.Scatter"), Scatter) || !TestNotNull(TEXT("ksp.Light"), Switch) || !TestNotNull(TEXT("ksp.Light.SkyGround"), SkyGround))
	{
		return false;
	}
	const int32 WasOn = Switch->GetInt();
	Switch->Set(1, ECVF_SetByCode);
	const FString Shots = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("light"), TEXT("shots")));
	const FString QuickSave = FPaths::Combine(Config.SavesDir, TEXT("light"), TEXT("quicksave.sfs"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error, PadSave;
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("light"), FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft")), TEXT("LaunchPad"), Error))
	{
		Switch->Set(WasOn, ECVF_SetByCode);
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	ON_SCOPE_EXIT
	{
		Scatter->Set(-1.0f, ECVF_SetByCode);
		Switch->Set(WasOn, ECVF_SetByCode);
		SkyGround->Set(0.0f, ECVF_SetByCode);
		Subsystem->StopSim();
		FKspGame::SetSetting(TEXT("PLANET_SCATTER"), TEXT("False"));
		FKspGame::SetSetting(TEXT("PLANET_SCATTER_FACTOR"), TEXT("0.5"));
	};
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	auto Run = [&](int32 Frames)
	{
		for (int32 I = 0; I < Frames && Subsystem->GetSim(); ++I)
		{
			TestWorld.Tick(0.02f);
		}
		return Subsystem->GetSim() && Subsystem->GetSim()->ActiveVessel();
	};
	if (!TestTrue(TEXT("the flight runs"), Run(150)) || !TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*Subsystem->MutableSim())) || !Run(5) ||
		!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(PadSave, *QuickSave)))
	{
		return false;
	}
	auto Resume = [&](const FString& Save)
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FKspTestWorld::EndRenderFrames();
		return FFileHelper::SaveStringToFile(Save, *QuickSave) && FKspSceneFlow::ResumeQuickSave(*Subsystem->MutableSim(), TEXT("light")) && Run(80);
	};
	// the save with another universal time (the planet has turned further)
	auto At = [](const FString& Save, double Seconds)
	{
		TArray<FString> Lines;
		Save.ParseIntoArrayLines(Lines, false);
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			if (Word.StartsWith(TEXT("UT = ")))
			{
				Line = Line.Replace(*Word, *FString::Printf(TEXT("UT = %.17g"), FCString::Atod(*Word.Mid(5)) + Seconds));
				break;
			}
		}
		return FString::Join(Lines, TEXT("\n"));
	};
	auto Ashore = [&](int32 Body, double Latitude, double Longitude)
	{
		return KspTestSave::EditFirstVessel(PadSave,
			{ { TEXT("sit"), TEXT("LANDED") }, { TEXT("landed"), TEXT("True") }, { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() },
				{ TEXT("lat"), FString::Printf(TEXT("%.17g"), Latitude) }, { TEXT("lon"), FString::Printf(TEXT("%.17g"), Longitude) } },
			{ { TEXT("REF"), FString::FromInt(Body) } });
	};
	auto Orbit = [&]()
	{
		return KspTestSave::EditFirstVessel(PadSave,
			{ { TEXT("sit"), TEXT("ORBITING") }, { TEXT("landed"), TEXT("False") }, { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() } },
			{ { TEXT("REF"), TEXT("1") }, { TEXT("SMA"), TEXT("700000") }, { TEXT("ECC"), TEXT("0") }, { TEXT("INC"), TEXT("0") } });
	};

	FKspShot Shot(TestWorld.World);
	struct FView
	{
		FVector Location;
		FRotator Rotation;
		double Fov;
	};
	auto GameView = [&]()
	{
		const FKspCameraState& View = Subsystem->GetSim()->Camera();
		return FView{ Subsystem->GetAnchor().ToWorld(View.Position), View.Rotation.Rotator(), View.VerticalFov };
	};
	// before (the engine's light as it was), after, and after with the sky / ground term
	auto Pictures = [&](const FString& Name, const FView& View, bool bSkyGround)
	{
		const TCHAR* Suffix[] = { TEXT("before"), TEXT("after"), TEXT("skyground") };
		for (int32 I = 0; I < (bSkyGround ? 3 : 2); ++I)
		{
			Switch->Set(I == 0 ? 0 : 1, ECVF_SetByCode);
			SkyGround->Set(I == 2 ? 0.5f : 0.0f, ECVF_SetByCode);
			Run(3);
			Shot.Take(TestWorld.World, View.Location, View.Rotation, View.Fov);
			Shot.SavePng(FPaths::Combine(Shots, FString::Printf(TEXT("%s_%s.png"), *Name, Suffix[I])));
		}
		Switch->Set(1, ECVF_SetByCode);
		SkyGround->Set(0.0f, ECVF_SetByCode);
		Run(3);
	};
	auto Light = [&](const TCHAR* Name)
	{
		const UKspSceneLight* SceneLight = Subsystem->GetSceneLight();
		const TOptional<FKspSceneLight> Last = SceneLight ? SceneLight->Last() : TOptional<FKspSceneLight>();
		if (!TestTrue(FString::Printf(TEXT("%s: core gives a light"), Name), Last.IsSet()))
		{
			return FKspSceneLight();
		}
		AddInfo(FString::Printf(TEXT("%s: ambient %.4f %.4f %.4f (source %d, pressure %.4f), sun %.4f (fade %.4f)"), Name, Last->Ambient.X,
			Last->Ambient.Y, Last->Ambient.Z, Last->Source, Last->PressureFraction, Last->SunIntensity, Last->SunFade));
		return *Last;
	};
	const FKspLightConfig Values = [&]() { return Subsystem->GetSceneLight() ? Subsystem->GetSceneLight()->Config() : FKspLightConfig(); }();

	// the pad
	const FKspSceneLight Pad = Light(TEXT("pad"));
	TestEqual(TEXT("pad: the ambient follows the pressure"), Pad.Source, 1);
	TestTrue(TEXT("pad: nearly Kerbin's ambient colour"), Pad.Ambient.Equals(KerbinAmbient, 0.004f));
	Pictures(TEXT("pad"), GameView(), true);

	// ten points of the ground 1.5 to 4 km from the craft, each seen straight down from 300 m: what the screen shows, and what the game's
	// ground shader needs there, for ue5/Tools/ground_colour_check.py
	{
		const FKspSim& Sim = *Subsystem->GetSim();
		const FVector Craft = Subsystem->GetAnchor().ToWorld(Sim.ActiveVessel()->Com);
		const FKspBodyState* Kerbin = Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
		const FVector Centre = Subsystem->GetAnchor().ToWorld(Kerbin->Position);
		struct FPoint
		{
			double Distance;
			UProceduralMeshComponent* Quad;
			int32 Vertex;
		};
		TArray<FPoint> Candidates;
		for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
		{
			const UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(It->GetMaterial(0));
			if (It->GetWorld() != TestWorld.World || !It->IsVisible() || !Material || !Material->Parent || Material->Parent->GetName() != TEXT("M_KspGround"))
			{
				continue;
			}
			const FProcMeshSection* Section = It->GetProcMeshSection(0);
			for (int32 V = 40; Section && V < Section->ProcVertexBuffer.Num(); V += 97)
			{
				const FProcMeshVertex& Vertex = Section->ProcVertexBuffer[V];
				const double Distance = FVector::Dist(It->GetComponentTransform().TransformPosition(Vertex.Position), Craft);
				if (Distance > 150000.0 && Distance < 400000.0 && Vertex.UV1.Y < 0.05)
				{
					Candidates.Add({ Distance, *It, V });
				}
			}
		}
		Candidates.Sort([](const FPoint& A, const FPoint& B) { return A.Distance < B.Distance; });
		if (TestTrue(TEXT("ground points to look at"), Candidates.Num() >= 10))
		{
			FString Out;
			USceneCaptureComponent2D* Capture = Shot.Actor->GetCaptureComponent2D();
			for (int32 N = 0; N < 10; ++N)
			{
				const FPoint& Point = Candidates[N * (Candidates.Num() - 1) / 9];
				const FProcMeshVertex& Vertex = Point.Quad->GetProcMeshSection(0)->ProcVertexBuffer[Point.Vertex];
				const FTransform& Place = Point.Quad->GetComponentTransform();
				const FVector Spot = Place.TransformPosition(Vertex.Position);
				const FVector Up = (Spot - Centre).GetSafeNormal();
				const FRotator Down = FRotationMatrix::MakeFromXZ(-Up, FVector::CrossProduct(Up, FVector::RightVector)).Rotator();
				Shot.Take(TestWorld.World, Spot + Up * 30000.0, Down, 60.0);
				const FColor Seen = Shot.TakeFinal()[FKspShot::Height / 2 * FKspShot::Width + FKspShot::Width / 2];
				Capture->CaptureSource = SCS_Normal;
				Capture->CaptureScene();
				FlushRenderingCommands();
				TArray<FLinearColor> Normals;
				Shot.Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Normals);
				Capture->CaptureSource = SCS_SceneColorHDR;
				const FLinearColor Bent = Normals[FKspShot::Height / 2 * FKspShot::Width + FKspShot::Width / 2];
				const TArray<float>& Origin = Point.Quad->GetCustomPrimitiveData().Data;
				const FVector Local = Vertex.Position / 100.0, Normal = Vertex.Normal, Radial = Place.TransformVector(FVector(Origin[0], Origin[1], Origin[2]) + Local).GetSafeNormal();
				const FVector Sun = Sim.SunDirection();
				Out += FString::Printf(TEXT("point %d seen %d %d %d origin %.9g %.9g %.9g local %.9g %.9g %.9g normal %.9g %.9g %.9g colour %d %d %d data %.9g %.9g bent %.9g %.9g %.9g radial %.9g %.9g %.9g sun %.9g %.9g %.9g distance %.3f height %.3f\n"),
					N, Seen.R, Seen.G, Seen.B, Origin[0], Origin[1], Origin[2], Local.X, Local.Y, Local.Z, Normal.X, Normal.Y, Normal.Z, Vertex.Color.R, Vertex.Color.G,
					Vertex.Color.B, Vertex.UV1.X, Vertex.UV1.Y, Bent.R, Bent.G, Bent.B, Radial.X, Radial.Y, Radial.Z, Sun.X, Sun.Y, Sun.Z, 300.0,
					(FVector::Dist(Spot + Up * 30000.0, Centre)) / 100.0 - Kerbin->Radius);
			}
			const FKspSceneLight Now = *Subsystem->GetSceneLight()->Last();
			Out += FString::Printf(TEXT("light %.9g %.9g %.9g %.9g\n"), Now.Ambient.X, Now.Ambient.Y, Now.Ambient.Z, Now.SunIntensity);
			FFileHelper::SaveStringToFile(Out, *FPaths::Combine(Shots, TEXT("ground_points.txt")));
		}
	}

	// a tree of the wood west of the space center, from the side the sun does not see
	Scatter->Set(0.5f, ECVF_SetByCode);
	{
		if (!TestTrue(TEXT("the craft resumes in the wood"), Resume(Ashore(1, -39.63, 60.41))))
		{
			return false;
		}
		const UKspScatterView* View = Subsystem->GetScatter();
		const FKspSim& Sim = *Subsystem->GetSim();
		const FVector Craft = Subsystem->GetAnchor().ToWorld(Sim.ActiveVessel()->Com);
		FVector Tree = FVector::ZeroVector;
		double Nearest = 1e30;
		// a tree: an instance of a scatter mesh taller than 4 m
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It && View; ++It)
		{
			const UStaticMesh* Mesh = It->GetStaticMesh();
			if (It->GetWorld() != TestWorld.World || !Mesh || Mesh->GetBounds().BoxExtent.GetAbsMax() < 200.0)
			{
				continue;
			}
			for (int32 I = 0; I < It->GetInstanceCount(); ++I)
			{
				FTransform Instance;
				It->GetInstanceTransform(I, Instance, true);
				const double Distance = FVector::Dist(Instance.GetLocation(), Craft);
				if (Distance > 3000.0 && Distance < Nearest)
				{
					Nearest = Distance;
					Tree = Instance.GetLocation();
				}
			}
		}
		if (TestTrue(TEXT("a tree stands near"), Nearest < 1e29))
		{
			const FKspBodyState* Kerbin = Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
			const FVector Up = (Tree - Subsystem->GetAnchor().ToWorld(Kerbin->Position)).GetSafeNormal();
			const FVector Level = FVector::VectorPlaneProject(Sim.SunDirection(), Up).GetSafeNormal();
			const FVector Eye = Tree - Level * 2000.0 + Up * 400.0;
			Pictures(TEXT("tree"), FView{ Eye, FRotationMatrix::MakeFromXZ(Tree + Up * 300.0 - Eye, Up).Rotator(), 60.0 }, true);
		}
		Light(TEXT("wood"));
	}

	// night: half a turn of Kerbin (rotationPeriod 21549.425 s) later
	if (!TestTrue(TEXT("the craft resumes at night"), Resume(At(PadSave, 21549.425 * 0.5))))
	{
		return false;
	}
	const FKspSceneLight Night = Light(TEXT("night"));
	TestEqual(TEXT("night: no sunlight"), Night.SunIntensity, 0.0f);
	TestTrue(TEXT("night: the air's ambient stays"), Night.Ambient.Equals(Pad.Ambient, 0.002f));
	Pictures(TEXT("night"), GameView(), false);

	// 100 km up
	if (!TestTrue(TEXT("the craft resumes in orbit"), Resume(Orbit())))
	{
		return false;
	}
	const FKspSceneLight Space = Light(TEXT("orbit"));
	TestTrue(TEXT("orbit: the vacuum ambient"), Space.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Pictures(TEXT("vacuum"), GameView(), false);

	// the map
	Subsystem->MutableSim()->SubmitCommand(8 /* KSPCORE_CMD_MAP_VIEW */, 1);
	Run(30);
	const FKspSceneLight Map = Light(TEXT("map"));
	TestEqual(TEXT("map: its own source"), Map.Source, 2);
	TestTrue(TEXT("map: the vacuum ambient"), Map.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Subsystem->MutableSim()->SubmitCommand(8, 0);
	Run(30);

	// the Mun
	if (!TestTrue(TEXT("the craft resumes on the Mun"), Resume(Ashore(2, 5.0, 30.0))))
	{
		return false;
	}
	const FKspSceneLight Mun = Light(TEXT("mun"));
	TestTrue(TEXT("the Mun has no air"), Mun.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Pictures(TEXT("mun"), GameView(), false);
	return true;
}

#endif
