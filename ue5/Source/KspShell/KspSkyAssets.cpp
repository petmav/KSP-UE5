#include "KspSkyAssets.h"

#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "KspShell.h"
#include "KspTexture.h"
#include "MeshDescription.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"

namespace
{
	TSharedPtr<FJsonObject> ReadJson(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Object;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
		}
		return Object;
	}

	TArray<double> Numbers(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<double> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object && Object->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(Value->AsNumber());
			}
		}
		return Out;
	}

	FLinearColor Colour(const TSharedPtr<FJsonObject>& C)
	{
		return FLinearColor(float(C->GetNumberField(TEXT("r"))), float(C->GetNumberField(TEXT("g"))), float(C->GetNumberField(TEXT("b"))),
			float(C->GetNumberField(TEXT("a"))));
	}

	/** One node of a description; the first enabled renderer of the node gives its mesh and material. */
	FKspSkyNode ReadNode(const TSharedPtr<FJsonObject>& In)
	{
		FKspSkyNode Node;
		Node.Name = In->GetStringField(TEXT("name"));
		const TArray<double> P = Numbers(In, TEXT("position")), R = Numbers(In, TEXT("rotation")), S = Numbers(In, TEXT("scale"));
		if (P.Num() == 3 && R.Num() == 4 && S.Num() == 3)
		{
			Node.Position = FVector(P[0], P[1], P[2]);
			Node.Rotation = FQuat(R[0], R[1], R[2], R[3]);
			Node.Scale = S[0];   // the sky's nodes are uniformly scaled
		}
		const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
		if (In->TryGetArrayField(TEXT("renderers"), Renderers))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Renderers)
			{
				const TSharedPtr<FJsonObject> Renderer = Value->AsObject();
				const TArray<double> None;
				const TArray<TSharedPtr<FJsonValue>>* Mats = nullptr;
				if (Renderer->GetBoolField(TEXT("enabled")) && Renderer->TryGetArrayField(TEXT("materials"), Mats) && !Mats->IsEmpty())
				{
					Renderer->TryGetStringField(TEXT("mesh"), Node.Mesh);
					(*Mats)[0]->TryGetString(Node.Material);
					break;
				}
			}
		}
		return Node;
	}

	TSharedPtr<FJsonObject> BehaviourFields(const TSharedPtr<FJsonObject>& Node, const TCHAR* Class)
	{
		const TArray<TSharedPtr<FJsonValue>>* Behaviours = nullptr;
		if (Node->TryGetArrayField(TEXT("behaviours"), Behaviours))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Behaviours)
			{
				if (Value->AsObject()->GetStringField(TEXT("class")) == Class)
				{
					return Value->AsObject()->GetObjectField(TEXT("fields"));
				}
			}
		}
		return nullptr;
	}
}

double FKspBodyAtmosphere::PressureAtm(double Altitude) const
{
	if (!bAtmosphere || Altitude >= Depth || Pressure.IsEmpty())
	{
		return 0.0;
	}
	const double T = FMath::Max(Altitude, Pressure[0].Time);
	int32 I = 0;
	while (I + 2 < Pressure.Num() && T > Pressure[I + 1].Time)
	{
		++I;
	}
	double KPa = Pressure.Last().Value;
	if (I + 1 < Pressure.Num() && T < Pressure[I + 1].Time)
	{
		const FKspCurveKey &A = Pressure[I], &B = Pressure[I + 1];
		const double Dt = B.Time - A.Time, S = (T - A.Time) / Dt, S2 = S * S, S3 = S2 * S;
		KPa = (2 * S3 - 3 * S2 + 1) * A.Value + (S3 - 2 * S2 + S) * Dt * A.OutSlope + (-2 * S3 + 3 * S2) * B.Value + (S3 - S2) * Dt * B.InSlope;
	}
	return FMath::Max(KPa, 0.0) * 0.009869232667160128;
}

bool UKspSkyAssets::Load(const FString& AssetRoot, const FString& RepoRoot)
{
	Root = AssetRoot;
	if (Root.IsEmpty() || !FPaths::DirectoryExists(Root))
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: no extracted game assets at '%s' (ue5/Tools/README.md): no scaled bodies, skybox or sun disc"), *Root);
		return false;
	}

	static const TCHAR* Names[] = { TEXT("Sun"), TEXT("Moho"), TEXT("Eve"), TEXT("Gilly"), TEXT("Kerbin"), TEXT("Mun"), TEXT("Minmus"),
		TEXT("Duna"), TEXT("Ike"), TEXT("Dres"), TEXT("Jool"), TEXT("Laythe"), TEXT("Vall"), TEXT("Tylo"), TEXT("Bop"), TEXT("Pol"), TEXT("Eeloo") };
	for (const TCHAR* Name : Names)
	{
		const FString File = FPaths::Combine(Root, TEXT("scaled_space"), FString(Name) + TEXT(".json"));
		const TSharedPtr<FJsonObject> In = ReadJson(File);
		if (!In)
		{
			UE_LOG(LogKspShell, Warning, TEXT("sky: %s is missing or unreadable"), *File);
			++Failures;
			continue;
		}
		FKspScaledBodyAsset& Body = ScaledBodies.AddDefaulted_GetRef();
		Body.Name = Name;
		Body.FlightGlobalsIndex = int32(In->GetNumberField(TEXT("flightGlobalsIndex")));
		Body.Radius = In->GetNumberField(TEXT("radius"));
		for (const TSharedPtr<FJsonValue>& Value : In->GetArrayField(TEXT("nodes")))
		{
			Body.Nodes.Add(ReadNode(Value->AsObject()));
			// AtmosphereFromGround.Start sets the shell's local scale: scaleToApply, 1.025 when it is not set (AtmosphereFromGround.cs:132).
			// Without it the shell is the planet's size and cuts through the surface
			if (const TSharedPtr<FJsonObject> Shell = BehaviourFields(Value->AsObject(), TEXT("AtmosphereFromGround")))
			{
				if (Shell->GetNumberField(TEXT("doScale")) != 0.0)
				{
					const double ScaleToApply = Shell->GetNumberField(TEXT("scaleToApply"));
					Body.Nodes.Last().Scale = ScaleToApply > 0.0 ? ScaleToApply : double(1.025f);
				}
			}
			if (const TSharedPtr<FJsonObject> Fader = BehaviourFields(Value->AsObject(), TEXT("ScaledSpaceFader")))
			{
				Body.FadeStart = float(Fader->GetNumberField(TEXT("fadeStart")));
				Body.FadeEnd = float(Fader->GetNumberField(TEXT("fadeEnd")));
			}
		}
	}

	const FString CubeFile = FPaths::Combine(Root, TEXT("skybox"), TEXT("galaxy_cube.json"));
	if (const TSharedPtr<FJsonObject> Cube = ReadJson(CubeFile))
	{
		const TArray<TSharedPtr<FJsonValue>>& Nodes = Cube->GetArrayField(TEXT("nodes"));
		for (int32 N = 0; N < Nodes.Num(); ++N)
		{
			const FKspSkyNode Node = ReadNode(Nodes[N]->AsObject());
			if (N == 0)
			{
				GalaxyRootScale = Node.Scale;
				if (const TSharedPtr<FJsonObject> F = BehaviourFields(Nodes[N]->AsObject(), TEXT("GalaxyCubeControl")))
				{
					Params.AtmosFadeLimit = float(F->GetNumberField(TEXT("atmosFadeLimit")));
					Params.GlareFadeLimit = float(F->GetNumberField(TEXT("glareFadeLimit")));
					Params.DaytimeFadeLimit = float(F->GetNumberField(TEXT("daytimeFadeLimit")));
					Params.AirPressureFade = float(F->GetNumberField(TEXT("airPressureFade")));
					Params.GlareFadeLerpRate = float(F->GetNumberField(TEXT("glareFadeLerpRate")));
					Params.MinColor = Colour(F->GetObjectField(TEXT("minGalaxyColor")));
					Params.MaxColor = Colour(F->GetObjectField(TEXT("maxGalaxyColor")));
				}
			}
			else if (!Node.Mesh.IsEmpty())
			{
				Galaxy.Add(Node);
			}
		}
	}
	else
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: %s is missing or unreadable"), *CubeFile);
		++Failures;
	}

	const FString BodiesFile = FPaths::Combine(RepoRoot, TEXT("harness"), TEXT("golden"), TEXT("serialized"), TEXT("celestial_bodies.serialized.json"));
	if (const TSharedPtr<FJsonObject> Doc = ReadJson(BodiesFile))
	{
		for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("bodies")))
		{
			const TSharedPtr<FJsonObject> Body = Value->AsObject()->GetObjectField(TEXT("celestialBody"));
			FKspBodyAtmosphere& Air = Atmospheres.Add(int32(Value->AsObject()->GetNumberField(TEXT("flightGlobalsIndex"))));
			Air.bAtmosphere = Body->GetNumberField(TEXT("atmosphere")) != 0.0;
			Air.Depth = Body->GetNumberField(TEXT("atmosphereDepth"));
			const TSharedPtr<FJsonObject>* Curve = nullptr;
			if (Body->TryGetObjectField(TEXT("atmospherePressureCurve"), Curve))
			{
				for (const TSharedPtr<FJsonValue>& KeyValue : (*Curve)->GetObjectField(TEXT("fCurve"))->GetArrayField(TEXT("m_Curve")))
				{
					const TSharedPtr<FJsonObject> K = KeyValue->AsObject();
					Air.Pressure.Add({ K->GetNumberField(TEXT("time")), K->GetNumberField(TEXT("value")), K->GetNumberField(TEXT("inSlope")),
						K->GetNumberField(TEXT("outSlope")) });
				}
			}
		}
	}
	else
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: %s is missing: no atmosphere"), *BodiesFile);
	}
	return !ScaledBodies.IsEmpty() || !Galaxy.IsEmpty();
}

const FKspSkyMaterial* UKspSkyAssets::Material(const FString& File)
{
	if (TUniquePtr<FKspSkyMaterial>* Found = Materials.Find(File))
	{
		return Found->Get();
	}
	TUniquePtr<FKspSkyMaterial>& Slot = Materials.Add(File);
	const TSharedPtr<FJsonObject> In = ReadJson(FPaths::Combine(Root, File));
	if (!In)
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: material %s is missing or unreadable"), *File);
		++Failures;
		return nullptr;
	}
	Slot = MakeUnique<FKspSkyMaterial>();
	Slot->Shader = In->GetStringField(TEXT("shader"));
	for (const auto& Pair : In->GetObjectField(TEXT("floats"))->Values)
	{
		Slot->Floats.Add(FString(Pair.Key), float(Pair.Value->AsNumber()));
	}
	for (const auto& Pair : In->GetObjectField(TEXT("colors"))->Values)
	{
		const TArray<TSharedPtr<FJsonValue>>& C = Pair.Value->AsArray();
		Slot->Colors.Add(FString(Pair.Key), FLinearColor(float(C[0]->AsNumber()), float(C[1]->AsNumber()), float(C[2]->AsNumber()), float(C[3]->AsNumber())));
	}
	for (const auto& Pair : In->GetObjectField(TEXT("textures"))->Values)
	{
		FString Path;
		if (Pair.Value->AsObject()->TryGetStringField(TEXT("texture"), Path))
		{
			Slot->Textures.Add(FString(Pair.Key), Path);
			FVector4f& Tiling = Slot->Tilings.Add(FString(Pair.Key), FVector4f(1.0f, 1.0f, 0.0f, 0.0f));
			const TArray<TSharedPtr<FJsonValue>>* Pairs = nullptr;
			if (Pair.Value->AsObject()->TryGetArrayField(TEXT("scale"), Pairs) && Pairs->Num() == 2)
			{
				Tiling.X = float((*Pairs)[0]->AsNumber());
				Tiling.Y = float((*Pairs)[1]->AsNumber());
			}
			if (Pair.Value->AsObject()->TryGetArrayField(TEXT("offset"), Pairs) && Pairs->Num() == 2)
			{
				Tiling.Z = float((*Pairs)[0]->AsNumber());
				Tiling.W = float((*Pairs)[1]->AsNumber());
			}
		}
	}
	return Slot.Get();
}

UStaticMesh* UKspSkyAssets::Mesh(const FString& File)
{
	if (File.IsEmpty())
	{
		return nullptr;
	}
	if (const TObjectPtr<UStaticMesh>* Found = Meshes.Find(File))
	{
		return *Found;
	}
	TObjectPtr<UStaticMesh>& Slot = Meshes.Add(File, nullptr);
	auto Fail = [&](const TCHAR* Why) -> UStaticMesh*
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: mesh %s %s"), *File, Why);
		++Failures;
		return nullptr;
	};
	const FString Path = FPaths::Combine(Root, File);
	const TSharedPtr<FJsonObject> Info = ReadJson(Path);
	TArray<uint8> Data;
	if (!Info || !FFileHelper::LoadFileToArray(Data, *FPaths::Combine(FPaths::GetPath(Path), Info->GetStringField(TEXT("binary")))))
	{
		return Fail(TEXT("is missing"));
	}
	const int32 Count = int32(Info->GetNumberField(TEXT("vertexCount")));
	const TSharedPtr<FJsonObject> Arrays = Info->GetObjectField(TEXT("arrays"));
	auto Array = [&](const TCHAR* Name, int32 Components) -> const float*
	{
		const TSharedPtr<FJsonObject>* A = nullptr;
		if (!Arrays->TryGetObjectField(Name, A) || int32((*A)->GetNumberField(TEXT("components"))) != Components)
		{
			return nullptr;
		}
		const int64 Offset = int64((*A)->GetNumberField(TEXT("offset")));
		return Offset + int64(Count) * Components * 4 <= Data.Num() ? reinterpret_cast<const float*>(Data.GetData() + Offset) : nullptr;
	};
	const float *P = Array(TEXT("position"), 3), *N = Array(TEXT("normal"), 3), *T = Array(TEXT("tangent"), 4), *U = Array(TEXT("uv0"), 2);
	const int64 IndexOffset = int64(Info->GetNumberField(TEXT("indexOffset")));
	const int64 IndexCount = int64(Info->GetNumberField(TEXT("indexCount")));
	if (Count <= 0 || !P || IndexCount <= 0 || IndexOffset + IndexCount * 4 > Data.Num())
	{
		return Fail(TEXT("does not match its description"));
	}
	UStaticMesh* Out = BuildMesh(Count, P, N, T, U, reinterpret_cast<const uint32*>(Data.GetData() + IndexOffset), IndexCount);
	if (!Out)
	{
		return Fail(TEXT("could not be built"));
	}
	Slot = Out;
	return Out;
}

UStaticMesh* UKspSkyAssets::BuildMesh(int32 Count, const float* P, const float* N, const float* T, const float* U, const uint32* Indices, int64 IndexCount)
{
	// Unity (x, y, z) -> UE (z, x, y), as FKspAxis::DirectionToUe
	auto Axis = [](const float* V) { return FVector3f(V[2], V[0], V[1]); };

	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TArray<FVertexInstanceID> Instances;
	Instances.Reserve(Count);
	Description.ReserveNewVertices(Count);
	Description.ReserveNewVertexInstances(Count);
	for (int32 V = 0; V < Count; ++V)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = Axis(P + 3 * V);
		const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
		Instances.Add(Instance);
		const FVector3f Normal = N ? Axis(N + 3 * V).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) : FVector3f::UpVector;
		FVector3f Tangent, Other;
		if (T)
		{
			Tangent = Axis(T + 4 * V);
		}
		else
		{
			Normal.FindBestAxisVectors(Tangent, Other);
		}
		Normals[Instance] = Normal;
		Tangents[Instance] = Tangent;
		Signs[Instance] = T && T[4 * V + 3] < 0.0f ? -1.0f : 1.0f;
		UVs.Set(Instance, 0, U ? FVector2f(U[2 * V], U[2 * V + 1]) : FVector2f::ZeroVector);
	}
	UStaticMesh* Out = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Sky");
	Out->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Sky")));
	for (int64 I = 0; I + 2 < IndexCount; I += 3)
	{
		const uint32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
		if (A != B && B != C && A != C && A < uint32(Count) && B < uint32(Count) && C < uint32(Count))
		{
			Description.CreateTriangle(Group, { Instances[A], Instances[C], Instances[B] });   // Unity's front faces are clockwise
		}
	}
	UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
	BuildParams.bFastBuild = true;
	BuildParams.bMarkPackageDirty = false;
	BuildParams.bCommitMeshDescription = false;
	return Out->BuildFromMeshDescriptions({ &Description }, BuildParams) ? Out : nullptr;
}

UTexture2D* UKspSkyAssets::Texture(const FString& File, bool bSrgb, bool bWrapV)
{
	if (File.IsEmpty())
	{
		return nullptr;
	}
	const FString Key = File + (bSrgb ? TEXT("|s") : TEXT("|l")) + (bWrapV ? TEXT("|w") : TEXT(""));
	if (const TObjectPtr<UTexture2D>* Found = Textures.Find(Key))
	{
		return *Found;
	}
	TObjectPtr<UTexture2D>& Slot = Textures.Add(Key, nullptr);
	TArray64<uint8> Data;
	if (File.EndsWith(TEXT(".png")))
	{
		// the uncompressed textures of the extraction: mip 0 only, rows in the same order as the DDS files (bottom first)
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
		TArray<uint8> Bgra;
		UTexture2D* Image = nullptr;
		if (FFileHelper::LoadFileToArray(Data, *FPaths::Combine(Root, File)) && Png && Png->SetCompressed(Data.GetData(), Data.Num()) &&
			Png->GetRaw(ERGBFormat::BGRA, 8, Bgra))
		{
			const TConstArrayView64<uint8> Level0(Bgra.GetData(), Bgra.Num());
			Image = KspTexture::Create(Png->GetWidth(), Png->GetHeight(), PF_B8G8R8A8, MakeArrayView(&Level0, 1), bSrgb, TA_Wrap, TA_Clamp);
		}
		if (!Image)
		{
			UE_LOG(LogKspShell, Warning, TEXT("sky: texture %s is missing or unreadable"), *File);
			++Failures;
			return nullptr;
		}
		Slot = Image;
		return Image;
	}
	auto Word = [&Data](int64 At) { uint32 V; FMemory::Memcpy(&V, Data.GetData() + At, 4); return V; };
	if (!FFileHelper::LoadFileToArray(Data, *FPaths::Combine(Root, File)) || Data.Num() < 148 || Word(0) != 0x20534444u /* "DDS " */)
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: texture %s is missing or not a DDS file"), *File);
		++Failures;
		return nullptr;
	}
	const int32 Height = int32(Word(12)), Width = int32(Word(16)), MipCount = FMath::Max(1, int32(Word(28)));
	const uint32 FourCc = Word(84);
	EPixelFormat Format = PF_Unknown;
	int64 Offset = 128;
	int32 BlockBytes = 16;
	if (FourCc == 0x31545844u /* DXT1 */)
	{
		Format = PF_DXT1;
		BlockBytes = 8;
	}
	else if (FourCc == 0x35545844u /* DXT5 */)
	{
		Format = PF_DXT5;
	}
	else if (FourCc == 0x30315844u /* DX10 */ && (Word(128) == 98u || Word(128) == 99u))
	{
		Format = PF_BC7;
		Offset = 148;
	}
	if (Format == PF_Unknown || Width <= 0 || Height <= 0)
	{
		UE_LOG(LogKspShell, Warning, TEXT("sky: texture %s has an unsupported format"), *File);
		++Failures;
		return nullptr;
	}
	TArray<TConstArrayView64<uint8>> Levels;
	for (int32 Level = 0; Level < MipCount; ++Level)
	{
		const int64 Size = int64(FMath::DivideAndRoundUp(FMath::Max(1, Width >> Level), 4)) * FMath::DivideAndRoundUp(FMath::Max(1, Height >> Level), 4) * BlockBytes;
		if (Offset + Size > Data.Num())
		{
			break;
		}
		Levels.Emplace(Data.GetData() + Offset, Size);
		Offset += Size;
	}
	// the sky cube's faces end at their edges; the planets' maps wrap in longitude
	UTexture2D* Out = KspTexture::Create(Width, Height, Format, Levels, bSrgb, File.Contains(TEXT("GalaxyTex")) ? TA_Clamp : TA_Wrap, bWrapV ? TA_Wrap : TA_Clamp);
	if (!Out)
	{
		++Failures;
		return nullptr;
	}
	Slot = Out;
	return Out;
}
