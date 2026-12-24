// M_KspHall, M_KspHallMasked, M_KspHallTranslucent, M_KspHallMultiply (WP-UE-47): the surfaces of the editor halls, unlit materials that add up the
// scene's own light in the game's gamma space, as Unity's forward renderer does:
//   colour = albedo * (lightmap, or the trilight ambient where there is none) + albedo * sum(light * N.L * attenuation) + emissive
// The lightmap is Unity's RGBM in gamma space (5 * a * rgb). The lights are rows of a small float texture, written by FKspEditorHall:
//   row 0: position (cm, UE axes) and range (cm), or for a sun the direction towards it and 0
//   row 1: colour * intensity, and the cosine of half the outer spot angle (-2: a point light)
//   row 2: the spot's direction, and the cosine of half the inner angle
// The pixel's position is camera relative (no large numbers in the shader), so CameraAt is set every frame.

#include "KspCreateHallMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	const TCHAR* HallShading = TEXT(
		"#define KSP_GAMMA(C) ((C) <= 0.0031308 ? (C) * 12.92 : 1.055 * pow(max((C), 1e-7), 1 / 2.4) - 0.055)\n"
		"float3 Albedo = KSP_GAMMA(Tex) * Col.rgb;\n"
		"float3 n = normalize(Nrm);\n"
		"float3 World = Ray + CameraAt.xyz;\n"
		"float3 Light = 0;\n"
		"if (Lightmapped > 0.5)\n"
		"{\n"
		"	float4 M = Texture2DSample(Lightmap, LightmapSampler, Uv1 * LightmapST.xy + LightmapST.zw);\n"
		"	Light = 5 * M.a * M.rgb;\n"
		"}\n"
		"else\n"
		"{\n"
		"	Light = n.z >= 0 ? lerp(AmbEquator.rgb, AmbSky.rgb, n.z) : lerp(AmbEquator.rgb, AmbGround.rgb, -n.z);\n"
		"}\n"
		"for (int I = 0; I < int(NumLights + 0.5); ++I)\n"
		"{\n"
		"	float4 P = Lights.Load(int3(I, 0, 0)), C = Lights.Load(int3(I, 1, 0)), D = Lights.Load(int3(I, 2, 0));\n"
		"	float3 L = P.xyz;\n"
		"	float Att = 1;\n"
		"	if (P.w > 0)\n"
		"	{\n"
		"		float3 To = P.xyz - World;\n"
		"		float Q = dot(To, To) / (P.w * P.w);\n"
		// Unity's built-in attenuation table: 1 / (1 + 25 q), faded out towards the range
		"		if (Q >= 1) continue;\n"
		"		Att = saturate((1 - Q) * 5) / (1 + 25 * Q);\n"
		"		L = normalize(To);\n"
		"		if (C.w > -1.5) Att *= saturate((dot(-L, D.xyz) - C.w) / max(D.w - C.w, 1e-4));\n"
		"	}\n"
		"	Light += C.rgb * (Att * saturate(dot(n, L)));\n"
		"}\n"
		"float3 Out = min(Albedo * Light + KSP_GAMMA(Emi) * EmiColor.rgb * EmiColor.a, 1);\n"
		"float Far = length(Ray) * 0.01;\n"
		"if (Fog.x > 2.5) Out = lerp(FogCol.rgb, Out, saturate(exp(-(Fog.w * Far) * (Fog.w * Far))));\n"
		"else if (Fog.x > 0.5) Out = lerp(FogCol.rgb, Out, saturate((Fog.z - Far) / max(Fog.z - Fog.y, 1e-4)));\n"
		"Alpha = TexA * Col.a * Opacity;\n"
		// a multiply decal: the factor itself (a product of gamma values is the product of the linear ones)
		"if (Multiply > 0.5) Out = lerp(float3(1, 1, 1), Albedo, saturate(Alpha));\n"
		"return Out <= 0.04045 ? Out / 12.92 : pow(max(Out, 1e-7) * (1 / 1.055) + 0.055 / 1.055, 2.4);");

	bool MakeHall(const TCHAR* Name, EBlendMode Blend, UTexture2D* White, UTexture2D* Black, UTexture2D* BlackLinear)
	{
		UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
		Package->FullyLoad();
		UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
		Material->SetShadingModel(MSM_Unlit);
		Material->BlendMode = Blend;

		auto Add = [Material](auto* Expression)
		{
			Material->GetExpressionCollection().AddExpression(Expression);
			return Expression;
		};
		UMaterialExpressionCustom* Code = Add(NewObject<UMaterialExpressionCustom>(Material));
		Code->OutputType = CMOT_Float3;
		Code->Code = HallShading;
		Code->Inputs.Reset();
		FCustomOutput& Alpha = Code->AdditionalOutputs.AddDefaulted_GetRef();
		Alpha.OutputName = TEXT("Alpha");
		Alpha.OutputType = CMOT_Float1;
		Code->RebuildOutputs();

		auto In = [Code](const TCHAR* InName, UMaterialExpression* From, int32 Pin = 0)
		{
			FCustomInput& Input = Code->Inputs.AddDefaulted_GetRef();
			Input.InputName = InName;
			Input.Input.Connect(Pin, From);
		};
		auto Vector = [&](const TCHAR* ParameterName, const FLinearColor& Default, const TCHAR* InName)
		{
			UMaterialExpressionVectorParameter* P = Add(NewObject<UMaterialExpressionVectorParameter>(Material));
			P->ParameterName = ParameterName;
			P->DefaultValue = Default;
			In(InName, P, 5);   // all four numbers
			return P;
		};
		auto Scalar = [&](const TCHAR* ParameterName, float Default)
		{
			UMaterialExpressionScalarParameter* P = Add(NewObject<UMaterialExpressionScalarParameter>(Material));
			P->ParameterName = ParameterName;
			P->DefaultValue = Default;
			In(ParameterName, P);
		};
		auto Sample = [&](const TCHAR* ParameterName, UTexture2D* Default, UMaterialExpression* Uv)
		{
			UMaterialExpressionTextureSampleParameter2D* T = Add(NewObject<UMaterialExpressionTextureSampleParameter2D>(Material));
			T->ParameterName = ParameterName;
			T->Texture = Default;
			T->SamplerType = SAMPLERTYPE_Color;
			if (Uv)
			{
				T->Coordinates.Connect(0, Uv);
			}
			return T;
		};

		// uv = uv0 * scale + offset, in the shader of its own small node so that the samples keep their mip level
		UMaterialExpressionTextureCoordinate* Uv0 = Add(NewObject<UMaterialExpressionTextureCoordinate>(Material));
		UMaterialExpressionVectorParameter* St = Add(NewObject<UMaterialExpressionVectorParameter>(Material));
		St->ParameterName = TEXT("MainTexST");
		St->DefaultValue = FLinearColor(1.0f, 1.0f, 0.0f, 0.0f);
		UMaterialExpressionCustom* Uv = Add(NewObject<UMaterialExpressionCustom>(Material));
		Uv->OutputType = CMOT_Float2;
		Uv->Code = TEXT("return Uv0 * St.xy + St.zw;");
		Uv->Inputs.Reset();
		{
			FCustomInput& A = Uv->Inputs.AddDefaulted_GetRef();
			A.InputName = TEXT("Uv0");
			A.Input.Connect(0, Uv0);
			FCustomInput& B = Uv->Inputs.AddDefaulted_GetRef();
			B.InputName = TEXT("St");
			B.Input.Connect(5, St);
		}

		UMaterialExpressionTextureSampleParameter2D* Main = Sample(TEXT("MainTex"), White, Uv);
		In(TEXT("Tex"), Main, 0);
		In(TEXT("TexA"), Main, 4);
		UMaterialExpressionTextureSampleParameter2D* Emissive = Sample(TEXT("Emissive"), Black, Uv);
		In(TEXT("Emi"), Emissive, 0);
		UMaterialExpressionTextureCoordinate* Second = Add(NewObject<UMaterialExpressionTextureCoordinate>(Material));
		Second->CoordinateIndex = 1;
		In(TEXT("Uv1"), Second);
		for (const TCHAR* TextureName : { TEXT("Lightmap"), TEXT("Lights") })
		{
			UMaterialExpressionTextureObjectParameter* T = Add(NewObject<UMaterialExpressionTextureObjectParameter>(Material));
			T->ParameterName = TextureName;
			T->Texture = BlackLinear;
			T->SamplerType = SAMPLERTYPE_LinearColor;   // numbers: the sampler type must match the texture's sRGB flag
			In(TextureName, T);
		}
		Vector(TEXT("Color"), FLinearColor::White, TEXT("Col"));
		Vector(TEXT("EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), TEXT("EmiColor"));
		Vector(TEXT("LightmapST"), FLinearColor(1.0f, 1.0f, 0.0f, 0.0f), TEXT("LightmapST"));
		Vector(TEXT("AmbSky"), FLinearColor(0.5f, 0.5f, 0.5f, 1.0f), TEXT("AmbSky"));
		Vector(TEXT("AmbEquator"), FLinearColor(0.5f, 0.5f, 0.5f, 1.0f), TEXT("AmbEquator"));
		Vector(TEXT("AmbGround"), FLinearColor(0.5f, 0.5f, 0.5f, 1.0f), TEXT("AmbGround"));
		Vector(TEXT("CameraAt"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), TEXT("CameraAt"));
		Scalar(TEXT("Lightmapped"), 0.0f);
		Scalar(TEXT("NumLights"), 0.0f);
		Scalar(TEXT("Opacity"), 1.0f);
		Scalar(TEXT("Multiply"), Blend == BLEND_Modulate ? 1.0f : 0.0f);
		Vector(TEXT("Fog"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), TEXT("Fog"));
		Vector(TEXT("FogColor"), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f), TEXT("FogCol"));
		In(TEXT("Nrm"), Add(NewObject<UMaterialExpressionPixelNormalWS>(Material)));
		UMaterialExpressionWorldPosition* Ray = Add(NewObject<UMaterialExpressionWorldPosition>(Material));
		Ray->WorldPositionShaderOffset = WPT_CameraRelativeNoOffsets;
		In(TEXT("Ray"), Ray);

		Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Code);
		if (Blend == BLEND_Masked)
		{
			// drawn where the texture's alpha is above _Cutoff (KSP/Scenery/Alpha/Cutoff)
			UMaterialExpressionScalarParameter* Cutoff = Add(NewObject<UMaterialExpressionScalarParameter>(Material));
			Cutoff->ParameterName = TEXT("Cutoff");
			Cutoff->DefaultValue = 0.5f;
			UMaterialExpressionCustom* Mask = Add(NewObject<UMaterialExpressionCustom>(Material));
			Mask->OutputType = CMOT_Float1;
			Mask->Code = TEXT("return Alpha - Cutoff + 0.5;");
			Mask->Inputs.Reset();
			FCustomInput& A = Mask->Inputs.AddDefaulted_GetRef();
			A.InputName = TEXT("Alpha");
			A.Input.Connect(1, Code);
			FCustomInput& B = Mask->Inputs.AddDefaulted_GetRef();
			B.InputName = TEXT("Cutoff");
			B.Input.Connect(0, Cutoff);
			Material->OpacityMaskClipValue = 0.5f;
			Material->GetEditorOnlyData()->OpacityMask.Connect(0, Mask);
		}
		else if (Blend == BLEND_Translucent)
		{
			Material->GetEditorOnlyData()->Opacity.Connect(1, Code);
		}
		Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);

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

bool KspHallMaterials::Create(UTexture2D* White, UTexture2D* Black, UTexture2D* BlackLinear)
{
	bool bOk = MakeHall(TEXT("M_KspHall"), BLEND_Opaque, White, Black, BlackLinear);
	bOk &= MakeHall(TEXT("M_KspHallMasked"), BLEND_Masked, White, Black, BlackLinear);
	bOk &= MakeHall(TEXT("M_KspHallTranslucent"), BLEND_Translucent, White, Black, BlackLinear);
	bOk &= MakeHall(TEXT("M_KspHallMultiply"), BLEND_Modulate, White, Black, BlackLinear);
	return bOk;
}
