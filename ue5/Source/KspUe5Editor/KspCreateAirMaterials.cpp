// WP-UE-65: the game draws the ship again with the replacement shader "KSP/FX/ReentryFlames N-Pass" (sharedassets7 265, 266, 269):
// each of the N - 1 passes (k = 1 .. N - 1, t = k / N) moves the vertices along a mix of the air stream and the normal, and adds a
// noisy colour that shows at the silhouette, not on the faces the air hits or on the far side, and not where the ship upstream
// covers the point (a depth picture from upstream). The formulas below are those of the compiled D3D11 programs. Here one instance
// is one pass (per instance custom data 0 = t).
// Deviations: the noise's sample point is the vertex' own UV scrolled by time (the game also turns the object's world position into
// it); UE adds linear light where the game adds display values ("Gain").
#include "KspCreateAirMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPerInstanceCustomData.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// common head of the two vertex programs: the noise sample point, the depth test against the ship upstream, the wobbled length
	const TCHAR* FlameHead = TEXT(
		"float T = CopyT;\n"
		"float2 Uv = Uv0 * P2.w + float2(-Flow.w * 0.05, -Flow.w) * P3.x;\n"
		"float3 L = normalize(Flow.xyz);\n"
		"float3 N = normalize(Nw);\n"
		"float Noise = Texture2DSampleLevel(Flame, FlameSampler, Uv, 0).b;\n"
		"float Lit = 1;\n"
		"if (P3.w > 0.5)\n"
		"{\n"
		"	float3 D = Pos - CamPos.xyz;\n"
		"	float2 Du = float2(dot(D, CamRight.xyz), -dot(D, CamUp.xyz)) / (2 * CamFwd.w) + 0.5;\n"
		"	float Near = 1.0e12;\n"
		"	if (all(Du > 0) && all(Du < 1)) Near = Texture2DSampleLevel(Depth, DepthSampler, Du, 0).r;\n"
		// the game compares the distance to the camera (with the 1 of its homogeneous w) with the picture's depth, both over far
		"	float Dist = sqrt(dot(D, D) * 0.0001 + 1);\n"
		"	float Behind = saturate((Dist / P3.z - P3.y - min(Near * 0.01 / P3.z, 1)) * 50);\n"
		"	Lit = 1 - Behind;\n"
		"}\n");
	const TCHAR* FlameOffset = TEXT(
		"float Length = (1 - Noise * P2.y * Lit) * P1.x;\n"
		"float3 Dir = P2.z * pow(max(T, 1e-4), P1.w) * L + (1 - P2.z) * N;\n"
		"return Dir * (T * Length * 100);");
	const TCHAR* FlameColour = TEXT(
		"float A = 1 - pow(saturate(dot(-L, N)), P2.x);\n"
		"float B = 1 - saturate(dot(L, N));\n"
		"float F = A * B * (2 - T * T - P1.y) * Lit;\n"
		"float G = pow(max(F, 0), P1.z);\n"
		"return float4(Tint.rgb * G, F * Tint.a * G);");
	// the pixel: the texture's grey at the noise point, added with SrcAlpha One
	const TCHAR* FlamePixel = TEXT(
		"float3 C = Texture2DSample(Flame, FlameSampler, Uv).rgb;\n"
		"return (C.r + C.g + C.b) * 0.333333 * Col.rgb * max(Col.a, 0) * Gain;");
}

bool KspAirMaterials::Create(UTexture2D* White)
{
	const TCHAR* Name = TEXT("M_KspReentryFlame");
	UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
	const auto Add = [Material]<class T>(T*)
	{
		T* Expression = NewObject<T>(Material);
		Material->GetExpressionCollection().AddExpression(Expression);
		return Expression;
	};
	const auto Custom = [&Add](const FString& Code, ECustomMaterialOutputType Type)
	{
		UMaterialExpressionCustom* Node = Add(static_cast<UMaterialExpressionCustom*>(nullptr));
		Node->OutputType = Type;
		Node->Code = Code;
		Node->Inputs.Reset();
		return Node;
	};
	const auto In = [](UMaterialExpressionCustom* Node, const TCHAR* InputName, UMaterialExpression* From, int32 Pin = 0)
	{
		FCustomInput& Input = Node->Inputs.AddDefaulted_GetRef();
		Input.InputName = InputName;
		Input.Input.Connect(Pin, From);
	};

	UMaterialExpressionTextureObjectParameter* Flame = Add(static_cast<UMaterialExpressionTextureObjectParameter*>(nullptr));
	Flame->ParameterName = TEXT("Flame");
	Flame->Texture = White;
	Flame->SamplerType = SAMPLERTYPE_LinearColor;
	UMaterialExpressionTextureObjectParameter* Depth = Add(static_cast<UMaterialExpressionTextureObjectParameter*>(nullptr));
	Depth->ParameterName = TEXT("Depth");
	Depth->Texture = White;
	Depth->SamplerType = SAMPLERTYPE_LinearColor;

	TMap<FName, UMaterialExpression*> Values;
	for (const TCHAR* Vector : { TEXT("Flow"), TEXT("Tint"), TEXT("P1"), TEXT("P2"), TEXT("P3"), TEXT("CamPos"), TEXT("CamRight"), TEXT("CamUp"), TEXT("CamFwd") })
	{
		UMaterialExpressionVectorParameter* P = Add(static_cast<UMaterialExpressionVectorParameter*>(nullptr));
		P->ParameterName = Vector;
		P->DefaultValue = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		Values.Add(Vector, P);
	}
	UMaterialExpression* Instance = Add(static_cast<UMaterialExpressionPerInstanceCustomData*>(nullptr));
	Cast<UMaterialExpressionPerInstanceCustomData>(Instance)->DataIndex = 0;
	UMaterialExpression* Uv0 = Add(static_cast<UMaterialExpressionTextureCoordinate*>(nullptr));
	UMaterialExpression* Position = Add(static_cast<UMaterialExpressionWorldPosition*>(nullptr));
	Cast<UMaterialExpressionWorldPosition>(Position)->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
	UMaterialExpression* Normal = Add(static_cast<UMaterialExpressionVertexNormalWS*>(nullptr));

	const auto Vertex = [&](UMaterialExpressionCustom* Node)
	{
		In(Node, TEXT("CopyT"), Instance);   // the pass' own t
		In(Node, TEXT("Uv0"), Uv0);
		In(Node, TEXT("Pos"), Position);
		In(Node, TEXT("Nw"), Normal);
		In(Node, TEXT("Flame"), Flame);
		In(Node, TEXT("Depth"), Depth);
		for (const TPair<FName, UMaterialExpression*>& Value : Values)
		{
			FCustomInput& Input = Node->Inputs.AddDefaulted_GetRef();
			Input.InputName = Value.Key;
			Input.Input.Connect(5, Value.Value);   // all four numbers
		}
	};
	UMaterialExpressionCustom* Offset = Custom(FString(FlameHead) + FlameOffset, CMOT_Float3);
	Vertex(Offset);
	UMaterialExpressionCustom* Colour = Custom(FString(FlameHead) + FlameColour, CMOT_Float4);
	Vertex(Colour);
	UMaterialExpressionCustom* Point = Custom(TEXT("return Uv0 * P2.w + float2(-Flow.w * 0.05, -Flow.w) * P3.x;"), CMOT_Float2);
	In(Point, TEXT("Uv0"), Uv0);
	In(Point, TEXT("P2"), Values[TEXT("P2")], 5);
	In(Point, TEXT("P3"), Values[TEXT("P3")], 5);
	In(Point, TEXT("Flow"), Values[TEXT("Flow")], 5);

	UMaterialExpressionVertexInterpolator* ColourIn = Add(static_cast<UMaterialExpressionVertexInterpolator*>(nullptr));
	ColourIn->Input.Connect(0, Colour);
	UMaterialExpressionVertexInterpolator* PointIn = Add(static_cast<UMaterialExpressionVertexInterpolator*>(nullptr));
	PointIn->Input.Connect(0, Point);
	UMaterialExpressionCustom* Pixel = Custom(FlamePixel, CMOT_Float3);
	In(Pixel, TEXT("Flame"), Flame);
	In(Pixel, TEXT("Uv"), PointIn);
	In(Pixel, TEXT("Col"), ColourIn);
	UMaterialExpressionScalarParameter* Gain = Add(static_cast<UMaterialExpressionScalarParameter*>(nullptr));
	Gain->ParameterName = TEXT("Gain");
	Gain->DefaultValue = 1.0f;
	In(Pixel, TEXT("Gain"), Gain);

	Material->SetShadingModel(MSM_Unlit);
	Material->BlendMode = BLEND_Additive;
	Material->TwoSided = false;
	Material->bUsedWithInstancedStaticMeshes = true;
	Material->bEnableFogging = false;
	UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
	Out->EmissiveColor.Connect(0, Pixel);
	Out->WorldPositionOffset.Connect(0, Offset);
	Material->PostEditChange();

	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Package, Material, *File, Args);
}
