// Automation tests of the sky (WP-UE-12). KspUe5.Sky.Build and .Missing run headless; .MunDisc and .FadeCrossover read rendered
// pixels back and need a renderer: Scripts\test.ps1 -Filter KspUe5.Sky -Render
#include "CoreMinimal.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTerrainView.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "StaticMeshResources.h"
#include "TextureResource.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr int32 MunIndex = 2;
	constexpr double MunRadius = 200000.0;

	FString AssetRoot()
	{
		return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
	}

	/** Reads what a camera sees as linear scene colour. */
	struct FKspShot
	{
		ASceneCapture2D* Actor = nullptr;
		UTextureRenderTarget2D* Target = nullptr;
		bool bWarm = false;
		static constexpr int32 Width = 1280, Height = 720;

		FKspShot(UWorld* World)
		{
			Target = NewObject<UTextureRenderTarget2D>();
			Target->AddToRoot();
			Target->RenderTargetFormat = RTF_RGBA16f;
			Target->InitAutoFormat(Width, Height);
			Actor = World->SpawnActor<ASceneCapture2D>();
			USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
			Capture->TextureTarget = Target;
			Capture->CaptureSource = SCS_SceneColorHDR;
			Capture->bCaptureEveryFrame = false;
			Capture->bCaptureOnMovement = false;
			Capture->bAlwaysPersistRenderingState = true;
		}

		~FKspShot() { Target->RemoveFromRoot(); }

		TArray<FLinearColor> Take(UWorld* World, const FVector& Location, const FRotator& Rotation, double VerticalFov)
		{
			USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
			Actor->SetActorLocationAndRotation(Location, Rotation);
			Capture->FOVAngle = float(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(VerticalFov) * 0.5) * Width / Height)));
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
			World->SendAllEndOfFrameUpdates();
			FlushRenderingCommands();
			// the first captures of a new view lack the atmosphere tables and streamed data: warm up, then read
			// a material's shaders are compiled when a draw first asks for them: draw, wait, then draw what is read
			for (int32 I = 0; I < (bWarm ? 2 : 8); ++I)
			{
				Capture->CaptureScene();
				FlushRenderingCommands();
				if (GShaderCompilingManager)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
			}
			bWarm = true;
			TArray<FLinearColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
			return Pixels;
		}
	};

	double MeanLuminance(const TArray<FLinearColor>& Pixels)
	{
		double Sum = 0.0;
		for (const FLinearColor& P : Pixels)
		{
			Sum += 0.2126 * P.R + 0.7152 * P.G + 0.0722 * P.B;
		}
		return Pixels.IsEmpty() ? 0.0 : Sum / Pixels.Num();
	}

	bool NeedsRenderer(FAutomationTestBase& Test)
	{
		if (FApp::CanEverRender())
		{
			return true;
		}
		Test.AddInfo(TEXT("skipped: no renderer (-nullrhi). Run Scripts\\test.ps1 -Filter KspUe5.Sky -Render"));
		return false;
	}

	void Show(const AActor* Actor, bool bShow)
	{
		if (Actor)
		{
			const_cast<AActor*>(Actor)->SetActorHiddenInGame(!bShow);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyBuildTest, "KspUe5.Sky.Build",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyBuildTest::RunTest(const FString& Parameters)
{
	FKspTestWorld TestWorld;
	UKspSkyView* Sky = NewObject<UKspSkyView>();
	Sky->AddToRoot();
	Sky->Init(TestWorld.World, AssetRoot(), KspTestPaths::RepoRoot());
	AddInfo(FString::Printf(TEXT("sky: %s"), *Sky->DescribeStats()));
	for (int32 Id = 0; Id < 17; ++Id)
	{
		TestNotNull(*FString::Printf(TEXT("body %d has a scaled actor"), Id), Sky->FindBody(Id));
	}
	TestNotNull(TEXT("the sky cube exists"), Sky->GetSkyCube());
	TestEqual(TEXT("no file of the extraction failed"), Sky->GetAssets()->NumFailures(), 0);
	TestEqual(TEXT("six faces of the GalaxyCube"), Sky->GetAssets()->GalaxyNodes().Num(), 6);
	TestEqual(TEXT("daytimeFadeLimit is the serialized one"), Sky->GetAssets()->GalaxyParams().DaytimeFadeLimit, 500.0f);
	const FKspBodyAtmosphere* Kerbin = Sky->GetAssets()->Atmosphere(1);
	if (TestNotNull(TEXT("Kerbin's atmosphere data"), Kerbin))
	{
		TestTrue(TEXT("Kerbin's sea level pressure is 1 atm"), FMath::IsNearlyEqual(Kerbin->PressureAtm(0.0), 1.0, 1e-4));
		TestEqual(TEXT("no pressure above the atmosphere"), Kerbin->PressureAtm(70000.0), 0.0);
	}

	// the impostor distance: identity to 60,000 km, then continuous, increasing and inside the sky cube
	double Last = 0.0;
	bool bMonotonic = true, bBounded = true;
	for (double D = 1000.0; D < 2.0e11; D *= 1.01)
	{
		const double Out = KspSky::ImpostorDistance(D);
		bMonotonic &= Out > Last;
		bBounded &= Out <= D && Out < KspSky::SkyHalfSizeM;
		Last = Out;
	}
	TestTrue(TEXT("impostor distance increases"), bMonotonic);
	TestTrue(TEXT("impostor distance stays below the sky cube"), bBounded);

	// GalaxyCubeControl: the stars are black by day at sea level and full above the atmosphere without glare
	const KspSky::FGalaxyParams& P = Sky->GetAssets()->GalaxyParams();
	TestEqual(TEXT("noon at sea level"), KspSky::GalaxyColor(P, KspSky::GalaxyAirFade(P, 1.0, 0.0)).R, 0.0f);
	TestEqual(TEXT("vacuum"), KspSky::GalaxyColor(P, KspSky::GalaxyAirFade(P, 0.0, 0.0)).R, 1.0f);
	TestTrue(TEXT("night at sea level keeps the air fade only"), FMath::IsNearlyEqual(KspSky::GalaxyAirFade(P, 1.0, 180.0), P.AtmosFadeLimit, 1e-6f));
	// Sun.LateUpdate: full light by day, none at night
	TestEqual(TEXT("sun overhead"), KspSky::SunHorizonFactor(600000.0, 0.0, 1.0), 1.0f);
	TestEqual(TEXT("sun below"), KspSky::SunHorizonFactor(600000.0, 0.0, -1.0), 0.0f);
	Sky->Clear();
	Sky->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyMissingTest, "KspUe5.Sky.Missing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyMissingTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("no extracted game assets"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FKspTestWorld TestWorld;
	UKspSkyView* Sky = NewObject<UKspSkyView>();
	Sky->AddToRoot();
	Sky->Init(TestWorld.World, FPaths::Combine(AssetRoot(), TEXT("no_such_directory")), KspTestPaths::RepoRoot());
	FKspBodyState Body;
	Body.Id = 1;
	Body.Flags = KspBodyFlag::Dominant;
	Body.Radius = 600000.0;
	FKspSkyFrame Frame;
	Frame.Bodies = MakeArrayView(&Body, 1);
	Frame.CameraPosition = FVector(0.0, 0.0, 60010000.0);
	Frame.SunDirection = FVector(0.0, 0.0, -1.0);   // midnight under the camera
	Sky->Update(Frame);
	TestNull(TEXT("no scaled actor"), Sky->FindBody(1));
	TestNull(TEXT("no sky cube"), Sky->GetSkyCube());
	TestEqual(TEXT("the sunlight still works"), Sky->SunFactor(), 0.0f);   // the sun is on the other side of the planet
	Sky->Clear();
	Sky->RemoveFromRoot();
	return true;
}

// The Mun at known distances, on both sides of the 60,000 km shell: the rendered disc against the mesh's own vertices projected
// through the same camera, and against the sphere of the Mun's radius (the spike's method).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyMunDiscTest, "KspUe5.Sky.MunDisc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyMunDiscTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FKspTestWorld TestWorld;
	UKspSkyView* Sky = NewObject<UKspSkyView>();
	Sky->AddToRoot();
	Sky->Init(TestWorld.World, AssetRoot(), KspTestPaths::RepoRoot());
	FKspShot Shot(TestWorld.World);

	struct FCase
	{
		double DistanceM, Fov;
	};
	// 12,000 km as the spike; 200,000 km is beyond the shell start, drawn nearer and smaller
	for (const FCase& Case : { FCase{ 12.0e6, 10.0 }, FCase{ 2.0e8, 0.6 } })
	{
		FKspBodyState Mun;
		Mun.Id = MunIndex;
		Mun.Radius = MunRadius;
		Mun.Position = FVector(Case.DistanceM * 100.0, 0.0, 0.0);
		FKspSkyFrame Frame;
		Frame.Bodies = MakeArrayView(&Mun, 1);
		Frame.Anchor.bValid = true;
		Frame.VerticalFov = Case.Fov;
		Frame.SunDirection = FVector(-1.0, 0.0, 0.0);   // behind the camera: the whole disc is lit
		Sky->Update(Frame);
		Show(Sky->GetSkyCube(), false);
		const TArray<FLinearColor> Pixels = Shot.Take(TestWorld.World, FVector::ZeroVector, FRotator::ZeroRotator, Case.Fov);
		if (!TestEqual(TEXT("pixels read"), Pixels.Num(), FKspShot::Width * FKspShot::Height))
		{
			return false;
		}
		int32 MinX = FKspShot::Width, MaxX = -1, MinY = FKspShot::Height, MaxY = -1;
		int64 Lit = 0;
		for (int32 Y = 0; Y < FKspShot::Height; ++Y)
		{
			for (int32 X = 0; X < FKspShot::Width; ++X)
			{
				const FLinearColor& P = Pixels[Y * FKspShot::Width + X];
				if (P.R + P.G + P.B > 0.02f)
				{
					MinX = FMath::Min(MinX, X);
					MaxX = FMath::Max(MaxX, X);
					MinY = FMath::Min(MinY, Y);
					MaxY = FMath::Max(MaxY, Y);
					++Lit;
				}
			}
		}
		// the geometry: every vertex of the mesh, placed as the component places it, through the same pinhole
		const AActor* Actor = Sky->FindBody(MunIndex);
		const UStaticMeshComponent* Component = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		if (!TestNotNull(TEXT("the Mun has a mesh"), Component ? Component->GetStaticMesh().Get() : nullptr))
		{
			return false;
		}
		const FPositionVertexBuffer& Vertices = Component->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
		const double Focal = FKspShot::Height * 0.5 / FMath::Tan(FMath::DegreesToRadians(Case.Fov) * 0.5);
		FBox2D Box(ForceInit);
		double RadiusSum = 0.0;
		for (uint32 V = 0; V < Vertices.GetNumVertices(); ++V)
		{
			const FVector World = Component->GetComponentTransform().TransformPosition(FVector(Vertices.VertexPosition(V)));
			RadiusSum += (World - Actor->GetActorLocation()).Size();
			Box += FVector2D(FKspShot::Width * 0.5 + Focal * World.Y / World.X, FKspShot::Height * 0.5 - Focal * World.Z / World.X);
		}
		const double Wide = MaxX - MinX + 1, High = MaxY - MinY + 1;
		const double Sphere = KspSky::DiscDiameterPx(MunRadius, Case.DistanceM, Case.Fov, FKspShot::Height);
		const double ByArea = 2.0 * FMath::Sqrt(double(Lit) / UE_DOUBLE_PI);
		const double DrawnM = Actor->GetActorLocation().Size() / 100.0;
		// the game's Mun mesh is relief around the body: its mean radius, scaled back from the shell to the true distance
		const double MeshRadius = RadiusSum / Vertices.GetNumVertices() / 100.0 * (Case.DistanceM / DrawnM);
		const double MeshSphere = KspSky::DiscDiameterPx(MeshRadius, Case.DistanceM, Case.Fov, FKspShot::Height);
		AddInfo(FString::Printf(TEXT("Mun at %.0f km (drawn at %.0f km), fov %.2f: disc %.0f x %.0f px, by area %.2f px; mesh vertices %.2f x %.2f px; sphere of the mesh's mean radius %.1f km %.2f px; sphere of 200 km %.2f px"),
			Case.DistanceM / 1000.0, DrawnM / 1000.0, Case.Fov, Wide, High, ByArea, Box.GetSize().X, Box.GetSize().Y, MeshRadius / 1000.0, MeshSphere, Sphere));
		TestTrue(TEXT("disc width within 1 px of the mesh"), FMath::Abs(Wide - Box.GetSize().X) <= 1.0);
		TestTrue(TEXT("disc height within 1 px of the mesh"), FMath::Abs(High - Box.GetSize().Y) <= 1.0);
		TestTrue(TEXT("disc diameter within 1 px of the sphere of the mesh's mean radius"), FMath::Abs(ByArea - MeshSphere) <= 1.0);
	}
	Sky->Clear();
	Sky->RemoveFromRoot();
	return true;
}

// The planet fade from the PQS terrain to Kerbin's scaled sphere with the camera held still: the mean luminance of the view as the
// fade runs from 0 to 1 in steps of 0.01, with both switches (sphere appears, terrain goes) inside the sweep.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyFadeTest, "KspUe5.Sky.FadeCrossover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyFadeTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("sky"));
	Config.ExtractionRoot = AssetRoot();
	const FString Craft = FPaths::Combine(Repo, TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	{
		FKspTestWorld TestWorld;
		UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
		FString Error;
		if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
			!Subsystem->StartSandboxFlight(Config, TEXT("sky"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
			return false;
		}
		Subsystem->FixedFrameDt = 0.02;
		Subsystem->PresentOverride = true;
		for (int32 Frame = 0; Frame < 5 && Subsystem->GetSim(); ++Frame)
		{
			TestWorld.Tick(0.02f);
		}
		const FKspSim* Sim = Subsystem->GetSim();
		UKspSkyView* Sky = const_cast<UKspSkyView*>(Subsystem->GetSky());
		UKspTerrainView* Terrain = const_cast<UKspTerrainView*>(Subsystem->GetTerrain());
		const FKspVesselState* Vessel = Sim ? Sim->ActiveVessel() : nullptr;
		if (!TestNotNull(TEXT("the sim runs"), Sim) || !TestNotNull(TEXT("sky"), Sky) || !TestNotNull(TEXT("terrain"), Terrain) ||
			!TestNotNull(TEXT("vessel"), Vessel))
		{
			return false;
		}
		const FKspBodyState* Kerbin = Sim->Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
		if (!TestNotNull(TEXT("Kerbin"), Kerbin))
		{
			return false;
		}
		const FKspRenderAnchor Anchor = Subsystem->GetAnchor();
		const FVector Centre = Anchor.ToWorld(Kerbin->Position);
		const FVector Up = (Anchor.ToWorld(Vessel->RootPosition) - Centre).GetSafeNormal();
		FKspShot Shot(TestWorld.World);

		// two altitudes: inside the atmosphere looking straight down, and at the altitude where the fade ends looking at the limb
		struct FView
		{
			double AltitudeM, PitchFromDown;
		};
		for (const FView& View : { FView{ 40000.0, 0.0 }, FView{ 110000.0, 40.0 } })
		{
			const FVector Camera = Centre + Up * ((Kerbin->Radius + View.AltitudeM) * 100.0);
			const FVector Side = FVector::CrossProduct(Up, FVector::RightVector).GetSafeNormal();
			const FVector Forward = FQuat(Side, FMath::DegreesToRadians(View.PitchFromDown)).RotateVector(-Up);
			FKspSkyFrame Frame;
			Frame.Bodies = Sim->Bodies();
			Frame.Anchor = Anchor;
			Frame.CameraPosition = Camera;
			Frame.CameraForward = Forward;
			Frame.SunDirection = Up;   // noon at the point below the camera
			Frame.PlanetariumRotation = Sim->PlanetariumRotation();
			TArray<double> Luminance;
			for (int32 Step = 0; Step <= 100; ++Step)
			{
				Sky->PlanetFadeOverride = float(Step) / 100.0f;
				Sky->Update(Frame);
				Terrain->SetHidden(Sky->HidesTerrain());
				Show(Sky->GetSkyCube(), false);   // no stars: only the planet and its air
				Luminance.Add(MeanLuminance(Shot.Take(TestWorld.World, Camera, Forward.Rotation(), 60.0)));
			}
			FString Series;
			for (int32 I = 0; I <= 100; I += 10)
			{
				Series += FString::Printf(TEXT(" %.4f"), Luminance[I]);
			}
			AddInfo(FString::Printf(TEXT("fade series at %.0f km (fade 0, 0.1 .. 1):%s; before the last %.4f"), View.AltitudeM / 1000.0, *Series, Luminance[99]));
			const double Scale = FMath::Max(Luminance[0], Luminance.Last());
			double MaxStep = 0.0;
			int32 At = 0;
			for (int32 I = 1; I < Luminance.Num(); ++I)
			{
				const double Step = FMath::Abs(Luminance[I] - Luminance[I - 1]) / Scale;
				if (Step > MaxStep)
				{
					MaxStep = Step;
					At = I;
				}
			}
			AddInfo(FString::Printf(TEXT("fade at %.0f km: mean luminance %.4f (terrain) to %.4f (scaled), largest step %.3f%% at fade %.2f; first and last steps %.3f%% / %.3f%%"),
				View.AltitudeM / 1000.0, Luminance[0], Luminance.Last(), MaxStep * 100.0, At / 100.0,
				FMath::Abs(Luminance[1] - Luminance[0]) / Scale * 100.0, FMath::Abs(Luminance.Last() - Luminance[Luminance.Num() - 2]) / Scale * 100.0));
			TestTrue(TEXT("the planet is lit in both presentations"), Luminance[0] > 0.01 && Luminance.Last() > 0.01);
			TestTrue(TEXT("no luminance step of 2% or more"), MaxStep < 0.02);
		}
		Sky->PlanetFadeOverride.Reset();
		Subsystem->StopSim();
	}
	return true;
}

// Map view on the launch pad, as the player enters it (M): the camera is outside the dominant body and the body is on screen where the
// camera sees it (pixels change when its actor is hidden).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyMapViewTest, "KspUe5.Sky.MapView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyMapViewTest::RunTest(const FString& Parameters)
{
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("skymap"));
	Config.ExtractionRoot = AssetRoot();
	const FString Craft = FPaths::Combine(Repo, TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error;
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("skymap"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	int32 Frame = 0;
	Subsystem->InputSource = [&Frame](FKspInputFrame& Input)
	{
		Input.ScreenWidth = 1280;
		Input.ScreenHeight = 720;
		if (Frame == 100)
		{
			Input.KeysDown.Add(109);   // UnityEngine.KeyCode.M
		}
		return true;
	};
	for (; Frame < 130 && Subsystem->GetSim(); ++Frame)
	{
		TestWorld.Tick(0.02f);
	}
	const FKspSim* Sim = Subsystem->GetSim();
	const UKspSkyView* Sky = Subsystem->GetSky();
	if (!TestNotNull(TEXT("the sim runs"), Sim) || !TestNotNull(TEXT("sky"), Sky) || !TestTrue(TEXT("the map is shown"), Sim->Camera().bMapValid))
	{
		return false;
	}
	const AActor* Kerbin = Sky->FindBody(1);
	const FKspVesselState* Vessel = Sim->ActiveVessel();
	if (!TestNotNull(TEXT("Kerbin's actor"), Kerbin) || !TestNotNull(TEXT("vessel"), Vessel))
	{
		return false;
	}
	const FVector Camera = Sim->Camera().MapPosition;
	const FQuat Rotation = Sim->Camera().MapRotation;
	const FVector VesselAt = Vessel->Com / KspSky::ScaledSpaceFactor;
	const FVector ToKerbin = Kerbin->GetActorLocation() - Camera;
	// scaled units (100 Unreal units each): Kerbin's radius is 100
	AddInfo(FString::Printf(TEXT("map: camera %.1f units from Kerbin's centre, %.1f from the vessel, vessel %.1f from the centre; view . to-centre %.3f; view . vessel-up %.3f; Kerbin hidden %d, scale %.1f"),
		ToKerbin.Size() / 100.0, (Camera - VesselAt).Size() / 100.0, VesselAt.Size() / 100.0, FVector::DotProduct(Rotation.GetForwardVector(), ToKerbin.GetSafeNormal()),
		FVector::DotProduct(Rotation.GetForwardVector(), VesselAt.GetSafeNormal()), Kerbin->IsHidden() ? 1 : 0, Kerbin->GetActorScale3D().X));
	// core places the map camera as MapView.Start does (MapView.cs:296-304): outside the body, so there is a picture to check
	if (!TestTrue(TEXT("the map camera is outside Kerbin"), ToKerbin.Size() / 100.0 > Kerbin->GetActorScale3D().X))
	{
		Subsystem->StopSim();
		return false;
	}
	TestFalse(TEXT("Kerbin is not hidden"), Kerbin->IsHidden());
	// the atmosphere shell lies wholly above the surface (AtmosphereFromGround.cs:132): at the planet's own radius the two cut
	// through each other and pale angular patches lie over the map
	TArray<UStaticMeshComponent*> Meshes;
	Kerbin->GetComponents(Meshes);
	if (!TestEqual(TEXT("Kerbin has the planet and the shell"), Meshes.Num(), 2))
	{
		Subsystem->StopSim();
		return false;
	}
	auto Extent = [](const UStaticMeshComponent* C) { return C->GetStaticMesh()->GetBounds().BoxExtent.GetMax() * C->GetComponentScale().X; };
	AddInfo(FString::Printf(TEXT("map: planet mesh half extent %.2f units, shell %.2f"), Extent(Meshes[0]) / 100.0, Extent(Meshes[1]) / 100.0));
	TestTrue(TEXT("the shell is outside the highest surface"), Extent(Meshes[1]) > Extent(Meshes[0]) * 1.01);
	if (NeedsRenderer(*this))
	{
		FKspShot Shot(TestWorld.World);
		const TArray<FLinearColor> With = Shot.Take(TestWorld.World, Camera, Rotation.Rotator(), 60.0);
		Show(Kerbin, false);
		const TArray<FLinearColor> Without = Shot.Take(TestWorld.World, Camera, Rotation.Rotator(), 60.0);
		Show(Kerbin, true);
		int64 Changed = 0;
		for (int32 I = 0; I < With.Num() && I < Without.Num(); ++I)
		{
			Changed += (FMath::Abs(With[I].R - Without[I].R) + FMath::Abs(With[I].G - Without[I].G) + FMath::Abs(With[I].B - Without[I].B)) > 0.01f ? 1 : 0;
		}
		const double Share = With.IsEmpty() ? 0.0 : double(Changed) / With.Num();
		AddInfo(FString::Printf(TEXT("map: hiding Kerbin changes %.1f%% of the pixels"), Share * 100.0));
		TestTrue(TEXT("Kerbin covers part of the map view"), Share > 0.05);
		// what the shell adds is smooth over the picture; where it cuts the surface its light stops at sharp edges
		Meshes[1]->SetVisibility(false);
		const TArray<FLinearColor> NoShell = Shot.Take(TestWorld.World, Camera, Rotation.Rotator(), 60.0);
		Meshes[1]->SetVisibility(true);
		int64 Lit = 0, Edges = 0;
		auto Added = [&With, &NoShell](int32 I) { return With[I].B - NoShell[I].B; };
		for (int32 Y = 0; Y < FKspShot::Height; ++Y)
		{
			for (int32 X = 1; X < FKspShot::Width; ++X)
			{
				const int32 I = Y * FKspShot::Width + X;
				if (I >= With.Num() || I >= NoShell.Num() || Without.Num() <= I)
				{
					continue;
				}
				// over the planet only (its limb against the sky is an edge of its own)
				auto OnPlanet = [&](int32 K) { return FMath::Abs(With[K].R - Without[K].R) + FMath::Abs(With[K].G - Without[K].G) > 0.01f; };
				if (!OnPlanet(I) || !OnPlanet(I - 1))
				{
					continue;
				}
				Lit += Added(I) > 0.02f ? 1 : 0;
				// a hard edge loses more than half of the light in one pixel; the rim's own brightening towards the limb does not
				const float Step = FMath::Abs(Added(I) - Added(I - 1));
				Edges += Step > 0.02f && Step > 0.5f * FMath::Max(Added(I), Added(I - 1)) ? 1 : 0;
			}
		}
		const double EdgeShare = double(Edges) / double(FKspShot::Width * FKspShot::Height);
		AddInfo(FString::Printf(TEXT("map: the shell lights %lld pixels over the planet, %lld sharp steps (%.4f %% of the picture)"), Lit, Edges, EdgeShare * 100.0));
		TestTrue(TEXT("no sharp steps of the shell's light over the planet"), EdgeShare < 0.0005);
		{
			Meshes[1]->SetWorldScale3D(Meshes[1]->GetComponentScale() / 1.025);
			const TArray<FLinearColor> Small = Shot.Take(TestWorld.World, Camera, Rotation.Rotator(), 60.0);
			Meshes[1]->SetWorldScale3D(Meshes[1]->GetComponentScale() * 1.025);
			int64 N = 0;
			for (int32 I = 1; I < Small.Num() && I < NoShell.Num(); ++I)
			{
				auto OnPlanet = [&](int32 K) { return FMath::Abs(With[K].R - Without[K].R) + FMath::Abs(With[K].G - Without[K].G) > 0.01f; };
				const float A = Small[I].B - NoShell[I].B, B = Small[I - 1].B - NoShell[I - 1].B, Step = FMath::Abs(A - B);
				N += I % FKspShot::Width && OnPlanet(I) && OnPlanet(I - 1) && Step > 0.02f && Step > 0.5f * FMath::Max(A, B) ? 1 : 0;
			}
			AddInfo(FString::Printf(TEXT("map: control, shell at the planet's radius: %lld sharp steps"), N));
			TestTrue(TEXT("the measure sees a shell that cuts the surface"), double(N) / double(FKspShot::Width * FKspShot::Height) >= 0.0005);
		}
	}
	Subsystem->StopSim();
	return true;
}

// The ground keeps core's colour under a low sun: the mean colour of the pad's terrain seen from 30 m is the same with the atmosphere
// as without it (over that distance the air itself adds next to nothing).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSkyGroundTest, "KspUe5.Sky.GroundColor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSkyGroundTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("skyground"));
	Config.ExtractionRoot = AssetRoot();
	const FString Craft = FPaths::Combine(Repo, TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error;
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("skyground"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	for (int32 Frame = 0; Frame < 5 && Subsystem->GetSim(); ++Frame)
	{
		TestWorld.Tick(0.02f);
	}
	const FKspSim* Sim = Subsystem->GetSim();
	const UKspSkyView* Sky = Subsystem->GetSky();
	const FKspVesselState* Vessel = Sim ? Sim->ActiveVessel() : nullptr;
	const AActor* Air = Sky ? Sky->GetAtmosphereActor() : nullptr;
	if (!TestNotNull(TEXT("vessel"), Vessel) || !TestNotNull(TEXT("atmosphere"), Air))
	{
		return false;
	}
	const FKspBodyState* Kerbin = Sim->Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
	if (!TestNotNull(TEXT("Kerbin"), Kerbin))
	{
		return false;
	}
	const FVector At = Subsystem->GetAnchor().ToWorld(Vessel->RootPosition);
	const FVector Up = (At - Subsystem->GetAnchor().ToWorld(Kerbin->Position)).GetSafeNormal();
	// 500 m to the side of the craft, 30 m up, looking down
	const FVector Side = FVector::CrossProduct(Up, FVector::RightVector).GetSafeNormal();
	const FVector Camera = At + Up * 3000.0 + Side * 50000.0;
	FKspShot Shot(TestWorld.World);
	auto Mean = [&](bool bAir)
	{
		USkyAtmosphereComponent* Component = Air->FindComponentByClass<USkyAtmosphereComponent>();
		Component->SetVisibility(bAir);
		FLinearColor Sum(0.0f, 0.0f, 0.0f, 0.0f);
		const TArray<FLinearColor> Pixels = Shot.Take(TestWorld.World, Camera, (-Up).Rotation(), 40.0);
		for (const FLinearColor& P : Pixels)
		{
			Sum += P;
		}
		return Sum * (1.0f / FMath::Max(1, Pixels.Num()));
	};
	const FLinearColor With = Mean(true), Without = Mean(false);
	const double SunUp = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Up, Sim->SunDirection())));
	AddInfo(FString::Printf(TEXT("ground: sun %.1f degrees from the zenith; with air r %.4f g %.4f b %.4f, without r %.4f g %.4f b %.4f"),
		SunUp, With.R, With.G, With.B, Without.R, Without.G, Without.B));
	TestTrue(TEXT("the ground is lit"), Without.G > 0.01f);
	TestTrue(TEXT("red / green unchanged within 5%"), FMath::Abs((With.R / With.G) / (Without.R / Without.G) - 1.0f) < 0.05f);
	TestTrue(TEXT("blue / green unchanged within 5%"), FMath::Abs((With.B / With.G) / (Without.B / Without.G) - 1.0f) < 0.05f);
	Subsystem->StopSim();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
