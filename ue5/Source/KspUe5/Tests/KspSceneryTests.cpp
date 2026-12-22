// Automation tests of the space center scenery (WP-UE-13). Headless (-nullrhi); they need the extraction ue5/GameAssets.
#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "KspSceneryView.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FTriangle
	{
		FVector A, B, C;
		int32 Object;
	};

	/** The highest hit of a vertical ray (UE Z = Unity up in the city frame). */
	bool RayDown(const TArray<FTriangle>& Triangles, double X, double Y, double& OutZ, int32& OutObject)
	{
		bool bHit = false;
		for (const FTriangle& T : Triangles)
		{
			const double Det = (T.B.Y - T.C.Y) * (T.A.X - T.C.X) + (T.C.X - T.B.X) * (T.A.Y - T.C.Y);
			if (FMath::Abs(Det) < 1e-6)
			{
				continue;
			}
			const double U = ((T.B.Y - T.C.Y) * (X - T.C.X) + (T.C.X - T.B.X) * (Y - T.C.Y)) / Det;
			const double V = ((T.C.Y - T.A.Y) * (X - T.C.X) + (T.A.X - T.C.X) * (Y - T.C.Y)) / Det;
			if (U < -1e-9 || V < -1e-9 || U + V > 1.0 + 1e-9)
			{
				continue;
			}
			const double Z = U * T.A.Z + V * T.B.Z + (1.0 - U - V) * T.C.Z;
			if (!bHit || Z > OutZ)
			{
				OutZ = Z;
				OutObject = T.Object;
				bHit = true;
			}
		}
		return bHit;
	}

	TSharedPtr<FJsonObject> Json(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		FFileHelper::LoadFileToString(Text, *File);
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out);
		return Out;
	}

	FVector Triple(const FJsonObject& Object, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = Object.GetArrayField(Field);
		return FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber());
	}

	/**
	 * The mesh colliders tagged LaunchPad, in the city frame (UE axes, cm), read from core's data independently of the view: the object
	 * chain is composed component-wise, in double. ObjectsDrawn: those the view draws something of (the selected level).
	 */
	TArray<FTriangle> PadColliders(const TSet<int32>& ObjectsDrawn)
	{
		const FString Dir = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("core"), TEXT("data"), TEXT("scenery"));
		const TSharedPtr<FJsonObject> Doc = Json(FPaths::Combine(Dir, TEXT("scenery_colliders.json")));
		TArray<uint8> Blob;
		FFileHelper::LoadFileToArray(Blob, *FPaths::Combine(Dir, TEXT("scenery_meshes.bin")));
		TArray<FTriangle> Out;
		if (!Doc || Blob.IsEmpty())
		{
			return Out;
		}
		const TArray<TSharedPtr<FJsonValue>>& Meshes = Doc->GetArrayField(TEXT("meshes"));
		for (const TSharedPtr<FJsonValue>& CityValue : Doc->GetArrayField(TEXT("cities")))
		{
			if (CityValue->AsObject()->GetStringField(TEXT("name")) != TEXT("Kerbin/KSC"))
			{
				continue;
			}
			const TArray<TSharedPtr<FJsonValue>>& Objects = CityValue->AsObject()->GetArrayField(TEXT("objects"));
			TArray<FTransform> InCity;   // Unity axes, metres
			InCity.SetNum(Objects.Num());
			// objects of the level the view selected: a level subtree is kept when the view draws anything in it
			TArray<bool> Selected;
			Selected.Init(true, Objects.Num());
			TArray<bool> Drawn;
			Drawn.Init(false, Objects.Num());
			for (int32 I = Objects.Num() - 1; I >= 0; --I)
			{
				Drawn[I] |= ObjectsDrawn.Contains(I);
				const int32 Parent = int32(Objects[I]->AsObject()->GetNumberField(TEXT("parent")));
				if (Parent >= 0)
				{
					Drawn[Parent] |= Drawn[I];
				}
			}
			for (int32 I = 0; I < Objects.Num(); ++I)
			{
				const FJsonObject& O = *Objects[I]->AsObject();
				const int32 Parent = int32(O.GetNumberField(TEXT("parent")));
				FString Group;
				Selected[I] = (Parent < 0 || Selected[Parent]) && (!O.TryGetStringField(TEXT("levelGroup"), Group) || Drawn[I]);
				const TArray<TSharedPtr<FJsonValue>>& R = O.GetArrayField(TEXT("rotation"));
				const FTransform Local(FQuat(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber(), R[3]->AsNumber()), Triple(O, TEXT("position")), Triple(O, TEXT("scale")));
				InCity[I] = Parent < 0 ? FTransform::Identity : Local * InCity[Parent];
				if (!Selected[I] || O.GetStringField(TEXT("tag")) != TEXT("LaunchPad"))
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& ColliderValue : O.GetArrayField(TEXT("colliders")))
				{
					const FJsonObject& Collider = *ColliderValue->AsObject();
					if (Collider.GetStringField(TEXT("type")) != TEXT("Mesh") || Collider.GetBoolField(TEXT("trigger")) || !Collider.GetBoolField(TEXT("enabled")))
					{
						continue;
					}
					const FJsonObject& Mesh = *Meshes[int32(Collider.GetNumberField(TEXT("mesh")))]->AsObject();
					const int64 Vertices = int64(Mesh.GetNumberField(TEXT("vertexCount"))), Indices = int64(Mesh.GetNumberField(TEXT("indexCount")));
					const uint8* Data = Blob.GetData() + int64(Mesh.GetNumberField(TEXT("offset")));
					auto Point = [&](int64 Index)
					{
						uint32 V;
						FMemory::Memcpy(&V, Data + Vertices * 12 + Index * 4, 4);
						float F[3];
						FMemory::Memcpy(F, Data + int64(V) * 12, 12);
						return FKspAxis::PositionToUe(InCity[I].TransformPosition(FVector(F[0], F[1], F[2])));
					};
					for (int64 T = 0; T + 2 < Indices; T += 3)
					{
						Out.Add({ Point(T), Point(T + 1), Point(T + 2), I });
					}
				}
			}
		}
		return Out;
	}

	TArray<FTriangle> RenderTriangles(const UKspSceneryView& Scenery)
	{
		TArray<FTriangle> Out;
		const FTransform ToCity = Scenery.CityTransform().Inverse();
		for (const FKspSceneryPiece& Piece : Scenery.Pieces())
		{
			const FKspSceneryMesh* Mesh = Scenery.MeshData(Piece.Mesh);
			const FTransform World = UKspSceneryView::PieceTransform(Piece);
			TArray<FVector> Points;
			for (const FVector3f& P : Mesh->Positions)
			{
				Points.Add(ToCity.TransformPosition(World.TransformPosition(FVector(P))));
			}
			for (int32 T = 0; T + 2 < Mesh->Indices.Num(); T += 3)
			{
				Out.Add({ Points[Mesh->Indices[T]], Points[Mesh->Indices[T + 1]], Points[Mesh->Indices[T + 2]], Piece.Object });
			}
		}
		return Out;
	}

	bool Mirror(FAutomationTestBase& Test, const TCHAR* Name, FKspGameConfig& Out)
	{
		Out = KspTestPaths::MirrorGameConfig(Name);
		Out.ExtractionRoot = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
		if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Out) && !FKspGame::Shutdown())
		{
			Test.AddError(TEXT("core is initialised with another configuration and a sim is running"));
			return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSceneryPadTest, "KspUe5.Scenery.Pad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSceneryPadTest::RunTest(const FString& Parameters)
{
	FKspGameConfig Config;
	if (!Mirror(*this, TEXT("scenery"), Config))
	{
		return false;
	}
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error;
	if (!TestNotNull(TEXT("the game world has the sim subsystem"), Subsystem) ||
		!Subsystem->StartSandboxFlight(Config, TEXT("scenery"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	for (int32 Frame = 0; Frame < 250 && Subsystem->GetSim(); ++Frame)
	{
		TestWorld.Tick(0.02f);
	}
	const FKspSim* Sim = Subsystem->GetSim();
	const UKspSceneryView* Scenery = Subsystem->GetScenery();
	const FKspVesselState* Vessel = Sim ? Sim->ActiveVessel() : nullptr;
	if (!TestNotNull(TEXT("the sim runs"), Sim) || !TestNotNull(TEXT("the scenery view exists"), Scenery) || !TestNotNull(TEXT("M2 is the active vessel"), Vessel) ||
		!TestTrue(TEXT("the space center is loaded"), Scenery->IsLoaded()))
	{
		return false;
	}
	const UKspSceneryView::FStats& Stats = Scenery->GetStats();
	AddInfo(FString::Printf(TEXT("scenery: %s"), *Scenery->DescribeStats()));
	TestEqual(TEXT("missing meshes"), Stats.MissingMeshes, 0);
	TestEqual(TEXT("missing materials"), Stats.MissingMaterials, 0);
	TestEqual(TEXT("missing textures"), Stats.MissingTextures, 0);
	TestEqual(TEXT("unknown shaders"), Stats.UnknownShaders.Num(), 0);

	// ---- render surface against collider surface, 41 vertical rays on the pad
	TSet<int32> DrawnObjects;
	for (const FKspSceneryPiece& Piece : Scenery->Pieces())
	{
		DrawnObjects.Add(Piece.Object);
	}
	const TArray<FTriangle> Colliders = PadColliders(DrawnObjects);
	const TArray<FTriangle> Render = RenderTriangles(*Scenery);
	if (!TestTrue(TEXT("pad collider triangles"), Colliders.Num() > 100) || !TestTrue(TEXT("render triangles"), Render.Num() > 1000))
	{
		return false;
	}
	// the sample points of WP-12c's ray check (tools/wp12c/scenery_reference.py): the 7 x 7 inner points of a 9 x 9 grid on the bounds
	FBox Bounds(ForceInit);
	for (const FTriangle& T : Colliders)
	{
		Bounds += T.A;
		Bounds += T.B;
		Bounds += T.C;
	}
	int32 Rays = 0, Within = 0, NoRender = 0, Above = 0;
	double WorstWithin = 0.0;
	for (int32 I = 1; I < 8; ++I)
	{
		for (int32 J = 1; J < 8; ++J)
		{
			const double X = FMath::Lerp(Bounds.Min.X, Bounds.Max.X, I / 8.0), Y = FMath::Lerp(Bounds.Min.Y, Bounds.Max.Y, J / 8.0);
			double ColliderZ = 0.0, RenderZ = 0.0;
			int32 ColliderObject = 0, RenderObject = 0;
			if (!RayDown(Colliders, X, Y, ColliderZ, ColliderObject))
			{
				continue;
			}
			++Rays;
			if (!RayDown(Render, X, Y, RenderZ, RenderObject))
			{
				++NoRender;
				AddInfo(FString::Printf(TEXT("ray (%.0f, %.0f): collider %.2f cm (object %d), no render surface"), X, Y, ColliderZ, ColliderObject));
				continue;
			}
			const double Difference = RenderZ - ColliderZ;
			if (FMath::Abs(Difference) <= 1.0)
			{
				++Within;
				WorstWithin = FMath::Max(WorstWithin, FMath::Abs(Difference));
			}
			else
			{
				Above += Difference > 0.0;
				AddInfo(FString::Printf(TEXT("ray (%.0f, %.0f): render %.2f cm (object %d), collider %.2f cm (object %d), difference %+.2f cm"), X, Y, RenderZ, RenderObject,
					ColliderZ, ColliderObject, Difference));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("pad rays: %d with a collider hit, %d within 1 cm (worst %.4f cm), %d render higher, %d lower, %d without render"), Rays, Within, WorstWithin,
		Above, Rays - Within - NoRender - Above, NoRender));
	TestEqual(TEXT("rays on the pad"), Rays, 41);
	TestEqual(TEXT("rays within 1 cm"), Within, Rays);

	// ---- the pose against core's own placement: the craft rests on core's collider, so its lowest point lies on the drawn pad
	const FKspRenderAnchor& Anchor = Subsystem->GetAnchor();
	const FTransform ToCity = Scenery->CityTransform().Inverse();
	double Lowest = TNumericLimits<double>::Max();
	FVector LowestPoint = FVector::ZeroVector;
	for (const FKspPartState& Part : Sim->Parts())
	{
		if (Part.VesselId != Vessel->Id)
		{
			continue;
		}
		TArray<FKspColliderProxy> Proxies;
		Sim->GetPartColliders(Part.Id, Proxies);
		const FTransform PartWorld(Part.Rotation, Anchor.ToWorld(Part.Position));
		for (const FKspColliderProxy& Proxy : Proxies)
		{
			const FTransform ToWorld = Proxy.Frame * PartWorld;
			auto Take = [&](const FVector& Local)
			{
				const FVector P = ToCity.TransformPosition(ToWorld.TransformPosition(Local));
				if (P.Z < Lowest)
				{
					Lowest = P.Z;
					LowestPoint = P;
				}
			};
			if (Proxy.Kind == FKspColliderProxy::EKind::ConvexHull)
			{
				for (const FVector& P : Proxy.HullPoints)
				{
					Take(P);
				}
			}
			else if (Proxy.Kind == FKspColliderProxy::EKind::Box)
			{
				for (int32 C = 0; C < 8; ++C)
				{
					Take(FVector(C & 1 ? 1 : -1, C & 2 ? 1 : -1, C & 4 ? 1 : -1) * Proxy.HalfExtents);
				}
			}
		}
	}
	double PadZ = 0.0;
	int32 PadObject = 0;
	if (TestTrue(TEXT("a drawn surface below the craft"), Lowest < TNumericLimits<double>::Max() && RayDown(Render, LowestPoint.X, LowestPoint.Y, PadZ, PadObject)))
	{
		AddInfo(FString::Printf(TEXT("craft's lowest collider point %.2f cm above the drawn surface (object %d), surface speed %.4f m/s"), Lowest - PadZ, PadObject,
			Vessel->SurfaceSpeed));
		TestTrue(TEXT("the craft rests on the drawn pad (within 3 cm)"), FMath::Abs(Lowest - PadZ) < 3.0);
	}

	// ---- range: out of PQSCity's LOD range the city is unloaded, back in range it is loaded again
	UKspSceneryView* Mutable = const_cast<UKspSceneryView*>(Scenery);
	const FVector Here = Scenery->CityTransform().GetLocation();
	const double Range = Scenery->VisibleRange() * 100.0;
	TestEqual(TEXT("PQSCity visible range (m)"), Scenery->VisibleRange(), 50000.0);
	Mutable->Update(Anchor, Sim->Bodies(), Here + FVector(Range + 1000.0, 0, 0), false);
	TestFalse(TEXT("unloaded out of range"), Scenery->IsLoaded());
	Mutable->Update(Anchor, Sim->Bodies(), Here + FVector(Range - 1000.0, 0, 0), true);
	TestTrue(TEXT("loaded again in range"), Scenery->IsLoaded());
	AddInfo(FString::Printf(TEXT("reload from the cache: %.3f s"), Scenery->GetStats().LoadSeconds));
	Subsystem->StopSim();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSceneryMissingTest, "KspUe5.Scenery.Missing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSceneryMissingTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("scenery: "), EAutomationExpectedErrorFlags::Contains, 0);
	FKspTestWorld TestWorld;
	UKspSceneryView* Scenery = NewObject<UKspSceneryView>();
	TestFalse(TEXT("no extraction"), Scenery->Init(TestWorld.World, FString(), KspTestPaths::RepoRoot()));
	TestFalse(TEXT("absent directory"), Scenery->Init(TestWorld.World, FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("no-such-directory")), KspTestPaths::RepoRoot()));
	Scenery->Update(FKspRenderAnchor(), {}, FVector::ZeroVector, false);
	TestFalse(TEXT("nothing is drawn"), Scenery->IsLoaded());
	return true;
}

#endif
