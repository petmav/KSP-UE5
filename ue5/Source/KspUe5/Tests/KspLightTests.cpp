// The scene's light as in KSP (WP-UE-11e, 11f). Surfaces: planes of every lit master turned away from the sun, half lit, fully lit and under
// a cast shadow, as scene colour and as the picture a player sees, against the game's gamma-space sum albedo * (ambient + light * N.L).
// Flight: the values that reach the shell on the pad, at night, in orbit, on the Mun and in the map, and pictures of each with and without
// the game's light (ksp.Light 1 and 0). Needs a renderer and ue5/GameAssets/scene_light.json: Scripts\test.ps1 -Filter KspUe5.Light -Render
// Pictures go to Saved/Shots/wpue11f and stay on this machine.
#include "EngineUtils.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "HAL/IConsoleManager.h"
#include "KspCamera.h"
#include "KspCareerShell.h"
#include "KspSceneDirector.h"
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

	FString ShotFolder()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue11f")));
	}

	/**
	 * What a surface gets of a light of 1 in the game: returns the part for its albedo, and the highlight. Without a highlight Lambert; with
	 * Power Unity's legacy Blinn-Phong; else Unity's Standard shader in gamma space (its published BRDF1, in doubles; the constants are
	 * those Tools/print_shader.py finds in the game's terrain shader).
	 */
	double Sunlit(const FVector& N, const FVector& V, const FVector& L, double Spec, double Smooth, double Power, double& OutHighlight)
	{
		const FVector H = (L + V).GetSafeNormal();
		const double NL = FMath::Max(N | L, 0.0), NV = FMath::Abs(N | V), NH = FMath::Max(N | H, 0.0), LH = FMath::Max(L | H, 0.0);
		OutHighlight = 0.0;
		if (Spec <= 0.0)
		{
			return NL;
		}
		if (Power > 0.0)
		{
			OutHighlight = NL > 0.001 ? Spec * FMath::Pow(NH, Power) : 0.0;
			return NL;
		}
		const double Rough = 1.0 - Smooth, Alpha = FMath::Max(Rough * Rough, 0.002);
		const double Fd90 = 0.5 + 2.0 * LH * LH * Rough;
		const double Diffuse = FMath::Lerp(1.0, Fd90, FMath::Pow(1.0 - NL, 5.0)) * FMath::Lerp(1.0, Fd90, FMath::Pow(1.0 - NV, 5.0));
		const double Visibility = 0.5 / (NL * FMath::Lerp(NV, 1.0, Alpha) + NV * FMath::Lerp(NL, 1.0, Alpha) + 1e-5);
		const double Distribution = Alpha * Alpha / (UE_DOUBLE_PI * FMath::Square(NH * NH * (Alpha * Alpha - 1.0) + 1.0));
		OutHighlight = FMath::Sqrt(FMath::Max(Visibility * Distribution * UE_DOUBLE_PI, 1e-4)) * NL * (Spec + (1.0 - Spec) * FMath::Pow(1.0 - LH, 5.0));
		return Diffuse * NL;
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
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!TestNotNull(TEXT("the plane"), Plane))
	{
		return false;
	}

	// the lit masters with a grey of a known display value; the plane has no vertex colours, which the engine reads as white
	struct FSurface
	{
		const TCHAR* Master;
		const TCHAR* Name;
		double Albedo;
		TArray<TPair<const TCHAR*, FLinearColor>> Colours;
		TArray<TPair<const TCHAR*, float>> Numbers;
		bool bWrapped = false;
		double Shine = 0.0, Smooth = 0.0, Power = 0.0;   // the highlight: _SpecColor, smoothness; Power not 0: Blinn-Phong
	};
	const float Half = FMath::Pow(0.5f, 2.2f);   // the scenery's tints are raised to 2.2 (UKspSceneryView)
	const FLinearColor Grey(0.5f, 0.5f, 0.5f, 1.0f), Zero(0.0f, 0.0f, 0.0f, 0.0f), Fifth(0.2f, 0.2f, 0.2f, 0.2f);
	const FSurface Surfaces[] = {
		{ TEXT("M_KspOpaque"), TEXT("part"), 0.5, { { TEXT("Color"), Grey } }, {} },
		{ TEXT("M_KspTerrain"), TEXT("plain ground"), 1.0, {}, {} },
		{ TEXT("M_KspSceneryGround"), TEXT("scenery ground"), 0.5, { { TEXT("GrassColor"), FLinearColor(Half, Half, Half, 1.0f) } }, {} },
		{ TEXT("M_KspScatter"), TEXT("scatter"), 0.5, { { TEXT("Color"), Grey } }, {} },
		{ TEXT("M_KspScatter"), TEXT("wrapped scatter"), 0.5, { { TEXT("Color"), Grey } }, { { TEXT("Wrapped"), 1.0f } }, true },
		// the default textures are 128 / 255 throughout; no tint, no cliffs, no highlight, no haze
		{ TEXT("M_KspGround"), TEXT("ground"), 128.0 / 255.0, { { TEXT("_tintColor"), Zero }, { TEXT("_specularColor"), Zero } },
			{ { TEXT("_steepPower"), 0.0f }, { TEXT("_albedoBrightness"), 1.0f }, { TEXT("_globalDensity"), 0.0f } } },
		// with a highlight, which takes its part of the colour (1 - 0.2)
		{ TEXT("M_KspGround"), TEXT("shining ground"), 0.8 * 128.0 / 255.0, { { TEXT("_tintColor"), Zero }, { TEXT("_specularColor"), Fifth } },
			{ { TEXT("_steepPower"), 0.0f }, { TEXT("_albedoBrightness"), 1.0f }, { TEXT("_globalDensity"), 0.0f } }, false, 0.2, 128.0 / 255.0 },
		{ TEXT("M_KspScatter"), TEXT("shining scatter"), 0.4, { { TEXT("Color"), Grey }, { TEXT("SpecColor"), Fifth } },
			{ { TEXT("Dim"), 0.8f }, { TEXT("Gloss"), 0.6f } }, false, 0.2, 0.6 },
		{ TEXT("M_KspScatter"), TEXT("Blinn-Phong scatter"), 0.5, { { TEXT("Color"), Grey }, { TEXT("SpecColor"), Fifth } },
			{ { TEXT("Power"), 10.0f } }, false, 0.2, 0.0, 10.0 },
	};

	// the sun 60 degrees from the zenith, seen from straight above: planes turned by it have N.L = 1, 0.5 and -0.5
	const FVector ToSun(FMath::Sin(UE_PI / 3.0), 0.0, FMath::Cos(UE_PI / 3.0));
	TArray<UStaticMeshComponent*> Planes;
	auto Add = [&](const FVector& At, double Tilt, double Scale)
	{
		AStaticMeshActor* Actor = TestWorld.World->SpawnActor<AStaticMeshActor>();
		UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(Plane);
		const FVector Normal(FMath::Sin(Tilt), 0.0, FMath::Cos(Tilt));
		Actor->SetActorTransform(FTransform(FRotationMatrix::MakeFromZX(Normal, FVector::RightVector).ToQuat(), At, FVector(Scale)));
		Planes.Add(Mesh);
	};
	const double Offsets[] = { -500.0, -200.0, 100.0, 400.0 };
	Add(FVector(0, Offsets[0], 0), -UE_PI / 3.0, 2.0);   // turned away
	Add(FVector(0, Offsets[1], 0), 0.0, 2.0);            // half lit
	Add(FVector(0, Offsets[2], 0), UE_PI / 3.0, 2.0);    // fully lit
	Add(FVector(0, Offsets[3], 0), UE_PI / 3.0, 2.0);    // fully lit, but for the plate between it and the sun
	Add(FVector(0, Offsets[3], 0) + ToSun * 700.0, UE_PI / 3.0, 2.6);

	ADirectionalLight* Sun = TestWorld.World->SpawnActor<ADirectionalLight>();
	Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* SunComponent = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	Sun->SetActorRotation((-ToSun).Rotation());
	UMaterialParameterCollectionInstance* Shared = TestWorld.World->GetParameterCollectionInstance(
		LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp")));

	struct FCase
	{
		const TCHAR* Name;
		FVector3f Ambient;
		float Intensity;
	};
	const FCase Cases[] = {
		{ TEXT("ground, day"), KerbinAmbient, Config.SunIntensity },
		{ TEXT("ground, dusk"), KerbinAmbient, 0.3f * Config.SunIntensity },
		{ TEXT("ground, night"), KerbinAmbient, 0.0f },
		{ TEXT("vacuum"), Config.VacuumAmbient, Config.SunIntensity },
	};
	const double Facing[] = { -0.5, 0.5, 1.0, 1.0 };
	const TCHAR* Where[] = { TEXT("turned away"), TEXT("half lit"), TEXT("fully lit"), TEXT("cast shadow") };

	const FVector Camera(0, 0, 1500);
	const double HalfWidth = 1500.0 * FMath::Tan(FMath::DegreesToRadians(30.0)) * FKspShot::Width / FKspShot::Height;
	auto Display = [](double Linear)
	{
		const double C = FMath::Clamp(Linear, 0.0, 1.0);
		return 255.0 * (C <= 0.0031308 ? C * 12.92 : 1.055 * FMath::Pow(C, 1.0 / 2.4) - 0.055);
	};
	FKspShot Shot(TestWorld.World);
	double Worst = 0.0, WorstScene = 0.0, WorstLinear = 0.0;
	for (const FSurface& Surface : Surfaces)
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Surface.Master, Surface.Master));
		if (!TestNotNull(Surface.Master, Master))
		{
			continue;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Master, TestWorld.World);
		for (const TPair<const TCHAR*, FLinearColor>& Value : Surface.Colours)
		{
			Material->SetVectorParameterValue(Value.Key, Value.Value);
		}
		for (const TPair<const TCHAR*, float>& Value : Surface.Numbers)
		{
			Material->SetScalarParameterValue(Value.Key, Value.Value);
		}
		for (UStaticMeshComponent* Mesh : Planes)
		{
			Mesh->SetMaterial(0, Material);
		}
		for (const FCase& Case : Cases)
		{
			FKspSceneLight Light;
			Light.Ambient = Case.Ambient;
			Light.SunColour = Config.SunColour;
			Light.SunIntensity = Case.Intensity;
			Light.SunScaledIntensity = Config.SunIntensity;
			Light.ShadowStrength = Config.ShadowStrength;
			SceneLight->Apply(Light);
			const float White = UKspSceneLight::SetSun(*SunComponent, Light);
			Shared->SetVectorParameterValue(TEXT("Sun"), FLinearColor(float(ToSun.X), float(ToSun.Y), float(ToSun.Z), White));   // UKspSkyView's part
			// what the material and the engine's light make (the scene colour), then what the screen shows
			const TArray<FLinearColor> Scene = Shot.Take(TestWorld.World, Camera, FRotator(-90.0, 0.0, 0.0), 60.0);
			const TArray<FColor> Pixels = Shot.TakeFinal();
			for (int32 I = 0; I < 4; ++I)
			{
				if (Surface.bWrapped && I == 0)
				{
					continue;   // lit by the wrapped light and in its own shadow or not: no one value
				}
				const int32 At = FKspShot::Height / 2 * FKspShot::Width + FMath::RoundToInt(FKspShot::Width * 0.5 * (1.0 + Offsets[I] / HalfWidth));
				const uint8 Channel[] = { Pixels[At].R, Pixels[At].G, Pixels[At].B };
				const double Tilts[] = { -60.0, 0.0, 60.0, 60.0 };
				const FVector Normal(FMath::Sin(FMath::DegreesToRadians(Tilts[I])), 0.0, FMath::Cos(FMath::DegreesToRadians(Tilts[I])));
				double Highlight = 0.0;
				const double Shadow = I == 3 ? 1.0 - Config.ShadowStrength : 1.0;
				const double X = Shadow * (Surface.bWrapped ? 0.5 + 0.5 * Facing[I] :
					Sunlit(Normal, (Camera - FVector(0.0, Offsets[I], 0.0)).GetSafeNormal(), ToSun, Surface.Shine, Surface.Smooth, Surface.Power, Highlight));
				Highlight *= Shadow;
				FString Line;
				for (int32 C = 0; C < 3; ++C)
				{
					const double A = Case.Ambient[C], L = Config.SunColour[C] * Case.Intensity;
					const double Want = 255.0 * FMath::Clamp(Surface.Albedo * (A + L * X) + L * Highlight, 0.0, 1.0);
					const double InScene = Display(Scene[At].Component(C));
					Worst = FMath::Max(Worst, FMath::Abs(Channel[C] - Want));
					WorstScene = FMath::Max(WorstScene, FMath::Abs(InScene - Want));
					TestTrue(FString::Printf(TEXT("%s, %s, %s, channel %d: %d, the game's %.1f"), Surface.Name, Case.Name, Where[I], C, Channel[C], Want),
						FMath::Abs(Channel[C] - Want) <= 2.5);
					Line += FString::Printf(TEXT(" %.1f/%d/%.1f"), InScene, Channel[C], Want);
					// what the engine's linear sum alone would show
					const double Al = UKspSceneLight::ToLinear(float(A)), E = UKspSceneLight::ToLinear(float(A + L)) - Al;
					WorstLinear = Surface.Shine > 0.0 ? WorstLinear : FMath::Max(WorstLinear, FMath::Abs(Display(UKspSceneLight::ToLinear(float(Surface.Albedo)) * (Al + E * X)) - Want));
				}
				AddInfo(FString::Printf(TEXT("%s, %s, %s: scene colour / screen / the game%s"), Surface.Name, Case.Name, Where[I], *Line));
			}
			if (&Surface == &Surfaces[0])
			{
				Shot.SavePng(FPaths::Combine(ShotFolder(), FString::Printf(TEXT("planes_%s.png"), *FString(Case.Name).Replace(TEXT(", "), TEXT("_")))));
			}
		}
		TestEqual(FString::Printf(TEXT("%s: compile errors"), Surface.Master), CompileErrors(Material), FString());
	}
	AddInfo(FString::Printf(TEXT("worst difference to the game's sum: %.1f of 255 on the screen, %.1f in the scene colour; the engine's linear light alone: %.1f"),
		Worst, WorstScene, WorstLinear));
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
	// the parts of the game copy (-KspGameRoot) where there is one, as KspUe5.Eva.Pictures: else the craft is drawn as boxes
	const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
	if (FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad"))))
	{
		Config.GameRoot = Real.GameRoot;
		Config.ReducedModelDir.Reset();
	}
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IConsoleVariable* Scatter = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Scatter"));
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Light"));
	if (!TestNotNull(TEXT("ksp.Scatter"), Scatter) || !TestNotNull(TEXT("ksp.Light"), Switch))
	{
		return false;
	}
	const int32 WasOn = Switch->GetInt();
	Switch->Set(1, ECVF_SetByCode);
	const FString Shots = ShotFolder();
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
	auto Orbit = [&](double MeanAnomaly)
	{
		return KspTestSave::EditFirstVessel(PadSave,
			{ { TEXT("sit"), TEXT("ORBITING") }, { TEXT("landed"), TEXT("False") }, { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() } },
			{ { TEXT("REF"), TEXT("1") }, { TEXT("SMA"), TEXT("700000") }, { TEXT("ECC"), TEXT("0") }, { TEXT("INC"), TEXT("0") },
				{ TEXT("LPE"), TEXT("0") }, { TEXT("LAN"), TEXT("0") }, { TEXT("MNA"), FString::Printf(TEXT("%.17g"), MeanAnomaly) } });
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
	// the shell's older light, then the game's, from the same camera
	auto Pictures = [&](const FString& Name, TFunctionRef<FView()> View)
	{
		for (int32 I = 0; I < 2; ++I)
		{
			Switch->Set(I, ECVF_SetByCode);
			Run(3);
			const FView At = View();
			Shot.Take(TestWorld.World, At.Location, At.Rotation, At.Fov);
			Shot.SavePng(FPaths::Combine(Shots, Name + (I == 0 ? TEXT("_before.png") : TEXT("_after.png"))));
		}
	};
	// the craft's place: up, north and east there, world axes
	struct FPlace
	{
		FVector Craft, Up, North, East;
	};
	auto Here = [&]()
	{
		const FKspSim& Sim = *Subsystem->GetSim();
		const FKspBodyState* Body = Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
		FPlace Out;
		Out.Craft = Subsystem->GetAnchor().ToWorld(Sim.ActiveVessel()->Com);
		Out.Up = (Out.Craft - Subsystem->GetAnchor().ToWorld(Body->Position)).GetSafeNormal();
		Out.North = FVector::VectorPlaneProject(Body->Rotation.RotateVector(FVector::UpVector), Out.Up).GetSafeNormal();
		Out.East = FVector::CrossProduct(Out.Up, Out.North);   // left-handed axes
		return Out;
	};
	/** The sun's height above the horizon, degrees. */
	auto SunHeight = [&]() { return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Here().Up, Subsystem->GetSim()->SunDirection()), -1.0, 1.0))); };
	/** From a place beside the craft (metres east, north and up of it) to one above it. */
	auto Beside = [&](double East, double North, double Up, double Target)
	{
		return [=, &Here]()
		{
			const FPlace P = Here();
			const FVector Eye = P.Craft + (P.East * East + P.North * North + P.Up * Up) * 100.0;
			return FView{ Eye, FRotationMatrix::MakeFromXZ(P.Craft + P.Up * Target * 100.0 - Eye, P.Up).Rotator(), 60.0 };
		};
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

	// the pad as the flight starts, then with the sun at its highest: the hour angle comes from the sun's height, morning or afternoon by trying
	const FKspSceneLight Pad = Light(TEXT("pad"));
	TestEqual(TEXT("pad: the ambient follows the pressure"), Pad.Source, 1);
	TestTrue(TEXT("pad: nearly Kerbin's ambient colour"), Pad.Ambient.Equals(KerbinAmbient, 0.004f));
	Pictures(TEXT("pad_player"), GameView);
	constexpr double Day = 21600.0;   // Kerbin's solar day
	double Afternoon = (90.0 - SunHeight()) / 360.0 * Day;   // seconds since noon
	if (!TestTrue(TEXT("the craft resumes at noon"), Resume(At(PadSave, -Afternoon))))
	{
		return false;
	}
	if (SunHeight() < 75.0)
	{
		Afternoon = -Afternoon;
		TestTrue(TEXT("the craft resumes at noon"), Resume(At(PadSave, -Afternoon)));
	}
	AddInfo(FString::Printf(TEXT("noon is %.0f s before the flight's start; the sun stands %.1f degrees high"), Afternoon, SunHeight()));
	TestTrue(TEXT("noon"), SunHeight() > 75.0);
	Pictures(TEXT("pad_noon"), Beside(-45.0, -55.0, 12.0, 6.0));
	Pictures(TEXT("pad_noon_north"), Beside(35.0, 60.0, 6.0, 8.0));
	Pictures(TEXT("shore"), [&]()
	{
		const FPlace P = Here();
		return FView{ P.Craft + P.Up * 15000.0, FRotationMatrix::MakeFromXZ(P.East - P.Up * 0.12, P.Up).Rotator(), 60.0 };
	});
	Pictures(TEXT("shore_2km"), [&]()
	{
		const FPlace P = Here();
		return FView{ P.Craft + P.Up * 200000.0, FRotationMatrix::MakeFromXZ(P.East - P.Up * 0.45, P.Up).Rotator(), 60.0 };
	});

	// what a picture costs with either light: capture and post process at 1280 x 720, until the card is done
	{
		const FView View = Beside(-45.0, -55.0, 12.0, 6.0)();
		USceneCaptureComponent2D* Capture = Shot.Actor->GetCaptureComponent2D();
		for (int32 I = 0; I < 2; ++I)
		{
			Switch->Set(I, ECVF_SetByCode);
			Run(3);
			Shot.Take(TestWorld.World, View.Location, View.Rotation, View.Fov);
			Capture->TextureTarget = Shot.Final;
			Capture->CaptureSource = SCS_FinalColorLDR;
			TArray<double> Ms;
			for (int32 N = 0; N < 120; ++N)
			{
				const double Start = FPlatformTime::Seconds();
				Capture->CaptureScene();
				ENQUEUE_RENDER_COMMAND(KspLightWait)([](FRHICommandListImmediate& RHICmdList) { RHICmdList.BlockUntilGPUIdle(); });
				FlushRenderingCommands();
				Ms.Add((FPlatformTime::Seconds() - Start) * 1000.0);
			}
			Capture->TextureTarget = Shot.Target;
			Capture->CaptureSource = SCS_SceneColorHDR;
			Ms.Sort();
			AddInfo(FString::Printf(TEXT("ksp.Light %d: a picture of the pad takes %.2f ms (median of 120, fastest %.2f)"), I, Ms[60], Ms[0]));
		}
	}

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
				// the ground's own normal: under the game's light a bright highlight turns the engine's one (KspMaterialLight.h)
				UKspSceneLight* Mutable = const_cast<UKspSceneLight*>(Subsystem->GetSceneLight());
				const FKspSceneLight Before = *Mutable->Last();
				TestWorld.World->GetParameterCollectionInstance(LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp")))
					->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
				Capture->CaptureSource = SCS_Normal;
				Capture->CaptureScene();
				FlushRenderingCommands();
				Mutable->Apply(Before);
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

	// a tree of a wood far from the space center in its afternoon, from the side the sun does not see
	Scatter->Set(0.5f, ECVF_SetByCode);
	{
		if (!TestTrue(TEXT("the craft resumes in the wood"), Resume(At(Ashore(1, -39.63, 60.41), (35.0 - (60.41 + 74.56)) / 360.0 * Day - Afternoon))))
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
			const FView FromShade{ Eye, FRotationMatrix::MakeFromXZ(Tree + Up * 300.0 - Eye, Up).Rotator(), 60.0 };
			const FView FromSun{ Tree + Level * 2500.0 + Up * 900.0, FRotationMatrix::MakeFromXZ(Up * -500.0 - Level * 2500.0, Up).Rotator(), 60.0 };
			Pictures(TEXT("tree"), [&]() { return FromShade; });
			Pictures(TEXT("tree_sunlit"), [&]() { return FromSun; });
		}
		AddInfo(FString::Printf(TEXT("wood: the sun stands %.1f degrees high"), SunHeight()));
		TestTrue(TEXT("wood: daylight"), Light(TEXT("wood")).SunFade == 1.0f);
	}

	// dusk: the sun 4 degrees high. The game keeps its light down to the horizon and fades it out below (Sun.cs:166-171, fadeStart 0, fadeEnd 0.1)
	if (!TestTrue(TEXT("the craft resumes at dusk"), Resume(At(PadSave, 86.0 / 360.0 * Day - Afternoon))))
	{
		return false;
	}
	const FKspSceneLight Dusk = Light(TEXT("dusk"));
	AddInfo(FString::Printf(TEXT("dusk: the sun stands %.1f degrees high"), SunHeight()));
	TestEqual(TEXT("dusk: all of the sunlight"), Dusk.SunFade, 1.0f);
	Pictures(TEXT("pad_dusk"), Beside(-45.0, -55.0, 12.0, 6.0));
	Pictures(TEXT("pad_dusk_east"), Beside(70.0, 25.0, 12.0, 6.0));
	if (!TestTrue(TEXT("the craft resumes after sunset"), Resume(At(PadSave, 93.0 / 360.0 * Day - Afternoon))))
	{
		return false;
	}
	const FKspSceneLight Twilight = Light(TEXT("twilight"));
	AddInfo(FString::Printf(TEXT("twilight: the sun stands %.1f degrees high"), SunHeight()));
	TestTrue(TEXT("twilight: a part of the sunlight"), Twilight.SunFade > 0.3f && Twilight.SunFade < 0.9f);
	Pictures(TEXT("pad_twilight"), Beside(-45.0, -55.0, 12.0, 6.0));

	// night: half a turn after noon
	if (!TestTrue(TEXT("the craft resumes at night"), Resume(At(PadSave, 0.5 * Day - Afternoon))))
	{
		return false;
	}
	const FKspSceneLight Night = Light(TEXT("night"));
	TestEqual(TEXT("night: no sunlight"), Night.SunIntensity, 0.0f);
	TestTrue(TEXT("night: the air's ambient stays"), Night.Ambient.Equals(Pad.Ambient, 0.002f));
	Pictures(TEXT("pad_night"), Beside(-45.0, -55.0, 12.0, 6.0));

	// 100 km up: at the start of the orbit to see where the sun stands, then 40 degrees from noon and at midnight
	if (!TestTrue(TEXT("the craft resumes in orbit"), Resume(Orbit(0.0))))
	{
		return false;
	}
	const FVector Along = Here().East;
	const double ToNoon = FMath::Atan2(FVector::DotProduct(Subsystem->GetSim()->SunDirection(), Along), FVector::DotProduct(Subsystem->GetSim()->SunDirection(), Here().Up));
	if (!TestTrue(TEXT("the craft resumes over the day side"), Resume(Orbit(ToNoon + FMath::DegreesToRadians(40.0)))))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("orbit, day side: the sun stands %.1f degrees high"), SunHeight()));
	TestTrue(TEXT("orbit: the day side"), SunHeight() > 30.0);
	const FKspSceneLight Space = Light(TEXT("orbit"));
	TestTrue(TEXT("orbit: the vacuum ambient"), Space.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Pictures(TEXT("orbit_day"), Beside(-25.0, -25.0, 14.0, 0.0));
	Pictures(TEXT("orbit_day_limb"), Beside(-18.0, -30.0, 4.0, 0.0));
	if (!TestTrue(TEXT("the craft resumes over the night side"), Resume(Orbit(ToNoon + UE_DOUBLE_PI))))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("orbit, night side: the sun stands %.1f degrees high"), SunHeight()));
	TestEqual(TEXT("orbit: no sunlight in the planet's shadow"), Light(TEXT("orbit, night side")).SunIntensity, 0.0f);
	Pictures(TEXT("orbit_night"), Beside(-25.0, -25.0, 14.0, 0.0));

	// the map
	Subsystem->MutableSim()->SubmitCommand(8 /* KSPCORE_CMD_MAP_VIEW */, 1);
	Run(30);
	const FKspSceneLight Map = Light(TEXT("map"));
	TestEqual(TEXT("map: its own source"), Map.Source, 2);
	TestTrue(TEXT("map: the vacuum ambient"), Map.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Pictures(TEXT("map"), [&]()
	{
		const FKspCameraState& View = Subsystem->GetSim()->Camera();
		return FView{ View.MapPosition, View.MapRotation.Rotator(), 60.0 };
	});
	Subsystem->MutableSim()->SubmitCommand(8, 0);
	Run(30);

	// the Mun
	if (!TestTrue(TEXT("the craft resumes on the Mun"), Resume(Ashore(2, 5.0, 30.0))))
	{
		return false;
	}
	// a quarter of its month (138984 s) later or three quarters: one of them is day
	const FString MunSave = Ashore(2, 5.0, 30.0);
	TestTrue(TEXT("the craft resumes on the Mun by day"), Resume(At(MunSave, 35000.0)) && (SunHeight() > 20.0 || Resume(At(MunSave, 105000.0))));
	AddInfo(FString::Printf(TEXT("mun: the sun stands %.1f degrees high"), SunHeight()));
	const FKspSceneLight Mun = Light(TEXT("mun"));
	TestTrue(TEXT("the Mun has no air"), Mun.Ambient.Equals(Values.VacuumAmbient, 1e-6f));
	Pictures(TEXT("mun"), Beside(-25.0, -30.0, 6.0, 3.0));
	return true;
}

// the space center's picture (UKspSimSubsystem::PresentSpaceCenter): the light of its own scene file
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLightSpaceCenterTest, "KspUe5.Light.SpaceCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLightSpaceCenterTest::RunTest(const FString& Parameters)
{
	using namespace KspLightTest;
	if (!NeedsRenderer(*this) || !Extracted(*this))
	{
		return true;
	}
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("lightksc"));
	Config.ExtractionRoot = ExtractionRoot();
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Light"));
	const int32 WasOn = Switch->GetInt();
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	UKspSceneDirector* Director = TestWorld.World->GetSubsystem<UKspSceneDirector>();
	FString Error;
	FKspShellSession Session;
	Session.Config = Config;
	Session.Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness/inputs/Ships/VAB/Jumping Flea.craft"));
	IFileManager::Get().DeleteDirectory(*Config.SavesDir, false, true);
	Subsystem->PresentOverride = true;
	if (!TestTrue(TEXT("the shell starts"), Director->Start(Session, Error)))
	{
		AddError(Error);
		return false;
	}
	// a sandbox game from the main menu: core moves the space center's camera (SpaceCenterCamera2)
	TestTrue(TEXT("new game entry"), Director->Press(UKspSceneDirector::NewGame));
	FKspCareerShell* Career = Director->GetCareer();
	TestTrue(TEXT("sandbox"), Career->Press(TEXT("mode:0")));
	Career->SetName(TEXT("lightksc"));
	TestTrue(TEXT("start"), Career->Press(TEXT("create")));
	for (int32 I = 0; I < 600 && !(Director->GetState() == EKspShellState::SpaceCenter && Career->GetBarPanel()); ++I)
	{
		TestWorld.Tick(0.02f);
	}
	if (!TestTrue(TEXT("the space center"), Director->GetState() == EKspShellState::SpaceCenter))
	{
		Director->Shutdown();
		return false;
	}
	FKspShot Shot(TestWorld.World);
	for (int32 I = 0; I < 2; ++I)
	{
		Switch->Set(I, ECVF_SetByCode);
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			TestWorld.Tick(0.02f);
		}
		const UKspSceneLight* Light = Subsystem->GetSceneLight();
		TestEqual(FString::Printf(TEXT("the game's light with ksp.Light %d"), I), Light && Light->Last().IsSet(), I == 1);
		const AActor* Camera = nullptr;
		for (TActorIterator<AKspCamera> It(TestWorld.World); It; ++It)
		{
			Camera = *It;
		}
		if (!TestNotNull(TEXT("the space center's camera"), Camera))
		{
			break;
		}
		const TArray<FLinearColor> Pixels = Shot.Take(TestWorld.World, Camera->GetActorLocation(), Camera->GetActorRotation(), 60.0);
		TestTrue(TEXT("the picture is lit"), MeanLuminance(Pixels) > 0.02);
		Shot.SavePng(FPaths::Combine(ShotFolder(), I == 0 ? TEXT("space_center_before.png") : TEXT("space_center_after.png")));
	}
	Switch->Set(WasOn, ECVF_SetByCode);
	Director->Shutdown();
	return true;
}

#endif
