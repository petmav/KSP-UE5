#include "KspPartExtras.h"

#include "KspGameLight.h"
#include "KspPartAssets.h"
#include "KspPartModel.h"
#include "KspRenderAnchor.h"
#include "KspSimSubsystem.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "KismetProceduralMeshLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
	TAutoConsoleVariable<int32> CVarLampShadows(TEXT("ksp.LampShadows"), 4, TEXT("How many part lamps cast shadows: the spot lamps nearest to the camera."));

	uint64 KeyOf(uint32 PartId, int32 Node)
	{
		return (uint64(PartId) << 32) | uint32(Node);
	}

	const FName EmissiveName(TEXT("_EmissiveColor"));
	const FName TintName(TEXT("_TintColor"));
	const FName BurnName(TEXT("_BurnColor"));
}

void UKspPartExtras::Update(const FKspSim& Core, const FContext& Context)
{
	UpdateLamps(Core, Context);
	UpdateColours(Core, Context);
	UpdatePanels(Core, Context);
}

void UKspPartExtras::Release()
{
	for (const TPair<uint64, TWeakObjectPtr<UPointLightComponent>>& Pair : Lamps)
	{
		if (UPointLightComponent* Light = Pair.Value.Get())
		{
			Light->DestroyComponent();
		}
	}
	for (const TPair<uint32, FPanel>& Pair : Panels)
	{
		if (UProceduralMeshComponent* Mesh = Pair.Value.Mesh.Get())
		{
			Mesh->DestroyComponent();
		}
	}
	if (Loose)
	{
		Loose->Destroy();
		Loose = nullptr;
	}
	Lamps.Reset();
	Coloured.Reset();
	Panels.Reset();
	PanelMaterials.Reset();
	Keep.Reset();
}

// ---- lamps ----------------------------------------------------------------------------------------------------------------

void UKspPartExtras::UpdateLamps(const FKspSim& Core, const FContext& Context)
{
	TSet<uint64> Seen;
	/** The lit spot lamps and their distance to the camera. */
	TArray<TPair<double, UPointLightComponent*>> Lit;
	for (const FKspLamp& Lamp : Core.Lamps())
	{
		// no stock part has a directional light
		if (Lamp.Type == 1)
		{
			continue;
		}
		const TObjectPtr<AActor>* Actor = Context.Actors->Find(Lamp.PartId);
		if (!Actor || !*Actor || !(*Actor)->GetRootComponent())
		{
			continue;
		}
		const uint64 Key = KeyOf(Lamp.PartId, Lamp.Node);
		Seen.Add(Key);
		UPointLightComponent* Light = Lamps.FindRef(Key).Get();
		if (!Light)
		{
			const bool bSpot = Lamp.Type == 0;
			Light = bSpot ? static_cast<UPointLightComponent*>(NewObject<USpotLightComponent>(*Actor)) : NewObject<UPointLightComponent>(*Actor);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetCastShadows(false);
			Light->bUseInverseSquaredFalloff = false;
			Light->SetupAttachment((*Actor)->GetRootComponent());
			Light->RegisterComponent();
			Lamps.Add(Key, Light);
		}
		FTransform At;
		bool bShown = false;
		if (!Context.Subsystem->FindPartNode(Lamp.PartId, Lamp.Node, At, bShown))
		{
			Light->SetVisibility(false);
			continue;
		}
		// Unity's spot light shines along its object's z axis, which the axis map makes Unreal's x: the axis of Unreal's spot
		Light->SetWorldLocationAndRotation(At.GetLocation(), At.GetRotation());
		// the colour's bytes are the game's gamma values, as the other lights of the shell have them
		if (Light->LightColor != Lamp.Color.ToFColor(false))
		{
			Light->LightColor = Lamp.Color.ToFColor(false);
			Light->MarkRenderStateDirty();
		}
		Light->SetAttenuationRadius(float(Lamp.Range * FKspAxis::CmPerMetre));
		if (USpotLightComponent* Spot = Cast<USpotLightComponent>(Light))
		{
			// Unity's spot is a round cookie that darkens towards the rim; the inner cone here is our choice for that
			const float Half = FMath::Clamp(Lamp.SpotAngle * 0.5f, 1.0f, 80.0f);
			Spot->SetOuterConeAngle(Half);
			Spot->SetInnerConeAngle(Half * 0.6f);
		}
		KspGameLight::SetIntensity(*Light, Lamp.Intensity, Context.SunFactor);
		const bool bOn = Lamp.bEnabled && Lamp.Intensity > 0.0f && bShown;
		Light->SetVisibility(bOn);
		if (bOn && Lamp.Type == 0)
		{
			Lit.Emplace(FVector::DistSquared(At.GetLocation(), Context.Eye), Light);
		}
		else if (Light->CastShadows)
		{
			Light->SetCastShadows(false);
		}
	}
	// shadows for the nearest ones only
	Lit.Sort([](const TPair<double, UPointLightComponent*>& A, const TPair<double, UPointLightComponent*>& B) { return A.Key < B.Key; });
	const int32 Budget = CVarLampShadows.GetValueOnGameThread();
	for (int32 I = 0; I < Lit.Num(); ++I)
	{
		if (bool(Lit[I].Value->CastShadows) != (I < Budget))
		{
			Lit[I].Value->SetCastShadows(I < Budget);
		}
	}
	for (auto It = Lamps.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (UPointLightComponent* Light = It.Value().Get())
			{
				Light->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}
}

const UPointLightComponent* UKspPartExtras::FindLamp(uint32 PartId, int32 Node) const
{
	return Lamps.FindRef(KeyOf(PartId, Node)).Get();
}

int32 UKspPartExtras::NumLampsShadowed() const
{
	int32 Count = 0;
	for (const TPair<uint64, TWeakObjectPtr<UPointLightComponent>>& Pair : Lamps)
	{
		Count += Pair.Value.IsValid() && Pair.Value->CastShadows ? 1 : 0;
	}
	return Count;
}

// ---- colours --------------------------------------------------------------------------------------------------------------

void UKspPartExtras::UpdateColours(const FKspSim& Core, const FContext& Context)
{
	TMap<uint64, FNodeColours> Wanted;
	// a property block wins over the renderer's material: written last
	for (const bool bBlock : { false, true })
	{
		for (const FKspMaterialColor& Entry : Core.MaterialColors())
		{
			if (Entry.bBlock != bBlock)
			{
				continue;
			}
			FNodeColours& Node = Wanted.FindOrAdd(KeyOf(Entry.PartId, Entry.Node));
			if (Entry.Property == EmissiveName)
			{
				Node.Emissive = Entry.Color;
			}
			else if (Entry.Property == TintName)
			{
				Node.Tint = Entry.Color;
			}
			else if (Entry.Property == BurnName)
			{
				Node.Burn = Entry.Color;
			}
		}
	}
	for (const TPair<uint64, FNodeColours>& Pair : Wanted)
	{
		FKspPartInstance* Part = Context.Parts->Find(uint32(Pair.Key >> 32));
		const int32 Node = int32(uint32(Pair.Key));
		if (!Part || !Part->Template || !Part->Nodes.IsValidIndex(Node))
		{
			continue;
		}
		UStaticMeshComponent* Component = Cast<UStaticMeshComponent>(Part->Nodes[Node].Get());
		if (!Component)
		{
			continue;   // nothing draws on the node
		}
		FColoured& State = Coloured.FindOrAdd(Pair.Key);
		TArray<UMaterialInterface*> Shared;
		for (int32 Slot = 0; Slot < Part->Template->Nodes[Node].Materials.Num(); ++Slot)
		{
			Shared.Add(Part->Base(Node, Slot));
		}
		if (State.Component.Get() != Component || State.Variant != Part->Variant)
		{
			for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Old : State.Own)
			{
				Keep.RemoveSingleSwap(Old.Get());
			}
			State = FColoured();
			State.Component = Component;
			State.Variant = Part->Variant;
			TArray<TWeakObjectPtr<UMaterialInterface>>& Replaced = Part->Recoloured.FindOrAdd(Node);
			Replaced.Reset();
			for (int32 Slot = 0; Slot < Shared.Num(); ++Slot)
			{
				UMaterialInstanceDynamic* Own = nullptr;
				if (UMaterialInstanceDynamic* Source = Cast<UMaterialInstanceDynamic>(Shared[Slot]))
				{
					Own = UMaterialInstanceDynamic::Create(Source->Parent, this);
					Keep.Add(Own);
					Component->SetMaterial(Slot, Own);
				}
				State.Own.Add(Own);
				Replaced.Add(Own ? static_cast<UMaterialInterface*>(Own) : Shared[Slot]);
			}
		}
		if (State.bApplied && State.Applied == Pair.Value)
		{
			continue;
		}
		State.bApplied = true;
		State.Applied = Pair.Value;
		for (int32 Slot = 0; Slot < State.Own.Num(); ++Slot)
		{
			UMaterialInstanceDynamic* Own = State.Own[Slot].Get();
			UMaterialInstanceDynamic* Source = Shared.IsValidIndex(Slot) ? Cast<UMaterialInstanceDynamic>(Shared[Slot]) : nullptr;
			if (!Own || !Source)
			{
				continue;
			}
			// the model's values, then what the modules wrote
			Own->CopyParameterOverrides(Source);
			if (Pair.Value.Emissive)
			{
				Own->SetVectorParameterValue(TEXT("EmissiveColor"), *Pair.Value.Emissive);
			}
			if (Pair.Value.Tint)
			{
				Own->SetVectorParameterValue(TEXT("Color"), *Pair.Value.Tint);
			}
			if (Pair.Value.Burn)
			{
				Own->SetVectorParameterValue(TEXT("BurnColor"), *Pair.Value.Burn);
			}
		}
	}
	for (auto It = Coloured.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It.Key()))
		{
			Uncolour(Context, It.Key(), It.Value());
			It.RemoveCurrent();
		}
	}
}

void UKspPartExtras::Uncolour(const FContext& Context, uint64 Key, FColoured& State)
{
	const int32 Node = int32(uint32(Key));
	FKspPartInstance* Part = Context.Parts->Find(uint32(Key >> 32));
	UStaticMeshComponent* Component = State.Component.Get();
	if (Part)
	{
		Part->Recoloured.Remove(Node);
		if (Component && Part->Template && Part->Template->Nodes.IsValidIndex(Node))
		{
			for (int32 Slot = 0; Slot < Part->Template->Nodes[Node].Materials.Num(); ++Slot)
			{
				Component->SetMaterial(Slot, Part->Base(Node, Slot));
			}
		}
	}
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Own : State.Own)
	{
		Keep.RemoveSingleSwap(Own.Get());
	}
}

const UMaterialInstanceDynamic* UKspPartExtras::FindColoured(uint32 PartId, int32 Node, int32 Slot) const
{
	const FColoured* State = Coloured.Find(KeyOf(PartId, Node));
	return State && State->Own.IsValidIndex(Slot) ? State->Own[Slot].Get() : nullptr;
}

// ---- fairing panels -------------------------------------------------------------------------------------------------------

UMaterialInterface* UKspPartExtras::PanelMaterial(const FContext& Context, const FKspFairingPanel& Panel)
{
	const FString Key = Panel.Texture + TEXT("|") + Panel.NormalMap + TEXT("|") + Panel.Shader + TEXT("|") + Panel.SpecularMap + TEXT("|") + Panel.Parameters;
	if (const TWeakObjectPtr<UMaterialInterface>* Found = PanelMaterials.Find(Key))
	{
		return Found->Get();
	}
	// Resources "Procedural/FairingsFlightMat" (ModuleProceduralFairing.cs:342): resources.assets, pathID 34 of the unmodded game
	FKspMaterialData Data;
	Data.Shader = Panel.NormalMap.IsEmpty() ? TEXT("KSP/Specular (Cutoff)") : TEXT("KSP/Bumped Specular (Cutoff)");
	const float Grey = 0.8039216f, Spec = 0.427451f;
	Data.Colors.Add(TEXT("_Color"), FLinearColor(Grey, Grey, Grey, 1.0f));
	Data.Colors.Add(TEXT("_SpecColor"), FLinearColor(Spec, Spec, Spec, 1.0f));
	Data.Scalars.Add(TEXT("_Shininess"), 0.05f);
	Data.Scalars.Add(TEXT("_Cutoff"), 0.5f);
	// what the variant sets on the side panels (ModuleProceduralFairing.cs:591). "(Mapped)" (Silver) takes its colour from a reflection the
	// master material has none of and would be drawn black: it keeps the default shader, with the variant's textures and numbers
	if (!Panel.Shader.IsEmpty() && !Panel.Shader.Contains(TEXT("(Mapped)")))
	{
		Data.Shader = Panel.Shader;
	}
	TArray<FString> Settings;
	Panel.Parameters.ParseIntoArray(Settings, TEXT(";"));
	for (const FString& Setting : Settings)
	{
		FString Name, Value;
		if (Setting.Split(TEXT("="), &Name, &Value))
		{
			Data.Scalars.Add(FName(*Name), FCString::Atof(*Value));
		}
	}
	UKspPartAssets* Assets = Context.Assets;
	auto Texture = [Assets, &Panel](const TCHAR* Property, bool bNormalMap) -> UTexture2D*
	{
		const FString Url = FCString::Strcmp(Property, TEXT("_MainTex")) == 0 ? Panel.Texture
			: FCString::Strcmp(Property, TEXT("_BumpMap")) == 0 ? Panel.NormalMap
			: FCString::Strcmp(Property, TEXT("_SpecMap")) == 0 ? Panel.SpecularMap : FString();
		return Url.IsEmpty() ? nullptr : Assets->GetTexture(Url, bNormalMap);
	};
	UMaterialInterface* Material = Assets->MakeMaterial(Data, Texture);
	PanelMaterials.Add(Key, Material);
	return Material;
}

void UKspPartExtras::UpdatePanels(const FKspSim& Core, const FContext& Context)
{
	TSet<uint32> Known;
	for (const TPair<uint32, FPanel>& Pair : Panels)
	{
		Known.Add(Pair.Key);
	}
	TArray<FKspFairingPanel> Listed;
	Core.ReadFairingPanels(Known, Listed);
	TSet<uint32> Seen;
	for (FKspFairingPanel& Entry : Listed)
	{
		Seen.Add(Entry.Id);
		FPanel& Panel = Panels.FindOrAdd(Entry.Id);
		if (Entry.bHasMesh)
		{
			Panel.Data = MoveTemp(Entry);
			Panel.Data.bHasMesh = true;
		}
		else
		{
			Panel.Data.PartId = Entry.PartId;
			Panel.Data.bFlying = Entry.bFlying;
			Panel.Data.Position = Entry.Position;
			Panel.Data.Rotation = Entry.Rotation;
		}
		const FKspFairingPanel& Data = Panel.Data;
		AActor* Owner = nullptr;
		if (Data.bFlying)
		{
			if (!Loose)
			{
				FActorSpawnParameters Params;
				Params.ObjectFlags = RF_Transient;
				Loose = Context.Subsystem->GetWorld()->SpawnActor<AActor>(Params);
				USceneComponent* Root = NewObject<USceneComponent>(Loose, TEXT("Panels"));
				Root->SetMobility(EComponentMobility::Movable);
				Loose->SetRootComponent(Root);
				Root->RegisterComponent();
			}
			Owner = Loose;
		}
		else if (const TObjectPtr<AActor>* Actor = Context.Actors->Find(Data.PartId))
		{
			Owner = *Actor;
		}
		UProceduralMeshComponent* Mesh = Panel.Mesh.Get();
		if (Mesh && (Mesh->GetOwner() != Owner))
		{
			Mesh->DestroyComponent();
			Mesh = nullptr;
		}
		if (!Owner)
		{
			continue;
		}
		if (!Mesh)
		{
			Mesh = NewObject<UProceduralMeshComponent>(Owner);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetupAttachment(Owner->GetRootComponent());
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			TArray<FVector> Normals;
			TArray<FProcMeshTangent> Tangents;
			UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Data.Vertices, Data.Indices, Data.Uv, Normals, Tangents);
			Mesh->RegisterComponent();
			Mesh->CreateMeshSection(0, Data.Vertices, Data.Indices, Data.Normals, Data.Uv, TArray<FColor>(), Tangents, false);
			if (UMaterialInterface* Material = PanelMaterial(Context, Data))
			{
				Mesh->SetMaterial(0, Material);
			}
			Panel.Mesh = Mesh;
		}
		if (Data.bFlying)
		{
			Mesh->SetWorldLocationAndRotation(Context.Anchor->ToWorld(Data.Position), Data.Rotation);
			Mesh->SetVisibility(!Context.bMapView);
		}
		else
		{
			Mesh->SetRelativeLocation(Data.Position);
			if (const FKspPartInstance* Instance = Context.Parts->Find(Data.PartId))
			{
				KspPartModel::SetColours(*Mesh, Instance->TemperatureColor, Instance->RimColor, Instance->RimFalloff);
			}
		}
	}
	for (auto It = Panels.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (UProceduralMeshComponent* Mesh = It.Value().Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			It.RemoveCurrent();
		}
	}
}

TArray<const UProceduralMeshComponent*> UKspPartExtras::FairingMeshes(bool bFlying) const
{
	TArray<const UProceduralMeshComponent*> Out;
	for (const TPair<uint32, FPanel>& Pair : Panels)
	{
		if (Pair.Value.Data.bFlying == bFlying && Pair.Value.Mesh.IsValid())
		{
			Out.Add(Pair.Value.Mesh.Get());
		}
	}
	return Out;
}
