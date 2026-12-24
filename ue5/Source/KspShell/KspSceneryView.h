#pragma once

#include "CoreMinimal.h"
#include "KspRenderAnchor.h"
#include "KspSim.h"
#include "UObject/Object.h"

#include "KspSceneryView.generated.h"

class UKspSkyAssets;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UWorld;

/** CPU copy of an extracted mesh, converted to UE axes and centimetres: what the surface tests cast rays against. */
struct FKspSceneryMesh
{
	TArray<FVector3f> Positions;
	/** The two texture coordinate sets (the second equals the first when the mesh has one). */
	TArray<FVector2f> Uv0, Uv1;
	TArray<uint32> Indices;
};

/** One drawn renderer: object `Object` of the KSC tree (the index of the WP-12c collider tree). */
struct FKspSceneryPiece
{
	int32 Object = INDEX_NONE;
	FString Mesh;
	UStaticMeshComponent* Component = nullptr;
	/** Instance of an instanced component, else INDEX_NONE. */
	int32 Instance = INDEX_NONE;
};

/**
 * Draws the Kerbal Space Center (WP-UE-13) from ue5/GameAssets/ksc, read at run time: the render tree of the Kerbin/KSC PQSCity, at
 * the pose PQSCity::Orientate gives it, with the facility level core uses for the colliders.
 *
 * The C ABI has no scenery pose, so it is derived here from the PQSCity fields core's own data holds (core/data/terrain/pqs_prefab.json)
 * and the body's radius and rotation from the snapshot. Visibility follows core/data/scenery/scenery_colliders.json (levelGroup / level,
 * activeSelf, the city's switched children, the destructibles' replacements). The city exists only within its LOD range of the focus
 * (PQSCity.cs:234) and while the body's sphere is active. Nothing here collides: collision is core's (DESIGN D13).
 */
UCLASS()
class KSPSHELL_API UKspSceneryView : public UObject
{
	GENERATED_BODY()

public:
	/** Kerbin's flightGlobalsIndex. */
	static constexpr int32 BodyIndex = 1;

	/** Reads the descriptions. False (one warning) when the extraction or core's data is not there: nothing is drawn then. */
	bool Init(UWorld* InWorld, const FString& AssetRoot, const FString& RepoRoot);
	/** Places (and builds or unloads) the city. Focus is an Unreal world position. */
	void Update(const FKspRenderAnchor& Anchor, TConstArrayView<FKspBodyState> Bodies, const FVector& Focus, bool bHidden);
	/** Destroys the city's actor. Loaded meshes and textures are kept. */
	void Unload();

	bool IsLoaded() const { return City != nullptr; }
	/** Metres: PQSCity.lod[0].visibleRange. */
	double VisibleRange() const { return Range; }
	/** The city frame in the world, valid while loaded. */
	FTransform CityTransform() const;
	/** The city's local pose on the body (Unity axes, metres), as PQSCity::Orientate computes it. */
	static void CityPose(const FVector& RepositionRadial, double RadiusOffset, double FinalAngle, const FVector& InitialUp, double BodyRadius, FVector& OutPosition, FQuat& OutRotation);

	/** The city's place on the home world, without a scene to read it from: the body's radius (metres) and CityPose's result. */
	bool HomeCity(double& OutBodyRadius, FVector& OutPosition, FQuat& OutRotation) const;

	TConstArrayView<FKspSceneryPiece> Pieces() const { return Drawn; }
	const FKspSceneryMesh* MeshData(const FString& File) const { const TUniquePtr<FKspSceneryMesh>* M = Meshes.Find(File); return M ? M->Get() : nullptr; }
	/** World transform of a piece's mesh. */
	static FTransform PieceTransform(const FKspSceneryPiece& Piece);

	struct FStats
	{
		int32 Objects = 0;
		int32 ActiveObjects = 0;
		int32 Renderers = 0;
		int32 Components = 0;
		int32 InstancedComponents = 0;
		int32 MeshesBuilt = 0;
		int32 Sections = 0;
		int64 Triangles = 0;
		int32 MissingMeshes = 0;
		int32 MissingMaterials = 0;
		int32 MissingTextures = 0;
		int32 Loads = 0;
		double LoadSeconds = 0.0;
		TMap<FString, int32> UnknownShaders;
	};
	const FStats& GetStats() const { return Stats; }
	FString DescribeStats() const;

private:
	struct FRenderer
	{
		FString Mesh;
		TArray<FString> Materials;
		bool bCastShadows = true;
	};
	struct FObject
	{
		int32 Parent = INDEX_NONE;
		/** In the parent's frame, UE axes and centimetres. */
		FTransform Local = FTransform::Identity;
		bool bActive = false;
		TArray<FRenderer> Renderers;
	};

	void Load();
	UStaticMesh* Mesh(const FString& File);
	UMaterialInterface* Material(const FString& File);

	TWeakObjectPtr<UWorld> World;
	FString Root;
	TArray<FObject> Objects;
	FVector Radial = FVector::ZeroVector;
	FVector InitialUp = FVector::ZeroVector;
	double RadiusOffset = 0.0;
	double FinalAngle = 0.0;
	double Range = 0.0;
	/** pqs_prefab.json: Kerbin's celestialBody.Radius. */
	double HomeRadius = 0.0;
	bool bReady = false;
	TArray<FKspSceneryPiece> Drawn;
	TMap<FString, TUniquePtr<FKspSceneryMesh>> Meshes;
	FStats Stats;

	UPROPERTY(Transient)
	TObjectPtr<AActor> City;

	UPROPERTY(Transient)
	TObjectPtr<UKspSkyAssets> Textures;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UStaticMesh>> StaticMeshes;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> Materials;
};
