#include "KspSpaceObjects.h"
#include "KspShell.h"
#include "KspSpace.h"
#include "KspSim.h"
#include "KspTexture.h"

#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

UProceduralMeshComponent* UKspSpaceObjects::Body(uint32 PartId) const
{
	const TObjectPtr<UProceduralMeshComponent>* Found = Bodies.Find(PartId);
	return Found ? Found->Get() : nullptr;
}

UTexture2D* UKspSpaceObjects::Texture(const FString& Name, const FString& ExtractionRoot, bool bSrgb)
{
	const FString Dir = FPaths::Combine(ExtractionRoot, TEXT("space_objects"));
	if (!bFilesRead)
	{
		bFilesRead = true;
		FString Text;
		TSharedPtr<FJsonObject> Doc;
		const TSharedPtr<FJsonObject>* Textures = nullptr;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir, TEXT("textures.json"))) &&
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) && Doc && Doc->TryGetObjectField(TEXT("textures"), Textures))
		{
			for (const auto& Entry : (*Textures)->Values)
			{
				FString File;
				if (Entry.Value->TryGetString(File))
				{
					Files.Add(FString(*Entry.Key), FPaths::Combine(Dir, File));
				}
			}
		}
		else
		{
			UE_LOG(LogKspShell, Warning, TEXT("no %s/textures.json: asteroids are drawn plain (ue5/Tools/extract_space_objects.py)"), *Dir);
		}
	}
	if (const TObjectPtr<UTexture2D>* Known = Loaded.Find(Name))
	{
		return Known->Get();
	}
	const FString* File = Files.Find(Name);
	UTexture2D* Made = File ? KspTexture::LoadFile(*File, bSrgb, TA_Wrap, TA_Wrap) : nullptr;
	Loaded.Add(Name, Made);
	return Made;
}

void UKspSpaceObjects::Update(const FKspSim& Sim, uint32 PartId, AActor& Actor, const FString& ExtractionRoot)
{
	UProceduralMeshComponent* Component = Body(PartId);
	if (!Component)
	{
		if (Asked.Contains(PartId))
		{
			return;
		}
		FKspSpaceBody Data;
		if (!FKspSpace::ReadBody(Sim, PartId, Data))
		{
			Asked.Add(PartId);
			return;
		}
		Component = NewObject<UProceduralMeshComponent>(&Actor, TEXT("SpaceObjectBody"));
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Actor.GetRootComponent());
		Component->RegisterComponent();
		Component->CreateMeshSection_LinearColor(0, Data.Positions, Data.Indices, Data.Normals, Data.UVs, TArray<FLinearColor>(),
			TArray<FProcMeshTangent>(), false);
		if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspSpaceObject.M_KspSpaceObject")))
		{
			UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Master, Component);
			const FString* Low = Data.Textures.Find(TEXT("_lowTex"));
			const FString* Bump = Data.Textures.Find(TEXT("_BumpMap"));
			if (UTexture2D* Map = Low ? Texture(*Low, ExtractionRoot, false) : nullptr)
			{
				Look->SetTextureParameterValue(TEXT("LowTex"), Map);
			}
			if (UTexture2D* Map = Bump ? Texture(*Bump, ExtractionRoot, false) : nullptr)
			{
				Look->SetTextureParameterValue(TEXT("BumpMap"), Map);
			}
			if (const FLinearColor* Frequency = Data.Values.Find(TEXT("_TriplanarFrequency")))
			{
				Look->SetScalarParameterValue(TEXT("TriplanarFrequency"), Frequency->R);
			}
			if (const FLinearColor* Color = Data.Values.Find(TEXT("_Color")))
			{
				Look->SetVectorParameterValue(TEXT("Color"), *Color);
			}
			if (Data.bSecondary)
			{
				Look->SetVectorParameterValue(TEXT("EmissiveColor"), Data.Emissive);
			}
			Component->SetMaterial(0, Look);
		}
		else
		{
			UE_LOG(LogKspShell, Warning, TEXT("no M_KspSpaceObject (Scripts/create_materials.ps1): the body has the engine's default look"));
		}
		Bodies.Add(PartId, Component);
		UE_LOG(LogKspShell, Log, TEXT("space object: part %u, %s, radius %.1f m, %d vertices"), PartId, *Data.Material, Data.Radius,
			Data.Positions.Num());
	}
	// the part model's own mesh stands in for the body in the game files: a shell must not draw it (kspcore_space.h)
	TInlineComponentArray<UStaticMeshComponent*> Meshes(&Actor);
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		Mesh->SetHiddenInGame(true);
		Mesh->SetVisibility(false);
	}
}
