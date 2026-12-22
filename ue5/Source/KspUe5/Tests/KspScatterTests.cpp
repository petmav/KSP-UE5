// Trees, grass and rocks on the terrain (WP-UE-11d) on the game's own data. The craft is set down at places with each kind by rewriting
// its own quicksave, because the terrain's detail follows the craft. At every place the drawn instances are compared with core's lists and
// measured against the drawn ground. Needs a renderer: Scripts\test.ps1 -Filter KspUe5.Scatter -Render
// Pictures go to Saved/ksp/scatter/shots and stay on this machine.
#include "Components/InstancedStaticMeshComponent.h"
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "KspScatterView.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTerrainView.h"
#include "KspTestMaterials.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** The scatter that is shown by core's lists alone. */
	struct FScatterLedger
	{
		TMap<uint32, FKspScatterQuad> Shown;
		int32 Added = 0, Removed = 0, Unknown = 0, Twice = 0;

		void Take(const FKspSim& Sim)
		{
			for (const FKspScatterRemoved& Gone : Sim.ScatterRemoved())
			{
				Unknown += Shown.Remove(Gone.Id) == 0;
				++Removed;
			}
			for (const FKspScatterQuad& Quad : Sim.ScatterAdded())
			{
				Twice += Shown.Contains(Quad.Id);
				Shown.Add(Quad.Id, Quad);
				++Added;
			}
		}
	};

	/** The height of a point over the drawn triangles of a ground quad along Up, centimetres; false when none is below or above it. */
	bool HeightOver(const FProcMeshSection& Section, const FVector& Point, const FVector& Up, double& OutHeight)
	{
		bool bFound = false;
		for (int32 I = 0; I + 2 < Section.ProcIndexBuffer.Num(); I += 3)
		{
			const FVector A = Section.ProcVertexBuffer[Section.ProcIndexBuffer[I]].Position;
			const FVector AB = Section.ProcVertexBuffer[Section.ProcIndexBuffer[I + 1]].Position - A;
			const FVector AC = Section.ProcVertexBuffer[Section.ProcIndexBuffer[I + 2]].Position - A;
			const FVector Normal = FVector::CrossProduct(AB, AC);
			const double Facing = FVector::DotProduct(Normal, Up);
			if (FMath::Abs(Facing) < 1.0e-6)
			{
				continue;
			}
			// Point - Up * Height = A + S * AB + T * AC
			const FVector AP = Point - A;
			const double S = FVector::DotProduct(FVector::CrossProduct(AP, AC), Up) / Facing;
			const double T = FVector::DotProduct(FVector::CrossProduct(AB, AP), Up) / Facing;
			if (S < -1.0e-3 || T < -1.0e-3 || S + T > 1.002)
			{
				continue;
			}
			const double Height = FVector::DotProduct(AP, Normal) / Facing;
			if (!bFound || FMath::Abs(Height) < FMath::Abs(OutHeight))
			{
				OutHeight = Height;
			}
			bFound = true;
		}
		return bFound;
	}

	/**
	 * The distance of a point to the nearest line on which PQSLandControl.CreateScatterMesh (PQSLandControl.cs:452-459) can put an instance:
	 * from a vertex to its neighbour in the row, in the column, or across the cell. The ground's triangles are cut along the other diagonal
	 * of the cell (PQS.cs:1646-1651), so the third kind of line is not on the drawn ground. bOutAcross: the nearest line is of that kind.
	 */
	double OffPlacingLines(const FProcMeshSection& Section, const FVector& Point, bool& bOutAcross)
	{
		const TArray<FProcMeshVertex>& Vertices = Section.ProcVertexBuffer;
		const int32 Side = FMath::RoundToInt(FMath::Sqrt(double(Vertices.Num())));
		double Best = TNumericLimits<double>::Max();
		for (int32 Z = 0; Side * Side == Vertices.Num() && Z < Side; ++Z)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const FVector A = Vertices[Z * Side + X].Position;
				for (int32 Way = 1; Way < 4; ++Way)
				{
					const int32 DX = Way & 1, DZ = Way >> 1;
					if (X >= DX && Z >= DZ)
					{
						const double Distance = FMath::PointDistToSegment(Point, A, Vertices[(Z - DZ) * Side + X - DX].Position);
						if (Distance < Best)
						{
							Best = Distance;
							bOutAcross = Way == 3;
						}
					}
				}
			}
		}
		return Best;
	}

	const FKspBodyState* DominantBody(const FKspSim& Sim)
	{
		return Sim.Bodies().FindByPredicate([](const FKspBodyState& B) { return (B.Flags & KspBodyFlag::Dominant) != 0; });
	}

	struct FScatterPlace
	{
		const TCHAR* Name;
		int32 Body;
		double Latitude, Longitude;
		/** The kind to look at. */
		const TCHAR* Kind;
		/** How far in front of it the picture from 2 m is taken, metres. */
		double Close;
	};
	// found by going over the bodies' land in steps of 10 x 20 degrees; what grows where depends on KSP's rules and the space centre's ground
	const FScatterPlace Places[] = {
		{ TEXT("grass"), 1, -15.0, 100.0, TEXT("Grass00"), 6.0 },
		{ TEXT("pines"), 1, 40.37, -119.59, TEXT("Pine00"), 25.0 },
		{ TEXT("cactus"), 1, 0.37, -139.59, TEXT("cactus"), 15.0 },
		{ TEXT("wood"), 1, -39.63, 60.41, TEXT("Tree00"), 60.0 },
		{ TEXT("mun"), 2, 5.0, 30.0, TEXT("Rock00"), 8.0 },
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspScatterViewsTest, "KspUe5.Scatter.Views",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspScatterViewsTest::RunTest(const FString& Parameters)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	const FString Repo = KspTestPaths::RepoRoot();
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("scatter"));
	Config.ExtractionRoot = FPaths::Combine(Repo, TEXT("ue5"), TEXT("GameAssets"));
	if (!FPaths::FileExists(FPaths::Combine(Config.ExtractionRoot, TEXT("pqs"), TEXT("scatter.json"))))
	{
		AddInfo(TEXT("skipped: the scatter was not extracted (ue5/Tools/extract_scatter.py)"));
		return true;
	}
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.Scatter"));
	if (!TestNotNull(TEXT("ksp.Scatter"), Switch))
	{
		return false;
	}
	const FString Shots = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("scatter"), TEXT("shots")));
	const FString QuickSave = FPaths::Combine(Config.SavesDir, TEXT("scatter"), TEXT("quicksave.sfs"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error, PadSave;
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("scatter"), FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal 1.craft")), TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	ON_SCOPE_EXIT
	{
		Switch->Set(-1.0f, ECVF_SetByCode);
		Subsystem->SceneLoadHandler = nullptr;
		Subsystem->StopSim();
		FKspGame::SetSetting(TEXT("PLANET_SCATTER"), TEXT("False"));   // the settings outlive the sim
		FKspGame::SetSetting(TEXT("PLANET_SCATTER_FACTOR"), TEXT("0.5"));
	};
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	FScatterLedger Ledger;
	// the views of the old scene are thrown away as a whole; core's lists start anew with the next one
	Subsystem->SceneLoadHandler = [&Ledger](int32) { Ledger.Shown.Reset(); return false; };
	auto Run = [&](int32 Frames)
	{
		for (int32 I = 0; I < Frames && Subsystem->GetSim(); ++I)
		{
			TestWorld.Tick(0.02f);
			if (Subsystem->GetSim())
			{
				Ledger.Take(*Subsystem->GetSim());
			}
		}
		return Subsystem->GetSim() && Subsystem->GetSim()->ActiveVessel() && DominantBody(*Subsystem->GetSim());
	};
	if (!TestTrue(TEXT("the flight runs"), Run(100)))
	{
		return false;
	}
	TestEqual(TEXT("KSP's default for the setting"), FKspGame::GetSetting(TEXT("PLANET_SCATTER")), FString(TEXT("False")));
	TestFalse(TEXT("no scatter with it"), Subsystem->GetSim()->Scatter().bPresent);
	TestNull(TEXT("nothing is drawn with it"), Subsystem->GetScatter());
	if (!TestTrue(TEXT("quicksave"), FKspSceneFlow::QuickSave(*Subsystem->MutableSim())) || !Run(5) ||
		!TestTrue(TEXT("the quicksave is there"), FFileHelper::LoadFileToString(PadSave, *QuickSave)))
	{
		return false;
	}
	auto Resume = [&](const FScatterPlace& Place)
	{
		const FString Save = KspTestSave::EditFirstVessel(PadSave,
			{ { TEXT("sit"), TEXT("LANDED") }, { TEXT("landed"), TEXT("True") }, { TEXT("landedAt"), FString() }, { TEXT("displaylandedAt"), FString() },
				{ TEXT("lat"), FString::Printf(TEXT("%.17g"), Place.Latitude) }, { TEXT("lon"), FString::Printf(TEXT("%.17g"), Place.Longitude) } },
			{ { TEXT("REF"), FString::FromInt(Place.Body) } });
		// a player's session gives the old scene back between frames; a test holds the engine's loop, and every scene is over a gigabyte
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FKspTestWorld::EndRenderFrames();
		return FFileHelper::SaveStringToFile(Save, *QuickSave) && FKspSceneFlow::ResumeQuickSave(*Subsystem->MutableSim(), TEXT("scatter")) && Run(60);
	};

	FKspShot Shot(TestWorld.World);
	auto Picture = [&](const FString& Name, const FVector& Camera, const FVector& Forward, const FVector& Up, bool bScatter)
	{
		const FKspSim& Sim = *Subsystem->GetSim();
		UKspSkyView* Sky = const_cast<UKspSkyView*>(Subsystem->GetSky());
		FKspSkyFrame Frame;
		Frame.Bodies = Sim.Bodies();
		Frame.Anchor = Subsystem->GetAnchor();
		Frame.CameraPosition = Camera;
		Frame.CameraForward = Forward;
		Frame.SunDirection = (Up + 0.9 * FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal()).GetSafeNormal();   // as in KspUe5.Ocean.Views
		Frame.PlanetariumRotation = Sim.PlanetariumRotation();
		Frame.OceanFade = Sim.Ocean().PlanetOpacity;
		Sky->Update(Frame);
		const_cast<UKspScatterView*>(Subsystem->GetScatter())->SetHidden(!bScatter);
		TArray<FLinearColor> Pixels = Shot.Take(TestWorld.World, Camera, FRotationMatrix::MakeFromXZ(Forward, Up).Rotator(), 60.0);
		if (!Name.IsEmpty())
		{
			Shot.SavePng(FPaths::Combine(Shots, Name + TEXT(".png")));
		}
		return Pixels;
	};

	Switch->Set(0.5f, ECVF_SetByCode);
	for (const FScatterPlace& Place : Places)
	{
		if (!TestTrue(FString::Printf(TEXT("%s: the craft resumes"), Place.Name), Resume(Place)))
		{
			return false;
		}
		const FKspSim& Sim = *Subsystem->GetSim();
		const FKspScatterState& State = Sim.Scatter();
		const UKspScatterView* Scatter = Subsystem->GetScatter();
		if (!TestTrue(FString::Printf(TEXT("%s: core has scatter"), Place.Name), State.bPresent && State.BodyId == Place.Body) || !TestNotNull(TEXT("the scatter view"), Scatter))
		{
			return false;
		}

		// what is drawn is what core lists
		TestEqual(FString::Printf(TEXT("%s: removed quads that were not shown"), Place.Name), Ledger.Unknown, 0);
		TestEqual(FString::Printf(TEXT("%s: ids used twice at a time"), Place.Name), Ledger.Twice, 0);
		TestEqual(FString::Printf(TEXT("%s: scatter quads"), Place.Name), Scatter->NumQuads(), Ledger.Shown.Num());
		TMap<int32, int32> PerKind;
		double WorstPlace = 0.0, WorstTurn = 0.0, WorstSize = 0.0, WorstHeight = 0.0, SumHeight = 0.0;
		double WorstLine = 0.0, WorstOnGround = 0.0;
		int32 NumHeights = 0, NumOff = 0, NumNoGround = 0, NumAcross = 0, NumStitched = 0;
		for (const auto& [Id, Quad] : Ledger.Shown)
		{
			PerKind.FindOrAdd(Quad.Kind) += Quad.Instances.Num();
			TArray<FTransform> Drawn;
			if (!Scatter->GetInstances(Id, Drawn) || Drawn.Num() != Quad.Instances.Num())
			{
				AddError(FString::Printf(TEXT("%s: scatter quad %u is drawn with %d instances, core has %d"), Place.Name, Id, Drawn.Num(), Quad.Instances.Num()));
				continue;
			}
			const FKspScatterKind* Kind = State.Kinds.FindByPredicate([&](const FKspScatterKind& K) { return K.Kind == Quad.Kind; });
			const UProceduralMeshComponent* Ground = Subsystem->GetTerrain()->FindQuad(Quad.QuadId);
			const FProcMeshSection* Section = Ground ? const_cast<UProceduralMeshComponent*>(Ground)->GetProcMeshSection(0) : nullptr;
			if (!Kind || !Section)
			{
				AddError(FString::Printf(TEXT("%s: scatter quad %u stands on terrain quad %d, which is not drawn"), Place.Name, Id, Quad.QuadId));
				continue;
			}
			TestTrue(TEXT("the ground quad's origin"), Ground->GetRelativeLocation().Equals(Quad.Origin, 0.01));
			for (int32 I = 0; I < Drawn.Num(); ++I)
			{
				const FTransform& Want = Quad.Instances[I];
				WorstPlace = FMath::Max(WorstPlace, FVector::Dist(Drawn[I].GetLocation(), Quad.Origin + Want.GetLocation()));
				WorstTurn = FMath::Max(WorstTurn, FMath::RadiansToDegrees(Drawn[I].GetRotation().AngularDistance(Want.GetRotation())));
				WorstSize = FMath::Max(WorstSize, (Drawn[I].GetScale3D() / Want.GetScale3D() - FVector::OneVector).GetAbsMax());
				if (I % 4 != 0)
				{
					continue;
				}
				const FVector Up = Drawn[I].GetLocation().GetSafeNormal();
				double Height = 0.0;
				if (!HeightOver(*Section, Drawn[I].GetLocation() - Quad.Origin, Up, Height))
				{
					++NumNoGround;
					continue;
				}
				const double Off = FMath::Abs(Height - Kind->VerticalOffset);
				WorstHeight = FMath::Max(WorstHeight, Off);
				SumHeight += Off;
				NumOff += Off > 1.0;
				++NumHeights;
				bool bAcross = false;
				WorstLine = FMath::Max(WorstLine, OffPlacingLines(*Section, Drawn[I].GetLocation() - Quad.Origin - Up * Kind->VerticalOffset, bAcross));
				NumAcross += bAcross;
				if (!bAcross)
				{
					// on an edge of a drawn triangle, unless the quad's rim is stitched to a coarser neighbour there
					NumStitched += Off > 1.0;
					WorstOnGround = FMath::Max(WorstOnGround, Off > 1.0 ? 0.0 : Off);
				}
			}
		}
		FString Counts;
		for (const FKspScatterKind& Kind : State.Kinds)
		{
			const UInstancedStaticMeshComponent* Component = Scatter->GetComponent(Kind.Kind);
			const int32 Want = PerKind.FindRef(Kind.Kind), Have = Component ? Component->GetNumInstances() : 0;
			TestEqual(FString::Printf(TEXT("%s: instances of %s"), Place.Name, *Kind.Name), Have, Want);
			Counts += FString::Printf(TEXT(" %s %d"), *Kind.Name, Have);
			if (Component)
			{
				TestEqual(FString::Printf(TEXT("%s: casts shadows"), *Kind.Name), bool(Component->CastShadow), Kind.bCastShadows);
			}
		}
		AddInfo(FString::Printf(TEXT("%s (%.2f, %.2f): %d scatter quads,%s; against core's lists: place %.4f cm, turn %.5f degrees, size %.1e; ")
			TEXT("height over the drawn triangle, less the kind's offset: %d measured, mean %.3f cm, worst %.2f cm, %d of them above 1 cm, %d without a triangle; ")
			TEXT("%.4f cm at most from a line of KSP's placing rule; %d on the diagonal that is not drawn, %d of the others above 1 cm, the rest at most %.4f cm"),
			Place.Name, Place.Latitude, Place.Longitude, Ledger.Shown.Num(), *Counts, WorstPlace, WorstTurn, WorstSize,
			NumHeights, NumHeights ? SumHeight / NumHeights : 0.0, WorstHeight, NumOff, NumNoGround, WorstLine, NumAcross, NumStitched, WorstOnGround));
		TestTrue(FString::Printf(TEXT("%s: places (%.4f cm)"), Place.Name, WorstPlace), WorstPlace < 0.1);
		TestTrue(FString::Printf(TEXT("%s: turns (%.5f degrees)"), Place.Name, WorstTurn), WorstTurn < 0.01);
		TestTrue(FString::Printf(TEXT("%s: sizes (%.2e)"), Place.Name, WorstSize), WorstSize < 1.0e-5);
		TestEqual(FString::Printf(TEXT("%s: instances without ground"), Place.Name), NumNoGround, 0);
		TestTrue(FString::Printf(TEXT("%s: on the lines of the drawn ground quad (%.4f cm)"), Place.Name, WorstLine), WorstLine < 1.0);

		// pictures around the instance of the kind that is nearest to the craft
		const FKspScatterKind* Kind = State.Kinds.FindByPredicate([&](const FKspScatterKind& K) { return K.Name == Place.Kind; });
		if (!TestTrue(FString::Printf(TEXT("%s: there are some of %s"), Place.Name, Place.Kind), Kind && PerKind.FindRef(Kind->Kind) > 0))
		{
			continue;
		}
		const FKspRenderAnchor Anchor = Subsystem->GetAnchor();
		const FKspBodyState& Body = *DominantBody(Sim);
		const FVector Craft = Body.Rotation.UnrotateVector(Sim.ActiveVessel()->RootPosition - Body.Position);
		FVector Nearest = FVector::ZeroVector;
		double Size = 0.0;
		for (const auto& [Id, Quad] : Ledger.Shown)
		{
			for (const FTransform& T : Quad.Instances)
			{
				const FVector At = Quad.Origin + T.GetLocation();
				if (Quad.Kind == Kind->Kind && (Nearest.IsZero() || FVector::DistSquared(At, Craft) < FVector::DistSquared(Nearest, Craft)))
				{
					Nearest = At - At.GetSafeNormal() * Kind->VerticalOffset;
					Size = 2.0 * Scatter->GetComponent(Kind->Kind)->GetStaticMesh()->GetBounds().SphereRadius * T.GetScale3D().X;
				}
			}
		}
		const FVector Foot = Anchor.ToWorld(Body.Position + Body.Rotation.RotateVector(Nearest));
		const FVector Up = (Foot - Anchor.ToWorld(Body.Position)).GetSafeNormal();
		const FVector East = FVector::CrossProduct(Body.Rotation.RotateVector(FVector::UpVector), Up).GetSafeNormal();
		struct FShotFrom { const TCHAR* Name; double Height, Away, Down; };
		for (const FShotFrom& From : { FShotFrom{ TEXT("2m"), 200.0, Place.Close * 100.0, Place.Close < 10.0 ? 0.2 : -0.05 }, FShotFrom{ TEXT("30m"), 3000.0, 8000.0, 0.3 }, FShotFrom{ TEXT("300m"), 30000.0, 60000.0, 0.4 } })
		{
			FVector Camera = Foot - East * From.Away;
			// over the ground there, not over the height of the foot
			double Ground = -TNumericLimits<double>::Max();
			for (const auto& [Id, Quad] : Subsystem->GetTerrain()->GetQuads())
			{
				const FProcMeshSection* Section = Quad->GetProcMeshSection(0);
				double Height = 0.0;
				if (Section && FVector::Dist(Quad->Bounds.Origin, Camera) < Quad->Bounds.SphereRadius + 100000.0 &&
					HeightOver(*Section, Quad->GetComponentTransform().InverseTransformPosition(Camera), Quad->GetComponentTransform().InverseTransformVectorNoScale(Up), Height))
				{
					Ground = FMath::Max(Ground, -Height);
				}
			}
			if (!TestTrue(FString::Printf(TEXT("%s: ground below the camera"), Place.Name), Ground > -1.0e7))
			{
				continue;
			}
			Camera += Up * (Ground + From.Height);
			const FVector Forward = (East - Up * From.Down).GetSafeNormal();
			const FString Name = FString::Printf(TEXT("%s_%s"), Place.Name, From.Name);
			const TArray<FLinearColor> With = Picture(Name, Camera, Forward, Up, true);
			const TArray<FLinearColor> Without = Picture(Name + TEXT("_off"), Camera, Forward, Up, false);
			// where the picture shows the object, and how large: its bounding sphere through a camera of 60 degrees from top to bottom
			const FVector Centre = Foot + Up * (0.5 * Size) - Camera;
			const double Depth = FVector::DotProduct(Centre, Forward), Focal = 0.5 * FKspShot::Height / FMath::Tan(FMath::DegreesToRadians(30.0));
			const double AtX = 0.5 * FKspShot::Width + Focal * FVector::DotProduct(Centre, FVector::CrossProduct(Up, Forward).GetSafeNormal()) / Depth;
			const double AtY = 0.5 * FKspShot::Height - Focal * FVector::DotProduct(Centre, FVector::CrossProduct(Forward, FVector::CrossProduct(Up, Forward)).GetSafeNormal()) / Depth;
			const double Pixels = Focal * Size / Depth;
			int32 Changed = 0, ChangedThere = 0;
			for (int32 I = 0; I < With.Num() && I < Without.Num(); ++I)
			{
				const FLinearColor D = With[I] - Without[I];
				if (FMath::Max3(FMath::Abs(D.R), FMath::Abs(D.G), FMath::Abs(D.B)) > 0.02f)
				{
					++Changed;
					ChangedThere += FMath::Max(FMath::Abs(I % FKspShot::Width - AtX), FMath::Abs(I / FKspShot::Width - AtY)) <= 0.5 * Pixels + 1.0;
				}
			}
			AddInfo(FString::Printf(TEXT("%s: mean luminance %.4f with scatter, %.4f without; %d pixels differ (%.2f %%), %d of them where the nearest %s is, %.1f pixels large around (%.0f, %.0f)"), *Name, MeanLuminance(With), MeanLuminance(Without),
				Changed, 100.0 * Changed / FMath::Max(With.Num(), 1), ChangedThere, Place.Kind, Pixels, AtX, AtY));
			if (Pixels >= 4.0)   // smaller ones can fall between the pixels: no anti-aliasing here
			{
				TestTrue(FString::Printf(TEXT("%s: the nearest %s is to be seen where it stands"), *Name, Place.Kind), ChangedThere > 0);
			}
		}

		for (const FKspScatterKind& Each : State.Kinds)
		{
			if (const UInstancedStaticMeshComponent* Component = PerKind.FindRef(Each.Kind) > 0 ? Scatter->GetComponent(Each.Kind) : nullptr)
			{
				const UMaterialInterface* Used = Component->GetMaterial(0);
				TestTrue(FString::Printf(TEXT("%s: its material"), *Each.Name), Used && Used->GetMaterial()->GetName().StartsWith(TEXT("M_KspScatter")));
				TestEqual(FString::Printf(TEXT("%s: compile errors"), *Each.Name), CompileErrors(Used), FString());
			}
		}

		// the cost of a picture, from 2 m: a sim frame, a capture, and the wait for its pixels; in turns with and without scatter
		const FVector Camera = Foot - East * 2500.0 + Up * 1500.0;
		TArray<double> Times[2];
		for (int32 I = 0; I < 41; ++I)
		{
			for (int32 Without = 0; Without < 2; ++Without)
			{
				if (I == 0)
				{
					Picture(FString(), Camera, East, Up, Without == 0);
				}
				const_cast<UKspScatterView*>(Scatter)->SetHidden(Without == 1);
				TestWorld.World->SendAllEndOfFrameUpdates();
				TArray<FLinearColor> Pixels;
				const double T0 = FPlatformTime::Seconds();
				Shot.Actor->GetCaptureComponent2D()->CaptureScene();
				Shot.Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
				if (I > 0)
				{
					Times[Without].Add(1000.0 * (FPlatformTime::Seconds() - T0));
				}
			}
		}
		Times[0].Sort();
		Times[1].Sort();
		AddInfo(FString::Printf(TEXT("%s: a capture of %d x %d with its pixels read back takes %.2f ms with scatter, %.2f ms without (medians of 40, in turns)"), Place.Name,
			FKspShot::Width, FKspShot::Height, Times[0][20], Times[1][20]));
	}

	// hidden with the terrain: the map view
	TestTrue(TEXT("back to the flight"), Run(2));
	TestFalse(TEXT("the scatter is shown in flight"), Subsystem->GetScatter()->IsHidden());
	Subsystem->MutableSim()->SubmitCommand(KspCommand::MapView, 1);
	TestTrue(TEXT("the map opens"), Run(10) && Subsystem->GetSim()->Camera().bMapValid);
	TestTrue(TEXT("the scatter is hidden in the map view"), Subsystem->GetScatter()->IsHidden());

	// another body, then the setting off: nothing stays
	if (TestTrue(TEXT("back on Kerbin"), Resume(Places[0])))
	{
		TestEqual(TEXT("the kinds are Kerbin's again"), Subsystem->GetScatter()->GetBodyId(), 1);
		TestEqual(TEXT("scatter quads after the change of the body"), Subsystem->GetScatter()->NumQuads(), Ledger.Shown.Num());
		AddInfo(Subsystem->GetScatter()->DescribeStats());
	}
	// the same scene again and again: nothing of the old one stays alive
	struct FAlive
	{
		int32 Instanced = 0, Meshes = 0, Materials = 0, Textures = 0, Ground = 0;
	};
	auto Alive = [&](const TCHAR* When)
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FKspTestWorld::EndRenderFrames();
		FAlive Out;
		for (TObjectIterator<UObject> It; It; ++It)
		{
			Out.Instanced += It->IsA<UInstancedStaticMeshComponent>();
			Out.Meshes += It->IsA<UStaticMesh>();
			Out.Materials += It->IsA<UMaterialInstanceDynamic>();
			Out.Textures += It->IsA<UTexture2D>();
			Out.Ground += It->IsA<UProceduralMeshComponent>();
		}
		const FPlatformMemoryStats Stats = FPlatformMemory::GetStats();
		AddInfo(FString::Printf(TEXT("%s: alive are %d instanced components, %d static meshes, %d dynamic materials, %d textures, %d terrain components; the process holds %.0f MB, %.0f MB committed"),
			When, Out.Instanced, Out.Meshes, Out.Materials, Out.Textures, Out.Ground, Stats.UsedPhysical / 1048576.0, Stats.UsedVirtual / 1048576.0));
		return Out;
	};
	const FAlive First = Alive(TEXT("the grassland"));
	TestTrue(TEXT("the same place again"), Resume(Places[0]));
	const FAlive Second = Alive(TEXT("the grassland, loaded again"));
	TestEqual(TEXT("instanced components after the reload"), Second.Instanced, First.Instanced);
	TestEqual(TEXT("static meshes after the reload"), Second.Meshes, First.Meshes);
	TestEqual(TEXT("dynamic materials after the reload"), Second.Materials, First.Materials);
	TestEqual(TEXT("textures after the reload"), Second.Textures, First.Textures);
	Switch->Set(0.0f, ECVF_SetByCode);
	if (TestTrue(TEXT("the flight resumes without scatter"), Resume(Places[0])))
	{
		TestFalse(TEXT("core has none"), Subsystem->GetSim()->Scatter().bPresent);
		TestEqual(TEXT("none is drawn"), Subsystem->GetScatter()->NumQuads(), 0);
		Alive(TEXT("the grassland without scatter"));
	}
	return true;
}

#endif
