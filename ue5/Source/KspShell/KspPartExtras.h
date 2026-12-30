#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"
#include "UObject/Object.h"

#include "KspPartExtras.generated.h"

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class UKspPartAssets;
class UKspSimSubsystem;
struct FKspPartInstance;
struct FKspRenderAnchor;

/**
 * What core says about a part beyond its nodes (WP-UE-48), applied to the presented parts each frame:
 *  - the lamps (FKspSim::Lamps): one point or spot light per entry at its node; the nearest `ksp.LampShadows` spot lamps cast shadows;
 *  - the module colours (FKspSim::MaterialColors): an own material instance for each recoloured mesh, the model's again when the entry goes;
 *  - the fairing panels (FKspSim::ReadFairingPanels): a mesh per panel, on its part while closed, a free one while it flies.
 * The shell keeps no state of its own about them: what is not listed is as the model file has it.
 */
UCLASS()
class KSPSHELL_API UKspPartExtras : public UObject
{
	GENERATED_BODY()

public:
	/** What the frame's placement gives. */
	struct FContext
	{
		UKspSimSubsystem* Subsystem = nullptr;
		const TMap<uint32, TObjectPtr<AActor>>* Actors = nullptr;
		TMap<uint32, FKspPartInstance>* Parts = nullptr;
		const FKspRenderAnchor* Anchor = nullptr;
		UKspPartAssets* Assets = nullptr;
		/** 0 night .. 1 day (KspGameLight). */
		float SunFactor = 1.0f;
		bool bMapView = false;
		/** Where the picture is taken from: which lamps get shadows. */
		FVector Eye = FVector::ZeroVector;
	};
	void Update(const FKspSim& Core, const FContext& Context);
	/** Everything goes (the scene ends). */
	void Release();

	/** For tests: the light of a lamp, null when there is none. */
	const UPointLightComponent* FindLamp(uint32 PartId, int32 Node) const;
	int32 NumLamps() const { return Lamps.Num(); }
	int32 NumLampsShadowed() const;
	/** The own material of a recoloured mesh, null when the node has none. */
	const UMaterialInstanceDynamic* FindColoured(uint32 PartId, int32 Node, int32 Slot = 0) const;
	int32 NumColoured() const { return Coloured.Num(); }
	/** The panels drawn: id -> mesh. */
	TArray<const UProceduralMeshComponent*> FairingMeshes(bool bFlying) const;

private:
	struct FNodeColours
	{
		/** Emissive, tint, burn; set only when listed. */
		TOptional<FLinearColor> Emissive, Tint, Burn;
		bool operator==(const FNodeColours& Other) const { return Emissive == Other.Emissive && Tint == Other.Tint && Burn == Other.Burn; }
	};
	struct FColoured
	{
		TWeakObjectPtr<UStaticMeshComponent> Component;
		/** Per slot: the own instance, null where the model's material is not an instance. */
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Own;
		/** The part's variant the instances were made from. */
		int32 Variant = INDEX_NONE;
		FNodeColours Applied;
		bool bApplied = false;
	};
	struct FPanel
	{
		FKspFairingPanel Data;
		TWeakObjectPtr<UProceduralMeshComponent> Mesh;
		uint32 OnPart = 0;
		bool bFlying = false;
	};

	void UpdateLamps(const FKspSim& Core, const FContext& Context);
	void UpdateColours(const FKspSim& Core, const FContext& Context);
	void UpdatePanels(const FKspSim& Core, const FContext& Context);
	void Uncolour(const FContext& Context, uint64 Key, FColoured& State);
	UMaterialInterface* PanelMaterial(const FContext& Context, const FKspFairingPanel& Panel);

	/** Key: part id in the high half, rig node in the low one. */
	TMap<uint64, TWeakObjectPtr<UPointLightComponent>> Lamps;
	TMap<uint64, FColoured> Coloured;
	TMap<uint32, FPanel> Panels;
	TMap<FString, TWeakObjectPtr<UMaterialInterface>> PanelMaterials;
	/** Where the flying panels hang. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> Loose;
	/** The material instances of the recoloured meshes and of the panels (the maps hold weak pointers). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Keep;
};
