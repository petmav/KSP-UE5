// The editor screen's materials (WP-UE-41). None of them is a KSP shader: they are what the shell draws KSP's own colours with.
//  M_KspEditorGhost      a held or loose part: its own texture, lit, translucent (EditorLogic's part.SetOpacity 0.4 / 0.6)
//  M_KspEditorHighlight  the overlay of a highlighted part: a rim of the highlighter's colour (Part.SetHighlightColor), unlit
//  M_KspEditorMarker     attach node spheres and the CoM / CoT / CoL markers, unlit, depth tested
//  M_KspEditorGizmo      the offset / rotate handles, unlit, drawn over everything
#include "KspCreateEditorMaterialsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	struct FCodeInput
	{
		const TCHAR* Name;
		UMaterialExpression* From;
		int32 Pin;
	};

	struct FEditorMaterial
	{
		UPackage* Package;
		UMaterial* Material;

		explicit FEditorMaterial(const TCHAR* Name)
		{
			Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
			Package->FullyLoad();
			Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
		}

		template <class T>
		T* Add()
		{
			T* Expression = NewObject<T>(Material);
			Material->GetExpressionCollection().AddExpression(Expression);
			return Expression;
		}

		UMaterialExpressionCustom* Code(const TCHAR* Text, ECustomMaterialOutputType Type, std::initializer_list<FCodeInput> Inputs)
		{
			UMaterialExpressionCustom* Custom = Add<UMaterialExpressionCustom>();
			Custom->Code = Text;
			Custom->OutputType = Type;
			Custom->Inputs.Reset();
			for (const FCodeInput& In : Inputs)
			{
				FCustomInput& Input = Custom->Inputs.AddDefaulted_GetRef();
				Input.InputName = In.Name;
				Input.Input.Connect(In.Pin, In.From);
			}
			return Custom;
		}

		bool Save()
		{
			Material->PostEditChange();
			Package->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Material);
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.SaveFlags = SAVE_NoError;
			const bool bOk = UPackage::SavePackage(Package, Material,
				*FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
			UE_LOG(LogTemp, Display, TEXT("KspCreateEditorMaterials: saved %s : %s"), *Package->GetName(), bOk ? TEXT("OK") : TEXT("FAILED"));
			return bOk;
		}
	};

	UMaterialExpressionVectorParameter* Vector(FEditorMaterial& M, const TCHAR* Name, const FLinearColor& Default)
	{
		UMaterialExpressionVectorParameter* E = M.Add<UMaterialExpressionVectorParameter>();
		E->ParameterName = Name;
		E->DefaultValue = Default;
		return E;
	}

	UMaterialExpressionScalarParameter* Scalar(FEditorMaterial& M, const TCHAR* Name, float Default)
	{
		UMaterialExpressionScalarParameter* E = M.Add<UMaterialExpressionScalarParameter>();
		E->ParameterName = Name;
		E->DefaultValue = Default;
		return E;
	}

	bool MakeGhost()
	{
		FEditorMaterial M(TEXT("M_KspEditorGhost"));
		M.Material->BlendMode = BLEND_Translucent;
		M.Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		M.Material->TwoSided = false;
		UTexture2D* White = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Ksp/Materials/T_KspWhite.T_KspWhite"));
		if (!White)
		{
			UE_LOG(LogTemp, Error, TEXT("KspCreateEditorMaterials: T_KspWhite is missing: run KspCreateMaterials first"));
			return false;
		}
		UMaterialExpressionTextureSampleParameter2D* Texture = M.Add<UMaterialExpressionTextureSampleParameter2D>();
		Texture->ParameterName = TEXT("MainTex");
		Texture->Texture = White;
		Texture->SamplerType = SAMPLERTYPE_Color;
		UMaterialExpressionVectorParameter* Colour = Vector(M, TEXT("Color"), FLinearColor::White);
		UMaterialExpressionScalarParameter* Opacity = Scalar(M, TEXT("Opacity"), 0.5f);
		UMaterialExpressionCustom* Base = M.Code(TEXT("return T * C.rgb;"), CMOT_Float3,
			{ { TEXT("T"), Texture, 0 }, { TEXT("C"), Colour, 5 } });
		UMaterialEditorOnlyData* Out = M.Material->GetEditorOnlyData();
		Out->BaseColor.Expression = Base;
		Out->EmissiveColor.Expression = M.Code(TEXT("return B * 0.25;"), CMOT_Float3, { { TEXT("B"), Base, 0 } });
		Out->Opacity.Expression = Opacity;
		return M.Save();
	}

	bool MakeHighlight()
	{
		FEditorMaterial M(TEXT("M_KspEditorHighlight"));
		M.Material->SetShadingModel(MSM_Unlit);
		M.Material->BlendMode = BLEND_Translucent;
		M.Material->TranslucencyPass = MTP_AfterDOF;
		UMaterialExpressionVectorParameter* Colour = Vector(M, TEXT("Color"), FLinearColor(0.0f, 1.0f, 0.0f, 1.0f));
		UMaterialExpressionPixelNormalWS* Normal = M.Add<UMaterialExpressionPixelNormalWS>();
		UMaterialExpressionCameraVectorWS* View = M.Add<UMaterialExpressionCameraVectorWS>();
		UMaterialExpressionCustom* Code = M.Code(
			TEXT("float Rim = pow(1 - saturate(abs(dot(N, V))), 2); return float4(pow(max(C.rgb, 0), 2.2), C.a * saturate(0.12 + 0.88 * Rim));"),
			CMOT_Float4, { { TEXT("N"), Normal, 0 }, { TEXT("V"), View, 0 }, { TEXT("C"), Colour, 5 } });
		UMaterialEditorOnlyData* Out = M.Material->GetEditorOnlyData();
		Out->EmissiveColor.Expression = Code;
		Out->EmissiveColor.SetMask(1, 1, 1, 1, 0);
		Out->Opacity.Expression = Code;
		Out->Opacity.SetMask(1, 0, 0, 0, 1);
		return M.Save();
	}

	bool MakeMarker(const TCHAR* Name, bool bOnTop)
	{
		FEditorMaterial M(Name);
		M.Material->SetShadingModel(MSM_Unlit);
		M.Material->BlendMode = BLEND_Translucent;
		M.Material->TwoSided = true;
		M.Material->bDisableDepthTest = bOnTop;
		UMaterialExpressionVectorParameter* Colour = Vector(M, TEXT("Color"), FLinearColor(0.0f, 1.0f, 0.0f, 0.6f));
		UMaterialEditorOnlyData* Out = M.Material->GetEditorOnlyData();
		Out->EmissiveColor.Expression = M.Code(TEXT("return pow(max(C.rgb, 0), 2.2);"), CMOT_Float3, { { TEXT("C"), Colour, 5 } });
		Out->Opacity.Connect(4, Colour);   // the alpha pin
		return M.Save();
	}
}

int32 UKspCreateEditorMaterialsCommandlet::Main(const FString&)
{
	const bool bGhost = MakeGhost();
	const bool bHighlight = MakeHighlight();
	const bool bMarker = MakeMarker(TEXT("M_KspEditorMarker"), false);
	const bool bGizmo = MakeMarker(TEXT("M_KspEditorGizmo"), true);
	return bGhost && bHighlight && bMarker && bGizmo ? 0 : 1;
}
