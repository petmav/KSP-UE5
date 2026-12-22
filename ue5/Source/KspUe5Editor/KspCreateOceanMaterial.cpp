// The ocean surface (WP-UE-11c). The game's shader "Terrain/PQS/Ocean Surface Quad" ships compiled, without source: this is a stand-in
// written from its property names and the values of the water material. Assumed, not known: both water textures and the bump map are laid
// triplanar over the unit direction from the planet's centre x _tiling / _bTiling; _Mix fades between the two textures; the lit water
// (texture x _Color) turns into _ColorFromSpace between _fadeStart and _fadeEnd of camera distance. The products are made in gamma space
// as the game does (Unity gamma colour space), then taken back.
#include "KspCreateOceanMaterial.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

bool KspOceanMaterial::Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal)
{
	const FString Name = TEXT("M_KspOcean");
	UPackage* Package = CreatePackage(*(TEXT("/Game/Ksp/Materials/") + Name));
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, FName(*Name), RF_Public | RF_Standalone);
	Material->SetShadingModel(MSM_DefaultLit);
	Material->bTangentSpaceNormal = false;

	auto Add = [Material](auto* Expression) { Material->GetExpressionCollection().AddExpression(Expression); return Expression; };
	auto Scalar = [&](const TCHAR* Parameter, float Default)
	{
		UMaterialExpressionScalarParameter* P = Add(NewObject<UMaterialExpressionScalarParameter>(Material));
		P->ParameterName = Parameter;
		P->DefaultValue = Default;
		return P;
	};
	auto Vector = [&](const TCHAR* Parameter, const FLinearColor& Default)
	{
		UMaterialExpressionVectorParameter* P = Add(NewObject<UMaterialExpressionVectorParameter>(Material));
		P->ParameterName = Parameter;
		P->DefaultValue = Default;
		return P;
	};
	auto Texture = [&](const TCHAR* Parameter, UTexture2D* Default, EMaterialSamplerType Sampler)
	{
		UMaterialExpressionTextureObjectParameter* T = Add(NewObject<UMaterialExpressionTextureObjectParameter>(Material));
		T->ParameterName = Parameter;
		T->Texture = Default;
		T->SamplerType = Sampler;
		return T;
	};
	auto Custom = [&](const TCHAR* Hlsl, ECustomMaterialOutputType Output)
	{
		UMaterialExpressionCustom* C = Add(NewObject<UMaterialExpressionCustom>(Material));
		C->OutputType = Output;
		C->Code = Hlsl;
		C->Inputs.Reset();
		return C;
	};
	auto In = [](UMaterialExpressionCustom* C, const TCHAR* Input, UMaterialExpression* From, int32 Pin = 0)
	{
		FCustomInput& I = C->Inputs.AddDefaulted_GetRef();
		I.InputName = Input;
		I.Input.Connect(Pin, From);
	};

	// the unit direction from the planet's centre: the quad's origin (UKspTerrainView's custom primitive data 0-2, metres) + the position in it
	UMaterialExpressionVectorParameter* Origin = Vector(TEXT("QuadOrigin"), FLinearColor(0, 0, 600000.0f, 0));
	Origin->bUseCustomPrimitiveData = true;
	Origin->PrimitiveDataIndex = 0;
	UMaterialExpressionCustom* Direction = Custom(TEXT("return normalize(Origin.xyz + Local / 100.0);"), CMOT_Float3);
	In(Direction, TEXT("Origin"), Origin);
	In(Direction, TEXT("Local"), Add(NewObject<UMaterialExpressionLocalPosition>(Material)));

	UMaterialExpressionCustom* Base = Custom(TEXT(
		"float3 W = pow(abs(D), 4); W /= W.x + W.y + W.z;\n"
		"float3 P = D * Tiling;\n"
		"float3 A = Texture2DSample(Tex0, Tex0Sampler, P.yz).rgb * W.x + Texture2DSample(Tex0, Tex0Sampler, P.xz).rgb * W.y + Texture2DSample(Tex0, Tex0Sampler, P.xy).rgb * W.z;\n"
		"float3 B = Texture2DSample(Tex1, Tex1Sampler, P.yz).rgb * W.x + Texture2DSample(Tex1, Tex1Sampler, P.xz).rgb * W.y + Texture2DSample(Tex1, Tex1Sampler, P.xy).rgb * W.z;\n"
		"float Mix = abs(frac(Seconds * MixRate) * 2 - 1);\n"
		"float3 Water = pow(max(lerp(A, B, Mix), 0), 1 / 2.2) * Color.rgb;\n"
		"float Far = saturate((Depth / 100.0 - FadeStart) / max(FadeEnd - FadeStart, 1));\n"
		"return pow(max(lerp(Water, FromSpace.rgb, Far), 0), 2.2);"), CMOT_Float3);
	In(Base, TEXT("D"), Direction);
	In(Base, TEXT("Tiling"), Scalar(TEXT("_tiling"), 1000.0f));
	In(Base, TEXT("Tex0"), Texture(TEXT("_WaterTex"), White, SAMPLERTYPE_Color));
	In(Base, TEXT("Tex1"), Texture(TEXT("_WaterTex1"), White, SAMPLERTYPE_Color));
	In(Base, TEXT("Seconds"), Add(NewObject<UMaterialExpressionTime>(Material)));
	In(Base, TEXT("MixRate"), Scalar(TEXT("MixRate"), 0.5f));   // OceanFX: Time.time * framesPerSecond / 20, modulo 1
	In(Base, TEXT("Color"), Vector(TEXT("_Color"), FLinearColor(0.45f, 0.53f, 0.53f, 1)));
	In(Base, TEXT("FromSpace"), Vector(TEXT("_ColorFromSpace"), FLinearColor(0.14f, 0.23f, 0.28f, 1)));
	In(Base, TEXT("Depth"), Add(NewObject<UMaterialExpressionPixelDepth>(Material)));
	In(Base, TEXT("FadeStart"), Scalar(TEXT("_fadeStart"), 20000.0f));
	In(Base, TEXT("FadeEnd"), Scalar(TEXT("_fadeEnd"), 60000.0f));

	// Unity's normal map layout (x in alpha, y in green), whiteout-blended per projection; flat where the ripples are smaller than a pixel
	UMaterialExpressionCustom* Bump = Custom(TEXT(
		"float3 W = pow(abs(D), 4); W /= W.x + W.y + W.z;\n"
		"float3 P = D * Tiling;\n"
		"float2 X = Texture2DSample(Tex, TexSampler, P.yz).ag * 2 - 1;\n"
		"float2 Y = Texture2DSample(Tex, TexSampler, P.xz).ag * 2 - 1;\n"
		"float2 Z = Texture2DSample(Tex, TexSampler, P.xy).ag * 2 - 1;\n"
		"float3 N = float3(0, X.x, X.y) * W.x + float3(Y.x, 0, Y.y) * W.y + float3(Z.x, Z.y, 0) * W.z;\n"
		"float Near = 1 - saturate(Depth / 100.0 / max(FadeStart, 1));\n"
		"return normalize(D + N * Strength * Near);"), CMOT_Float3);
	In(Bump, TEXT("D"), Direction);
	In(Bump, TEXT("Tiling"), Scalar(TEXT("_bTiling"), 800.0f));
	In(Bump, TEXT("Tex"), Texture(TEXT("_BumpMap"), FlatNormal, SAMPLERTYPE_LinearColor));
	In(Bump, TEXT("Depth"), Add(NewObject<UMaterialExpressionPixelDepth>(Material)));
	In(Bump, TEXT("FadeStart"), Scalar(TEXT("_fadeStart"), 20000.0f));
	In(Bump, TEXT("Strength"), Scalar(TEXT("BumpStrength"), 0.35f));
	UMaterialExpressionTransform* World = Add(NewObject<UMaterialExpressionTransform>(Material));
	World->Input.Connect(0, Bump);
	World->TransformSourceType = TRANSFORMSOURCE_Local;
	World->TransformType = TRANSFORM_World;

	UMaterialExpressionCollectionParameter* Ambient = Add(NewObject<UMaterialExpressionCollectionParameter>(Material));
	Ambient->Collection = Collection;
	Ambient->ParameterName = TEXT("Ambient");
	Ambient->ParameterId = Collection->GetParameterId(TEXT("Ambient"));
	UMaterialExpressionCustom* Emissive = Custom(TEXT("return Base * Amb.rgb;"), CMOT_Float3);
	In(Emissive, TEXT("Base"), Base);
	In(Emissive, TEXT("Amb"), Ambient);

	UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
	Out->BaseColor.Connect(0, Base);
	Out->Normal.Connect(0, World);
	Out->EmissiveColor.Connect(0, Emissive);
	// Unity's Blinn-Phong exponent _Shininess x 128 as a GGX roughness, sqrt(sqrt(2 / (n + 2))); _Gloss scales the highlight
	UMaterialExpressionCustom* Roughness = Custom(TEXT("return sqrt(sqrt(2 / (max(Shininess, 0.01) * 128 + 2)));"), CMOT_Float1);
	In(Roughness, TEXT("Shininess"), Scalar(TEXT("_Shininess"), 0.7f));
	Out->Roughness.Connect(0, Roughness);
	Out->Specular.Connect(0, Scalar(TEXT("_Gloss"), 0.2f));
	Material->PostEditChange();

	Package->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Material);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const bool bOk = UPackage::SavePackage(Package, Material,
		*FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	UE_LOG(LogTemp, Display, TEXT("KspCreateMaterials: saved %s : %s"), *Package->GetName(), bOk ? TEXT("OK") : TEXT("FAILED"));
	return bOk;
}
