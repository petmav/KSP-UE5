#pragma once

#include "CoreMinimal.h"
#include "KspMapExtras.h"
#include "KspRenderAnchor.h"
#include "KspSceneLightBridge.h"
#include "KspSim.h"
#include "KspSkyAssets.h"
#include "UObject/Object.h"

#include "KspSkyView.generated.h"

class ADirectionalLight;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class USkyAtmosphereComponent;
class UStaticMeshComponent;
class UTexture2D;

/** What the sky needs of one frame. Positions are Unreal world units unless said otherwise. */
struct FKspSkyFrame
{
	TConstArrayView<FKspBodyState> Bodies;
	FKspRenderAnchor Anchor;
	/** The camera: in the flight view relative to the render anchor, in map view in scaled space. */
	FVector CameraPosition = FVector::ZeroVector;
	FVector CameraForward = FVector::ForwardVector;
	double VerticalFov = 60.0;
	bool bMap = false;
	/** Unit vector from the dominant body's centre to the sun. */
	FVector SunDirection = FVector::ForwardVector;
	/** Planetarium.Rotation, UE axes: the skybox turns with it. */
	FQuat PlanetariumRotation = FQuat::Identity;
	/** The dominant body's ocean is drawn: the planet opacity of its sphere, which fades later than the land (WP-UE-11c). */
	TOptional<float> OceanFade;
	/** The game's light of this frame (UKspSceneLight). Unset without the extracted values: a white sun of 10 lux. */
	TOptional<FKspSceneLight> Light;
};

/**
 * The sky (WP-UE-12, ue5/DESIGN.md 3.3, D10): one actor per body with the game's ScaledVersion mesh and textures, the GalaxyCube, the
 * Sun's surface and coronas, the sunlight and the atmosphere of the dominant body. Everything is placed from the frame's values; no
 * state is kept but the eased glare term of the skybox. In map view the bodies sit in scaled units around the dominant body.
 */
UCLASS()
class KSPSHELL_API UKspSkyView : public UObject
{
	GENERATED_BODY()

public:
	/** Loads the extraction (AssetRoot, may be empty) and the body data. Without them only the sunlight is made. */
	void Init(UWorld* World, const FString& AssetRoot, const FString& RepoRoot);
	void Update(const FKspSkyFrame& Frame);
	void Clear();
	/**
	 * The planetary resource overlay (WP-UE-71): core's texture on a second sphere just over its body's scaled version, in the map only
	 * (OverlaySetup.cs adds it to the scaled body's materials).
	 */
	void SetOverlay(const FKspMapOverlay& Overlay, bool bMap);
	/** The overlay's component; null or hidden: none drawn. */
	const UStaticMeshComponent* GetOverlay() const { return OverlayMesh; }

	/** The dominant body's scaled version has fully replaced the PQS terrain (planet fade 1): the terrain is not drawn. */
	bool HidesTerrain() const { return bHidesTerrain; }
	/**
	 * The dominant body's ground and water bring the game's haze themselves (KspSurfaceMaterials): the engine's is then off. It cannot
	 * stand in for the game's, which is gone from 50 km up, while the scaled planet has none at all.
	 */
	void SetSurfaceHaze(bool bIn) { bSurfaceHaze = bIn; }
	/** Tests: the planet fade to use instead of the snapshot's for the dominant body. */
	TOptional<float> PlanetFadeOverride;

	/** The scaled actor of a body; null without assets. */
	const AActor* FindBody(int32 FlightGlobalsIndex) const;
	const AActor* GetSkyCube() const { return SkyActor; }
	/** The atmosphere's actor; null while no body with an atmosphere has been dominant. */
	const AActor* GetAtmosphereActor() const { return AtmosphereActor; }
	/** The opacity the body was last drawn with: 0 = hidden. */
	float BodyOpacity(int32 FlightGlobalsIndex) const { return Opacities.FindRef(FlightGlobalsIndex); }
	/** The factor on the sunlight and the sky's fade of the last frame. */
	float SunFactor() const { return LightFactor; }
	float GalaxyFade() const { return LastGalaxyFade; }
	const UKspSkyAssets* GetAssets() const { return Assets; }
	FString DescribeStats() const;

private:
	UStaticMeshComponent* AddMesh(AActor* Actor, const FKspSkyNode& Node, UMaterialInterface* Material);
	UMaterialInstanceDynamic* MakeBodyMaterial(const FKspSkyNode& Node, const TCHAR* Master);
	void SpawnBody(const FKspScaledBodyAsset& Body);
	void SpawnSky();
	void PlaceBody(const FKspScaledBodyAsset& Asset, const FKspSkyFrame& Frame, const FKspBodyState& State, const FKspBodyState* Sun);
	void UpdateSky(const FKspSkyFrame& Frame, const FKspBodyState* Dominant, const FKspBodyState* Sun);
	void UpdateLight(const FKspSkyFrame& Frame, const FKspBodyState* Dominant);
	void UpdateAtmosphere(const FKspSkyFrame& Frame, const FKspBodyState* Dominant);

	/** One body's actor and its components, in the order of the asset's nodes. */
	struct FBody
	{
		TObjectPtr<AActor> Actor;
		TArray<TObjectPtr<UStaticMeshComponent>> Parts;
		TObjectPtr<UMaterialInstanceDynamic> Opaque;
		TObjectPtr<UMaterialInstanceDynamic> Faded;
	};
	TMap<int32, FBody> BodyActors;
	TMap<int32, float> Opacities;

	UPROPERTY(Transient)
	TObjectPtr<UKspSkyAssets> Assets;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> OverlayMesh;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> OverlayTexture;

	uint32 OverlayRevision = 0;

	/** Keeps everything of BodyActors alive. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Keep;

	UPROPERTY(Transient)
	TObjectPtr<AActor> SkyActor;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SkyMaterials;

	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> SunLight;

	/** Lights the sky only (no lighting channel): the sun as the atmosphere sees it. */
	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> SkySun;

	UPROPERTY(Transient)
	TObjectPtr<AActor> AtmosphereActor;

	UPROPERTY(Transient)
	TObjectPtr<USkyAtmosphereComponent> Air;

	UPROPERTY(Transient)
	TObjectPtr<UWorld> OwnWorld;

	/** MPC_Ksp: the sun for the materials that light themselves (water). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Shared;

	int32 AirBody = INDEX_NONE;
	bool bHidesTerrain = false;
	bool bSurfaceHaze = false;
	float Glare = 0.0f;
	float LightFactor = 1.0f;
	float LastGalaxyFade = 0.0f;
};
