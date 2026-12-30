// WP-UE-72: the firework shells and bursts of core (kspcore_firework.h) as the shell draws them.
#pragma once

#include "CoreMinimal.h"

/** kspcore_firework in Unreal's axes and centimetres, positions relative to the dominant body. */
struct FKspFirework
{
	uint32 Id = 0, PartId = 0;
	bool bFlying = false;
	/** Launched inside the atmosphere: it sounds (ModulePartFirework.cs:497). */
	bool bAtmosphere = false;
	bool bRandomOrientation = false;
	/** A burst: where it was set off. */
	FVector Position = FVector::ZeroVector;
	/** UE cm/s. */
	FVector Velocity = FVector::ZeroVector;
	float Age = 0.0f, BurstTime = 0.0f, BurstAge = 0.0f, BurstDuration = 1.0f, BurstSpread = 1.0f, FlareSize = 1.0f;
	float MinTrailLife = -1.0f, MaxTrailLife = -1.0f;
	/** Game gamma space. */
	FLinearColor BurstColor[3], TrailColor[2];
	/** The force on the burst's particles, m/s^2 in Unity's axes. */
	FVector GravityUnity = FVector::ZeroVector;
	/** The prefab names ("Rocket_01_Classic"), empty: none. */
	FString TrailPrefab, BurstPrefab;
	/** Game database names, empty: none. */
	FString CrackleClip, WhistleClip, ExplosionClip;
};
