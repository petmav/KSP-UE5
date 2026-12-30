// WP-UE-72: the fireworks (KSP.FX.Fireworks.FireworkFX / FireworkFXComponent): the shell, its trail and its burst with the game's
// particle prefabs (Tools/extract_fireworks.py -> GameAssets/fx/fireworks.json) and the launcher's sounds. Core launches, flies and
// times the shells (kspcore_firework.h); this draws and plays what it lists. Without the extraction nothing is drawn.
#pragma once

#include "CoreMinimal.h"
#include "KspEffectsView.h"
#include "KspFirework.h"
#include "KspFx.h"
#include "KspRenderAnchor.h"
#include "UObject/Object.h"

#include "KspFireworkView.generated.h"

struct FKspPartInstance;
class UStaticMesh;
class UStaticMeshComponent;

struct FKspFireworkContext
{
	const TMap<uint32, FKspPartInstance>* Parts = nullptr;
	/** The launchers' rotations: the shell leaves with its launcher's (ModulePartFirework.cs:473). */
	TMap<uint32, FQuat> PartRotations;
	float Dt = 0.0f;
	bool bPaused = false;
	bool bHidden = false;
	/** The game's GameData folder's parent: where the clips are. */
	FString GameRoot;
};

/** One particle system of a shell. */
struct FKspFireworkSystem
{
	/** The prefab's definition with what FireworkFXComponent.configureParticleSystems (FireworkFXComponent.cs) wrote into it. */
	TUniquePtr<FKspParticleDef> Def;
	/** Stepped here, drawn by UKspEffectsView. */
	FKspLegacySystem System;
	FString Path;
	/** In the prefab's root, Unity axes and metres. */
	FVector Offset = FVector::ZeroVector;
	FQuat LocalRotation = FQuat::Identity;
	/** Emits only for its parents' particles. */
	bool bSubEmitter = false;
	/** The system index and type (0 birth, 2 death) of each sub-emitter. */
	TArray<TPair<int32, int32>> Subs;
	float NoiseStrength = 0.0f, NoiseFrequency = 0.0f;
};

struct FKspFireworkShell
{
	uint32 Id = 0;
	FKspFirework State;
	TArray<TUniquePtr<FKspFireworkSystem>> Trail, Burst;
	/** Body relative: where the flight began and the shell (the burst) is. */
	FVector Start = FVector::ZeroVector, Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	bool bBurst = false, bListed = true;
	int32 Crackles = 0;
	float WhistlePitch = 1.0f;
	TWeakObjectPtr<UStaticMeshComponent> Body;
};

UCLASS(Transient)
class KSPSHELL_API UKspFireworkView : public UObject
{
	GENERATED_BODY()

public:
	/** The folder of the extraction (ue5/GameAssets). */
	FString AssetDir;

	/** Steps the shells and adds their systems (drawn) and sounds (played) to this frame's effects. */
	void AddEffects(UWorld* World, const TArray<FKspFirework>& List, const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context,
		FKspEffectsFrame& Frame, FKspFxFrame& Fx);
	/** The scene goes. */
	void Reset();

	// what is shown (tests)
	const TArray<TUniquePtr<FKspFireworkShell>>& GetShells() const { return Shells; }
	bool HasParticleData() const { return Library.IsValid(); }
	int32 CountParticles(bool bBurst) const;
	int32 GetExplosions() const { return Explosions; }
	int32 GetCracklesPlayed() const { return CracklesPlayed; }

private:
	struct FPrefab
	{
		struct FObject
		{
			FString Path;
			FVector Position = FVector::ZeroVector, Scale = FVector::OneVector;
			FQuat Rotation = FQuat::Identity;
		};
		TArray<FObject> Objects;
		TSharedPtr<class FJsonObject> Fireworks;
	};

	bool Load();
	void Build(FKspFireworkShell& Shell, const FString& PrefabName, bool bTrail, TArray<TUniquePtr<FKspFireworkSystem>>& Out);
	void StepSystems(TArray<TUniquePtr<FKspFireworkSystem>>& Systems, FKspFireworkShell& Shell, bool bEmit, const FKspRenderAnchor& Anchor,
		const FKspFireworkContext& Context, FKspEffectsFrame& Frame, FKspFxFrame& Fx);
	void UpdateBody(UWorld* World, FKspFireworkShell& Shell, const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context);
	void AddSound(FKspFireworkShell& Shell, const FKspRenderAnchor& Anchor, const FKspFireworkContext& Context, const FKspEffectsFrame& Frame,
		FKspFxFrame& Fx, const FString& Clip, const FVector& Place);
	float Rolloff(const FVector& Eye, const FVector& Place) const;
	void Destroy(FKspFireworkShell& Shell);

	bool bTried = false;
	TUniquePtr<FKspParticleLibrary> Library;
	TMap<FString, FPrefab> Prefabs;
	/** AudioSource.rolloffCustomCurve of the shell and its maxDistance; FireworkFX.dopplerIntensity. */
	FKspPsCurve RolloffCurve;
	float MaxDistance = 500.0f, DopplerIntensity = 0.01f;
	FString ShellMeshFile;
	FTransform ShellLocal = FTransform::Identity;
	TArray<TUniquePtr<FKspFireworkShell>> Shells;
	int32 Explosions = 0, CracklesPlayed = 0;
	uint32 NextSound = 0;
	FRandomStream Random;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> ShellMesh;
	UPROPERTY(Transient)
	TObjectPtr<AActor> Host;
};
