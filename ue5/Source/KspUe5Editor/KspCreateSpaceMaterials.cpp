// The surface of asteroids and comets (WP-UE-61). The game's two shaders ("Comet", "Asteroid Emissive") ship compiled and have not been
// read; this is the shell's own triplanar material over the game's textures and the values of its materials that need no guessing:
// _lowTex, _BumpMap (Unity's layout: x in alpha, y in green), _TriplanarFrequency, _Color and, on a secondary object, the emissive colour
// core gives, as a rim. Left out: the colour bands by height and slope, saturation and contrast, the specular highlight.
#include "KspCreateSpaceMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	const TCHAR* SpaceObjectShading = TEXT(
		"float3 P = Pos * 0.01 * TriplanarFrequency;\n"
		"float3 N = normalize(Nl);\n"
		"float3 W = pow(abs(N), 4); W /= max(W.x + W.y + W.z, 1e-5);\n"
		"float2 Ux = P.yz, Uy = P.zx, Uz = P.xy;\n"
		"float3 C = Texture2DSample(LowTex, LowTexSampler, Ux).rgb * W.x + Texture2DSample(LowTex, LowTexSampler, Uy).rgb * W.y\n"
		"	+ Texture2DSample(LowTex, LowTexSampler, Uz).rgb * W.z;\n"
		"float4 Bx = Texture2DSample(BumpMap, BumpMapSampler, Ux), By = Texture2DSample(BumpMap, BumpMapSampler, Uy),\n"
		"	Bz = Texture2DSample(BumpMap, BumpMapSampler, Uz);\n"
		"float2 Tx = Bx.ag * 2 - 1, Ty = By.ag * 2 - 1, Tz = Bz.ag * 2 - 1;\n"
		// each plane's tilt in its own two axes, added to the surface's normal
		"NormalOut = normalize(N + float3(0, Tx.x, Tx.y) * W.x + float3(Ty.y, 0, Ty.x) * W.y + float3(Tz.x, Tz.y, 0) * W.z);\n"
		"float3 Lin = pow(max(C * Color.rgb, 0), 2.2);\n"
		"float Rim = pow(1 - saturate(dot(normalize(Nw), V)), 2);\n"
		"Glow = Lin * Amb.rgb + pow(max(EmissiveColor.rgb, 0), 2.2) * EmissiveColor.a * Rim;\n"
		"return Lin;");
}

bool KspSpaceMaterials::Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal)
{
	const TCHAR* Name = TEXT("M_KspSpaceObject");
	UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
	const auto Add = [Material]<class T>(T*)
	{
		T* Expression = NewObject<T>(Material);
		Material->GetExpressionCollection().AddExpression(Expression);
		return Expression;
	};
	UMaterialExpressionCustom* Code = Add(static_cast<UMaterialExpressionCustom*>(nullptr));
	Code->OutputType = CMOT_Float3;
	Code->Code = SpaceObjectShading;
	Code->Inputs.Reset();
	for (const TCHAR* Extra : { TEXT("Glow"), TEXT("NormalOut") })
	{
		FCustomOutput& Output = Code->AdditionalOutputs.AddDefaulted_GetRef();
		Output.OutputName = Extra;
		Output.OutputType = CMOT_Float3;
	}
	Code->RebuildOutputs();
	const auto In = [Code](const TCHAR* InputName, UMaterialExpression* From, int32 Pin = 0)
	{
		FCustomInput& Input = Code->Inputs.AddDefaulted_GetRef();
		Input.InputName = InputName;
		Input.Input.Connect(Pin, From);
	};

	In(TEXT("Pos"), Add(static_cast<UMaterialExpressionLocalPosition*>(nullptr)));
	UMaterialExpressionVertexNormalWS* WorldNormal = Add(static_cast<UMaterialExpressionVertexNormalWS*>(nullptr));
	UMaterialExpressionTransform* LocalNormal = Add(static_cast<UMaterialExpressionTransform*>(nullptr));
	LocalNormal->TransformSourceType = TRANSFORMSOURCE_World;
	LocalNormal->TransformType = TRANSFORM_Local;
	LocalNormal->Input.Connect(0, WorldNormal);
	In(TEXT("Nl"), LocalNormal);
	In(TEXT("Nw"), WorldNormal);
	In(TEXT("V"), Add(static_cast<UMaterialExpressionCameraVectorWS*>(nullptr)));
	// numbers, not colours: the shader works on gamma-space values as the game does
	for (const TPair<const TCHAR*, UTexture2D*>& Map : { TPair<const TCHAR*, UTexture2D*>(TEXT("LowTex"), White), TPair<const TCHAR*, UTexture2D*>(TEXT("BumpMap"), FlatNormal) })
	{
		UMaterialExpressionTextureObjectParameter* T = Add(static_cast<UMaterialExpressionTextureObjectParameter*>(nullptr));
		T->ParameterName = Map.Key;
		T->Texture = Map.Value;
		T->SamplerType = SAMPLERTYPE_LinearColor;
		In(Map.Key, T);
	}
	UMaterialExpressionScalarParameter* Frequency = Add(static_cast<UMaterialExpressionScalarParameter*>(nullptr));
	Frequency->ParameterName = TEXT("TriplanarFrequency");
	Frequency->DefaultValue = 0.02f;
	In(TEXT("TriplanarFrequency"), Frequency);
	for (const TPair<const TCHAR*, FLinearColor>& Value : { TPair<const TCHAR*, FLinearColor>(TEXT("Color"), FLinearColor::White),
		TPair<const TCHAR*, FLinearColor>(TEXT("EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)) })
	{
		UMaterialExpressionVectorParameter* P = Add(static_cast<UMaterialExpressionVectorParameter*>(nullptr));
		P->ParameterName = Value.Key;
		P->DefaultValue = Value.Value;
		In(Value.Key, P, 5);   // all four numbers
	}
	UMaterialExpressionCollectionParameter* Ambient = Add(static_cast<UMaterialExpressionCollectionParameter*>(nullptr));
	Ambient->Collection = Collection;
	Ambient->ParameterName = TEXT("Ambient");
	Ambient->ParameterId = Collection->GetParameterId(TEXT("Ambient"));
	In(TEXT("Amb"), Ambient);

	UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
	Out->BaseColor.Connect(0, Code);
	Out->EmissiveColor.Connect(1, Code);
	UMaterialExpressionTransform* Normal = Add(static_cast<UMaterialExpressionTransform*>(nullptr));
	Normal->TransformSourceType = TRANSFORMSOURCE_Local;
	Normal->TransformType = TRANSFORM_World;
	Normal->Input.Connect(2, Code);
	Material->bTangentSpaceNormal = false;
	Out->Normal.Connect(0, Normal);
	UMaterialExpressionScalarParameter* Rough = Add(static_cast<UMaterialExpressionScalarParameter*>(nullptr));
	Rough->ParameterName = TEXT("Roughness");
	Rough->DefaultValue = 1.0f;
	Out->Roughness.Connect(0, Rough);
	UMaterialExpressionScalarParameter* Specular = Add(static_cast<UMaterialExpressionScalarParameter*>(nullptr));
	Specular->ParameterName = TEXT("Specular");
	Specular->DefaultValue = 0.0f;
	Out->Specular.Connect(0, Specular);
	// seen from inside (a camera in the rock) nothing is missing
	Material->PostEditChange();

	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Package, Material, *File, Args);
}
