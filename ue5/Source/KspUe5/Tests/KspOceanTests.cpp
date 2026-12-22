// The ocean surface (WP-UE-11c) on the game's own data, from the coast to above the height where the ocean sphere is switched off. The
// craft is put at each height by rewriting the ORBIT node of its own quicksave, because the terrain's detail follows the craft: a camera
// moved away from a craft on the pad would see something no flight shows. Needs a renderer: Scripts\test.ps1 -Filter KspUe5.Ocean -Render
// Pictures go to Saved/ksp/ocean/shots and stay on this machine.
#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTerrainView.h"
#include "KspTestMaterials.h"
#include "ProceduralMeshComponent.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** The save with its first vessel on a circular equatorial orbit of Kerbin; the rest of the file unchanged. */
	FString MoveToOrbit(const FString& Save, double Sma, double MeanAnomaly)
	{
		TArray<FString> Lines;
		Save.ParseIntoArrayLines(Lines, false);
		int32 Depth = 0, VesselDepth = -1, OrbitDepth = -1;
		bool bDone = false;
		FString Last;
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			FString Key, Value;
			if (Word == TEXT("{"))
			{
				++Depth;
				if (Last == TEXT("VESSEL") && !bDone)
				{
					VesselDepth = Depth;
					bDone = true;
				}
				else if (Last == TEXT("ORBIT") && VesselDepth >= 0 && Depth == VesselDepth + 1)
				{
					OrbitDepth = Depth;
				}
			}
			else if (Word == TEXT("}"))
			{
				OrbitDepth = Depth == OrbitDepth ? -1 : OrbitDepth;
				VesselDepth = Depth == VesselDepth ? -1 : VesselDepth;
				--Depth;
			}
			else if (Word.Split(TEXT("="), &Key, &Value))
			{
				Key.TrimEndInline();
				TOptional<FString> New;
				if (Depth == OrbitDepth)
				{
					if (Key == TEXT("SMA")) { New = FString::Printf(TEXT("%.17g"), Sma); }
					else if (Key == TEXT("MNA")) { New = FString::Printf(TEXT("%.17g"), MeanAnomaly); }
					else if (Key == TEXT("REF")) { New = TEXT("1"); }
					else if (Key == TEXT("ECC") || Key == TEXT("INC") || Key == TEXT("LPE") || Key == TEXT("LAN")) { New = TEXT("0"); }
				}
				else if (Depth == VesselDepth)
				{
					if (Key == TEXT("sit")) { New = TEXT("ORBITING"); }
					else if (Key == TEXT("landed")) { New = TEXT("False"); }
					else if (Key == TEXT("landedAt") || Key == TEXT("displaylandedAt")) { New = FString(); }
				}
				if (New)
				{
					Line = Key + TEXT(" = ") + *New;
				}
			}
			Last = Word;
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	/** The angle around the body's axis in its own frame, growing eastwards (Unity x, z = UE Y, X). */
	double Longitude(const FKspBodyState& Body, const FVector& Position)
	{
		const FVector Local = Body.Rotation.UnrotateVector(Position - Body.Position);
		return FMath::Atan2(Local.X, Local.Y);
	}

	const FKspBodyState* Dominant(const FKspSim& Sim)
	{
		return Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspOceanViewsTest, "KspUe5.Ocean.Views",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspOceanViewsTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("ocean"));
	Config.ExtractionRoot = FPaths::Combine(Repo, TEXT("ue5"), TEXT("GameAssets"));
	if (!FPaths::FileExists(FPaths::Combine(Config.ExtractionRoot, TEXT("pqs"), TEXT("ocean_spheres.json"))))
	{
		AddInfo(TEXT("skipped: the ocean settings were not extracted (ue5/Tools/extract_ocean_pqs.py)"));
		return true;
	}
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	const FString Shots = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("ocean"), TEXT("shots")));
	const FString QuickSave = FPaths::Combine(Config.SavesDir, TEXT("ocean"), TEXT("quicksave.sfs"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error, PadSave;
	// Kerbal 1 has no launch clamps, whose ground contact would keep an orbiting craft "landed"
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("ocean"), FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal 1.craft")), TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	auto Run = [&](int32 Frames)
	{
		for (int32 I = 0; I < Frames && Subsystem->GetSim(); ++I)
		{
			TestWorld.Tick(0.02f);
		}
		return Subsystem->GetSim() && Subsystem->GetSim()->ActiveVessel() && Dominant(*Subsystem->GetSim());
	};
	if (!TestTrue(TEXT("the flight runs"), Run(150)))
	{
		return false;
	}
	const double PadLongitude = Longitude(*Dominant(*Subsystem->GetSim()), Subsystem->GetSim()->ActiveVessel()->RootPosition);
	FKspShot Shot(TestWorld.World);

	// one picture with the ocean and one without; the sun stands above the camera, as in KspUe5.Sky.FadeCrossover
	auto Picture = [&](const TCHAR* Name, const FVector& Camera, const FVector& Forward, const FVector& Top)
	{
		const FVector Up = (Camera - Subsystem->GetAnchor().ToWorld(Dominant(*Subsystem->GetSim())->Position)).GetSafeNormal();
		const FKspSim& Sim = *Subsystem->GetSim();
		UKspSkyView* Sky = const_cast<UKspSkyView*>(Subsystem->GetSky());
		UKspTerrainView* Terrain = const_cast<UKspTerrainView*>(Subsystem->GetTerrain());
		UKspTerrainView* Ocean = const_cast<UKspTerrainView*>(Subsystem->GetOcean());
		FKspSkyFrame Frame;
		Frame.Bodies = Sim.Bodies();
		Frame.Anchor = Subsystem->GetAnchor();
		Frame.CameraPosition = Camera;
		Frame.CameraForward = Forward;
		Frame.SunDirection = (Up + 0.6 * FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal()).GetSafeNormal();
		Frame.PlanetariumRotation = Sim.PlanetariumRotation();
		Frame.OceanFade = Sim.Ocean().PlanetOpacity;
		Sky->Update(Frame);
		const bool bOceanDrawn = Ocean && Ocean->NumQuads() > 0 && !Sky->HidesTerrain() && Sim.Ocean().PlanetOpacity < 1.0f;
		Terrain->SetHidden(Sky->HidesTerrain());
		double Luminance[2] = {};
		for (int32 Without = 0; Without < 2; ++Without)
		{
			if (Ocean)
			{
				Ocean->SetHidden(Without == 1 || !bOceanDrawn);
			}
			Luminance[Without] = MeanLuminance(Shot.Take(TestWorld.World, Camera, FRotationMatrix::MakeFromXZ(Forward, Top).Rotator(), 60.0));
			Shot.SavePng(FPaths::Combine(Shots, FString(Name) + (Without ? TEXT("_no_ocean.png") : TEXT(".png"))));
		}
		AddInfo(FString::Printf(TEXT("%s: mean luminance %.4f with the ocean, %.4f without; land fade %.3f, ocean opacity %.3f, %d terrain and %d ocean quads"),
			Name, Luminance[0], Luminance[1], Dominant(Sim)->PlanetFade, Sim.Ocean().PlanetOpacity, Terrain->NumQuads(), Ocean ? Ocean->NumQuads() : 0));
		TestTrue(FString::Printf(TEXT("%s: the picture is lit"), Name), Luminance[0] > 0.005);
		return Luminance[0];
	};

	{
		const FKspSim& Sim = *Subsystem->GetSim();
		const FKspRenderAnchor Anchor = Subsystem->GetAnchor();
		const FKspBodyState& Kerbin = *Dominant(Sim);
		const FVector Pad = Anchor.ToWorld(Sim.ActiveVessel()->RootPosition);
		const FVector Up = (Pad - Anchor.ToWorld(Kerbin.Position)).GetSafeNormal();
		const FVector North = Kerbin.Rotation.RotateVector(FVector::UpVector);
		const FVector East = FVector::CrossProduct(North, Up).GetSafeNormal() * (Longitude(Kerbin, Sim.ActiveVessel()->RootPosition + FVector::CrossProduct(North, Up) * 100000.0) > PadLongitude ? 1.0 : -1.0);
		TestTrue(TEXT("the ocean has quads at the pad"), Subsystem->GetOcean() && Subsystem->GetOcean()->NumQuads() > 0);
		// a standing view on the grass west of the space centre: over the terrain corner nearest to the wanted place
		FVector Ground = FVector::ZeroVector;
		const FVector Wanted = Pad - East * 500000.0;
		double Nearest = TNumericLimits<double>::Max();
		for (const auto& [Id, Quad] : Subsystem->GetTerrain()->GetQuads())
		{
			const FProcMeshSection* Section = Quad->GetProcMeshSection(0);
			if (!Section || FVector::Dist(Quad->Bounds.Origin, Wanted) > Quad->Bounds.SphereRadius + 200000.0)
			{
				continue;
			}
			for (const FProcMeshVertex& Corner : Section->ProcVertexBuffer)
			{
				const FVector At = Quad->GetComponentTransform().TransformPosition(Corner.Position);
				const double Off = FVector::VectorPlaneProject(At - Wanted, Up).Size();
				if (Off < Nearest)
				{
					Nearest = Off;
					Ground = At;
				}
			}
		}
		if (TestTrue(FString::Printf(TEXT("there is ground west of the pad (%.0f m off)"), Nearest / 100.0), Nearest < 20000.0))
		{
			Picture(TEXT("ground_2m"), Ground + Up * 250.0, (-East - Up * 0.1).GetSafeNormal(), Up);
			Picture(TEXT("ground_30m"), Ground + Up * 3000.0, (East - Up * 0.2).GetSafeNormal(), Up);
		}
		Picture(TEXT("ground_300m"), Pad - East * 600000.0 + Up * 30000.0, (-East - Up * 0.25).GetSafeNormal(), Up);
		Picture(TEXT("water_down_60m"), Pad + East * 200000.0 + Up * 6000.0, (East - Up * 1.5).GetSafeNormal(), Up);
		Picture(TEXT("coast_150m"), Pad + Up * 15000.0, (East - Up * 0.06).GetSafeNormal(), Up);
		// the quads are those of the craft on the pad: from 10 km up this picture sees past their outer edge
		Picture(TEXT("coast_2km"), Pad + Up * 200000.0, (East - Up * 0.35).GetSafeNormal(), Up);
		Picture(TEXT("coast_10km"), Pad + Up * 1000000.0, (East - Up * 0.8).GetSafeNormal(), Up);
		// asked for after the first pictures: until something is drawn with it a material may not have been compiled
		for (const TPair<const UKspTerrainView*, const TCHAR*>& View : { TPair<const UKspTerrainView*, const TCHAR*>(Subsystem->GetTerrain(), TEXT("M_KspGround")), { Subsystem->GetOcean(), TEXT("M_KspOcean") } })
		{
			for (const auto& [Id, Quad] : View.Key->GetQuads())
			{
				const UMaterialInterface* Used = Quad->GetMaterial(0);
				TestEqual(TEXT("the surface's material"), Used ? Used->GetMaterial()->GetName() : FString(), FString(View.Value));
				TestEqual(FString::Printf(TEXT("%s: compile errors"), View.Value), CompileErrors(Used), FString());
				break;
			}
		}
	}
	if (!TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*Subsystem->MutableSim())) || !Run(5) ||
		!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(PadSave, *QuickSave)))
	{
		return false;
	}

	const double Wanted = PadLongitude + FMath::DegreesToRadians(2.0);   // just off the space centre's coast
	double MeanAnomaly = 0.0;
	auto Orbit = [&](double AltitudeKm)
	{
		return FFileHelper::SaveStringToFile(MoveToOrbit(PadSave, 600000.0 + AltitudeKm * 1000.0, MeanAnomaly), *QuickSave) &&
			FKspSceneFlow::ResumeQuickSave(*Subsystem->MutableSim(), TEXT("ocean")) && Run(150);
	};
	if (!TestTrue(TEXT("the craft resumes in orbit"), Orbit(200.0)))
	{
		return false;
	}
	MeanAnomaly = FMath::UnwindRadians(Wanted - Longitude(*Dominant(*Subsystem->GetSim()), Subsystem->GetSim()->ActiveVessel()->RootPosition));
	for (const double AltitudeKm : { 50.0, 90.0, 110.0, 140.0, 170.0 })
	{
		if (!TestTrue(TEXT("the craft resumes in orbit"), Orbit(AltitudeKm)))
		{
			return false;
		}
		const FKspSim& Sim = *Subsystem->GetSim();
		const FKspBodyState& Kerbin = *Dominant(Sim);
		const FKspVesselState& Vessel = *Sim.ActiveVessel();
		TestTrue(FString::Printf(TEXT("the craft is at %.0f km (%.0f m)"), AltitudeKm, Vessel.Altitude), FMath::Abs(Vessel.Altitude / 1000.0 - AltitudeKm) < 2.0);
		const double Off = FMath::Abs(FMath::RadiansToDegrees(FMath::UnwindRadians(Longitude(Kerbin, Vessel.RootPosition) - Wanted)));
		TestTrue(FString::Printf(TEXT("above the coast (%.2f degrees off)"), Off), Off < 2.0);
		const FKspRenderAnchor Anchor = Subsystem->GetAnchor();
		const FVector Craft = Anchor.ToWorld(Vessel.RootPosition);
		const FVector Up = (Craft - Anchor.ToWorld(Kerbin.Position)).GetSafeNormal();
		const FVector North = Kerbin.Rotation.RotateVector(FVector::UpVector);
		const FVector Camera = Craft - Up * 3000.0;   // the craft is behind the camera
		Picture(*FString::Printf(TEXT("orbit_%.0fkm_down"), AltitudeKm), Camera, -Up, North);
		Picture(*FString::Printf(TEXT("orbit_%.0fkm_limb"), AltitudeKm), Camera, (North - Up * 0.75).GetSafeNormal(), Up);
		// PQS.cs: the sphere is off above 160 km; the quads it leaves are not to be seen
		TestEqual(FString::Printf(TEXT("terrain and ocean are drawn at %.0f km"), AltitudeKm), !Subsystem->GetSky()->HidesTerrain(), AltitudeKm < 150.0);
	}
	Subsystem->StopSim();
	return true;
}

#endif
