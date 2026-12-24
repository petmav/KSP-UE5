// The reader of an extracted .kmesh (WP-UE-13, moved here for the editor halls of WP-UE-47).
#include "KspExtractedMesh.h"

#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "KspSceneryView.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"

TSharedPtr<FJsonObject> KspExtracted::ReadJson(const FString& Path)
{
	FString Text;
	TSharedPtr<FJsonObject> Out;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out))
	{
		return nullptr;
	}
	return Out;
}

UStaticMesh* KspExtracted::LoadMesh(UObject* Outer, const FString& Path, FKspSceneryMesh& Copy, const TCHAR*& Why)
{
	const auto Fail = [&Why](const TCHAR* Text) -> UStaticMesh*
	{
		Why = Text;
		return nullptr;
	};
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
	const float *P = Array(TEXT("position"), 3), *N = Array(TEXT("normal"), 3), *T = Array(TEXT("tangent"), 4), *U = Array(TEXT("uv0"), 2), *U1 = Array(TEXT("uv1"), 2);
	const int64 IndexOffset = int64(Info->GetNumberField(TEXT("indexOffset")));
	const int64 IndexCount = int64(Info->GetNumberField(TEXT("indexCount")));
	if (Count <= 0 || !P || IndexCount <= 0 || IndexOffset + IndexCount * 4 > Data.Num())
	{
		return Fail(TEXT("does not match its description"));
	}
	const uint32* Indices = reinterpret_cast<const uint32*>(Data.GetData() + IndexOffset);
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
	UVs.SetNumChannels(2);
	TArray<FVertexInstanceID> Instances;
	Instances.Reserve(Count);
	Description.ReserveNewVertices(Count);
	Description.ReserveNewVertexInstances(Count);
	for (int32 V = 0; V < Count; ++V)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = Axis(P + 3 * V) * float(FKspAxis::CmPerMetre);
		Copy.Positions.Add(Positions[Vertex]);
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
		const FVector2f Uv = U ? FVector2f(U[2 * V], U[2 * V + 1]) : FVector2f::ZeroVector;
		UVs.Set(Instance, 0, Uv);
		UVs.Set(Instance, 1, U1 ? FVector2f(U1[2 * V], U1[2 * V + 1]) : Uv);
		Copy.Uv0.Add(Uv);
		Copy.Uv1.Add(UVs.Get(Instance, 1));
	}

	UStaticMesh* Out = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
	int32 Section = 0;
	for (const TSharedPtr<FJsonValue>& Value : Info->GetArrayField(TEXT("submeshes")))
	{
		const FJsonObject& Sub = *Value->AsObject();
		const int64 First = int64(Sub.GetNumberField(TEXT("firstIndex")));
		const int64 Num = int64(Sub.GetNumberField(TEXT("indexCount")));
		const uint32 Base = uint32(Sub.GetNumberField(TEXT("baseVertex")));
		const FName Slot_(*FString::Printf(TEXT("Section%d"), Section++));
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot_;
		Out->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface), Slot_));
		for (int64 I = First; I + 2 < First + Num && I + 2 < IndexCount; I += 3)
		{
			const uint32 A = Indices[I] + Base, B = Indices[I + 1] + Base, C = Indices[I + 2] + Base;
			if (A != B && B != C && A != C && A < uint32(Count) && B < uint32(Count) && C < uint32(Count))
			{
				Description.CreateTriangle(Group, { Instances[A], Instances[C], Instances[B] });   // Unity's front faces are clockwise
				Copy.Indices.Append({ A, C, B });
			}
		}
	}
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	if (!Out->BuildFromMeshDescriptions({ &Description }, Params))
	{
		return Fail(TEXT("could not be built"));
	}
	return Out;
}
