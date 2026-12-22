// Automation tests of the space center scenery (WP-UE-13). Headless (-nullrhi); they need the extraction ue5/GameAssets.
#include "CoreMinimal.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "Dom/JsonObject.h"
#include "KspSceneryView.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "RHIShaderPlatform.h"
#include "ShaderCompiler.h"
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
	 * The KSC's solid mesh colliders (all, or those tagged LaunchPad), in the city frame (UE axes, cm), read from core's data independently of the view: the object
	 * chain is composed component-wise, in double. ObjectsDrawn: those the view draws something of (the selected level).
	 */
	TArray<FTriangle> Colliders(const TSet<int32>& ObjectsDrawn, bool bPadOnly)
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
			TSet<int32> Replacements, Switched;
			for (const TSharedPtr<FJsonValue>& D : CityValue->AsObject()->GetArrayField(TEXT("destructibles")))
			{
				for (const TSharedPtr<FJsonValue>& Collapsible : D->AsObject()->GetArrayField(TEXT("collapsibles")))
				{
					Replacements.Add(int32(Collapsible->AsObject()->GetNumberField(TEXT("replacement"))));
				}
			}
			for (const TSharedPtr<FJsonValue>& Child : CityValue->AsObject()->GetArrayField(TEXT("children")))
			{
				Switched.Add(int32(Child->AsNumber()));
			}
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
				Selected[I] = (Parent < 0 || Selected[Parent]) && (!O.TryGetStringField(TEXT("levelGroup"), Group) || Drawn[I]) &&
					!Replacements.Contains(I) && (I == 0 || Switched.Contains(I) || O.GetBoolField(TEXT("active")));
				const TArray<TSharedPtr<FJsonValue>>& R = O.GetArrayField(TEXT("rotation"));
				const FTransform Local(FQuat(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber(), R[3]->AsNumber()), Triple(O, TEXT("position")), Triple(O, TEXT("scale")));
				InCity[I] = Parent < 0 ? FTransform::Identity : Local * InCity[Parent];
				if (!Selected[I] || (bPadOnly && O.GetStringField(TEXT("tag")) != TEXT("LaunchPad")))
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

	/** The compile errors of a material's base material on this platform ("" = it compiles; a failed one is drawn as the default material). */
	FString CompileErrors(const UMaterialInterface* Material)
	{
		const UMaterial* Base = Material ? Material->GetMaterial() : nullptr;
		if (!Base)
		{
			return TEXT("no material");
		}
		if (Base == UMaterial::GetDefaultMaterial(MD_Surface))
		{
			return TEXT("the engine's default material");
		}
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		const FMaterialResource* Resource = Base->GetMaterialResource(GMaxRHIShaderPlatform);
		if (!Resource)
		{
			return TEXT("no material resource");
		}
#if WITH_EDITOR
		return FString::Join(Resource->GetCompileErrors(), TEXT("; "));
#else
		// a cooked build keeps no error texts: a material that failed has no shader map
		return Resource->GetGameThreadShaderMap() ? FString() : FString(TEXT("no shader map"));
#endif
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

	// every section of every component is drawn with a material that compiles (a null or failed one is drawn as the engine's default)
	// materials have shader maps only with a renderer: Scripts\test.ps1 -Filter KspUe5.Scenery -Render
	int32 Sections = 0, Bad = 0;
	TSet<const UStaticMeshComponent*> Seen;
	for (const FKspSceneryPiece& Piece : FApp::CanEverRender() ? Scenery->Pieces() : TConstArrayView<FKspSceneryPiece>())
	{
		bool bAlready = false;
		Seen.Add(Piece.Component, &bAlready);
		for (int32 Slot = 0; !bAlready && Slot < Piece.Component->GetNumMaterials(); ++Slot)
		{
			++Sections;
			const FString Errors = CompileErrors(Piece.Component->GetMaterial(Slot));
			if (!Errors.IsEmpty() && ++Bad <= 5)
			{
				AddInfo(FString::Printf(TEXT("%s section %d: %s"), *Piece.Mesh, Slot, *Errors));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d component sections, %d without a working material"), Sections, Bad));
	TestEqual(TEXT("scenery sections without a working material"), Bad, 0);

	// ---- render surface against collider surface, 41 vertical rays on the pad
	TSet<int32> DrawnObjects;
	for (const FKspSceneryPiece& Piece : Scenery->Pieces())
	{
		DrawnObjects.Add(Piece.Object);
	}
	// The samples are the inner points of a 9 x 9 grid on the bounds of the colliders tagged LaunchPad, as WP-12c's ray check chose its
	// points (tools/wp12c/scenery_reference.py); the collider surface is the highest of all the KSC's solid mesh colliders there.
	const TArray<FTriangle> Pad = Colliders(DrawnObjects, true);
	const TArray<FTriangle> All = Colliders(DrawnObjects, false);
	const TArray<FTriangle> Render = RenderTriangles(*Scenery);
	AddInfo(FString::Printf(TEXT("%d pad collider triangles, %d collider triangles, %d render triangles"), Pad.Num(), All.Num(), Render.Num()));
	if (!TestTrue(TEXT("pad collider triangles"), Pad.Num() >= 80) || !TestTrue(TEXT("render triangles"), Render.Num() > 1000))
	{
		return false;
	}
	FBox Bounds(ForceInit);
	for (const FTriangle& T : Pad)
	{
		Bounds += T.A;
		Bounds += T.B;
		Bounds += T.C;
	}
	int32 GrateObject = INDEX_NONE;
	const TSharedPtr<FJsonObject> Tree = Json(FPaths::Combine(Config.ExtractionRoot, TEXT("ksc"), TEXT("Kerbin_KSC.json")));
	for (const TSharedPtr<FJsonValue>& O : Tree->GetArrayField(TEXT("objects")))
	{
		const int32 Index = int32(O->AsObject()->GetNumberField(TEXT("index")));
		if (O->AsObject()->GetStringField(TEXT("path")).EndsWith(TEXT("/Launch Pad Grate")) && DrawnObjects.Contains(Index))
		{
			GrateObject = Index;
		}
	}
	int32 Rays = 0, Within = 0, Grate = 0, Outside = 0;
	double Worst = 0.0;
	for (int32 I = 1; I < 8; ++I)
	{
		for (int32 J = 1; J < 8; ++J)
		{
			const double X = FMath::Lerp(Bounds.Min.X, Bounds.Max.X, I / 8.0), Y = FMath::Lerp(Bounds.Min.Y, Bounds.Max.Y, J / 8.0);
			double PadZ = 0.0, ColliderZ = 0.0, RenderZ = 0.0;
			int32 ColliderObject = 0, RenderObject = -1;
			if (!RayDown(Pad, X, Y, PadZ, ColliderObject))
			{
				continue;
			}
			++Rays;
			RayDown(All, X, Y, ColliderZ, ColliderObject);
			const bool bHit = RayDown(Render, X, Y, RenderZ, RenderObject);
			const double Difference = bHit ? RenderZ - ColliderZ : 0.0;
			if (bHit && FMath::Abs(Difference) <= 1.0)
			{
				++Within;
				Worst = FMath::Max(Worst, FMath::Abs(Difference));
				continue;
			}
			// the game's own data: the grate is drawn 3.23 cm below the pad's collider (there is no grate collider)
			const bool bGrate = bHit && RenderObject == GrateObject && FMath::Abs(Difference + 3.23) < 0.01;
			Grate += bGrate;
			Outside += !bGrate;
			AddInfo(FString::Printf(TEXT("ray (%.0f, %.0f): render %.2f cm (object %d), collider %.2f cm (object %d), difference %+.2f cm%s"), X, Y, RenderZ,
				RenderObject, ColliderZ, ColliderObject, Difference, bGrate ? TEXT(" (grate)") : TEXT("")));
		}
	}
	AddInfo(FString::Printf(TEXT("pad rays: %d, %d within 1 cm (worst %.4f cm), %d on the grate at -3.23 cm, %d other"), Rays, Within, Worst, Grate, Outside));
	TestTrue(TEXT("at least 41 rays on the pad"), Rays >= 41);
	TestEqual(TEXT("rays outside 1 cm that are not the grate's offset"), Outside, 0);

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
		double ColliderZ = 0.0;
		int32 ColliderObject = 0;
		RayDown(All, LowestPoint.X, LowestPoint.Y, ColliderZ, ColliderObject);
		AddInfo(FString::Printf(TEXT("craft's lowest collider point: %+.2f cm from the collider surface (object %d), %+.2f cm from the drawn one (object %d), %.4f m/s"),
			Lowest - ColliderZ, ColliderObject, Lowest - PadZ, PadObject, Vessel->SurfaceSpeed));
		TestTrue(TEXT("the craft rests on the pad collider placed by the view's pose (within 3 cm)"), FMath::Abs(Lowest - ColliderZ) < 3.0);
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

// every master material of the shell (parts, terrain, sky, scenery: all of /Game/Ksp/Materials) compiles
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSceneryMasterMaterialsTest, "KspUe5.Scenery.MasterMaterials",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSceneryMasterMaterialsTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (run with Scripts\\test.ps1 -Filter KspUe5.Scenery -Render)"));
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Ksp"), TEXT("Materials"), TEXT("M_*.uasset")), true, false);
	TestTrue(TEXT("the masters are there"), Files.Num() >= 13);
	for (const FString& File : Files)
	{
		const FString Name = FPaths::GetBaseFilename(File);
		const UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), *Name, *Name));
		const FString Errors = CompileErrors(Material);
		TestTrue(FString::Printf(TEXT("%s compiles %s"), *Name, *Errors), Errors.IsEmpty());
	}
	AddInfo(FString::Printf(TEXT("%d master materials checked"), Files.Num()));
	return true;
}

namespace
{
	/** Level 0 of an extracted DXT1 / DXT5 texture as linear values, rows as stored (v = 0 first). sRGB: the colour channels are decoded. */
	struct FKspImage
	{
		int32 Width = 0, Height = 0;
		TArray<FVector3f> Pixels;

		bool Load(const FString& File, bool bSrgb)
		{
			TArray<uint8> Data;
			if (!FFileHelper::LoadFileToArray(Data, *File) || Data.Num() < 128)
			{
				return false;
			}
			Height = *reinterpret_cast<const int32*>(Data.GetData() + 12);
			Width = *reinterpret_cast<const int32*>(Data.GetData() + 16);
			const bool bDxt1 = FMemory::Memcmp(Data.GetData() + 84, "DXT1", 4) == 0;
			const int32 BlockBytes = bDxt1 ? 8 : 16;
			if (128 + int64((Width + 3) / 4) * ((Height + 3) / 4) * BlockBytes > Data.Num())
			{
				return false;
			}
			Pixels.SetNumZeroed(Width * Height);
			const uint8* Block = Data.GetData() + 128;
			for (int32 By = 0; By < Height; By += 4)
			{
				for (int32 Bx = 0; Bx < Width; Bx += 4, Block += BlockBytes)
				{
					const uint8* C = Block + BlockBytes - 8;
					const uint16 C0 = uint16(C[0] | (C[1] << 8)), C1 = uint16(C[2] | (C[3] << 8));
					auto Rgb = [](uint16 V) { return FVector3f(((V >> 11) & 31) / 31.0f, ((V >> 5) & 63) / 63.0f, (V & 31) / 31.0f); };
					FVector3f Palette[4] = { Rgb(C0), Rgb(C1), FVector3f::ZeroVector, FVector3f::ZeroVector };
					if (C0 > C1 || !bDxt1)
					{
						Palette[2] = (Palette[0] * 2.0f + Palette[1]) / 3.0f;
						Palette[3] = (Palette[0] + Palette[1] * 2.0f) / 3.0f;
					}
					else
					{
						Palette[2] = (Palette[0] + Palette[1]) * 0.5f;
					}
					for (FVector3f& P : Palette)
					{
						for (int32 K = 0; K < 3 && bSrgb; ++K)
						{
							P[K] = P[K] <= 0.04045f ? P[K] / 12.92f : FMath::Pow((P[K] + 0.055f) / 1.055f, 2.4f);
						}
					}
					const uint32 Bits = C[4] | (C[5] << 8) | (C[6] << 16) | (uint32(C[7]) << 24);
					for (int32 I = 0; I < 16; ++I)
					{
						const int32 X = Bx + I % 4, Y = By + I / 4;
						if (X < Width && Y < Height)
						{
							Pixels[Y * Width + X] = Palette[(Bits >> (2 * I)) & 3];
						}
					}
				}
			}
			return true;
		}
		FVector3f Mean() const
		{
			FVector3d Sum = FVector3d::ZeroVector;
			for (const FVector3f& P : Pixels)
			{
				Sum += FVector3d(P);
			}
			return FVector3f(Sum / FMath::Max(1, Pixels.Num()));
		}
		/** The smallest and largest red value within Radius texels of a wrapped coordinate. */
		void Range(const FVector2f& Uv, int32 Radius, float& OutMin, float& OutMax) const
		{
			OutMin = 1.0f;
			OutMax = 0.0f;
			const int32 X = int32(FMath::Frac(Uv.X) * Width), Y = int32(FMath::Frac(Uv.Y) * Height);
			for (int32 Dy = -Radius; Dy <= Radius; ++Dy)
			{
				for (int32 Dx = -Radius; Dx <= Radius; ++Dx)
				{
					const float V = Pixels[((Y + Dy + Height) % Height) * Width + ((X + Dx + Width) % Width)].X;
					OutMin = FMath::Min(OutMin, V);
					OutMax = FMath::Max(OutMax, V);
				}
			}
		}
	};

	/** The sRGB byte of a linear value: what a screenshot shows. */
	int32 Byte(float Linear)
	{
		const float V = Linear <= 0.0031308f ? Linear * 12.92f : 1.055f * FMath::Pow(Linear, 1.0f / 2.4f) - 0.055f;
		return FMath::Clamp(FMath::RoundToInt(V * 255.0f), 0, 255);
	}
	FString Bytes(const FVector3f& C) { return FString::Printf(TEXT("(%d, %d, %d)"), Byte(C.X), Byte(C.Y), Byte(C.Z)); }
}

// Needs a renderer: the ground stand-in's colour against its textures at points of known mask value, and against core's terrain colour
// where the space center's ground ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSceneryGroundColorTest, "KspUe5.Scenery.GroundColor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSceneryGroundColorTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (run with Scripts\\test.ps1 -Filter KspUe5.Scenery -Render)"));
		return true;
	}
	FKspGameConfig Config;
	if (!Mirror(*this, TEXT("sceneryground"), Config))
	{
		return false;
	}
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	FString Error;
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem) || !Subsystem->StartSandboxFlight(Config, TEXT("sceneryground"), Craft, TEXT("LaunchPad"), Error))
	{
		AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
		return false;
	}
	Subsystem->FixedFrameDt = 0.02;
	Subsystem->PresentOverride = true;
	for (int32 Frame = 0; Frame < 30 && Subsystem->GetSim(); ++Frame)
	{
		TestWorld.Tick(0.02f);
	}
	const UKspSceneryView* Scenery = Subsystem->GetScenery();
	if (!TestNotNull(TEXT("the scenery"), Scenery) || !TestTrue(TEXT("loaded"), Scenery->IsLoaded()))
	{
		return false;
	}
	const FTransform City = Scenery->CityTransform();
	const TArray<FTriangle> Render = RenderTriangles(*Scenery);

	ASceneCapture2D* CaptureActor = TestWorld.World->SpawnActor<ASceneCapture2D>();
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
	Target->AddToRoot();
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->InitAutoFormat(128, 128);
	USceneCaptureComponent2D* Capture = CaptureActor->GetCaptureComponent2D();
	Capture->TextureTarget = Target;
	Capture->CaptureSource = SCS_BaseColor;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	// the mean base colour of a patch 4 m wide below a camera 10 m above a point of the city frame
	constexpr double Height = 1000.0, Patch = 400.0;
	auto Colour = [&](const FVector& InCity)
	{
		const FVector Up = City.GetRotation().GetUpVector();
		CaptureActor->SetActorLocationAndRotation(City.TransformPosition(InCity) + Up * Height, (-Up).Rotation());
		Capture->FOVAngle = float(FMath::RadiansToDegrees(2.0 * FMath::Atan(Patch * 0.5 / Height)));
		TestWorld.World->SendAllEndOfFrameUpdates();
		for (int32 I = 0; I < 3; ++I)
		{
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
			Capture->CaptureScene();
			FlushRenderingCommands();
		}
		TArray<FLinearColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
		FVector3f Sum = FVector3f::ZeroVector;
		for (const FLinearColor& P : Pixels)
		{
			Sum += FVector3f(P.R, P.G, P.B);
		}
		return Sum / float(FMath::Max(1, Pixels.Num()));
	};

	// ---- points of the ground meshes whose mask is pure around them and which nothing else of the scenery covers
	struct FSample
	{
		FVector At;
		FString Material;
		bool bTarmac;
		FVector3f Expected, Got;
	};
	TArray<FSample> Samples;
	TMap<FString, TUniquePtr<FKspImage>> Images;
	auto Image = [&](const FString& File, bool bSrgb) -> const FKspImage&
	{
		TUniquePtr<FKspImage>& Slot = Images.FindOrAdd(File);
		if (!Slot)
		{
			Slot = MakeUnique<FKspImage>();
			TestTrue(*File, Slot->Load(FPaths::Combine(Config.ExtractionRoot, File), bSrgb));
		}
		return *Slot;
	};
	const TSharedPtr<FJsonObject> Tree = Json(FPaths::Combine(Config.ExtractionRoot, TEXT("ksc"), TEXT("Kerbin_KSC.json")));
	int32 Found[2] = { 0, 0 };
	for (const FKspSceneryPiece& Piece : Scenery->Pieces())
	{
		const FKspSceneryMesh* Mesh = Scenery->MeshData(Piece.Mesh);
		const TSharedPtr<FJsonObject> Info = Json(FPaths::Combine(Config.ExtractionRoot, Piece.Mesh));
		const TArray<TSharedPtr<FJsonValue>>& Materials = Tree->GetArrayField(TEXT("objects"))[Piece.Object]->AsObject()->GetArrayField(TEXT("renderers"))[0]->AsObject()->GetArrayField(TEXT("materials"));
		const FTransform ToCity = UKspSceneryView::PieceTransform(Piece).GetRelativeTransform(City);
		// Mesh->Indices holds the triangles of every submesh in order, degenerate ones left out: walk the submeshes the same way
		int32 At = 0, SubIndex = 0;
		for (const TSharedPtr<FJsonValue>& Sub : Info->GetArrayField(TEXT("submeshes")))
		{
			const int32 First = At;
			At += int32(Sub->AsObject()->GetNumberField(TEXT("indexCount")));
			const int32 Slot = SubIndex++;
			if (!Materials.IsValidIndex(Slot))
			{
				continue;
			}
			const FString File = Materials[Slot]->AsString();
			const TSharedPtr<FJsonObject> Material = Json(FPaths::Combine(Config.ExtractionRoot, File));
			if (!Material || Material->GetStringField(TEXT("shader")) != TEXT("KSP/Scenery/Diffuse Ground KSC"))
			{
				continue;
			}
			const TSharedPtr<FJsonObject> Textures = Material->GetObjectField(TEXT("textures"));
			auto TextureOf = [&](const TCHAR* Name) { return Textures->GetObjectField(Name)->GetStringField(TEXT("texture")); };
			const FKspImage& Mask = Image(TextureOf(TEXT("_BlendMaskTexture")), false);
			for (int32 T = First; T + 2 < FMath::Min(At, Mesh->Indices.Num()); T += 3)
			{
				const uint32 A = Mesh->Indices[T], B = Mesh->Indices[T + 1], C = Mesh->Indices[T + 2];
				const FVector Pa = ToCity.TransformPosition(FVector(Mesh->Positions[A])), Pb = ToCity.TransformPosition(FVector(Mesh->Positions[B])),
					Pc = ToCity.TransformPosition(FVector(Mesh->Positions[C]));
				const FVector Centre = (Pa + Pb + Pc) / 3.0;
				// large flat triangles only: a 4 m patch at the centroid stays inside
				if (FVector::CrossProduct(Pb - Pa, Pc - Pa).Size() < 2.0 * 2000.0 * 2000.0 || Centre.Size2D() < 15000.0)
				{
					continue;
				}
				float Min, Max;
				Mask.Range((Mesh->Uv1[A] + Mesh->Uv1[B] + Mesh->Uv1[C]) / 3.0f, FMath::Max(8, Mask.Width / 128), Min, Max);
				const bool bTarmac = Min > 0.95f;
				if ((!bTarmac && Max > 0.05f) || Found[bTarmac] >= 4 ||
					Samples.ContainsByPredicate([&](const FSample& S) { return S.bTarmac == bTarmac && FVector::Dist2D(S.At, Centre) < 20000.0; }))
				{
					continue;
				}
				double Top = 0.0;
				int32 TopObject = -1;
				if (!RayDown(Render, Centre.X, Centre.Y, Top, TopObject) || FMath::Abs(Top - Centre.Z) > 1.0)
				{
					continue;
				}
				const FKspImage& Tarmac = Image(TextureOf(TEXT("_TarmacTexture")), true);
				const FKspImage& Near = Image(TextureOf(TEXT("_NearGrassTexture")), true);
				const FKspImage& Far = Image(TextureOf(TEXT("_FarGrassTexture")), true);
				auto Tint = [&](const TCHAR* Name)
				{
					const TArray<TSharedPtr<FJsonValue>>& V = Material->GetObjectField(TEXT("colors"))->GetArrayField(Name);
					return FVector3f(FMath::Pow(float(V[0]->AsNumber()), 2.2f), FMath::Pow(float(V[1]->AsNumber()), 2.2f), FMath::Pow(float(V[2]->AsNumber()), 2.2f));
				};
				// 10 m below the camera: a tenth of the way to the far grass (blend distance 100 m)
				const FVector3f Expected = bTarmac ? Tarmac.Mean() * Tint(TEXT("_TarmacColor")) : FMath::Lerp(Near.Mean(), Far.Mean(), 0.1f) * Tint(TEXT("_GrassColor"));
				Samples.Add({ Centre, FPaths::GetBaseFilename(File), bTarmac, Expected, FVector3f::ZeroVector });
				++Found[bTarmac];
			}
		}
	}
	TestTrue(TEXT("pure grass and pure tarmac points"), Found[0] >= 2 && Found[1] >= 2);
	for (FSample& S : Samples)
	{
		S.Got = Colour(S.At);
		AddInfo(FString::Printf(TEXT("%s at (%.0f, %.0f) m, %s: rendered %s, textures x tint %s (sRGB bytes)"), S.bTarmac ? TEXT("tarmac") : TEXT("grass"),
			S.At.X / 100.0, S.At.Y / 100.0, *S.Material, *Bytes(S.Got), *Bytes(S.Expected)));
		// a 4 m patch against the whole texture's mean: within a quarter
		for (int32 K = 0; K < 3; ++K)
		{
			TestTrue(FString::Printf(TEXT("%s channel %d within 25%% of its inputs"), *S.Material, K), FMath::Abs(S.Got[K] - S.Expected[K]) <= 0.25f * S.Expected[K] + 0.005f);
		}
	}

	// ---- where the space center's ground ends: its grass against core's terrain colour beside it
	TArray<FTriangle> Ground;
	TSet<int32> GroundObjects;
	for (const FKspSceneryPiece& Piece : Scenery->Pieces())
	{
		for (int32 Slot = 0; Slot < Piece.Component->GetNumMaterials(); ++Slot)
		{
			const UMaterialInterface* M = Piece.Component->GetMaterial(Slot);
			if (M && M->GetMaterial()->GetName() == TEXT("M_KspSceneryGround"))
			{
				GroundObjects.Add(Piece.Object);
			}
		}
	}
	for (const FTriangle& T : Render)
	{
		if (GroundObjects.Contains(T.Object))
		{
			Ground.Add(T);
		}
	}
	int32 Edges = 0;
	FVector3f StepSum = FVector3f::ZeroVector;
	for (int32 Direction = 0; Direction < 8; ++Direction)
	{
		const FVector2D D(FMath::Cos(Direction * UE_DOUBLE_PI / 4.0), FMath::Sin(Direction * UE_DOUBLE_PI / 4.0));
		// walk out from the city origin; the edge is the last step with ground below
		double Edge = 0.0, EdgeZ = 0.0;
		for (double R = 20000.0; R < 400000.0; R += 2000.0)
		{
			double Z = 0.0;
			int32 Object = -1;
			if (RayDown(Ground, D.X * R, D.Y * R, Z, Object))
			{
				Edge = R;
				EdgeZ = Z;
			}
		}
		// inside: 30 m in from the edge, the ground the topmost surface there; outside: 30 m out, no scenery at all
		double Z = 0.0, Top = 0.0;
		int32 Object = -1;
		const double In = Edge - 3000.0, Out = Edge + 3000.0;
		if (Edge <= 0.0 || !RayDown(Ground, D.X * In, D.Y * In, Z, Object) || !RayDown(Render, D.X * In, D.Y * In, Top, Object) || Top > Z + 1.0 ||
			RayDown(Render, D.X * Out, D.Y * Out, EdgeZ, Object))
		{
			AddInfo(FString::Printf(TEXT("edge at %3d degrees: not sampled (another surface at the inside or outside point)"), Direction * 45));
			continue;
		}
		const FVector3f Inside = Colour(FVector(D.X * In, D.Y * In, Z));
		const FVector3f Outside = Colour(FVector(D.X * Out, D.Y * Out, Z));
		++Edges;
		StepSum += FVector3f(Byte(Inside.X) - Byte(Outside.X), Byte(Inside.Y) - Byte(Outside.Y), Byte(Inside.Z) - Byte(Outside.Z));
		AddInfo(FString::Printf(TEXT("edge at %3d degrees, %.0f m out: KSC ground %s, terrain %s"), Direction * 45, Edge / 100.0, *Bytes(Inside), *Bytes(Outside)));
	}
	TestTrue(TEXT("edges found"), Edges >= 3);
	AddInfo(FString::Printf(TEXT("mean step at the edge of the KSC ground over %d places, KSC minus terrain in sRGB bytes: (%+.0f, %+.0f, %+.0f)"), Edges,
		StepSum.X / FMath::Max(1, Edges), StepSum.Y / FMath::Max(1, Edges), StepSum.Z / FMath::Max(1, Edges)));
	Target->RemoveFromRoot();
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

// The city released and made again while the render thread is still drawing it, as in play: out of range and back in one flight (its
// meshes and textures are cached), and a new flight in the same session (every file of the sky and the city is loaded again).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSceneryReloadTest, "KspUe5.Scenery.Reload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSceneryReloadTest::RunTest(const FString& Parameters)
{
	FKspGameConfig Config;
	if (!Mirror(*this, TEXT("sceneryreload"), Config))
	{
		return false;
	}
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	FKspTestWorld TestWorld;
	UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
	if (!TestNotNull(TEXT("the sim subsystem"), Subsystem))
	{
		return false;
	}
	USceneCaptureComponent2D* Capture = nullptr;
	if (FApp::CanEverRender())
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(TestWorld.World);
		Target->InitAutoFormat(256, 256);
		Capture = TestWorld.World->SpawnActor<ASceneCapture2D>()->GetCaptureComponent2D();
		Capture->TextureTarget = Target;
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
	}
	int32 Pieces = 0;
	for (int32 Flight = 0; Flight < 3; ++Flight)
	{
		FString Error;
		if (!Subsystem->StartSandboxFlight(Config, TEXT("sceneryreload"), Craft, TEXT("LaunchPad"), Error))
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
		UKspSceneryView* Scenery = const_cast<UKspSceneryView*>(Subsystem->GetScenery());
		if (!TestNotNull(TEXT("the scenery"), Scenery) || !TestTrue(TEXT("loaded"), Scenery->IsLoaded()))
		{
			return false;
		}
		const FTransform City = Scenery->CityTransform();
		const FVector Up = City.GetRotation().GetUpVector();
		const double Range = Scenery->VisibleRange() * 100.0;
		// draws the city from 300 m above it; the render thread is not waited for
		auto Draw = [&]()
		{
			if (Capture)
			{
				Capture->GetOwner()->SetActorLocationAndRotation(City.GetLocation() + Up * 30000.0, (-Up).Rotation());
				TestWorld.World->SendAllEndOfFrameUpdates();
				Capture->CaptureScene();
			}
		};
		Draw();
		Pieces = Flight == 0 ? Scenery->Pieces().Num() : Pieces;
		TestTrue(TEXT("the city has pieces"), Pieces > 100);
		for (int32 Trip = 0; Trip < 2; ++Trip)
		{
			Scenery->Update(Subsystem->GetAnchor(), Subsystem->GetSim()->Bodies(), City.GetLocation() + Up * (Range + 1000.0), false);
			TestFalse(TEXT("unloaded out of range"), Scenery->IsLoaded());
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			Scenery->Update(Subsystem->GetAnchor(), Subsystem->GetSim()->Bodies(), City.GetLocation(), false);
			TestTrue(TEXT("loaded again in range"), Scenery->IsLoaded());
			TestEqual(TEXT("the same pieces"), Scenery->Pieces().Num(), Pieces);
			Draw();
		}
		AddInfo(FString::Printf(TEXT("flight %d: %s"), Flight, *Scenery->DescribeStats()));
		const TWeakObjectPtr<UKspSceneryView> Old = Scenery;
		Subsystem->StopSim();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestFalse(TEXT("the flight's scenery is collected"), Old.IsValid());
	}
	FlushRenderingCommands();
	return true;
}

#endif
