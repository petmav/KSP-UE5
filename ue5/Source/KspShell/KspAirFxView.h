// WP-UE-65: what the air and the ground show around a ship: reentry flames and transonic vapour (AerodynamicsFX, FXCamera), the glow
// light, the airspeed noise, and the engines' dust, spray and pad smoke (ModuleSurfaceFX, SurfaceFX, LaunchPadFX). Core says what
// shows (kspcore_fx_air.h); this draws it with the game's values (Tools/extract_air_fx.py -> GameAssets/fx/air.json). Without the
// extraction the flames use a plain texture and there is no ground effect and no noise.
#pragma once

#include "CoreMinimal.h"
#include "KspFxAir.h"
#include "KspShuriken.h"
#include "UObject/Object.h"

#include "KspAirFxView.generated.h"

struct FKspEffectsFrame;
struct FKspFxFrame;
struct FKspPartInstance;
struct FKspRenderAnchor;
class UDirectionalLightComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTexture2D;
class UTextureRenderTarget2D;

struct FKspAirFxContext
{
	const TMap<uint32, FKspPartInstance>* Parts = nullptr;
	/** The flight camera and the active vessel's centre of mass, world. */
	FVector Camera = FVector::ZeroVector, Pivot = FVector::ZeroVector;
	/** The parts of the active vessel (their box is Vessel.vesselSize). */
	TArray<uint32> ActiveParts;
	uint32 ActiveRootPart = 0;
	float Dt = 0.0f;
	bool bPaused = false;
	/** Map view: nothing of the flight scene shows. */
	bool bHidden = false;
	float SunFactor = 1.0f;
	/** ksp.AeroFxDepth: the picture from upstream that keeps flames off what the ship covers (FXDepthCamera's part). */
	bool bDepth = true;
};

UCLASS(Transient)
class KSPSHELL_API UKspAirFxView : public UObject
{
	GENERATED_BODY()

public:
	/** The folder of the extraction (ue5/GameAssets). */
	FString AssetDir;

	/** The engines' particle systems and the airspeed noise, added to what UKspEffectsView draws and plays this frame. */
	void AddEffects(const FKspAirFx& Air, const FKspRenderAnchor& Anchor, const FKspAirFxContext& Context, FKspEffectsFrame& Frame, FKspFxFrame& Fx);
	/** The flames and the glow light. */
	void Update(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context);
	/** The scene goes: every component with it. */
	void Reset();

	// what is shown (tests)
	int32 GetFlameMeshes() const { return Shown; }
	int32 GetCopies() const { return Copies; }
	bool IsLightOn() const { return bLightOn; }
	int32 GetSurfaceSystems() const { return SurfaceSystems; }
	bool HasParticleData() const { return Library.IsValid(); }
	const FString& GetNoiseFile() const { return NoiseFile; }
	const FKspAirFx& GetLast() const { return Last; }
	double GetUpdateMs() const { return UpdateMs; }
	UTextureRenderTarget2D* GetDepthTarget() const { return DepthTarget; }

private:
	struct FObject
	{
		const FKspParticleDef* Def = nullptr;
		FString Name;
		FVector Position = FVector::ZeroVector, Scale = FVector::OneVector;
		FQuat Rotation = FQuat::Identity;
	};
	struct FPrefab
	{
		FVector RootScale = FVector::OneVector;
		TArray<FObject> Objects;
	};
	struct FFlame
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Copy;
		int32 Copies = 0;
	};

	bool Load();
	void UpdateFlames(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context);
	void UpdateLight(UWorld* World, const FKspAirFx& Air, const FKspAirFxContext& Context);
	void HideFlames();
	AActor* GetHost(UWorld* World);
	void AddGuests(const FPrefab& Prefab, uint32 Id, const FVector& Position, const FQuat& Rotation, uint32 Flags, float StartAlpha,
		const FKspAirSurface* Surface, FKspEffectsFrame& Frame);

	bool bTried = false;
	TUniquePtr<FKspParticleLibrary> Library;
	TMap<FString, FPrefab> Prefabs;
	/** SurfaceFX.srfCloud / srfDust / srfWake by prefab, and PushThreshold. */
	TMap<FString, TArray<FString>> SurfaceParts;
	TMap<int32, FString> PadPrefabs;
	FString NoiseFile, FlameFile;
	TMap<uint32, FFlame> Flames;   // by the mesh component's unique id
	FKspAirFx Last;
	double Time = 0.0, UpdateMs = 0.0;
	int32 Shown = 0, Copies = 0, SurfaceSystems = 0;
	bool bLightOn = false;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Host;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlameMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FlameTexture;
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> DepthTarget;
	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> DepthCapture;
	UPROPERTY(Transient)
	TObjectPtr<UDirectionalLightComponent> Glow;
};
