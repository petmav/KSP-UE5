#pragma once

#include "CoreMinimal.h"
#include "KspEditorCamera.h"
#include "UObject/GCObject.h"

class AActor;
class FJsonObject;
class UKspSkyAssets;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;
class UWorld;

/**
 * The inside of the Vehicle Assembly Building or the Spaceplane Hangar (WP-UE-47), from ue5/GameAssets/editor_halls
 * (ue5/Tools/extract_editor_halls.py): the scene EditorDriver adds ("VABscenery" / "SPHscenery", EditorDriver.cs:96-105) and the
 * interior scene of the building's level (Upgradeables/UpgradeableInteriorScene.cs). The surfaces compute the scene's light
 * themselves (M_KspHall: lightmaps, ambient, the lights Unity runs at run time); two Unreal suns made of the same lights light the ship.
 * The crew is not in the extraction. Without the extraction Build returns false and the editor draws its grey hall.
 */
class KSPSHELL_API FKspEditorHall : public FGCObject
{
public:
	struct FStats
	{
		int32 Level = -1;
		FString Scene;
		int32 Objects = 0;
		int32 Renderers = 0;
		int32 Components = 0;
		int32 InstancedComponents = 0;
		int32 Sections = 0;
		int32 LightmappedRenderers = 0;
		int32 SceneLights = 0;
		int32 ShipLights = 0;
		int32 MissingMeshes = 0;
		int32 MissingMaterials = 0;
		int32 MissingTextures = 0;
		TMap<FString, int32> UnknownShaders;
		/** Faces of the editor scene's skybox (6), and the height (cm) of the hall's shadow receiver. */
		int32 SkyFaces = 0;
		double ShadowHeight = 0.0;
		double LoadSeconds = 0.0;
	};

	FKspEditorHall();
	~FKspEditorHall();

	/** Facility 1 VAB, 2 SPH; level 0..2, -1 the highest. */
	bool Build(UWorld* World, const FString& AssetRoot, int32 Facility, int32 Level);
	/** Once a frame: the camera, which the surfaces need for positions relative to it. */
	/** Per frame: the camera (the sky stays around it). */
	void Update(const FVector& CameraAt);
	/** The soft shadow under the ship, at the height of the game's shadow receiver; an invalid box hides it. */
	void SetShadow(const FBox& Ship);
	void Destroy();

	bool IsBuilt() const { return Actor.IsValid(); }
	const AActor* GetActor() const { return Actor.Get(); }
	const FStats& GetStats() const { return Stats; }
	FString DescribeStats() const;

	/** The camera's numbers: the prefab's VABCamera / SPHCamera and the level's EditorBounds. False without the extraction. */
	static bool ReadLimits(const FString& AssetRoot, int32 Facility, int32 Level, FKspEditorCameraLimits& Out);
	/** The extraction is there. */
	static bool Available(const FString& AssetRoot);

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FKspEditorHall"); }

private:
	struct FLight
	{
		int32 Type = 0;          // Unity: 0 spot, 1 directional, 2 point
		FVector Position = FVector::ZeroVector;
		FVector Forward = FVector::ForwardVector;
		FLinearColor Value;      // colour * intensity, gamma values
		double RangeCm = 0.0;
		double CosOuter = -2.0, CosInner = 1.0;
		uint32 Mask = 0;
	};
	struct FPiece
	{
		FString Mesh;
		TArray<FString> Materials;
		FTransform World = FTransform::Identity;
		int32 Layer = 0;
		FLinearColor LightmapSt = FLinearColor(1, 1, 0, 0);
		FString LightmapFile;
	};

	void Collect(const TSharedPtr<FJsonObject>& Scene, const FVector* RootAt, TArray<FPiece>& Pieces);
	UStaticMesh* Mesh(const FString& Root, const FString& File);
	UMaterialInstanceDynamic* Material(const FString& Root, const FString& File, const FPiece& Piece, UTexture2D* Lights, int32 NumLights);
	UTexture2D* LightTexture(const FBox& Bounds, int32 Layer, int32& OutCount);
	void ShipLights(const FVector& Spawn);
	void Screen(UWorld* World);
	void BuildSky(const FString& Root, const FString& File);
	void BuildShadow();

	TWeakObjectPtr<AActor> Actor, Volume;
	TWeakObjectPtr<UProceduralMeshComponent> Sky;
	TWeakObjectPtr<UStaticMeshComponent> Shadow;
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Extra;
	TObjectPtr<UTexture2D> ShadowTexture;
	TArray<FLight> Lights;
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> CameraRelative;
	TMap<FString, TObjectPtr<UStaticMesh>> Meshes;
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> Instances;
	TMap<FString, TObjectPtr<UTexture2D>> LightTextures;
	TObjectPtr<UKspSkyAssets> Textures;
	FLinearColor Ambient[3];
	FLinearColor FogColor = FLinearColor::Black;
	FVector4 Fog = FVector4(0, 0, 0, 0);   // mode (0 none), start, end, density
	FStats Stats;
};
