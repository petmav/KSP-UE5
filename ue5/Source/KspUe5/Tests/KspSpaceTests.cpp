// WP-UE-61: asteroids and comets as the shell draws them.
#include "CoreMinimal.h"
#include "KspDebug.h"
#include "KspInputDevice.h"
#include "KspMapView.h"
#include "KspSimSubsystem.h"
#include "KspSpaceObjects.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspView.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSpaceObjectBodyTest, "KspUe5.Space.Asteroid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspSpaceObjectBodyTest::RunTest(const FString&)
{
	FKspTestWorld World;
	UKspSimSubsystem* Shell = World.World->GetSubsystem<UKspSimSubsystem>();
	ON_SCOPE_EXIT { Shell->StopSim(); };
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("space_asteroid"));
	const FString Assets = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	if (!FPaths::FileExists(FPaths::Combine(Assets, TEXT("space_objects"), TEXT("prefabs.cfg"))))
	{
		AddWarning(TEXT("no space_objects/prefabs.cfg (ue5/Tools/extract_space_objects.py): core builds no body, nothing checked"));
		return true;
	}
	Config.ExtractionRoot = Assets;
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IFileManager::Get().DeleteDirectory(*Config.SavesDir, false, true);
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	FString Error;
	if (!Shell->StartSandboxFlight(Config, TEXT("space_asteroid"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(Error);
		return false;
	}
	Shell->FixedFrameDt = 0.02;
	Shell->PresentOverride = true;
	const auto Step = [&World, Shell](int32 Frames)
	{
		for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
		{
			World.Tick(0.02f);
		}
	};
	Step(150);
	const auto Tap = [Shell, &Step](const FKey& Key)
	{
		Shell->GetInputDevice()->KeyDown(Key);
		Step(2);
		Shell->GetInputDevice()->KeyUp(Key);
		Step(30);
	};
	// the unloaded ones are on the map as core reports them
	Tap(EKeys::M);
	const TSharedPtr<SKspMapView> Map = Shell->GetMapView();
	TestTrue(TEXT("the map shows space objects"), Map && Map->Nodes().ContainsByPredicate([](const FKspMapNode& N) { return N.Sprite == TEXT("OrbitIcons_SpaceObj"); }));
	Tap(EKeys::M);

	// the game spawns its own asteroids (ScenarioDiscoverableObjects); the craft is taken to one of them
	int32 Index = INDEX_NONE;
	for (int32 Try = 0; Try < 2000 && Index == INDEX_NONE; Try += 20)
	{
		Step(20);
		Index = Shell->GetSim()->Vessels().IndexOfByPredicate([](const FKspVesselState& V)
			{ return V.VesselType == KspVesselType::SpaceObject; });
	}
	if (!TestTrue(TEXT("an asteroid was spawned"), Index != INDEX_NONE))
	{
		return false;
	}
	const int32 RockId = Shell->GetSim()->Vessels()[Index].Id;
	const FKspConsoleReply Reply = FKspDebug::Execute(*Shell->MutableSim(), FString::Printf(TEXT("/rendezvous %d 0 -150 0 0 0 0"), Index));
	AddInfo(FString::Printf(TEXT("rendezvous with vessel %d: %s"), RockId, *Reply.Text));
	uint32 PartId = 0;
	for (int32 Try = 0; Try < 2000 && !PartId; Try += 20)
	{
		Step(20);
		for (const FKspPartState& Part : Shell->GetSim()->Parts())
		{
			if (Part.VesselId == RockId && Shell->GetSpaceObjects() && Shell->GetSpaceObjects()->Body(Part.Id))
			{
				PartId = Part.Id;
			}
		}
	}
	if (!TestTrue(TEXT("the loaded asteroid has its body"), PartId != 0))
	{
		return false;
	}
	UProceduralMeshComponent* Body = Shell->GetSpaceObjects()->Body(PartId);
	const FProcMeshSection* Section = Body->GetProcMeshSection(0);
	TestTrue(TEXT("a mesh"), Section && Section->ProcVertexBuffer.Num() > 100 && Section->ProcIndexBuffer.Num() > 300);
	TestTrue(TEXT("it is drawn"), Body->IsVisible() && !Body->GetOwner()->IsHidden());
	// metres in size, not a re-creation at another scale
	const double Radius = Body->Bounds.SphereRadius / 100.0;
	TestTrue(FString::Printf(TEXT("its size is an asteroid's (%.1f m)"), Radius), Radius > 1.0 && Radius < 100.0);
	TInlineComponentArray<UStaticMeshComponent*> Meshes(Body->GetOwner());
	for (const UStaticMeshComponent* Mesh : Meshes)
	{
		TestFalse(TEXT("the part model's stand-in is not drawn"), Mesh->IsVisible());
	}
	const UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Body->GetMaterial(0));
	if (TestNotNull(TEXT("its material"), Look))
	{
		UTexture* Low = nullptr;
		Look->GetTextureParameterValue(FName(TEXT("LowTex")), Low);
		TestTrue(TEXT("the game's texture"), Low && Low->GetFName() != FName(TEXT("T_KspWhite")) && Low->GetOutermost() == GetTransientPackage());
	}
	Step(100);
	if (FApp::CanEverRender())
	{
		// from between the camera and the sun's side, far enough to see the whole body
		const FVector Centre = Body->Bounds.Origin;
		const FVector Out = (Shell->GetSim()->SunDirection() + FVector(0.5, 0.4, 0.3)).GetSafeNormal();
		const FVector At = Centre + Out * Body->Bounds.SphereRadius * 3.0;
		FKspShot Shot(World.World);
		Shot.Take(World.World, At, (Centre - At).Rotation(), 60.0f);
		Shot.SavePng(FPaths::ProjectSavedDir() / TEXT("Space") / TEXT("asteroid.png"));
		// with the craft beside it
		const FVector Ship = Shell->GetAnchor().ToWorld(Shell->GetSim()->ActiveVessel()->Com);
		const FVector Beside = (Ship + Centre) * 0.5;
		const FVector Side = FVector::CrossProduct((Ship - Centre).GetSafeNormal(), Out).GetSafeNormal();
		const FVector From = Beside + (Side * 0.8 + Out * 0.4).GetSafeNormal() * FVector::Dist(Ship, Centre) * 1.1;
		Shot.Take(World.World, From, (Beside - From).Rotation(), 60.0f);
		Shot.SavePng(FPaths::ProjectSavedDir() / TEXT("Space") / TEXT("asteroid_and_craft.png"));
	}
	return true;
}

#endif
