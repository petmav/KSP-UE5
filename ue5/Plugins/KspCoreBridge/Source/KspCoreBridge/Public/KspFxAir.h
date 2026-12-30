#pragma once

#include "CoreMinimal.h"

/**
 * Reentry flames, transonic vapour and the engines' ground effect through the facade (WP-UE-65): kspcore_fx_air.h. Directions and
 * positions are UE's (cm, dominant-body relative as the snapshot's); lengths that the flame material needs stay in metres.
 */
namespace KspAirFxFlag
{
	inline constexpr uint32 Flames = 1u, Light = 2u, Noise = 4u;
	inline constexpr uint32 Playing = 1u, Emitting = 2u, Atmosphere = 4u;
	inline constexpr int32 Terrain = 1, Water = 2;
}

struct FKspAirSurface
{
	uint32 Id = 0;
	int32 Kind = 0;
	uint32 Flags = 0;
	float FxScale = 0.0f, StartAlpha = 0.0f;
	/** Body relative, UE cm. */
	FVector Position = FVector::ZeroVector;
	/** LookRotation(forward, up) of the SurfaceFX object as a UE rotation. */
	FQuat Rotation = FQuat::Identity;
	/** What SurfaceFX.UpdateParticle adds to a particle's velocity: Unity world axes, m/s (times (life left / life) ^ threshold). */
	FVector Push = FVector::ZeroVector;
};

struct FKspAirPad
{
	int32 Receiver = 0;
	uint32 Flags = 0;
	float FxScale = 0.0f, StartAlpha = 0.0f;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};

struct FKspAirFx
{
	uint32 Flags = 0;
	float FxScalar = 0.0f, State = 0.0f;
	int32 ShaderLod = 0;
	/** The way the air streams past the ship, unit, UE axes. */
	FVector Flow = FVector::ZeroVector;
	/** Gamma-space values, as the game's shader takes them. */
	FLinearColor Color = FLinearColor::Transparent;
	float Length = 0.0f, EdgeFade = 0.0f, Falloff1 = 0.0f, Falloff2 = 0.0f, Falloff3 = 0.0f, Intensity = 0.0f, Wobble = 0.0f;
	float Obliqueness = 0.0f, TextureSpeed = 0.0f, TextureScale = 0.0f;
	FLinearColor LightColor = FLinearColor::Black;
	float LightIntensity = 0.0f, Volume = 0.0f, Pitch = 1.0f;
	TArray<FKspAirSurface> Surfaces;
	TArray<FKspAirPad> Pads;

	void Reset() { *this = FKspAirFx(); }
};
