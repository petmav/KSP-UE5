// WP-UE-64: the worlds in the shell. The ground and water materials of all bodies against the extracted files, the ground around the space
// center in its scene, and pictures of a landing and of a low orbit on five bodies. Needs a renderer for all but the first:
// Scripts\test.ps1 -Filter KspUe5.Worlds -Render. Pictures go to Saved/Shots/wpue64 and stay on this machine.
#include "Components/SkyAtmosphereComponent.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "KspCamera.h"
#include "KspCareerShell.h"
#include "KspSceneDirector.h"
#include "KspSceneFlow.h"
#include "KspScatterView.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyAssets.h"
#include "KspSkyView.h"
#include "KspSurfaceMaterials.h"
#include "KspTerrainView.h"
#include "KspTestMaterials.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"
#include "RenderTransform.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspWorldsTest
{
	FString ExtractionRoot()
	{
		return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
	}

	FString ShotFolder()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue64")));
	}

	bool Extracted(FAutomationTestBase& Test)
	{
		if (FPaths::FileExists(FPaths::Combine(ExtractionRoot(), TEXT("pqs"), TEXT("Mun.json"))))
		{
			return true;
		}
		Test.AddInfo(TEXT("skipped: the ground of the bodies was not extracted (ue5/Tools/extract_ground_pqs.py)"));
		return false;
	}

	TSharedPtr<FJsonObject> Json(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		FFileHelper::LoadFileToString(Text, *FPaths::Combine(ExtractionRoot(), File));
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out);
		return Out;
	}

	/** The file of the material in a role of the body's sphere. */
	FString RoleFile(const FString& Body, const FString& GameObject, const FString& Field)
	{
		const TSharedPtr<FJsonObject> Doc = Json(FPaths::Combine(TEXT("pqs"), Body + TEXT(".json")));
		if (Doc)
		{
			for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("roles")))
			{
				const TSharedPtr<FJsonObject>& Role = Value->AsObject();
				if (Role->GetStringField(TEXT("gameObject")) == GameObject && Role->GetStringField(TEXT("field")) == Field)
				{
					return Role->GetStringField(TEXT("file"));
				}
			}
		}
		return FString();
	}

	/** Every number of the game's material that the master knows; returns how many. Skip: set by the shell from the keywords. */
	int32 CompareNumbers(FAutomationTestBase& Test, const FString& Body, const UMaterialInstanceDynamic& Got, const FJsonObject& Want, const TSet<FString>& Skip)
	{
		int32 Compared = 0;
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Got.GetAllScalarParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			const FString Name = Info.Name.ToString();
			double Number = 0.0;
			float Value = 0.0f;
			if (!Skip.Contains(Name) && Want.GetObjectField(TEXT("floats"))->TryGetNumberField(Name, Number) && Got.GetScalarParameterValue(Info, Value))
			{
				Test.TestEqual(FString::Printf(TEXT("%s %s"), *Body, *Name), Value, float(Number));
				++Compared;
			}
		}
		Got.GetAllVectorParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			const TArray<TSharedPtr<FJsonValue>>* Numbers = nullptr;
			FLinearColor Value;
			if (Want.GetObjectField(TEXT("colors"))->TryGetArrayField(Info.Name.ToString(), Numbers) && Got.GetVectorParameterValue(Info, Value))
			{
				for (int32 I = 0; I < 4; ++I)
				{
					Test.TestEqual(FString::Printf(TEXT("%s %s [%d]"), *Body, *Info.Name.ToString(), I), Value.Component(I), float((*Numbers)[I]->AsNumber()));
				}
				++Compared;
			}
		}
		return Compared;
	}

	/** Every texture slot: the file's size where the material names one, the master's own default where it does not. */
	int32 CompareTextures(FAutomationTestBase& Test, const FString& Body, const UMaterialInstanceDynamic& Got, const FJsonObject& Want, UKspSkyAssets* Assets)
	{
		int32 Named = 0;
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Got.GetAllTextureParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			const TSharedPtr<FJsonObject>* Slot = nullptr;
			FString File;
			UTexture* Value = nullptr;
			Got.GetTextureParameterValue(Info, Value);
			if (Want.GetObjectField(TEXT("textures"))->TryGetObjectField(Info.Name.ToString(), Slot))
			{
				(*Slot)->TryGetStringField(TEXT("texture"), File);
			}
			UTexture* Expected = File.IsEmpty() ? nullptr : static_cast<UTexture*>(Assets->Texture(File, false, true));
			if (Expected)
			{
				Test.TestTrue(FString::Printf(TEXT("%s %s shows %s"), *Body, *Info.Name.ToString(), *File), Value == Expected);
				++Named;
			}
			else
			{
				UTexture* Default = nullptr;
				Got.GetMaterial()->GetTextureParameterValue(Info, Default);
				Test.TestTrue(FString::Printf(TEXT("%s %s has no texture: the master's"), *Body, *Info.Name.ToString()), File.IsEmpty() && Value == Default);
			}
		}
		return Named;
	}

	/** What the shell should draw: the ids and corners of the quads core has told so far. */
	struct FStream
	{
		TMap<int32, FKspTerrainQuad> Quads;
		void Take(TConstArrayView<FKspTerrainQuad> Added, TConstArrayView<FKspTerrainRemoved> Removed)
		{
			for (const FKspTerrainRemoved& Gone : Removed)
			{
				Quads.Remove(Gone.Id);
			}
			for (const FKspTerrainQuad& Quad : Added)
			{
				Quads.Add(Quad.Id, Quad);
			}
		}
	};

	/** Where the graphics card puts a point of a primitive: Unreal packs the rotation (FCompressedTransform), the place is exact. */
	FVector OnCard(const FTransform& Primitive, const FVector& Point)
	{
		const FRenderTransform Card = FCompressedTransform(FRenderTransform(FMatrix44f(FRotationMatrix::Make(Primitive.GetRotation())))).ToRenderTransform();
		return Primitive.GetLocation() + Point.X * FVector(Card.TransformRows[0]) + Point.Y * FVector(Card.TransformRows[1]) + Point.Z * FVector(Card.TransformRows[2]);
	}

	/** The drawn quads are core's, corner by corner, as the graphics card places them in the body's frame. Returns the largest distance, centimetres. */
	double CompareQuads(FAutomationTestBase& Test, const TCHAR* What, const FStream& Want, const UKspTerrainView* Got, const FTransform& Body)
	{
		if (!Test.TestTrue(FString::Printf(TEXT("%s is drawn"), What), Got && Want.Quads.Num() > 0) || !Test.TestEqual(FString::Printf(TEXT("%s: number of quads"), What), Got->NumQuads(), Want.Quads.Num()))
		{
			return -1.0;
		}
		double Worst = 0.0;
		for (const auto& [Id, Quad] : Want.Quads)
		{
			const UProceduralMeshComponent* Drawn = Got->FindQuad(Id);
			const FProcMeshSection* Section = Drawn ? const_cast<UProceduralMeshComponent*>(Drawn)->GetProcMeshSection(0) : nullptr;
			int32 Corners = 0;   // KSP empties the triangles an edge to a coarser neighbour does not need; Unreal drops them
			for (int32 I = 0; I + 2 < Quad.Indices.Num(); I += 3)
			{
				Corners += Quad.Indices[I] != Quad.Indices[I + 1] && Quad.Indices[I + 1] != Quad.Indices[I + 2] && Quad.Indices[I] != Quad.Indices[I + 2] ? 3 : 0;
			}
			if (!Section || Section->ProcVertexBuffer.Num() != Quad.Positions.Num() || Section->ProcIndexBuffer.Num() != Corners)
			{
				Test.AddError(FString::Printf(TEXT("%s: quad %d is not drawn as core has it"), What, Id));
				return -1.0;
			}
			for (int32 I = 0; I < Quad.Positions.Num(); I += 14)
			{
				Worst = FMath::Max(Worst, FVector::Dist(OnCard(Drawn->GetComponentTransform(), Section->ProcVertexBuffer[I].Position),
					Body.TransformPosition(Quad.Origin + FVector(Quad.Positions[I]))));
			}
		}
		Test.TestTrue(FString::Printf(TEXT("%s: every corner is where core has it (%.4f cm off)"), What, Worst), Worst < 1.0);
		return Worst;
	}

	/** The material of the drawn quads and its compile errors. */
	void CheckMaterial(FAutomationTestBase& Test, const FString& What, const UKspTerrainView* View, const TCHAR* Master)
	{
		for (const auto& [Id, Quad] : View->GetQuads())
		{
			const UMaterialInterface* Used = Quad->GetMaterial(0);
			Test.TestEqual(What + TEXT(": the material"), Used ? Used->GetMaterial()->GetName() : FString(), FString(Master));
			Test.TestEqual(What + TEXT(": compile errors"), CompileErrors(Used), FString());
			return;
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspWorldsMaterialsTest, "KspUe5.Worlds.Materials",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspWorldsMaterialsTest::RunTest(const FString& Parameters)
{
	using namespace KspWorldsTest;
	if (!Extracted(*this))
	{
		return true;
	}
	UKspSkyAssets* Assets = NewObject<UKspSkyAssets>();
	Assets->AddToRoot();
	ON_SCOPE_EXIT { Assets->RemoveFromRoot(); };
	if (!TestTrue(TEXT("the extraction loads"), Assets->Load(ExtractionRoot(), KspTestPaths::RepoRoot())))
	{
		return false;
	}
	// what each body has, read from its material by hand (keywords of the .json files): low layer, high layer, haze
	struct FBody
	{
		const TCHAR* Name;
		bool bLow, bHigh, bHaze, bOcean;
	};
	const FBody Bodies[] = { { TEXT("Mun"), false, false, false, false }, { TEXT("Minmus"), false, false, false, false }, { TEXT("Moho"), true, false, false, false },
		{ TEXT("Eve"), true, true, true, true }, { TEXT("Duna"), true, false, true, false }, { TEXT("Ike"), false, false, false, false },
		{ TEXT("Laythe"), true, true, true, true }, { TEXT("Vall"), false, true, false, false }, { TEXT("Bop"), false, true, false, false },
		{ TEXT("Tylo"), false, false, false, false }, { TEXT("Gilly"), false, true, false, false }, { TEXT("Pol"), false, false, false, false },
		{ TEXT("Dres"), false, true, false, false }, { TEXT("Eeloo"), true, true, true, false } };
	for (const FBody& Body : Bodies)
	{
		const FString Name = Body.Name;
		const TSharedPtr<FJsonObject> Want = Json(RoleFile(Name, Name, TEXT("highQualitySurfaceMaterial")));
		const UMaterialInstanceDynamic* Ground = KspSurface::CreateGround(GetTransientPackage(), Assets, ExtractionRoot(), Name);
		if (!TestTrue(Name + TEXT(": its ground material"), Want.IsValid() && Ground != nullptr))
		{
			continue;
		}
		TestEqual(Name + TEXT(": the master"), Ground->GetMaterial()->GetName(), FString(TEXT("M_KspGroundZoom")));
		const int32 Numbers = CompareNumbers(*this, Name, *Ground, *Want, Body.bHaze ? TSet<FString>() : TSet<FString>{ TEXT("_globalDensity") });
		const int32 Textures = CompareTextures(*this, Name, *Ground, *Want, Assets);
		TestTrue(FString::Printf(TEXT("%s: %d numbers and %d textures are the game's"), *Name, Numbers, Textures), Numbers >= 20 && Textures >= 4);
		float Low = -1.0f, High = -1.0f, Haze = 1.0f;
		Ground->GetScalarParameterValue(FName(TEXT("LowOn")), Low);
		Ground->GetScalarParameterValue(FName(TEXT("HighOn")), High);
		Ground->GetScalarParameterValue(FName(TEXT("_globalDensity")), Haze);
		TestEqual(Name + TEXT(": the low layer"), Low, Body.bLow ? 1.0f : 0.0f);
		TestEqual(Name + TEXT(": the high layer"), High, Body.bHigh ? 1.0f : 0.0f);
		TestTrue(FString::Printf(TEXT("%s: haze %g"), *Name, Haze), Body.bHaze ? Haze < 0.0f : Haze == 0.0f);
		const FString OceanFile = RoleFile(Name, Name + TEXT("/") + Name + TEXT("Ocean"), TEXT("surfaceMaterial"));
		TestEqual(Name + TEXT(": has a sea"), !OceanFile.IsEmpty(), Body.bOcean);
		if (Body.bOcean)
		{
			const UMaterialInstanceDynamic* Sea = KspSurface::CreateOcean(GetTransientPackage(), Assets, ExtractionRoot(), Name);
			if (TestNotNull(*(Name + TEXT(": its water")), Sea))
			{
				const FString Water = Name + TEXT(" sea");
				const int32 SeaNumbers = CompareNumbers(*this, Water, *Sea, *Json(OceanFile), {});
				TestTrue(FString::Printf(TEXT("%s: %d numbers"), *Water, SeaNumbers), SeaNumbers >= 12);
				TestEqual(Water + TEXT(": textures"), CompareTextures(*this, Water, *Sea, *Json(OceanFile), Assets), 3);
			}
		}
	}
	const UMaterialInstanceDynamic* Kerbin = KspSurface::CreateGround(GetTransientPackage(), Assets, ExtractionRoot(), TEXT("Kerbin"));
	TestEqual(TEXT("Kerbin keeps its own"), Kerbin ? Kerbin->GetMaterial()->GetName() : FString(), FString(TEXT("M_KspGround")));
	return true;
}

// the thin line in the sea (WP-UE-64): two quads of 7 km side by side on Kerbin, in many rotations of the planet
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspWorldsSeamTest, "KspUe5.Worlds.Seam",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspWorldsSeamTest::RunTest(const FString& Parameters)
{
	using namespace KspWorldsTest;
	FRandomStream Random(64);
	double Before = 0.0, After = 0.0, Turned = 0.0, AtFocus = 0.0, Repacked = 0.0, Stepped = 0.0, OffAfterStep = 0.0;
	for (int32 I = 0; I < 2000; ++I)
	{
		const FVector Axis = Random.GetUnitVector();
		const FQuat Rotation(Axis, Random.FRandRange(-UE_DOUBLE_PI, UE_DOUBLE_PI));
		const FVector Up = Random.GetUnitVector(), Side = FVector::CrossProduct(Up, Axis).GetSafeNormal();
		FKspRenderAnchor Anchor;
		Anchor.Update(Rotation.RotateVector(Up) * 6.0e7 + Side * 9.0e6, 0);
		Anchor.Update(Rotation.RotateVector(Up) * 6.0e7, 0);   // the focus has moved, the anchor has not
		const FTransform Exact(Rotation, Anchor.ToWorld(FVector::ZeroVector)), Drawn = Anchor.SurfaceFrame(FVector::ZeroVector, Rotation);
		const FVector Left = Up * 6.0e7 - Side * 368150.0, Right = Up * 6.0e7 + Side * 368150.0;   // the middles of the two quads
		const FVector Edge = Up * 6.0e7 + FVector::CrossProduct(Up, Side) * 368150.0;              // a corner both have
		auto Gap = [&](const FTransform& Body)
		{
			const FTransform A(Body.GetRotation(), Body.TransformPosition(Left)), B(Body.GetRotation(), Body.TransformPosition(Right));
			return FVector::Dist(OnCard(A, Edge - Left), OnCard(B, Edge - Right));
		};
		Before = FMath::Max(Before, Gap(Exact));
		After = FMath::Max(After, Gap(Drawn));
		Turned = FMath::Max(Turned, Rotation.AngularDistance(Drawn.GetRotation()));
		AtFocus = FMath::Max(AtFocus, FVector::Dist(Drawn.TransformPosition(Up * 6.0e7), Exact.TransformPosition(Up * 6.0e7)));
		// a camera that moves by 49 m over resting ground does not move the ground
		const FVector Near = Rotation.RotateVector(Up) * 6.0e7 + Random.GetUnitVector() * 4900.0;
		Anchor.Update(Near, 0);
		const FTransform Next = Anchor.SurfaceFrame(FVector::ZeroVector, Rotation);
		Stepped = FMath::Max(Stepped, FVector::Dist(Next.GetLocation(), Drawn.GetLocation()));
		OffAfterStep = FMath::Max(OffAfterStep, FVector::Dist(Next.TransformPosition(Rotation.UnrotateVector(Near)), Anchor.ToWorld(Near)));
		Repacked = FMath::Max(Repacked, FKspRenderAnchor::PackedRotation(Drawn.GetRotation()).AngularDistance(Drawn.GetRotation()));
	}
	AddInfo(FString::Printf(TEXT("the gap between two quads of 7.4 km: up to %.2f cm as the body stands, up to %.4f cm in the frame drawn; that is turned by up to %.2g, %.2g cm off at the focus"),
		Before, After, Turned, AtFocus));
	TestTrue(TEXT("without it there is a gap (else Unreal packs its rotations no more, and SurfaceFrame can go)"), Before > 5.0);
	TestTrue(TEXT("the edges meet"), After < 0.2);
	TestTrue(TEXT("the body is turned by less than a twentieth of a pixel"), Turned < 6.0e-5);
	TestTrue(TEXT("the focus stays where it is"), AtFocus < 0.001);
	TestEqual(TEXT("a small move of the focus leaves the frame as it is"), Stepped, 0.0);
	TestTrue(TEXT("and the ground there is off by a quarter of a centimetre at most"), OffAfterStep > 0.0 && OffAfterStep < 0.25);
	TestTrue(TEXT("the rotation is packed without loss"), Repacked < 1.0e-6);
	TestTrue(TEXT("no rotation stays none"), FKspRenderAnchor::PackedRotation(FQuat::Identity).AngularDistance(FQuat::Identity) < 1.0e-9);
	return true;
}

// the space center's scene (UKspSimSubsystem::PresentSpaceCenter) opened from the main menu, without and with the ground around it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspWorldsSpaceCenterTest, "KspUe5.Worlds.SpaceCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspWorldsSpaceCenterTest::RunTest(const FString& Parameters)
{
	using namespace KspWorldsTest;
	if (!NeedsRenderer(*this) || !Extracted(*this))
	{
		return true;
	}
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("worldksc"));
	Config.ExtractionRoot = ExtractionRoot();
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.SpaceCenterGround"));
	IConsoleVariable* Density = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Scatter"));
	if (!TestTrue(TEXT("the switches"), Switch && Density))
	{
		return false;
	}
	Density->Set(0.5f, ECVF_SetByCode);   // the trees are off by default
	ON_SCOPE_EXIT
	{
		Switch->Set(1, ECVF_SetByCode);
		Density->Set(-1.0f, ECVF_SetByCode);
		FKspGame::SetSetting(TEXT("PLANET_SCATTER"), TEXT("False"));
		FKspGame::SetSetting(TEXT("PLANET_SCATTER_FACTOR"), TEXT("0.5"));
	};
	double Seconds[3] = {}, FrameMs[3] = {};
	for (int32 With = 0; With < 3; ++With)   // the first opening also loads the files and is not compared
	{
		Switch->Set(With == 0 ? 1 : With - 1, ECVF_SetByCode);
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
		ON_SCOPE_EXIT { Director->Shutdown(); };
		TestTrue(TEXT("new game entry"), Director->Press(UKspSceneDirector::NewGame));
		FKspCareerShell* Career = Director->GetCareer();
		TestTrue(TEXT("sandbox"), Career->Press(TEXT("mode:0")));
		Career->SetName(TEXT("worldksc"));
		FStream Land, Sea;
		auto Tick = [&]()
		{
			TestWorld.Tick(0.02f);
			if (const FKspSim* Sim = Subsystem->GetSim())
			{
				Land.Take(Sim->QuadsAdded(), Sim->QuadsRemoved());
				Sea.Take(Sim->OceanAdded(), Sim->OceanRemoved());
			}
		};
		const double T0 = FPlatformTime::Seconds();
		TestTrue(TEXT("start"), Career->Press(TEXT("create")));
		for (int32 I = 0; I < 600 && !(Director->GetState() == EKspShellState::SpaceCenter && Career->GetBarPanel()); ++I)
		{
			Tick();
		}
		Seconds[With] = FPlatformTime::Seconds() - T0;
		if (!TestTrue(TEXT("the space center"), Director->GetState() == EKspShellState::SpaceCenter))
		{
			return false;
		}
		for (int32 I = 0; I < 60; ++I)
		{
			Tick();
		}
		const double T1 = FPlatformTime::Seconds();
		for (int32 I = 0; I < 100; ++I)
		{
			Tick();
		}
		FrameMs[With] = 10.0 * (FPlatformTime::Seconds() - T1);
		if (With == 0)
		{
			continue;
		}
		const AActor* Camera = nullptr;
		for (TActorIterator<AKspCamera> It(TestWorld.World); It; ++It)
		{
			Camera = *It;
		}
		if (!TestNotNull(TEXT("the space center's camera"), Camera))
		{
			return false;
		}
		FKspShot Shot(TestWorld.World);
		auto Picture = [&](const TCHAR* Name, const FVector& Eye, const FRotator& Look)
		{
			TestTrue(FString::Printf(TEXT("%s is lit"), Name), MeanLuminance(Shot.Take(TestWorld.World, Eye, Look, 60.0)) > 0.02);
			Shot.SavePng(FPaths::Combine(ShotFolder(), FString(Name) + (With == 2 ? TEXT(".png") : TEXT("_before.png"))));
		};
		const FVector Eye = Camera->GetActorLocation(), Centre = Subsystem->GetAnchor().ToWorld(FVector::ZeroVector), Up = (Eye - Centre).GetSafeNormal();
		const FVector North = FVector::VectorPlaneProject(FKspAxis::PositionToUe(FVector(0.0, 1.0, 0.0)), Up).GetSafeNormal(), East = FVector::CrossProduct(Up, North);
		const UKspTerrainView* Terrain = Subsystem->GetTerrain();
		if (With == 1)
		{
			TestEqual(TEXT("switched off: core tells no ground"), Land.Quads.Num() + Sea.Quads.Num(), 0);
			TestTrue(TEXT("switched off: nothing is drawn"), !Terrain || Terrain->NumQuads() == 0);
			Picture(TEXT("space_center"), Eye, Camera->GetActorRotation());
			continue;
		}
		// Kerbin rests at the origin of the scene, in its own frame
		const FTransform Kerbin(FQuat::Identity, Centre);
		CompareQuads(*this, TEXT("the ground"), Land, Terrain, Kerbin);
		CompareQuads(*this, TEXT("the sea"), Sea, Subsystem->GetOcean(), Kerbin);
		TestTrue(TEXT("trees and grass are drawn"), Subsystem->GetScatter() && Subsystem->GetScatter()->GetBodyId() == 1);
		// the ground below the camera, and the ground around the space center's middle, stand below what is built on them
		double Below = TNumericLimits<double>::Max(), Nearest = Below;
		for (const auto& [Id, Quad] : Land.Quads)
		{
			for (const FVector& P : Quad.Positions)
			{
				const FVector At = Kerbin.TransformPosition(Quad.Origin + P);
				const double Off = FVector::VectorPlaneProject(At - Eye, Up).Size();
				if (Off < Nearest && FVector::DotProduct(At - Eye, Up) > -200000.0)
				{
					Nearest = Off;
					Below = FVector::DotProduct(Eye - At, Up) / 100.0;
				}
			}
		}
		AddInfo(FString::Printf(TEXT("the camera is %.1f m over the ground (a corner %.0f m away); %d ground and %d sea quads"), Below, Nearest / 100.0, Land.Quads.Num(), Sea.Quads.Num()));
		TestTrue(TEXT("the camera is over the ground"), Below > 1.0 && Below < 1000.0 && Nearest < 10000.0);
		Picture(TEXT("space_center"), Eye, Camera->GetActorRotation());
		CheckMaterial(*this, TEXT("the ground"), Terrain, TEXT("M_KspGround"));
		CheckMaterial(*this, TEXT("the sea"), Subsystem->GetOcean(), TEXT("M_KspOcean"));
		// low over the grass where the camera stands, to the sea and inland, and from high up
		const FVector Low = Eye - Up * (Below - 12.0) * 100.0;
		Picture(TEXT("space_center_low_east"), Low, FRotationMatrix::MakeFromXZ(East - Up * 0.03, Up).Rotator());
		Picture(TEXT("space_center_low_west"), Low, FRotationMatrix::MakeFromXZ(-East - Up * 0.03, Up).Rotator());
		Picture(TEXT("space_center_low_north"), Low, FRotationMatrix::MakeFromXZ(North - Up * 0.03, Up).Rotator());
		Picture(TEXT("space_center_high"), Eye + Up * 150000.0 - East * 300000.0, FRotationMatrix::MakeFromXZ(East - Up * 0.6, Up).Rotator());
	}
	AddInfo(FString::Printf(TEXT("from the button to the space center: %.2f s without its ground, %.2f s with it (%.2f s the first time); a frame there: %.2f ms without, %.2f ms with"),
		Seconds[1], Seconds[2], Seconds[0], FrameMs[1], FrameMs[2]));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspWorldsLandingsTest, "KspUe5.Worlds.Landings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspWorldsLandingsTest::RunTest(const FString& Parameters)
{
	using namespace KspWorldsTest;
	if (!NeedsRenderer(*this) || !Extracted(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("worlds"));
	Config.ExtractionRoot = ExtractionRoot();
	// the parts of the game copy (-KspGameRoot) where there is one: else the craft is drawn as boxes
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
	const FString QuickSave = FPaths::Combine(Config.SavesDir, TEXT("worlds"), TEXT("quicksave.sfs"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error, PadSave;
	// Kerbal 1 has no launch clamps, whose ground contact would keep an orbiting craft "landed"
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("worlds"), FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal 1.craft")), TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	ON_SCOPE_EXIT { Subsystem->StopSim(); };
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	FStream Land, Sea;
	auto Run = [&](int32 Frames)
	{
		for (int32 I = 0; I < Frames && Subsystem->GetSim(); ++I)
		{
			TestWorld.Tick(0.02f);
			if (const FKspSim* Sim = Subsystem->GetSim())
			{
				Land.Take(Sim->QuadsAdded(), Sim->QuadsRemoved());
				Sea.Take(Sim->OceanAdded(), Sim->OceanRemoved());
			}
		}
		return Subsystem->GetSim() && Subsystem->GetSim()->ActiveVessel();
	};
	if (!TestTrue(TEXT("the flight runs"), Run(100)))
	{
		return false;
	}
	{
		// the view of KspUe5.Light.Flight's "shore" (150 m over the pad, eastwards), where the sky shone through between two quads of the sea
		FKspShot Shore(TestWorld.World);
		const FKspSim& Sim = *Subsystem->GetSim();
		const FKspBodyState& Kerbin = *Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
		CompareQuads(*this, TEXT("Kerbin ground"), Land, Subsystem->GetTerrain(), Subsystem->GetAnchor().SurfaceFrame(Kerbin.Position, Kerbin.Rotation));
		CompareQuads(*this, TEXT("Kerbin sea"), Sea, Subsystem->GetOcean(), Subsystem->GetAnchor().SurfaceFrame(Kerbin.Position, Kerbin.Rotation));
		const FVector Craft = Subsystem->GetAnchor().ToWorld(Sim.ActiveVessel()->Com), Up = (Craft - Subsystem->GetAnchor().ToWorld(Kerbin.Position)).GetSafeNormal();
		const FVector North = FVector::VectorPlaneProject(Kerbin.Rotation.RotateVector(FVector::UpVector), Up).GetSafeNormal(), East = FVector::CrossProduct(Up, North);
		Shore.Take(TestWorld.World, Craft + Up * 15000.0, FRotationMatrix::MakeFromXZ(East - Up * 0.12, Up).Rotator(), 60.0);
		const TArray<FColor> Pixels = Shore.TakeFinal();
		Shore.SavePng(FPaths::Combine(ShotFolder(), TEXT("shore.png")));
		// pixels of the sea with much more green and blue than two rows above and below, as the sky has (a wave differs by 20 at most):
		// 192 in the picture before WP-UE-64
		int32 Bright = 0;
		for (int32 Y = 325; Y < 345; ++Y)
		{
			for (int32 X = 0; X < 900; ++X)
			{
				const FColor &At = Pixels[Y * FKspShot::Width + X], &Above = Pixels[(Y - 2) * FKspShot::Width + X], &Under = Pixels[(Y + 2) * FKspShot::Width + X];
				Bright += At.G > FMath::Max(Above.G, Under.G) + 40 && At.B > FMath::Max(Above.B, Under.B) + 60 ? 1 : 0;
			}
		}
		AddInfo(FString::Printf(TEXT("the shore: %d pixels of the sea show the sky behind"), Bright));
		TestEqual(TEXT("no sky shines through the sea"), Bright, 0);
	}
	if (!TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*Subsystem->MutableSim())) || !Run(5) ||
		!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(PadSave, *QuickSave)))
	{
		return false;
	}
	FKspShot Shot(TestWorld.World);
	auto Resume = [&](const FString& Save, double Seconds)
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
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FKspTestWorld::EndRenderFrames();
		Land.Quads.Reset();
		Sea.Quads.Reset();
		return FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")), *QuickSave) && FKspSceneFlow::ResumeQuickSave(*Subsystem->MutableSim(), TEXT("worlds")) && Run(80);
	};
	struct FPlace
	{
		const FKspBodyState* Body;
		FVector Craft, Up, North, East;
		double SunHeight;
	};
	auto Here = [&]()
	{
		const FKspSim& Sim = *Subsystem->GetSim();
		FPlace Out;
		Out.Body = Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
		Out.Craft = Subsystem->GetAnchor().ToWorld(Sim.ActiveVessel()->Com);
		Out.Up = (Out.Craft - Subsystem->GetAnchor().ToWorld(Out.Body->Position)).GetSafeNormal();
		Out.North = FVector::VectorPlaneProject(Out.Body->Rotation.RotateVector(FVector::UpVector), Out.Up).GetSafeNormal();
		Out.East = FVector::CrossProduct(Out.Up, Out.North);   // left-handed axes
		Out.SunHeight = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Out.Up, Sim.SunDirection()), -1.0, 1.0)));
		return Out;
	};
	auto Picture = [&](const FString& Name, const FVector& Eye, const FVector& Forward, const FVector& Top)
	{
		const double Bright = MeanLuminance(Shot.Take(TestWorld.World, Eye, FRotationMatrix::MakeFromXZ(Forward, Top).Rotator(), 60.0));
		Shot.SavePng(FPaths::Combine(ShotFolder(), Name + TEXT(".png")));
		TestTrue(FString::Printf(TEXT("%s is lit (%.4f)"), *Name, Bright), Bright > 0.002);
	};
	/** A nearly level place on land, found with core's heights; the wide pictures look along the bearing (degrees from north, clockwise): to the sea on Eve and Laythe. */
	struct FWorld
	{
		const TCHAR* Name;
		int32 Body;
		double Latitude, Longitude, Height, Bearing;
		/** The body's day in seconds (CelestialBody.rotationPeriod). */
		double Day;
		double OrbitKm;
	};
	const FWorld Worlds[] = {
		{ TEXT("Mun"), 2, -2.8, 17.8, 3352.0, 0.0, 138984.38, 25.0 },
		{ TEXT("Minmus"), 3, -28.3, 169.6, 41.0, 0.0, 40400.0, 20.0 },
		{ TEXT("Duna"), 6, 4.0, 38.5, 2313.0, 45.0, 65517.859, 60.0 },
		{ TEXT("Eve"), 5, 0.6, -104.1, 189.0, 315.0, 80500.0, 100.0 },
		{ TEXT("Laythe"), 9, 5.7, -175.4, 19.0, 270.0, 52980.879, 60.0 },
	};
	for (const FWorld& W : Worlds)
	{
		const FString Name = W.Name;
		const TMap<FString, FString> Common = { { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() } };
		TMap<FString, FString> Vessel = Common;
		Vessel.Append(TMap<FString, FString>{ { TEXT("sit"), TEXT("LANDED") }, { TEXT("landed"), TEXT("True") }, { TEXT("lat"), FString::Printf(TEXT("%.17g"), W.Latitude) },
			{ TEXT("lon"), FString::Printf(TEXT("%.17g"), W.Longitude) }, { TEXT("alt"), FString::Printf(TEXT("%.17g"), W.Height + 5.0) } });
		const FString Landed = KspTestSave::EditFirstVessel(PadSave, Vessel, { { TEXT("REF"), FString::FromInt(W.Body) } });
		double Clock = 0.0;
		bool bUp = false;
		for (int32 Try = 0; Try < 6 && !bUp; ++Try, Clock += W.Day / 6.0)
		{
			if (!TestTrue(Name + TEXT(": the craft resumes on the ground"), Resume(Landed, Clock)))
			{
				return false;
			}
			bUp = Here().SunHeight > 25.0;
			if (bUp)
			{
				break;
			}
		}
		const FPlace P = Here();
		const FKspSim& Sim = *Subsystem->GetSim();
		TestTrue(Name + TEXT(": by day"), bUp);
		TestEqual(Name + TEXT(": the body"), P.Body->Id, W.Body);
		const FTransform Body = Subsystem->GetAnchor().SurfaceFrame(P.Body->Position, P.Body->Rotation);
		CompareQuads(*this, *(Name + TEXT(" ground")), Land, Subsystem->GetTerrain(), Body);
		// the ground under the craft
		double Nearest = TNumericLimits<double>::Max(), Below = 0.0, Highest = -Nearest;
		for (const auto& [Id, Quad] : Land.Quads)
		{
			for (const FVector& At : Quad.Positions)
			{
				const FVector To = Body.TransformPosition(Quad.Origin + At) - P.Craft;
				const double Off = FVector::VectorPlaneProject(To, P.Up).Size(), Drop = -FVector::DotProduct(To, P.Up);
				if (Off < Nearest && Drop > -100000.0)
				{
					Nearest = Off;
					Below = Drop / 100.0;
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%s: lat %.2f lon %.2f, altitude %.1f m, the sun %.0f degrees high after %.0f s; the ground %.1f m below the craft (a corner %.0f m away); %d ground and %d sea quads"),
			W.Name, W.Latitude, W.Longitude, Sim.ActiveVessel()->Altitude, P.SunHeight, Clock, Below, Nearest / 100.0, Land.Quads.Num(), Sea.Quads.Num()));
		// the corner is up to 80 m away on a slope of 1 in 20
		TestTrue(Name + TEXT(": the craft is on the ground"), Below > -4.0 && Below < 15.0);
		// the air scatters as the game's file says (AtmosphereFromGround.waveLength)
		const TSharedPtr<FJsonObject> Scaled = Json(FPaths::Combine(TEXT("scaled_space"), Name + TEXT(".json")));
		for (TActorIterator<AActor> It(TestWorld.World); It; ++It)
		{
			if (const USkyAtmosphereComponent* Air = It->FindComponentByClass<USkyAtmosphereComponent>(); Air && (W.Body == 5 || W.Body == 6 || W.Body == 9))
			{
				for (const TSharedPtr<FJsonValue>& Node : Scaled->GetArrayField(TEXT("nodes")))
				{
					for (const TSharedPtr<FJsonValue>& Behaviour : Node->AsObject()->GetArrayField(TEXT("behaviours")))
					{
						const TSharedPtr<FJsonObject>* Wave = nullptr;
						if (Behaviour->AsObject()->GetObjectField(TEXT("fields"))->TryGetObjectField(TEXT("waveLength"), Wave))
						{
							const double RedToBlue = FMath::Pow((*Wave)->GetNumberField(TEXT("b")) / (*Wave)->GetNumberField(TEXT("r")), 4.0);
							AddInfo(FString::Printf(TEXT("%s: the air scatters %.2f times as much red as blue"), W.Name, RedToBlue));
							TestTrue(Name + TEXT(": the colour of the air"), Air->IsVisible() && FMath::IsNearlyEqual(double(Air->RayleighScattering.R / Air->RayleighScattering.B), RedToBlue, 1.0e-3 * RedToBlue));
						}
					}
				}
			}
		}
		const FVector Ahead = P.North * FMath::Cos(FMath::DegreesToRadians(W.Bearing)) + P.East * FMath::Sin(FMath::DegreesToRadians(W.Bearing));
		const FVector Side = FVector::CrossProduct(P.Up, Ahead);
		Picture(Name + TEXT("_landed"), P.Craft - Ahead * 3200.0 + Side * 1400.0 + P.Up * 250.0, Ahead * 32.0 - Side * 14.0 - P.Up * 0.5, P.Up);
		Picture(Name + TEXT("_ground"), P.Craft - Ahead * 1500.0 + P.Up * 300.0, Ahead - P.Up * 1.2, P.Up);
		Picture(Name + TEXT("_150m"), P.Craft + P.Up * 15000.0, Ahead - P.Up * 0.12, P.Up);
		Picture(Name + TEXT("_2km"), P.Craft + P.Up * 200000.0, Ahead - P.Up * 0.45, P.Up);
		CheckMaterial(*this, Name + TEXT(" ground"), Subsystem->GetTerrain(), TEXT("M_KspGroundZoom"));
		TestEqual(Name + TEXT(": a sea"), Sim.Ocean().bPresent, W.Body == 5 || W.Body == 9);
		if (Sim.Ocean().bPresent && TestTrue(Name + TEXT(": the sea belongs to it"), Sim.Ocean().BodyId == W.Body))
		{
			CompareQuads(*this, *(Name + TEXT(" sea")), Sea, Subsystem->GetOcean(), Body);
			CheckMaterial(*this, Name + TEXT(" sea"), Subsystem->GetOcean(), TEXT("M_KspOcean"));
		}

		// a low orbit over the same place at about the same time
		const double Radius = P.Body->Radius;
		auto Orbit = [&](double MeanAnomaly)
		{
			TMap<FString, FString> Flying = Common;
			Flying.Append(TMap<FString, FString>{ { TEXT("sit"), TEXT("ORBITING") }, { TEXT("landed"), TEXT("False") } });
			return KspTestSave::EditFirstVessel(PadSave, Flying,
				{ { TEXT("REF"), FString::FromInt(W.Body) }, { TEXT("SMA"), FString::Printf(TEXT("%.17g"), Radius + W.OrbitKm * 1000.0) }, { TEXT("ECC"), TEXT("0") }, { TEXT("INC"), TEXT("0") },
					{ TEXT("LPE"), TEXT("0") }, { TEXT("LAN"), TEXT("0") }, { TEXT("MNA"), FString::Printf(TEXT("%.17g"), MeanAnomaly) } });
		};
		bool bOverDay = false;
		for (int32 Try = 0; Try < 6 && !bOverDay; ++Try)
		{
			if (!TestTrue(Name + TEXT(": the craft resumes in orbit"), Resume(Orbit(Try * UE_DOUBLE_PI / 3.0), Clock)))
			{
				return false;
			}
			bOverDay = Here().SunHeight > 40.0;
		}
		const FPlace O = Here();
		AddInfo(FString::Printf(TEXT("%s: orbit at %.1f km, the sun %.0f degrees high, %d ground and %d sea quads"), W.Name, Subsystem->GetSim()->ActiveVessel()->Altitude / 1000.0,
			O.SunHeight, Land.Quads.Num(), Sea.Quads.Num()));
		TestTrue(Name + TEXT(": over the day side"), bOverDay);
		const FVector Eye = O.Craft - O.Up * 3000.0;   // the craft is behind the camera
		Picture(Name + TEXT("_orbit"), Eye, O.East - O.Up * 0.7, O.Up);
		Picture(Name + TEXT("_orbit_down"), Eye, -O.Up, O.North);
	}
	return true;
}

#endif
