#include "KspPartModel.h"

#include "KspShell.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"

namespace
{
	/** The component a node hangs on in the template: its rig parent's, else the part's root. */
	USceneComponent* TemplateParent(const FKspPartInstance& Part, int32 Node)
	{
		const int32 Parent = Part.Template->Nodes[Node].Parent;
		USceneComponent* Component = Part.Nodes.IsValidIndex(Parent) ? Part.Nodes[Parent].Get() : nullptr;
		return Component ? Component : Part.Root.Get();
	}

	void Attach(USceneComponent& Component, USceneComponent* Parent)
	{
		if (Parent && Component.GetAttachParent() != Parent)
		{
			Component.AttachToComponent(Parent, FAttachmentTransformRules::KeepRelativeTransform);
		}
	}

	void Show(USceneComponent& Component, bool bVisible)
	{
		// the node's own meshes only: every hidden node has its own entry
		if (Component.GetVisibleFlag() != bVisible)
		{
			Component.SetVisibility(bVisible, false);
		}
	}

	void Restore(FKspPartInstance& Part, int32 Node)
	{
		USceneComponent* Component = Part.Nodes[Node].Get();
		if (!Component)
		{
			return;
		}
		Attach(*Component, TemplateParent(Part, Node));
		KspPartModel::SetLocal(*Component, Part.Template->Nodes[Node].Local);
		Show(*Component, true);
	}
}

void KspPartModel::SetLocal(USceneComponent& Component, const FTransform& Local)
{
	const FVector Location = Local.GetTranslation(), Scale = Local.GetScale3D();
	const FQuat Rotation = Local.GetRotation();
	if (Component.GetRelativeLocation() == Location && Component.GetRelativeScale3D() == Scale &&
		Component.GetRelativeRotationCache().GetCachedQuat().Equals(Rotation, 1e-12))
	{
		return;
	}
	// The component stores a rotator and a cache of the quaternion it came from. Near a pole (pitch +-90, common in the models) many
	// quaternions give the same rotator, so the cache itself is given the quaternion; SetRelativeRotationCache would skip it there.
	const FRotator Rotator = Component.GetRelativeRotationCache().QuatToRotator(Rotation);
	Component.SetRelativeLocation_Direct(Location);
	Component.SetRelativeRotation_Direct(Rotator);
	Component.SetRelativeScale3D_Direct(Scale);
	Component.UpdateComponentToWorld();
}

void KspPartModel::Apply(TMap<uint32, FKspPartInstance>& Parts, TConstArrayView<FKspNodeState> States)
{
	TSet<uint32> Listed;
	TArray<int32> Now;
	for (int32 Begin = 0, End = 0; Begin < States.Num(); Begin = End)
	{
		const uint32 PartId = States[Begin].PartId;
		while (End < States.Num() && States[End].PartId == PartId)
		{
			++End;
		}
		FKspPartInstance* Part = Parts.Find(PartId);
		if (!Part)
		{
			continue;
		}
		Listed.Add(PartId);
		Now.Reset();
		for (int32 I = Begin; I < End; ++I)
		{
			const FKspNodeState& State = States[I];
			// no component: nothing draws at or below the node (FKspPartNodeTemplate::bKeep)
			USceneComponent* Component = Part->Nodes.IsValidIndex(State.Node) ? Part->Nodes[State.Node].Get() : nullptr;
			if (!Component)
			{
				continue;
			}
			Now.Add(State.Node);
			USceneComponent* Parent = TemplateParent(*Part, State.Node);
			bool bVisible = !State.bHidden;
			if (State.bReparented)
			{
				const FKspPartInstance* Other = Parts.Find(State.ParentPartId);
				if (Other && Other->Root.IsValid())
				{
					Parent = Other->Root.Get();
				}
				else
				{
					// the part it should ride on is not presented: there is no place to draw it
					UE_LOG(LogKspShell, Warning, TEXT("part %u node %d rides on part %u, which is not presented"), PartId, State.Node, State.ParentPartId);
					bVisible = false;
				}
			}
			Attach(*Component, Parent);
			FTransform Local = State.Local;
			if (!State.bHasScale)
			{
				Local.SetScale3D(Part->Template->Nodes[State.Node].Local.GetScale3D());
			}
			SetLocal(*Component, Local);
			Show(*Component, bVisible);
		}
		// both ascending: what was listed last frame and is not now goes back
		for (int32 Old = 0, New = 0; Old < Part->Changed.Num(); ++Old)
		{
			while (New < Now.Num() && Now[New] < Part->Changed[Old])
			{
				++New;
			}
			if (New == Now.Num() || Now[New] != Part->Changed[Old])
			{
				Restore(*Part, Part->Changed[Old]);
			}
		}
		Part->Changed = Now;
	}
	for (TPair<uint32, FKspPartInstance>& Pair : Parts)
	{
		if (Pair.Value.Changed.Num() > 0 && !Listed.Contains(Pair.Key))
		{
			for (const int32 Node : Pair.Value.Changed)
			{
				Restore(Pair.Value, Node);
			}
			Pair.Value.Changed.Reset();
		}
	}
}

void KspPartModel::SetColours(FKspPartInstance& Instance, const FLinearColor& TemperatureColor, const FLinearColor& RimColor, float RimFalloff)
{
	if (Instance.TemperatureColor == TemperatureColor && Instance.RimColor == RimColor && Instance.RimFalloff == RimFalloff)
	{
		return;
	}
	Instance.TemperatureColor = TemperatureColor;
	Instance.RimColor = RimColor;
	Instance.RimFalloff = RimFalloff;
	for (const TWeakObjectPtr<USceneComponent>& Node : Instance.Nodes)
	{
		if (UPrimitiveComponent* Mesh = Cast<UPrimitiveComponent>(Node.Get()))
		{
			SetColours(*Mesh, TemperatureColor, RimColor, RimFalloff);
		}
	}
}

void KspPartModel::SetColours(UPrimitiveComponent& Mesh, const FLinearColor& TemperatureColor, const FLinearColor& RimColor, float RimFalloff)
{
	Mesh.SetCustomPrimitiveDataVector4(0, FVector4(TemperatureColor.R, TemperatureColor.G, TemperatureColor.B, TemperatureColor.A));
	Mesh.SetCustomPrimitiveDataVector4(4, FVector4(RimColor.R, RimColor.G, RimColor.B, RimColor.A));
	Mesh.SetCustomPrimitiveDataFloat(8, RimFalloff);
}

void KspPartModel::SetVariant(FKspPartInstance& Instance, const FKspPartLook& Look, int32 Variant)
{
	Instance.Variant = Variant;
	Instance.Varied.Reset();
	for (int32 N = 0; N < Instance.Nodes.Num(); ++N)
	{
		UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Instance.Nodes[N].Get());
		if (!Mesh || !Instance.Template->Nodes.IsValidIndex(N))
		{
			continue;
		}
		if (Look.Materials.IsValidIndex(N) && !Look.Materials[N].IsEmpty())
		{
			TArray<TWeakObjectPtr<UMaterialInterface>>& Own = Instance.Varied.Add(N);
			Own.Append(Look.Materials[N]);
		}
		for (int32 M = 0; M < Instance.Template->Nodes[N].Materials.Num(); ++M)
		{
			Mesh->SetMaterial(M, Instance.Material(N, M));
		}
	}
}

void KspPartModel::Release(FKspPartInstance& Part)
{
	USceneComponent* Root = Part.Root.Get();
	if (!Root)
	{
		return;
	}
	const TArray<TObjectPtr<USceneComponent>> Attached = Root->GetAttachChildren();
	for (USceneComponent* Child : Attached)
	{
		if (Child && Child->GetOwner() != Root->GetOwner())
		{
			TArray<USceneComponent*> Below;
			Child->GetChildrenComponents(true, Below);
			for (USceneComponent* Component : Below)
			{
				Component->DestroyComponent();
			}
			Child->DestroyComponent();
		}
	}
}
