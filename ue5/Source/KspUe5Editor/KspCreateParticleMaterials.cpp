// The particle masters of WP-UE-16b, unlit and two-sided, computed in the game's gamma space as the game's shaders do.
// KSP/Particles/Additive and Alpha Blended: 2 x vertex colour x _TintColor x _MainTex, added (SrcAlpha One) or blended
// (SrcAlpha OneMinusSrcAlpha). KSP/Particles/Additive (Soft): texture x vertex colour, times its own alpha, times the tint's rgb
// (no factor two; the tint's alpha does not reach the colour), blended One OneMinusSrcColor.
#include "KspCreateParticleMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	/** bSoft: the soft additive blend (One OneMinusSrcColor), approximated by a premultiplied composite with the colour's largest channel. */
	bool Make(const TCHAR* Name, EBlendMode Blend, UTexture2D* White, bool bSoft = false)
	{
		UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
		Package->FullyLoad();
		UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
		Material->SetShadingModel(MSM_Unlit);
		Material->BlendMode = Blend;
		Material->TwoSided = true;
		Material->TranslucencyPass = MTP_BeforeDOF;

		auto Add = [Material](UMaterialExpression* E) { Material->GetExpressionCollection().AddExpression(E); };
		UMaterialExpressionTextureSampleParameter2D* Texture = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
		Add(Texture);
		Texture->ParameterName = TEXT("MainTex");
		Texture->Texture = White;
		Texture->SamplerType = SAMPLERTYPE_Color;
		UMaterialExpressionVectorParameter* Tint = NewObject<UMaterialExpressionVectorParameter>(Material);
		Add(Tint);
		Tint->ParameterName = TEXT("Tint");
		Tint->DefaultValue = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);
		UMaterialExpressionVertexColor* Vertex = NewObject<UMaterialExpressionVertexColor>(Material);
		Add(Vertex);

		UMaterialExpressionCustom* Code = NewObject<UMaterialExpressionCustom>(Material);
		Add(Code);
		Code->OutputType = CMOT_Float4;
		// the texture arrives linear: the product is made in gamma space as the game does, then taken back
		// Gain: what a gamma value of 1 is in the scene's linear radiance (a white surface under the sun, SunLux / pi); 1 leaves it
		Code->Code = bSoft
			? TEXT("float4 C = saturate(float4(V, VA) * float4(pow(max(T, 0), 1 / 2.2), TA)); C.rgb = saturate(C.rgb * C.a * Tint.rgb);")
			  TEXT(" return float4(pow(C.rgb, 2.2) * Gain, max(C.r, max(C.g, C.b)));")
			: TEXT("float4 C = saturate(2 * float4(V, VA) * Tint * float4(pow(max(T, 0), 1 / 2.2), TA)); return float4(pow(C.rgb, 2.2) * Gain, C.a);");
		Code->Inputs.Reset();
		auto In = [Code](const TCHAR* Input, UMaterialExpression* E, int32 Pin)
		{
			FCustomInput& I = Code->Inputs.AddDefaulted_GetRef();
			I.InputName = Input;
			I.Input.Connect(Pin, E);
		};
		In(TEXT("V"), Vertex, 0);
		In(TEXT("VA"), Vertex, 4);
		In(TEXT("Tint"), Tint, 5);   // RGBA
		In(TEXT("T"), Texture, 0);
		In(TEXT("TA"), Texture, 4);
		UMaterialExpressionScalarParameter* Gain = NewObject<UMaterialExpressionScalarParameter>(Material);
		Add(Gain);
		Gain->ParameterName = TEXT("Gain");
		Gain->DefaultValue = 1.0f;
		In(TEXT("Gain"), Gain, 0);

		UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
		Out->EmissiveColor.Expression = Code;
		Out->EmissiveColor.SetMask(1, 1, 1, 1, 0);
		Out->Opacity.Expression = Code;
		Out->Opacity.SetMask(1, 0, 0, 0, 1);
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
}

bool KspParticleMaterials::Create(UTexture2D* White)
{
	const bool bAdditive = Make(TEXT("M_KspParticleAdditive"), BLEND_Additive, White);
	const bool bAlpha = Make(TEXT("M_KspParticleAlpha"), BLEND_Translucent, White);
	const bool bSoft = Make(TEXT("M_KspParticleAdditiveSoft"), BLEND_AlphaComposite, White, true);
	return bAdditive && bAlpha && bSoft;
}
