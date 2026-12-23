#pragma once

#include "CoreMinimal.h"
#include "InstanceDataTypes.h"
#include "KspRenderAnchor.h"
#include "KspSim.h"
#include "UObject/Object.h"

#include "KspScatterView.generated.h"

class UInstancedStaticMeshComponent;
class UKspSkyAssets;
class UMaterialInterface;
class UStaticMesh;

/**
 * The trees, grass and rocks on the terrain of the dominant body as core's PQSLandControl places them (WP-UE-11d): one instanced static
 * mesh component per kind. The instances of a scatter quad are added and removed when core lists it, nothing is done in between. Like the
 * terrain (UKspTerrainView) everything hangs below one actor that stands for the body's fixed frame. A component stands near the instances
 * it holds, because an instance's place is a float relative to it: when a quad comes in farther away than RebaseDistance, it moves there.
 */
UCLASS()
class KSPSHELL_API UKspScatterView : public UObject
{
	GENERATED_BODY()

public:
	/** The kinds of a body with their meshes and materials (GameAssets/pqs/scatter.json). A kind without them is not drawn. */
	void Setup(UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName, const FKspScatterState& State);
	/** One frame of the scatter stream, the removed quads first. */
	void Apply(UWorld* World, TConstArrayView<FKspScatterQuad> Added, TConstArrayView<FKspScatterRemoved> Removed);
	/** Puts the body frame where the snapshot has it, relative to the render anchor. */
	void Place(const FKspRenderAnchor& Anchor, TConstArrayView<FKspBodyState> Bodies);
	void SetHidden(bool bHidden);
	bool IsHidden() const;
	/** Destroys what is drawn (scene change); the kinds stay. */
	void Clear();

	int32 GetBodyId() const { return BodyId; }
	int32 NumQuads() const { return Quads.Num(); }
	/** The component of a kind; null while the kind has not been drawn. */
	const UInstancedStaticMeshComponent* GetComponent(int32 Kind) const;
	/** The instances of a scatter quad as the component holds them, in the body's frame (centimetres). False when the quad is not drawn. */
	bool GetInstances(uint32 QuadId, TArray<FTransform>& Out) const;

	/** Centimetres: 5 km keep an instance's place exact to 0.03 cm. */
	static constexpr double RebaseDistance = 500000.0;

	struct FStats
	{
		int32 Added = 0;
		int32 Removed = 0;
		int32 MaxQuads = 0;
		int32 MaxInstances = 0;
		int32 Rebases = 0;
		/** Seconds spent adding and removing instances, and the longest single frame of it. */
		double Seconds = 0.0;
		double MaxFrameSeconds = 0.0;
	};
	const FStats& GetStats() const { return Stats; }
	FString DescribeStats() const;

private:
	struct FQuad
	{
		int32 Kind = INDEX_NONE;
		FVector Origin = FVector::ZeroVector;
		TArray<FTransform> Instances;
		TArray<FPrimitiveInstanceId> Ids;
	};
	UInstancedStaticMeshComponent* FindOrMake(UWorld* World, int32 Kind);
	void AddToComponent(UInstancedStaticMeshComponent& Component, FQuad& Quad);

	int32 BodyId = INDEX_NONE;
	TArray<FKspScatterKind> Kinds;
	TMap<uint32, FQuad> Quads;
	int32 NumInstances = 0;
	FStats Stats;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> Materials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;

	UPROPERTY(Transient)
	TObjectPtr<AActor> BodyFrame;
};
