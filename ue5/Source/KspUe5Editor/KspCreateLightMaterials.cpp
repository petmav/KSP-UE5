// M_KspGammaLight (WP-UE-11e). KSP renders in gamma space: a surface appears as albedo * (ambient + light * N.L * shadow), all of them
// the numbers on the screen (DynamicAmbientLight.cs, Sun.cs; Unity's built-in Lambert lighting). This engine adds linear light, which
// gets the same picture in full shadow and in full light but is up to 0.16 x albedo too bright in between. So, for every lit surface:
// the scene colour the engine made is Base * (Alin + E * x), x being N.L times what the shadow leaves of the sun; x is recovered from
// it and the game's sum redone. What a surface gives off on top (x above 1: emissive, highlights) is added unchanged.
#include "KspCreateLightMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

bool KspLightMaterials::Create(UMaterialParameterCollection* Collection)
{
	const TCHAR* Name = TEXT("M_KspGammaLight");
	UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
	Material->MaterialDomain = MD_PostProcess;
	// translucency drawn after the depth of field (the engine's default: particles, plumes, water) goes over the result unchanged
	Material->BlendableLocation = BL_SceneColorBeforeDOF;

	auto Add = [Material](auto* Expression)
	{
		Material->GetExpressionCollection().AddExpression(Expression);
		return Expression;
	};
	UMaterialExpressionCustom* Code = Add(NewObject<UMaterialExpressionCustom>(Material));
	Code->OutputType = CMOT_Float3;
	Code->Inputs.Reset();
	Code->Code = TEXT(
		"#define KSP_LIN(C) ((C) <= 0.04045 ? (C) / 12.92 : pow(((C) + 0.055) / 1.055, 2.4))\n"
		"float3 S = Scene.rgb;\n"
		"if (abs(Model.r - 1) > 0.5) return S;\n"   // MSM_DefaultLit only
		"if (Mark.r < 0.998) return S;\n"   // the part masters are on the game's sum already (KspCreateMaterialsCommandlet.cpp)
		"float3 B = saturate(Base.rgb), Ag = Ambient.rgb, I = Sun.rgb;\n"
		"float3 Al = KSP_LIN(Ag), E = max(KSP_LIN(Ag + I) - Al, 0);\n"
		"float Span = dot(B, E);\n"
		"float X = Span > 1e-6 ? saturate(dot(S - B * Al, 1) / Span) : 0;\n"
		"float3 Albedo = B <= 0.0031308 ? B * 12.92 : 1.055 * pow(B, 1 / 2.4) - 0.055;\n"
		// the game's ambient is one colour from all sides; Up.w turns it into more from the sky than from the ground (off at 0)
		"float3 Lit = Albedo * (Ag * max(1 + Up.w * dot(Normal.rgb, Up.rgb), 0) + I * X);\n"
		"return KSP_LIN(Lit) + (S - B * (Al + E * X));");

	auto In = [&Code](const TCHAR* InName, UMaterialExpression* From, int32 Pin)
	{
		FCustomInput& Input = Code->Inputs.AddDefaulted_GetRef();
		Input.InputName = InName;
		Input.Input.Connect(Pin, From);
	};
	const TPair<const TCHAR*, ESceneTextureId> Textures[] = { { TEXT("Scene"), PPI_PostProcessInput0 }, { TEXT("Base"), PPI_BaseColor },
		{ TEXT("Model"), PPI_ShadingModelID }, { TEXT("Normal"), PPI_WorldNormal },
		{ TEXT("Mark"), PPI_MaterialAO } };
	for (const TPair<const TCHAR*, ESceneTextureId>& Texture : Textures)
	{
		UMaterialExpressionSceneTexture* Lookup = Add(NewObject<UMaterialExpressionSceneTexture>(Material));
		Lookup->SceneTextureId = Texture.Value;
		In(Texture.Key, Lookup, 0);
	}
	const TPair<const TCHAR*, const TCHAR*> Shared[] = { { TEXT("Ambient"), TEXT("AmbientGamma") }, { TEXT("Sun"), TEXT("SunGamma") },
		{ TEXT("Up"), TEXT("Up") } };
	for (const TPair<const TCHAR*, const TCHAR*>& Value : Shared)
	{
		UMaterialExpressionCollectionParameter* P = Add(NewObject<UMaterialExpressionCollectionParameter>(Material));
		P->Collection = Collection;
		P->ParameterName = Value.Value;
		P->ParameterId = Collection->GetParameterId(Value.Value);
		In(Value.Key, P, 0);
	}
	Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Code);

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
