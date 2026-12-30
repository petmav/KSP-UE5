#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "KspSpaceObjects.generated.h"

class AActor;
class FKspSim;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class UTexture2D;

/**
 * Draws the bodies core builds for loaded asteroids and comets (WP-UE-61): one procedural mesh on the part's actor in place of the part
 * model's stand-in, with the game's textures (space_objects/ of the extraction, ue5/Tools/extract_space_objects.py). Without the textures
 * the body is drawn plain. A comet's coma and tails are not drawn: their particle assets are not extracted.
 */
UCLASS()
class KSPSHELL_API UKspSpaceObjects : public UObject
{
	GENERATED_BODY()
public:
	/** After the part's actor was spawned and placed; builds its body once and hides what the part model draws. */
	void Update(const FKspSim& Sim, uint32 PartId, AActor& Actor, const FString& ExtractionRoot);
	/** The part's actor is gone. */
	void Forget(uint32 PartId) { Bodies.Remove(PartId); Asked.Remove(PartId); }
	void Reset() { Bodies.Reset(); Asked.Reset(); }
	/** The body drawn for a part, null when it has none (tests). */
	UProceduralMeshComponent* Body(uint32 PartId) const;

private:
	UTexture2D* Texture(const FString& Name, const FString& ExtractionRoot, bool bSrgb);

	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UProceduralMeshComponent>> Bodies;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Loaded;
	/** Parts that were asked about and have no body. */
	TSet<uint32> Asked;
	TMap<FString, FString> Files;
	bool bFilesRead = false;
};
