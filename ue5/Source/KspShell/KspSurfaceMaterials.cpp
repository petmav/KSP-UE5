#include "KspSurfaceMaterials.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspSkyAssets.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* GroundShader = TEXT("Terrain/PQS/PQS Main Shader - Triplanar Zoom Rotation");   // Kerbin's
	const TCHAR* GroundZoomShader = TEXT("Terrain/PQS/PQS Triplanar Zoom Rotation");             // every other body's

	/** The game's haze in the ground: Kerbin's shader always has it, the other one unless the material switches it off. */
	bool HasHaze(const FKspSkyMaterial& Ground)
	{
		return Ground.Shader == GroundShader || (Ground.Shader == GroundZoomShader && !Ground.Keywords.Contains(TEXT("AERIAL_OFF")));
	}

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
	if (Values && Values->Shader == GroundZoomShader)
	{
		UMaterialInstanceDynamic* Out = Instance(Outer, Assets, *Values, TEXT("M_KspGroundZoom"));
		if (Out)
		{
			// a material without keywords gets the shader's first variant: everything on (Eeloo)
			Out->SetScalarParameterValue(TEXT("LowOn"), Values->Keywords.Contains(TEXT("LOW_TEXTURING_OFF")) ? 0.0f : 1.0f);
			Out->SetScalarParameterValue(TEXT("HighOn"), Values->Keywords.Contains(TEXT("HIGH_TEXTURING_OFF")) ? 0.0f : 1.0f);
			if (!HasHaze(*Values))
			{
				Out->SetScalarParameterValue(TEXT("_globalDensity"), 0.0f);   // the property holds 1 on some of them
			}
		}
		return Out;
	}
	if (!Values || Values->Shader != GroundShader)
	{
		UE_LOG(LogKspShell, Log, TEXT("ground of %s: no textures (%s), vertex colours only"), *BodyName, Values ? *Values->Shader : TEXT("its material was not extracted"));
		return nullptr;
	}
	return Instance(Outer, Assets, *Values, TEXT("M_KspGround"));
}

namespace
{
	float Number(const FKspSkyMaterial& In, const TCHAR* Name, float Default)
	{
		const float* Found = In.Floats.Find(Name);
		return Found ? *Found : Default;
	}

	/** PQSLandControl.cs:345 BuildCacheQuad: what a kind without a mesh gets, one metre square, both sides. */
	UStaticMesh* ScatterQuad(UKspSkyAssets* Assets)
	{
		const float P[8 * 3] = { 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0 };
		const float N[8 * 3] = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1 };
		const float U[8 * 2] = { 0, 0, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 0, 1, 1, 1 };
		const uint32 I[12] = { 0, 1, 2, 2, 1, 3, 4, 6, 5, 6, 7, 5 };
		return Assets->BuildMesh(8, P, N, nullptr, U, I, 12);
	}

	/**
	 * The shaders of the game's scatter materials brought to the inputs of M_KspScatter / M_KspScatterCutout (KspCreateSurfaceMaterials.cpp).
	 * What each does was read from the compiled shaders of the copy on this PC.
	 */
	UMaterialInstanceDynamic* ScatterMaterial(UObject* Outer, UKspSkyAssets* Assets, const FKspSkyMaterial& In, const FKspSkyMaterial* Ground)
	{
		const FString& Shader = In.Shader;
		const bool bAerial = Shader == TEXT("Terrain/PQS/Aerial Cutout");   // cut at _texCutoff; its _Cutoff is not used
		const bool bCut = bAerial || Shader.Contains(TEXT("Cutout"));
		const bool bWrapped = Shader == TEXT("Diffuse Wrapped");
		const bool bStandard = Shader.StartsWith(TEXT("Standard"));
		const bool bShiny = Shader.EndsWith(TEXT("Specular"));   // Blinn-Phong with the gloss in the texture's alpha
		const TCHAR* MasterName = bCut ? TEXT("M_KspScatterCutout") : TEXT("M_KspScatter");
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), MasterName, MasterName));
		if (!Master)
		{
			UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), MasterName);
			return nullptr;
		}
		UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Master, Outer);
		auto Texture = [&](const FKspSkyMaterial& From, const TCHAR* Name, const TCHAR* Slot)
		{
			const FString* File = From.Textures.Find(Name);
			UTexture2D* Found = File ? Assets->Texture(*File, false, true) : nullptr;
			if (Found)
			{
				Out->SetTextureParameterValue(Slot, Found);
			}
			return Found != nullptr;
		};
		auto Tiling = [&](const TCHAR* Name, const TCHAR* Slot)
		{
			const FVector4f* Found = In.Tilings.Find(Name);
			Out->SetVectorParameterValue(Slot, Found ? FLinearColor(Found->X, Found->Y, Found->Z, Found->W) : FLinearColor(1, 1, 0, 0));
		};
		Texture(In, TEXT("_MainTex"), TEXT("MainTex"));
		Tiling(TEXT("_MainTex"), TEXT("MainTexST"));
		Texture(In, TEXT("_BumpMap"), TEXT("BumpMap"));
		Tiling(bStandard ? TEXT("_MainTex") : TEXT("_BumpMap"), TEXT("BumpMapST"));   // the Standard shader lays it with the colours
		const bool bDetail = Shader.Contains(TEXT("Detail")) && Texture(In, TEXT("_Detail"), TEXT("Detail"));
		Tiling(TEXT("_Detail"), TEXT("DetailST"));
		Out->SetScalarParameterValue(TEXT("Detailed"), bDetail ? 1.0f : 0.0f);

		const FLinearColor White(1, 1, 1, 1);
		const FLinearColor* Color = In.Colors.Find(TEXT("_Color"));
		Out->SetVectorParameterValue(TEXT("Color"), Color ? *Color : White);
		// two of the shaders lay _Color over the texture by its alpha, the others multiply
		Out->SetScalarParameterValue(TEXT("Over"), bAerial || bWrapped ? 1.0f : 0.0f);
		Out->SetScalarParameterValue(TEXT("Cut"), Number(In, bAerial ? TEXT("_texCutoff") : TEXT("_Cutoff"), 0.5f));
		Out->SetScalarParameterValue(TEXT("Wrapped"), bWrapped ? 1.0f : 0.0f);
		Out->SetScalarParameterValue(TEXT("Diff"), Number(In, TEXT("_Diff"), 1.0f));

		const FLinearColor* Spec = In.Colors.Find(TEXT("_SpecColor"));
		float Shine = 0.0f, Rough = 1.0f, Gloss = 0.0f, Dim = 1.0f, Power = 0.0f;
		if (bStandard && Spec)
		{
			Shine = FMath::Min(FMath::Pow(Spec->G, 2.2f) / 0.08f, 1.0f);   // this engine's Specular 1 is a reflectance of 0.08
			Gloss = Number(In, TEXT("_GlossMapScale"), 1.0f);
			Dim = 1.0f - FMath::Max3(Spec->R, Spec->G, Spec->B);
		}
		else if (bShiny && Spec)
		{
			Shine = 0.5f * Spec->GetLuminance();   // as the parts' (M_KspOpaque)
			Rough = FMath::Lerp(0.9f, 0.3f, Number(In, TEXT("_Shininess"), 0.4f));
			Power = Number(In, TEXT("_Shininess"), 0.4f) * 128.0f;
		}
		// under the game's light: the Standard shader's highlight, or (Power) Blinn-Phong
		Out->SetVectorParameterValue(TEXT("SpecColor"), Spec && (bStandard || bShiny) ? *Spec : FLinearColor(0, 0, 0, 0));
		Out->SetScalarParameterValue(TEXT("Power"), Power);
		Out->SetScalarParameterValue(TEXT("Shine"), Shine);
		Out->SetScalarParameterValue(TEXT("ShineByAlpha"), bShiny ? 1.0f : 0.0f);
		Out->SetScalarParameterValue(TEXT("RoughMax"), Rough);
		Out->SetScalarParameterValue(TEXT("Gloss"), Gloss);
		Out->SetScalarParameterValue(TEXT("Dim"), Dim);

		// the haze of the ground below, up to the brightness that it ends in there (M_KspGround)
		if (Ground && Texture(*Ground, TEXT("_fogColorRamp"), TEXT("FogRamp")))
		{
			const FLinearColor* GroundSpec = Ground->Colors.Find(TEXT("_specularColor"));
			Out->SetScalarParameterValue(TEXT("HazeDensity"), Number(*Ground, TEXT("_globalDensity"), 0.0f));
			Out->SetScalarParameterValue(TEXT("HazeRow"), Ground->Shader == GroundShader ? 0.5f : 0.75f);   // KspCreateSurfaceMaterials.cpp
			Out->SetScalarParameterValue(TEXT("HazeLight"), Number(*Ground, TEXT("_albedoBrightness"), 1.0f) * (1.0f - (GroundSpec ? FMath::Max3(GroundSpec->R, GroundSpec->G, GroundSpec->B) : 0.0f)));
		}
		return Out;
	}
}

TArray<KspSurface::FScatterLook> KspSurface::CreateScatter(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName,
	TConstArrayView<FKspScatterKind> Kinds)
{
	TArray<FScatterLook> Out;
	Out.SetNum(Kinds.Num());
	FString Text;
	TSharedPtr<FJsonObject> Doc;
	const TSharedPtr<FJsonObject>*Bodies = nullptr, *Body = nullptr;
	if (!Assets || !FFileHelper::LoadFileToString(Text, *FPaths::Combine(AssetRoot, TEXT("pqs"), TEXT("scatter.json"))) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc) || !Doc || !Doc->TryGetObjectField(TEXT("bodies"), Bodies) ||
		!(*Bodies)->TryGetObjectField(BodyName, Body))
	{
		return Out;
	}
	const FKspSkyMaterial* Ground = FindRole(Assets, AssetRoot, BodyName, BodyName, TEXT("highQualitySurfaceMaterial"));
	if (Ground && !HasHaze(*Ground))
	{
		Ground = nullptr;
	}
	for (int32 I = 0; I < Kinds.Num(); ++I)
	{
		const TSharedPtr<FJsonObject>* Files = nullptr;
		FString MeshFile, MaterialFile;
		if (!(*Body)->TryGetObjectField(Kinds[I].Name, Files) || !(*Files)->TryGetStringField(TEXT("material"), MaterialFile))
		{
			continue;
		}
		Out[I].Mesh = (*Files)->TryGetStringField(TEXT("mesh"), MeshFile) ? Assets->Mesh(MeshFile) : ScatterQuad(Assets);
		const FKspSkyMaterial* Values = Assets->Material(MaterialFile);
		Out[I].Material = Values ? ScatterMaterial(Outer, Assets, *Values, Ground) : nullptr;
	}
	return Out;
}
