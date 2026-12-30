#pragma once

#include "CoreMinimal.h"

class FKspSim;

/** The body core builds for a loaded asteroid or comet part (kspcore_space.h), in part space: UE axes and centimetres. */
struct FKspSpaceBody
{
	bool bComet = false;
	/** A secondary object: the secondary material with Emissive. */
	bool bSecondary = false;
	FLinearColor Emissive = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	/** Metres. */
	float Radius = 0.0f;
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Indices;
	/** The game's material and shader. */
	FString Material, Shader;
	/** The material's textures (property -> Texture2D name) and its numbers and colours. */
	TMap<FString, FString> Textures;
	TMap<FString, FLinearColor> Values;
};

struct KSPCOREBRIDGE_API FKspSpace
{
	/** False: the part has no such body (not an asteroid or comet, or no space_objects/prefabs.cfg). Does not change the simulation. */
	static bool ReadBody(const FKspSim& Sim, uint32 PartId, FKspSpaceBody& Out);
};
