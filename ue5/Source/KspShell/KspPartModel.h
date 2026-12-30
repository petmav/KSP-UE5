#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "KspPartAssets.h"
#include "Materials/MaterialInterface.h"
#include "KspSim.h"

class UPrimitiveComponent;

/**
 * The component tree of one presented part and the model state applied to it (WP-UE-10, second half). The shell computes no model state
 * of its own: what is visible and where a node sits comes from core's node list (FKspSim::Nodes), everything else is the template.
 */
struct FKspPartInstance
{
	/** Owned by UKspPartAssets, which outlives the instance. */
	const FKspPartTemplate* Template = nullptr;
	/** The part transform: the root component of the part's actor. */
	TWeakObjectPtr<USceneComponent> Root;
	/** Index = rig node. Null: no component for it (nothing draws there), or it went with the part it was riding on. */
	TArray<TWeakObjectPtr<USceneComponent>> Nodes;
	/** The part's variant (WP-UE-62) as applied, INDEX_NONE: none yet; and the slot materials it gives the nodes that differ. */
	int32 Variant = INDEX_NONE;
	TMap<int32, TArray<TWeakObjectPtr<UMaterialInterface>>> Varied;
	/** The material of a slot without a module's colour: the variant's, else the template's. */
	UMaterialInterface* Base(int32 Node, int32 Slot) const
	{
		const TArray<TWeakObjectPtr<UMaterialInterface>>* Own = Varied.Find(Node);
		return Own && Own->IsValidIndex(Slot) ? (*Own)[Slot].Get() : Template->Nodes[Node].Materials[Slot];
	}
	/** Nodes whose materials a module's colour replaced (UKspPartExtras): what the slots of the node's mesh are now. */
	TMap<int32, TArray<TWeakObjectPtr<UMaterialInterface>>> Recoloured;
	/** The material a slot of a node's mesh has: the recoloured one, else Base. */
	UMaterialInterface* Material(int32 Node, int32 Slot) const
	{
		const TArray<TWeakObjectPtr<UMaterialInterface>>* Own = Recoloured.Find(Node);
		return Own && Own->IsValidIndex(Slot) ? (*Own)[Slot].Get() : Base(Node, Slot);
	}
	/** The nodes of the last frame's list, ascending: the ones to put back when they leave it. */
	TArray<int32> Changed;
	/** What the meshes' custom primitive data holds (FKspPartState; all zero is the data of a new component). */
	FLinearColor TemperatureColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	FLinearColor RimColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	float RimFalloff = 0.0f;
};

struct FKspPartLook;

namespace KspPartModel
{
	/** Gives the part's meshes the materials of a variant (the shown objects come with the nodes). Module colours are reapplied by their owner. */
	KSPSHELL_API void SetVariant(FKspPartInstance& Instance, const FKspPartLook& Look, int32 Variant);
	/**
	 * Gives the part's meshes the heat glow and the highlight as custom primitive data (0-3 temperature colour, 4-7 rim colour, 8 rim
	 * falloff: the part masters' layout). Writes only when something changed.
	 */
	KSPSHELL_API void SetColours(FKspPartInstance& Instance, const FLinearColor& TemperatureColor, const FLinearColor& RimColor, float RimFalloff);
	/** The same for one mesh, always written. */
	KSPSHELL_API void SetColours(UPrimitiveComponent& Mesh, const FLinearColor& TemperatureColor, const FLinearColor& RimColor, float RimFalloff);

	/**
	 * Sets a component's relative transform exactly. SetRelativeTransform drops moves below 1e-4 cm / degree and keeps a rotator, which
	 * loses the quaternion near the poles; a model node must be where core says.
	 */
	KSPSHELL_API void SetLocal(USceneComponent& Component, const FTransform& Local);

	/**
	 * Applies the frame's node list: transform, parent and visibility of every listed node; a node that left the list goes back to the
	 * template. `Parts` holds every presented part, keyed by the part id of the snapshot.
	 */
	KSPSHELL_API void Apply(TMap<uint32, FKspPartInstance>& Parts, TConstArrayView<FKspNodeState> States);

	/** Before the actor of a part is destroyed: the nodes of other parts that ride on it go with it. */
	KSPSHELL_API void Release(FKspPartInstance& Part);
}
