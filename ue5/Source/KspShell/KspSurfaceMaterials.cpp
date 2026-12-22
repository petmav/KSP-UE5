#include "KspSurfaceMaterials.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "KspShell.h"
#include "KspSkyAssets.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** The extracted material in a role of the body's planet spheres; null when it is not there. */
	const FKspSkyMaterial* FindRole(UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName, const FString& GameObject, const TCHAR* Field)
	{
		FString Text;
		TSharedPtr<FJsonObject> Doc;
		const TArray<TSharedPtr<FJsonValue>>* Roles = nullptr;
		if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(AssetRoot, TEXT("pqs"), BodyName + TEXT(".json"))) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc || !Doc->TryGetArrayField(TEXT("roles"), Roles))
		{
			return nullptr;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Roles)
		{
			const TSharedPtr<FJsonObject>& Role = Value->AsObject();
			if (Role && Role->GetStringField(TEXT("gameObject")) == GameObject && Role->GetStringField(TEXT("field")) == Field)
			{
				return Assets->Material(Role->GetStringField(TEXT("file")));
			}
		}
		return nullptr;
	}

	/** An instance with every value of the game's material under its own name; colours and textures stay the plain numbers they are. */
	UMaterialInstanceDynamic* Instance(UObject* Outer, UKspSkyAssets* Assets, const FKspSkyMaterial& Values, const TCHAR* MasterName)
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), MasterName, MasterName));
		if (!Master)
		{
			UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), MasterName);
			return nullptr;
		}
		UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Master, Outer);
		for (const TPair<FString, float>& Value : Values.Floats)
		{
			Out->SetScalarParameterValue(FName(*Value.Key), Value.Value);
		}
		for (const TPair<FString, FLinearColor>& Value : Values.Colors)
		{
			Out->SetVectorParameterValue(FName(*Value.Key), Value.Value);
		}
		TArray<FMaterialParameterInfo> Slots;
		TArray<FGuid> Ids;
		Master->GetAllTextureParameterInfo(Slots, Ids);
		for (const FMaterialParameterInfo& Slot : Slots)
		{
			const FString* File = Values.Textures.Find(Slot.Name.ToString());
			if (UTexture2D* Texture = File ? Assets->Texture(*File, false, true) : nullptr)
			{
				Out->SetTextureParameterValue(Slot.Name, Texture);
			}
		}
		return Out;
	}
}

UMaterialInstanceDynamic* KspSurface::CreateOcean(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName)
{
	const FKspSkyMaterial* Values = FindRole(Assets, AssetRoot, BodyName, BodyName + TEXT("/") + BodyName + TEXT("Ocean"), TEXT("surfaceMaterial"));
	if (!Values)
	{
		UE_LOG(LogKspShell, Warning, TEXT("ocean of %s: its material was not extracted; no water is drawn"), *BodyName);
		return nullptr;
	}
	return Instance(Outer, Assets, *Values, TEXT("M_KspOcean"));
}

UMaterialInstanceDynamic* KspSurface::CreateGround(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName)
{
	const FKspSkyMaterial* Values = FindRole(Assets, AssetRoot, BodyName, BodyName, TEXT("highQualitySurfaceMaterial"));
	if (!Values || Values->Shader != TEXT("Terrain/PQS/PQS Main Shader - Triplanar Zoom Rotation"))
	{
		UE_LOG(LogKspShell, Log, TEXT("ground of %s: no textures (%s), vertex colours only"), *BodyName, Values ? *Values->Shader : TEXT("its material was not extracted"));
		return nullptr;
	}
	return Instance(Outer, Assets, *Values, TEXT("M_KspGround"));
}
