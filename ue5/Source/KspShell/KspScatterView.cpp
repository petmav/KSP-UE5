#include "KspScatterView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspShell.h"
#include "KspSkyAssets.h"
#include "KspSurfaceMaterials.h"
#include "Materials/MaterialInstanceDynamic.h"

void UKspScatterView::Setup(UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName, const FKspScatterState& State)
{
	Clear();
	BodyId = State.BodyId;
	Kinds = State.Kinds;
	Meshes.Init(nullptr, Kinds.Num());
	Materials.Init(nullptr, Kinds.Num());
	const TArray<KspSurface::FScatterLook> Looks = KspSurface::CreateScatter(this, Assets, AssetRoot, BodyName, Kinds);
	for (int32 I = 0; I < Kinds.Num(); ++I)
	{
		Meshes[I] = Looks[I].Mesh;
		Materials[I] = Looks[I].Material;
		if (!Meshes[I] || !Materials[I])
		{
			UE_LOG(LogKspShell, Warning, TEXT("scatter %s of %s: not extracted (ue5/Tools/extract_scatter.py), not drawn"), *Kinds[I].Name, *BodyName);
		}
	}
}

UInstancedStaticMeshComponent* UKspScatterView::FindOrMake(UWorld* World, int32 Kind)
{
	const int32 Index = Kinds.IndexOfByPredicate([Kind](const FKspScatterKind& K) { return K.Kind == Kind; });
	if (Index == INDEX_NONE || !Meshes[Index] || !Materials[Index])
	{
		return nullptr;
	}
	if (!BodyFrame)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		BodyFrame = World->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(BodyFrame, TEXT("BodyFrame"));
		Root->SetMobility(EComponentMobility::Movable);
		BodyFrame->SetRootComponent(Root);
		Root->RegisterComponent();
		BodyFrame->SetActorEnableCollision(false);
	}
	Components.SetNum(Kinds.Num());
	TObjectPtr<UInstancedStaticMeshComponent>& Component = Components[Index];
	if (!Component)
	{
		Component = NewObject<UInstancedStaticMeshComponent>(BodyFrame);
		Component->SetMobility(EComponentMobility::Movable);
		Component->bDisableCollision = true;   // the game's have none (PQSLandControl.cs:384)
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCastShadow(Kinds[Index].bCastShadows);
		Component->SetupAttachment(BodyFrame->GetRootComponent());
		Component->SetStaticMesh(Meshes[Index]);
		Component->SetMaterial(0, Materials[Index]);
		Component->RegisterComponent();
	}
	return Component;
}

void UKspScatterView::AddToComponent(UInstancedStaticMeshComponent& Component, FQuad& Quad)
{
	const FVector Offset = Quad.Origin - Component.GetRelativeLocation();
	TArray<FTransform> Shifted = Quad.Instances;
	for (FTransform& T : Shifted)
	{
		T.AddToTranslation(Offset);
	}
	Quad.Ids = Component.AddInstancesById(Shifted, false, false);
}

void UKspScatterView::Apply(UWorld* World, TConstArrayView<FKspScatterQuad> Added, TConstArrayView<FKspScatterRemoved> Removed)
{
	if (Added.IsEmpty() && Removed.IsEmpty())
	{
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	TMap<int32, TArray<FPrimitiveInstanceId>> Gone;   // one call per kind: each call looks through the whole component
	for (const FKspScatterRemoved& R : Removed)
	{
		FQuad Quad;
		if (Quads.RemoveAndCopyValue(R.Id, Quad))
		{
			NumInstances -= Quad.Ids.Num();
			Gone.FindOrAdd(Quad.Kind).Append(Quad.Ids);
			++Stats.Removed;
		}
	}
	for (const TPair<int32, TArray<FPrimitiveInstanceId>>& Pair : Gone)
	{
		if (UInstancedStaticMeshComponent* Component = FindOrMake(World, Pair.Key))
		{
			Component->RemoveInstancesById(Pair.Value, false);
		}
	}
	for (const FKspScatterQuad& In : Added)
	{
		UInstancedStaticMeshComponent* Component = In.BodyId == BodyId ? FindOrMake(World, In.Kind) : nullptr;
		if (!Component || Quads.Contains(In.Id))
		{
			continue;
		}
		if (Component->GetNumInstances() == 0 || FVector::Dist(Component->GetRelativeLocation(), In.Origin) > RebaseDistance)
		{
			Stats.Rebases += Component->GetNumInstances() > 0;
			Component->ClearInstances();
			Component->SetRelativeLocation(In.Origin);
			// where it stands on the planet, for the haze of the material (M_KspScatter), metres in the body frame
			Component->SetCustomPrimitiveDataVector3(0, In.Origin / FKspAxis::CmPerMetre);
			for (TPair<uint32, FQuad>& Pair : Quads)
			{
				if (Pair.Value.Kind == In.Kind)
				{
					AddToComponent(*Component, Pair.Value);
				}
			}
		}
		FQuad& Quad = Quads.Add(In.Id);
		Quad.Kind = In.Kind;
		Quad.Origin = In.Origin;
		Quad.Instances = In.Instances;
		AddToComponent(*Component, Quad);
		NumInstances += Quad.Ids.Num();
		++Stats.Added;
	}
	Stats.MaxQuads = FMath::Max(Stats.MaxQuads, Quads.Num());
	Stats.MaxInstances = FMath::Max(Stats.MaxInstances, NumInstances);
	const double Seconds = FPlatformTime::Seconds() - T0;
	Stats.Seconds += Seconds;
	Stats.MaxFrameSeconds = FMath::Max(Stats.MaxFrameSeconds, Seconds);
}

void UKspScatterView::Place(const FKspRenderAnchor& Anchor, TConstArrayView<FKspBodyState> Bodies)
{
	const FKspBodyState* Body = Bodies.FindByPredicate([this](const FKspBodyState& B) { return B.Id == BodyId; });
	if (BodyFrame && Body)
	{
		BodyFrame->SetActorLocationAndRotation(Anchor.ToWorld(Body->Position), Body->Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void UKspScatterView::SetHidden(bool bHidden)
{
	if (BodyFrame)
	{
		BodyFrame->SetActorHiddenInGame(bHidden);
	}
}

bool UKspScatterView::IsHidden() const
{
	return !BodyFrame || BodyFrame->IsHidden();
}

void UKspScatterView::Clear()
{
	if (BodyFrame)
	{
		BodyFrame->Destroy();
	}
	BodyFrame = nullptr;
	Components.Reset();
	Quads.Reset();
	NumInstances = 0;
}

const UInstancedStaticMeshComponent* UKspScatterView::GetComponent(int32 Kind) const
{
	const int32 Index = Kinds.IndexOfByPredicate([Kind](const FKspScatterKind& K) { return K.Kind == Kind; });
	return Components.IsValidIndex(Index) ? Components[Index].Get() : nullptr;
}

bool UKspScatterView::GetInstances(uint32 QuadId, TArray<FTransform>& Out) const
{
	Out.Reset();
	const FQuad* Quad = Quads.Find(QuadId);
	const UInstancedStaticMeshComponent* Component = Quad ? GetComponent(Quad->Kind) : nullptr;
	if (!Component)
	{
		return false;
	}
	for (const FPrimitiveInstanceId Id : Quad->Ids)
	{
		FTransform T;
		if (!Component->GetInstanceTransform(Component->GetInstanceIndexForId(Id), T))
		{
			return false;
		}
		T.AddToTranslation(Component->GetRelativeLocation());
		Out.Add(T);
	}
	return true;
}

FString UKspScatterView::DescribeStats() const
{
	return FString::Printf(TEXT("%d scatter quads added, %d removed, at most %d with %d instances at once, components moved %d time(s); ")
		TEXT("%.1f ms in total, %.2f ms in the worst frame"),
		Stats.Added, Stats.Removed, Stats.MaxQuads, Stats.MaxInstances, Stats.Rebases, 1000.0 * Stats.Seconds, 1000.0 * Stats.MaxFrameSeconds);
}
