#include "KspOceanMaterial.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "KspShell.h"
#include "KspSkyAssets.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

UMaterialInstanceDynamic* KspOcean::CreateMaterial(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName)
{
	const FString Path = FPaths::Combine(AssetRoot, TEXT("pqs"), BodyName + TEXT(".json"));
	FString Text, File;
	TSharedPtr<FJsonObject> Doc;
	if (FFileHelper::LoadFileToString(Text, *Path) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) && Doc)
	{
		const TArray<TSharedPtr<FJsonValue>>* Roles = nullptr;
		if (Doc->TryGetArrayField(TEXT("roles"), Roles))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Roles)
			{
				const TSharedPtr<FJsonObject>& Role = Value->AsObject();
				if (Role && Role->GetStringField(TEXT("gameObject")).EndsWith(BodyName + TEXT("Ocean")) && Role->GetStringField(TEXT("field")) == TEXT("surfaceMaterial"))
				{
					File = Role->GetStringField(TEXT("file"));
				}
			}
		}
	}
	const FKspSkyMaterial* Values = File.IsEmpty() ? nullptr : Assets->Material(File);
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspOcean.M_KspOcean"));
	if (!Values || !Master)
	{
		UE_LOG(LogKspShell, Warning, TEXT("ocean of %s: %s; no water is drawn"), *BodyName,
			Master ? TEXT("its material was not extracted") : TEXT("master material M_KspOcean is missing, run Scripts\\create_materials.ps1"));
		return nullptr;
	}
	UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Master, Outer);
	for (const auto& [Name, Value] : Values->Floats)
	{
		Out->SetScalarParameterValue(FName(*Name), Value);
	}
	for (const auto& [Name, Value] : Values->Colors)
	{
		Out->SetVectorParameterValue(FName(*Name), Value);
	}
	for (const TCHAR* Name : { TEXT("_WaterTex"), TEXT("_WaterTex1"), TEXT("_BumpMap") })
	{
		const FString* Texture = Values->Textures.Find(Name);
		if (UTexture2D* Loaded = Texture ? Assets->Texture(*Texture, FCString::Strcmp(Name, TEXT("_BumpMap")) != 0, true) : nullptr)
		{
			Out->SetTextureParameterValue(Name, Loaded);
		}
	}
	return Out;
}
