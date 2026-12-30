// The surfaces of the planet spheres (WP-UE-11c, WP-UE-64): water and textured ground. The shaders of the game ship compiled; what they compute
// was read from the copy on this PC, and the maths below is written anew from it, with the property names of the game's materials so that
// the extracted values go in as they are. They work on gamma-space values as the game does (Unity's gamma colour space: the textures are
// loaded as plain numbers) and go to linear light at the end. They bring the game's own haze, towards _fogColorRamp with the distance and
// thinner the higher the camera is; the engine's is switched off where they are drawn (UKspSkyView::SetSurfaceHaze). Left out:
// _oceanFogDistance (a camera under water) and _fogColor (a share of 1 in 100,000). Unity's x, y, z are this engine's Y, Z, X.
#include "KspCreateSurfaceMaterials.h"
#include "KspMaterialLight.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	/** A material around one custom HLSL node. */
	struct FSurfaceGraph
	{
		UMaterial* Material = nullptr;
		UMaterialExpressionCustom* Main = nullptr;
		UMaterialParameterCollection* Collection = nullptr;

		FSurfaceGraph(const TCHAR* Name, UMaterialParameterCollection* InCollection) : Collection(InCollection)
		{
			UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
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

		UMaterialExpressionCustom* Code(const TCHAR* Hlsl, ECustomMaterialOutputType Output)
		{
			UMaterialExpressionCustom* C = Add<UMaterialExpressionCustom>();
			C->OutputType = Output;
			C->Code = Hlsl;
			C->Inputs.Reset();
			return Main = C;
		}

		/** A further output of the node: pin 1, 2, ... */
		void Out(const TCHAR* Name, ECustomMaterialOutputType Type)
		{
			FCustomOutput& Output = Main->AdditionalOutputs.AddDefaulted_GetRef();
			Output.OutputName = Name;
			Output.OutputType = Type;
			Main->RebuildOutputs();   // else there is no pin to connect to
		}

		void In(const TCHAR* Name, UMaterialExpression* From, int32 Pin = 0)
		{
			FCustomInput& Input = Main->Inputs.AddDefaulted_GetRef();
			Input.InputName = Name;
			Input.Input.Connect(Pin, From);
		}

		/** An input named as the game's property, without its underscore. */
		void Scalar(const TCHAR* Name, float Default)
		{
			UMaterialExpressionScalarParameter* P = Add<UMaterialExpressionScalarParameter>();
			P->ParameterName = Name;
			P->DefaultValue = Default;
			In(Name + (*Name == TEXT('_')), P);
		}

		void Vector(const TCHAR* Name, const FLinearColor& Default)
		{
			UMaterialExpressionVectorParameter* P = Add<UMaterialExpressionVectorParameter>();
			P->ParameterName = Name;
			P->DefaultValue = Default;
			In(Name + (*Name == TEXT('_')), P, 5);   // all four numbers
		}

		/** Numbers, not colours: sampled without a conversion. */
		void Texture(const TCHAR* Name, UTexture2D* Default)
		{
			UMaterialExpressionTextureObjectParameter* T = Add<UMaterialExpressionTextureObjectParameter>();
			T->ParameterName = Name;
			T->Texture = Default;
			T->SamplerType = SAMPLERTYPE_LinearColor;
			In(Name + (*Name == TEXT('_')), T);
		}

		UMaterialExpression* Shared(const TCHAR* Name)
		{
			UMaterialExpressionCollectionParameter* P = Add<UMaterialExpressionCollectionParameter>();
			P->Collection = Collection;
			P->ParameterName = Name;
			P->ParameterId = Collection->GetParameterId(Name);
			return P;
		}

		/** The inputs of KSP_LIGHT_SUM, and Amb for the light without the game's values. */
		void Light()
		{
			In(TEXT("Sun"), Shared(TEXT("Sun")));
			In(TEXT("Amb"), Shared(TEXT("Ambient")));
			In(TEXT("AmbG"), Shared(TEXT("AmbientGamma")));
			In(TEXT("SunG"), Shared(TEXT("SunGamma")));
		}

		/** Where the quad stands on the planet: UKspTerrainView's custom primitive data 0-2, metres in the body's frame. */
		UMaterialExpression* QuadOrigin()
		{
			UMaterialExpressionVectorParameter* P = Add<UMaterialExpressionVectorParameter>();
			P->ParameterName = TEXT("QuadOrigin");
			P->DefaultValue = FLinearColor(0, 0, 600000.0f, 0);
			P->bUseCustomPrimitiveData = true;
			P->PrimitiveDataIndex = 0;
			return P;
		}

		UMaterialExpression* Transform(UMaterialExpression* From, int32 Pin, bool bToLocal)
		{
			UMaterialExpressionTransform* T = Add<UMaterialExpressionTransform>();
			T->Input.Connect(Pin, From);
			T->TransformSourceType = bToLocal ? TRANSFORMSOURCE_World : TRANSFORMSOURCE_Local;
			T->TransformType = bToLocal ? TRANSFORM_Local : TRANSFORM_World;
			return T;
		}

		bool Save()
		{
			Material->PostEditChange();
			UPackage* Package = Material->GetOutermost();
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
	};
}

bool KspSurfaceMaterials::CreateOcean(UMaterialParameterCollection* Collection, UTexture2D* FlatNormal)
{
	FSurfaceGraph G(TEXT("M_KspOcean"), Collection);
	G.Material->SetShadingModel(MSM_Unlit);
	G.Material->BlendMode = BLEND_Translucent;   // the sea floor shows through where one looks down into the water
	// with the scene, so that a capture of the scene colour has it and the fading planet stays in front of it
	G.Material->TranslucencyPass = MTP_BeforeDOF;
	G.Material->bComputeFogPerPixel = true;

	G.Code(TEXT(
		KSP_LIGHT_MACROS
		"float3 Place = Origin.xyz + Local / 100.0;\n"
		"float3 D = normalize(Place).yzx, W = abs(D);\n"
		"float Dist = Depth / 100.0;\n"
		"float Near = 1 - smoothstep(fadeStart, fadeEnd, Dist);\n"
		"float3 Eye = Up * length(Place) - Ray / 100.0;\n"   // the camera, seen from the planet's centre
		"float Haze = 1 - exp(Dist * globalDensity * Thin.x);\n"
		// the first texture bends the coordinates of the second one, more so with the distance
		"float Swell = sin(Seconds / 8) * displacement;\n"
		"float3 P = D * tiling + Swell;\n"
		"float3 A = Texture2DSample(WaterTex, WaterTexSampler, P.zy).rgb * W.x + Texture2DSample(WaterTex, WaterTexSampler, P.zx).rgb * W.y\n"
		"	+ Texture2DSample(WaterTex, WaterTexSampler, P.xy).rgb * W.z;\n"
		"A = lerp(A, A.yzx, Swell) * (1 + 39 * saturate(3 * Haze));\n"
		"float T = Seconds * dispFreq;\n"
		"float3 Q = P + A * texDisplacement + T / 20 + float3(0.3 * cos(T + 0.2), -0.2 * sin(T), 0.4 * cos(T));\n"
		"float3 B = Texture2DSample(WaterTex1, WaterTex1Sampler, Q.zy).rgb * W.x + Texture2DSample(WaterTex1, WaterTex1Sampler, Q.zx).rgb * W.y\n"
		"	+ Texture2DSample(WaterTex1, WaterTex1Sampler, -Q.xy).rgb * W.z;\n"
		"float3 C = max(lerp(ColorFromSpace.rgb, B * Color.rgb, Near), 0);\n"
		"C = lerp(C, fogColorRamp.SampleLevel(fogColorRampSampler, float2(clamp(-dot(Up, Sun.xyz), 0.5 / 512, 1 - 0.5 / 512), 0.5), 0).rgb, Haze);\n"
		// solid towards the horizon and with the distance
		"float Rim = pow(saturate(1 - dot(V, Up)) * falloffPower, falloffExp);\n"
		"Alpha = saturate(lerp(1, lerp(oceanOpacity, 1, Rim), Near));\n"
		// Blinn-Phong; PQSMod_OceanFX takes the highlight away as the camera turns down to the planet
		"float Down = acos(clamp(dot(ResolvedView.ViewForward, normalize(Eye)), -1, 1)) / 3.14159265;\n"
		"float3 S = pow(saturate(dot(Up, normalize(V + Sun.xyz))), Shininess * 128) * Gloss * (1 - saturate((Down - 0.5) * 2)) * saturate(dot(Up, Sun.xyz) * 8 + 0.5);\n"
		// the game's light: its sum, in gamma space: ambient and sunlight on the colour, the highlight added
		"if (Ambient.w > 0.5) return KSP_LIN(max(C * (Ambient.rgb + Light.rgb * saturate(dot(Up, Sun.xyz))) + S * Light.rgb, 0));\n"
		"float3 Lit = pow(C, 2.2);\n"
		"return Lit * (saturate(dot(Up, Sun.xyz)) * Sun.w + Amb.rgb) + (pow(C + S, 2.2) - Lit) * Sun.w;"), CMOT_Float3);
	G.Out(TEXT("Alpha"), CMOT_Float1);
	G.In(TEXT("Origin"), G.QuadOrigin());
	G.In(TEXT("Local"), G.Add<UMaterialExpressionLocalPosition>());
	G.In(TEXT("Depth"), G.Add<UMaterialExpressionPixelDepth>());
	G.In(TEXT("Seconds"), G.Add<UMaterialExpressionTime>());
	G.In(TEXT("Up"), G.Add<UMaterialExpressionVertexNormalWS>());
	G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
	UMaterialExpressionWorldPosition* Ray = G.Add<UMaterialExpressionWorldPosition>();
	Ray->WorldPositionShaderOffset = WPT_CameraRelativeNoOffsets;
	// Up * |Place| - Ray / 100 is minus the way from the camera to the centre: the camera in a frame at the centre
	G.In(TEXT("Ray"), Ray);
	G.In(TEXT("Sun"), G.Shared(TEXT("Sun")));
	G.In(TEXT("Amb"), G.Shared(TEXT("Ambient")));
	G.In(TEXT("Ambient"), G.Shared(TEXT("AmbientGamma")));
	G.In(TEXT("Light"), G.Shared(TEXT("SunGamma")));
	G.In(TEXT("Thin"), G.Shared(TEXT("Air")));
	G.Texture(TEXT("_fogColorRamp"), FlatNormal);
	G.Texture(TEXT("_WaterTex"), FlatNormal);
	G.Texture(TEXT("_WaterTex1"), FlatNormal);
	G.Vector(TEXT("_Color"), FLinearColor(0.45f, 0.53f, 0.53f, 1));
	G.Vector(TEXT("_ColorFromSpace"), FLinearColor(0.14f, 0.23f, 0.28f, 1));
	G.Scalar(TEXT("_Shininess"), 0.7f);
	G.Scalar(TEXT("_Gloss"), 0.2f);
	G.Scalar(TEXT("_tiling"), 1000.0f);
	G.Scalar(TEXT("_displacement"), 0.05f);
	G.Scalar(TEXT("_texDisplacement"), -0.31f);
	G.Scalar(TEXT("_dispFreq"), 0.15f);
	G.Scalar(TEXT("_oceanOpacity"), 0.5f);
	G.Scalar(TEXT("_falloffPower"), 1.1f);
	G.Scalar(TEXT("_falloffExp"), 2.0f);
	G.Scalar(TEXT("_fadeStart"), 20000.0f);
	G.Scalar(TEXT("_fadeEnd"), 60000.0f);
	G.Scalar(TEXT("_globalDensity"), -8.0e-6f);

	UMaterialEditorOnlyData* Out = G.Material->GetEditorOnlyData();
	Out->EmissiveColor.Connect(0, G.Main);
	Out->Opacity.Connect(1, G.Main);
	return G.Save();
}

// ---- the pieces both ground shaders of the game share -----------------------------------------------------------------------------
// The ground is laid from three sides (W) over the planet's own coordinates and shown at the two powers of _factor around the distance
// (Last and Last * Step, mixed by Between), every step turned by _factorRotation.
#define KSP_GROUND_ZOOM \
	"#define KSP_LAID(Tex, Uv) Tex.SampleGrad(Tex##Sampler, Uv, Dx, Dy)\n" \
	"#define KSP_BENT(Tex, Uv) Tex.SampleGrad(Tex##Sampler, Uv, Bx, By).ag\n" \
	"#define KSP_TURN(X) float2((X).x * Co + (X).y * Si, (X).y * Co - (X).x * Si)\n" \
	"float3 P0 = Origin.yzx, P1 = Local.yzx / 100.0, Gx = ddx(P1), Gy = ddy(P1);\n" \
	"float3 N = normalize(Normal).yzx;\n" \
	"float3 W = max(pow(abs(N), 10), 1e-5); W /= W.x + W.y + W.z;\n" \
	"float Dist = Depth / 100.0, Last = 1, Next = 1, Count = 0;\n" \
	"[loop] while (Next < Dist && Count < 15) { Last = Next; Next *= factor; Count += 1; }\n" \
	"float Step = Dist < 1 ? 1 : factor;\n" \
	"float Between = Dist < 1 ? Dist : smoothstep(factorBlendWidth * factor, (1 - factorBlendWidth) * factor, Dist / Last);\n"
// The three sides' normal maps reoriented onto the ground's own normal, side by side.
#define KSP_GROUND_BEND \
	"float3 Sum = 0;\n" \
	"[unroll] for (int J = 0; J < 3; ++J)\n" \
	"{\n" \
	"	float3 T = J == 0 ? float3(N.zy, abs(N.x) + 1) : J == 1 ? float3(N.xz, abs(N.y) + 1) : float3(N.xy, abs(N.z) + 1);\n" \
	"	float3 U = Bent[J] * float3(-1, -1, 1), R = T * dot(T, U) / T.z - U;\n" \
	"	R.z *= N[J] < 0 ? -1 : 1;\n" \
	"	Sum += (J == 0 ? R.zyx : J == 1 ? R.xzy : R.xyz) * W[J];\n" \
	"}\n" \
	"Turned = normalize(Sum + N * 1e-4).zxy;\n"
// The colour of the vertices, more saturated: what the layers are multiplied with.
#define KSP_GROUND_TINT \
	"float Grey = dot(Colour, float3(0.299, 0.587, 0.114));\n" \
	"float3 Tint = (lerp(Grey.xxx, Colour, saturation) - tintColor.rgb * tintColor.a) * contrast + tintColor.rgb * tintColor.a;\n"

namespace
{
	/** What both ground materials read, under the names of the game's properties; the textures come after. Returns the main node. */
	UMaterialExpressionCustom* GroundInputs(FSurfaceGraph& G, UTexture2D* NoHaze)
	{
		UMaterialExpressionCustom* Ground = G.Main;
		UMaterialExpressionCustom* Radial = G.Code(TEXT("return normalize(Origin.xyz + Local / 100.0);"), CMOT_Float3);
		G.In(TEXT("Origin"), G.QuadOrigin());
		G.In(TEXT("Local"), G.Add<UMaterialExpressionLocalPosition>());
		G.Main = Ground;
		G.In(TEXT("Radial"), G.Transform(Radial, 0, false));
		G.In(TEXT("Sun"), G.Shared(TEXT("Sun")));
		G.In(TEXT("Thin"), G.Shared(TEXT("Air")));
		G.Texture(TEXT("_fogColorRamp"), NoHaze);
		G.Scalar(TEXT("_globalDensity"), -8.0e-6f);
		G.In(TEXT("Origin"), G.QuadOrigin());
		G.In(TEXT("Local"), G.Add<UMaterialExpressionLocalPosition>());
		G.In(TEXT("Normal"), G.Transform(G.Add<UMaterialExpressionVertexNormalWS>(), 0, true));
		G.In(TEXT("Depth"), G.Add<UMaterialExpressionPixelDepth>());
		G.In(TEXT("Colour"), G.Add<UMaterialExpressionVertexColor>());
		UMaterialExpressionTextureCoordinate* Data = G.Add<UMaterialExpressionTextureCoordinate>();
		Data->CoordinateIndex = 1;
		G.In(TEXT("Data"), Data);
		G.Scalar(TEXT("_factor"), 6.0f);
		G.Scalar(TEXT("_factorBlendWidth"), 0.1f);
		G.Scalar(TEXT("_factorRotation"), 30.0f);
		G.Scalar(TEXT("_lowStart"), 0.0f);
		G.Scalar(TEXT("_lowEnd"), 0.01f);
		G.Scalar(TEXT("_highStart"), 0.5f);
		G.Scalar(TEXT("_highEnd"), 1.0f);
		G.Scalar(TEXT("_steepPower"), 2.5f);
		G.Scalar(TEXT("_saturation"), 1.5f);
		G.Scalar(TEXT("_contrast"), 1.0f);
		G.Scalar(TEXT("_albedoBrightness"), 2.0f);
		G.Vector(TEXT("_tintColor"), FLinearColor(0.04f, 0.04f, 0.04f, 0.48f));
		G.Vector(TEXT("_specularColor"), FLinearColor(0.2f, 0.2f, 0.2f, 0.2f));
		return Ground;
	}

	/** The light on the ground: Unity's Standard shading with the raw _specularColor. */
	bool FinishGround(FSurfaceGraph& G, UMaterialExpressionCustom* Ground)
	{
		UMaterialExpression* World = G.Transform(Ground, 1, false);
		UMaterialExpressionCustom* Rough = G.Code(TEXT("return 1 - Smooth;"), CMOT_Float1);
		G.In(TEXT("Smooth"), Ground, 2);
		// this engine's highlight only without the game's light; its Specular 1 is a reflectance of 0.08
		UMaterialExpressionCustom* Shine = G.Code(TEXT("return Game.w < 0.5 ? saturate(pow(Grey.g, 2.2) / 0.08) : 0;"), CMOT_Float1);
		G.In(TEXT("Game"), G.Shared(TEXT("AmbientGamma")));
		UMaterialExpressionVectorParameter* Grey = G.Add<UMaterialExpressionVectorParameter>();
		Grey->ParameterName = TEXT("_specularColor");
		Grey->DefaultValue = FLinearColor(0.2f, 0.2f, 0.2f, 0.2f);
		G.In(TEXT("Grey"), Grey);
		UMaterialExpressionCustom* Lit = G.Code(TEXT(
			KSP_LIGHT_MACROS
			"float3 C = Colour;\n"
			"float3 KspN = normalize(Nrm), F0 = Grey.rgb;\n"
			"float Rough = 1 - Smooth;\n"
			"Turned = KspN;\n"
			"if (AmbG.w < 0.5) { C = pow(C, 2.2); Glow = C * Amb.rgb; return C; }\n"
			KSP_LIGHT_STANDARD
			KSP_LIGHT_SUM
			"Turned = KspNormal;\n"
			"return KspBase;"), CMOT_Float3);
		G.Out(TEXT("Glow"), CMOT_Float3);
		G.Out(TEXT("Turned"), CMOT_Float3);
		G.In(TEXT("Colour"), Ground);
		G.In(TEXT("Nrm"), World);
		G.In(TEXT("Smooth"), Ground, 2);
		G.In(TEXT("Grey"), Grey);
		G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
		G.Light();

		UMaterialEditorOnlyData* Out = G.Material->GetEditorOnlyData();
		Out->BaseColor.Connect(0, Lit);
		Out->Normal.Connect(2, Lit);
		Out->Roughness.Connect(0, Rough);
		Out->Specular.Connect(0, Shine);
		Out->EmissiveColor.Connect(1, Lit);
		return G.Save();
	}
}

bool KspSurfaceMaterials::CreateGround(UMaterialParameterCollection* Collection, UTexture2D* FlatNormal)
{
	FSurfaceGraph G(TEXT("M_KspGround"), Collection);
	G.Material->SetShadingModel(MSM_DefaultLit);
	G.Material->bTangentSpaceNormal = false;

	// Three layers by height factor (vertex data 1 x) and the cliffs by slope (y), each laid from three sides over the planet's own
	// coordinates (one metre a tile) and shown at the two powers of _factor around the distance, every step turned by _factorRotation.
	G.Code(TEXT(
		KSP_GROUND_ZOOM
		"float AboveLow = smoothstep(lowStart, lowEnd, Data.x), High = smoothstep(highStart, highEnd, Data.x);\n"
		"float Low = 1 - AboveLow, Mid = AboveLow - High, Slope = saturate(Data.y * steepPower);\n"
		"float4 Flat = 0; float3 Cliff = 0; float3 Bent[3] = { float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0) };\n"
		"[unroll] for (int K = 0; K < 2; ++K)\n"
		"{\n"
		"	float Part = K == 0 ? 1 - Between : Between;\n"
		"	[branch] if (Part > 0.002)\n"
		"	{\n"
		"		float Si, Co; sincos(radians(factorRotation) * (Count - 1 + K), Si, Co);\n"
		"		float Scale = K == 0 ? Last : Last * Step;\n"
		"		[unroll] for (int I = 0; I < 3; ++I)\n"
		"		{\n"
		"			float Side = W[I] * Part;\n"
		"			[branch] if (W[I] > 0.005)\n"
		"			{\n"
		"				float2 O2 = I == 0 ? P0.zy : I == 1 ? P0.zx : P0.xy, L2 = I == 0 ? P1.zy : I == 1 ? P1.zx : P1.xy;\n"
		"				float2 X2 = I == 0 ? Gx.zy : I == 1 ? Gx.zx : Gx.xy, Y2 = I == 0 ? Gy.zy : I == 1 ? Gy.zx : Gy.xy;\n"
		// the whole tiles up to the quad's origin are taken off first: the rest is small and exact
		"				float2 Uv = frac(KSP_TURN(O2) / Scale) + KSP_TURN(L2) / Scale, Dx = KSP_TURN(X2) / Scale, Dy = KSP_TURN(Y2) / Scale;\n"
		// the game lays the normal maps of the top side the other way round (x, z) than its colours (z, x)
		"				float2 O3 = I == 1 ? O2.yx : O2, L3 = I == 1 ? L2.yx : L2, X3 = I == 1 ? X2.yx : X2, Y3 = I == 1 ? Y2.yx : Y2;\n"
		"				float2 Bv = frac(KSP_TURN(O3) / Scale) + KSP_TURN(L3) / Scale, Bx = KSP_TURN(X3) / Scale, By = KSP_TURN(Y3) / Scale;\n"
		"				float4 F = 0; float3 M = 0;\n"
		"				[branch] if (Low > 0.004) { F += KSP_LAID(lowTex, Uv) * Low; float2 E = KSP_BENT(lowBumpMap, Bv) * 2 - 1; M += float3(E, sqrt(1 - min(dot(E, E), 1))) * Low; }\n"
		"				[branch] if (Mid > 0.004) { F += KSP_LAID(midTex, Uv) * Mid; float2 E = KSP_BENT(midBumpMap, Bv) * 2 - 1; M += float3(E, sqrt(1 - min(dot(E, E), 1))) * Mid; }\n"
		"				[branch] if (High > 0.004) { F += KSP_LAID(highTex, Uv) * High; float2 E = KSP_BENT(highBumpMap, Bv) * 2 - 1; M += float3(E, sqrt(1 - min(dot(E, E), 1))) * High; }\n"
		"				[branch] if (Slope > 0.004)\n"
		"				{\n"
		"					Cliff += KSP_LAID(steepTex, Uv).rgb * Side;\n"
		"					float2 E = KSP_BENT(steepBumpMap, Bv) * 2 - 1; M = lerp(M, float3(E, sqrt(1 - min(dot(E, E), 1))), Slope);\n"
		"				}\n"
		"				Flat += F * Side;\n"
		"				Bent[I] += float3(M.x * Co - M.y * Si, M.x * Si + M.y * Co, M.z) * Part;\n"
		"			}\n"
		"		}\n"
		"	}\n"
		"}\n"
		// reoriented onto the ground's own normal, side by side
		KSP_GROUND_BEND
		"Smooth = saturate(Flat.a);\n"
		// the colour of the vertices, more saturated, tints the three layers but not the cliffs
		KSP_GROUND_TINT
		"float3 Mixed = lerp(Flat.rgb * Tint, Cliff, Slope);\n"
		"float3 Far = fogColorRamp.SampleLevel(fogColorRampSampler, float2(clamp(-dot(normalize(Radial), Sun.xyz), 0.5 / 512, 1 - 0.5 / 512), 0.5), 0).rgb;\n"
		"Mixed = lerp(Mixed, Far, 1 - exp(Dist * globalDensity * Thin.x)) * albedoBrightness;\n"
		"Mixed *= 1 - max(specularColor.r, max(specularColor.g, specularColor.b));\n"
		"return saturate(Mixed);"), CMOT_Float3);
	G.Out(TEXT("Turned"), CMOT_Float3);
	G.Out(TEXT("Smooth"), CMOT_Float1);
	UMaterialExpressionCustom* Ground = GroundInputs(G, FlatNormal);
	for (const TCHAR* Name : { TEXT("_lowTex"), TEXT("_midTex"), TEXT("_highTex"), TEXT("_steepTex"), TEXT("_lowBumpMap"), TEXT("_midBumpMap"), TEXT("_highBumpMap"), TEXT("_steepBumpMap") })
	{
		G.Texture(Name, FlatNormal);
	}
	return FinishGround(G, Ground);
}

bool KspSurfaceMaterials::CreateGroundZoom(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal)
{
	FSurfaceGraph G(TEXT("M_KspGroundZoom"), Collection);
	G.Material->SetShadingModel(MSM_DefaultLit);
	G.Material->bTangentSpaceNormal = false;

	// Against Kerbin's: every layer has a size of its own (_...Tiling, a hundred thousandth of a tile a metre) and the layers share one
	// normal map; a layer that the material's keywords switch off adds nothing (LowOn, HighOn); the cliffs lie at two fixed sizes over the
	// direction from the planet's centre, the near one going over into the far one between _steepTexStart and _steepTexEnd; the haze is
	// read in another row of its ramp.
	G.Code(TEXT(
		KSP_GROUND_ZOOM
		// the borders may be the same height (0 / 0 is 0 there)
		"#define KSP_STEP(A, B) ((A) == (B) ? (Data.x > (A) ? 1.0 : 0.0) : smoothstep(A, B, Data.x))\n"
		"float AboveLow = KSP_STEP(lowStart, lowEnd), High = KSP_STEP(highStart, highEnd);\n"
		"float Low = (1 - AboveLow) * LowOn, Mid = AboveLow - High, Slope = saturate(Data.y * steepPower);\n"
		"High *= HighOn;\n"
		"float4 Flat = 0; float3 Bent[3] = { float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0) };\n"
		"[unroll] for (int K = 0; K < 2; ++K)\n"
		"{\n"
		"	float Part = K == 0 ? 1 - Between : Between;\n"
		"	[branch] if (Part > 0.002)\n"
		"	{\n"
		"		float Si, Co; sincos(radians(factorRotation) * (Count - 1 + K), Si, Co);\n"
		"		float Scale = (K == 0 ? Last : Last * Step) * 100000.0;\n"
		"		[unroll] for (int I = 0; I < 3; ++I)\n"
		"		{\n"
		"			float Side = W[I] * Part;\n"
		"			[branch] if (W[I] > 0.005)\n"
		"			{\n"
		"				float2 O2 = I == 0 ? P0.zy : I == 1 ? P0.zx : P0.xy, L2 = I == 0 ? P1.zy : I == 1 ? P1.zx : P1.xy;\n"
		"				float2 X2 = I == 0 ? Gx.zy : I == 1 ? Gx.zx : Gx.xy, Y2 = I == 0 ? Gy.zy : I == 1 ? Gy.zx : Gy.xy;\n"
		"				float2 O3 = KSP_TURN(O2) / Scale, L3 = KSP_TURN(L2) / Scale, X3 = KSP_TURN(X2) / Scale, Y3 = KSP_TURN(Y2) / Scale;\n"
		// the whole tiles up to the quad's origin are taken off first: the rest is small and exact
		"#define KSP_LAYER(Tex, Tiles) Tex.SampleGrad(Tex##Sampler, frac(O3 * Tiles) + L3 * Tiles, X3 * Tiles, Y3 * Tiles)\n"
		"				float4 F = 0;\n"
		"				[branch] if (Low > 0.004) F += KSP_LAYER(lowTex, lowTiling) * Low;\n"
		"				[branch] if (Mid > 0.004) F += KSP_LAYER(midTex, midTiling) * Mid;\n"
		"				[branch] if (High > 0.004) F += KSP_LAYER(highTex, highTiling) * High;\n"
		"				Flat += F * Side;\n"
		// the normal map of the top side lies the other way round (x, z) than its colours (z, x)
		"				O2 = I == 1 ? O2.yx : O2; L2 = I == 1 ? L2.yx : L2; X2 = I == 1 ? X2.yx : X2; Y2 = I == 1 ? Y2.yx : Y2;\n"
		"				float2 Bv = frac(KSP_TURN(O2) / Scale * midBumpTiling) + KSP_TURN(L2) / Scale * midBumpTiling;\n"
		"				float2 Bx = KSP_TURN(X2) / Scale * midBumpTiling, By = KSP_TURN(Y2) / Scale * midBumpTiling;\n"
		"				float2 E = KSP_BENT(midBumpMap, Bv) * 2 - 1;\n"
		"				Bent[I] += float3(E.x * Co - E.y * Si, E.x * Si + E.y * Co, sqrt(1 - min(dot(E, E), 1))) * Part;\n"
		"			}\n"
		"		}\n"
		"	}\n"
		"}\n"
		KSP_GROUND_TINT
		"float3 Mixed = Flat.rgb * Tint;\n"
		// the direction from the centre in two parts, of the quad's origin (its whole tiles taken off) and the small rest
		"float Ro = length(P0), Grow = dot(P1, 2 * P0 + P1) / (length(P0 + P1) + Ro);\n"
		"float3 Od = P0 / Ro, Rest = (P1 - Od * Grow) / (Ro + Grow), Rx = ddx(Rest), Ry = ddy(Rest), Dw = abs(Od + Rest);\n"
		"float Away = smoothstep(steepTexStart, steepTexEnd, Dist);\n"
		"[unroll] for (int R = 0; R < 2; ++R)\n"
		"{\n"
		"	float Part = Slope * (R == 0 ? 1 - Away : Away), Tiles = R == 0 ? steepNearTiling : steepTiling;\n"
		"	[branch] if (Part > 0.002)\n"
		"	{\n"
		"		float3 At = frac(Od * Tiles) + Rest * Tiles, Ax = Rx * Tiles, Ay = Ry * Tiles, Rock = 0;\n"
		"		[unroll] for (int I = 0; I < 3; ++I)\n"
		"		{\n"
		"			float2 Uv = I == 0 ? At.zy : I == 1 ? At.zx : At.xy, Dx = I == 0 ? Ax.zy : I == 1 ? Ax.zx : Ax.xy, Dy = I == 0 ? Ay.zy : I == 1 ? Ay.zx : Ay.xy;\n"
		"			float2 Bx = Dx, By = Dy;\n"
		"			Rock += KSP_LAID(steepTex, Uv).rgb * Dw[I];\n"
		"			float2 E = KSP_BENT(steepBumpMap, Uv) * 2 - 1;\n"
		"			Bent[I] = lerp(Bent[I], float3(E, sqrt(1 - min(dot(E, E), 1))) * Dw[I], Part);\n"
		"		}\n"
		"		Mixed = lerp(Mixed, Rock, Part);\n"
		"	}\n"
		"}\n"
		KSP_GROUND_BEND
		"Smooth = saturate(Flat.a);\n"
		"float3 Far = fogColorRamp.SampleLevel(fogColorRampSampler, float2(clamp(-dot(normalize(Radial), Sun.xyz), 0.5 / 512, 1 - 0.5 / 512), 0.75), 0).rgb;\n"
		"Mixed = lerp(Mixed, Far, 1 - exp(Dist * globalDensity * Thin.x)) * albedoBrightness;\n"
		"Mixed *= 1 - max(specularColor.r, max(specularColor.g, specularColor.b));\n"
		"return saturate(Mixed);"), CMOT_Float3);
	G.Out(TEXT("Turned"), CMOT_Float3);
	G.Out(TEXT("Smooth"), CMOT_Float1);
	UMaterialExpressionCustom* Ground = GroundInputs(G, White);
	for (const TCHAR* Name : { TEXT("_lowTex"), TEXT("_midTex"), TEXT("_highTex"), TEXT("_steepTex") })
	{
		G.Texture(Name, White);   // as the shader's own defaults
	}
	for (const TCHAR* Name : { TEXT("_midBumpMap"), TEXT("_steepBumpMap") })
	{
		G.Texture(Name, FlatNormal);
	}
	for (const TCHAR* Name : { TEXT("_lowTiling"), TEXT("_midTiling"), TEXT("_highTiling"), TEXT("_midBumpTiling") })
	{
		G.Scalar(Name, 100000.0f);
	}
	G.Scalar(TEXT("_steepNearTiling"), 500.0f);
	G.Scalar(TEXT("_steepTiling"), 50.0f);
	G.Scalar(TEXT("_steepTexStart"), 10000.0f);
	G.Scalar(TEXT("_steepTexEnd"), 100000.0f);
	G.Scalar(TEXT("LowOn"), 1.0f);
	G.Scalar(TEXT("HighOn"), 1.0f);
	return FinishGround(G, Ground);
}

bool KspSurfaceMaterials::CreateScatter(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal, bool bCutout)
{
	FSurfaceGraph G(bCutout ? TEXT("M_KspScatterCutout") : TEXT("M_KspScatter"), Collection);
	G.Material->SetShadingModel(MSM_DefaultLit);
	G.Material->BlendMode = bCutout ? BLEND_Masked : BLEND_Opaque;
	G.Material->OpacityMaskClipValue = 0.5f;
	G.Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);

	// The colour as the game's shaders of these objects have it, then the haze of the ground they stand on, so that they go into the
	// distance with it. "Diffuse Wrapped" lights by (N.L / 2 + 1 / 2) * _Diff: the part with N.L goes to the engine, which knows the
	// shadows, the rest is given out here; under the game's light KSP_LIGHT_SUM does it. The highlight there is the Standard shader's, or
	// Blinn-Phong with the texture's alpha as its strength (Power not 0).
	G.Code(TEXT(
		KSP_LIGHT_MACROS
		"float4 Tex = Texture2DSample(MainTex, MainTexSampler, Uv * MainTexST.xy + MainTexST.zw);\n"
		"float3 C = lerp(Tex.rgb * Color.rgb, lerp(Tex.rgb, Color.rgb, Color.a), Over);\n"
		"C *= lerp(1, Texture2DSample(Detail, DetailSampler, Uv * DetailST.xy + DetailST.zw).rgb * 2, Detailed) * Dim;\n"
		"float Haze = 1 - exp(Depth / 100.0 * HazeDensity * Thin.x);\n"
		"float3 Far = FogRamp.SampleLevel(FogRampSampler, float2(clamp(-dot(normalize(Radial), Sun.xyz), 0.5 / 512, 1 - 0.5 / 512), HazeRow), 0).rgb * HazeLight;\n"
		"float3 Own = pow(saturate(C), 2.2), Whole = pow(saturate(lerp(C, Far, Haze)), 2.2);\n"
		"Specular = AmbG.w < 0.5 ? Shine * lerp(1, Tex.a, ShineByAlpha) * (1 - Haze) : 0;\n"
		"Roughness = saturate(RoughMax - Tex.a * Gloss);\n"
		"float3 KspN = normalize(Mapped), F0 = SpecColor.rgb;\n"
		"float Rough = Roughness;\n"
		"Turned = KspN;\n"
		"if (AmbG.w < 0.5)\n"
		"{\n"
		"	Glow = Whole * Amb.rgb + Own * (1 - Haze) * Wrapped * Diff * 0.5 * (1 + min(dot(N, Sun.xyz), 0)) * Sun.w;\n"
		"	return lerp(Whole, lerp(Own * Diff * 0.5, Whole, Haze), Wrapped);\n"
		"}\n"
		"C = saturate(lerp(C, Far, Haze));\n"
		KSP_LIGHT_STANDARD
		"if (!any(F0) || Power > 0) KspDiffuse = KspCosL;\n"
		"if (Power > 0) KspShine = KspCosL > 0.001 ? F0 * Tex.a * pow(KspCosH, Power) : 0;\n"
		"if (Wrapped > 0.5) KspDiffuse = saturate((dot(KspN, Sun.xyz) * 0.5 + 0.5) * Diff);\n"
		"KspShine *= 1 - Haze;\n"
		KSP_LIGHT_SUM
		"Turned = KspNormal;\n"
		"return KspBase;"), CMOT_Float3);
	G.Out(TEXT("Glow"), CMOT_Float3);
	G.Out(TEXT("Specular"), CMOT_Float1);
	G.Out(TEXT("Roughness"), CMOT_Float1);
	G.Out(TEXT("Turned"), CMOT_Float3);
	UMaterialExpressionCustom* Main = G.Main;
	UMaterialExpressionCustom* Radial = G.Code(TEXT("return normalize(Origin.xyz);"), CMOT_Float3);
	G.In(TEXT("Origin"), G.QuadOrigin());   // UKspScatterView's custom primitive data: the component's place on the planet
	G.Main = Main;
	UMaterialExpression* Uv = G.Add<UMaterialExpressionTextureCoordinate>();
	G.In(TEXT("Uv"), Uv);
	G.In(TEXT("Radial"), G.Transform(Radial, 0, false));
	G.In(TEXT("Depth"), G.Add<UMaterialExpressionPixelDepth>());
	G.In(TEXT("N"), G.Add<UMaterialExpressionVertexNormalWS>());
	G.Light();
	G.In(TEXT("Thin"), G.Shared(TEXT("Air")));
	G.Texture(TEXT("MainTex"), White);
	G.Texture(TEXT("Detail"), White);
	G.Texture(TEXT("FogRamp"), White);
	G.Vector(TEXT("MainTexST"), FLinearColor(1, 1, 0, 0));
	G.Vector(TEXT("DetailST"), FLinearColor(1, 1, 0, 0));
	G.Vector(TEXT("Color"), FLinearColor(1, 1, 1, 1));
	G.Vector(TEXT("SpecColor"), FLinearColor(0, 0, 0, 0));
	G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
	const TPair<const TCHAR*, float> Numbers[] = { { TEXT("Over"), 0.0f }, { TEXT("Detailed"), 0.0f }, { TEXT("Dim"), 1.0f }, { TEXT("Wrapped"), 0.0f },
		{ TEXT("Diff"), 1.0f }, { TEXT("Shine"), 0.0f }, { TEXT("ShineByAlpha"), 0.0f }, { TEXT("RoughMax"), 1.0f }, { TEXT("Gloss"), 0.0f },
		{ TEXT("Power"), 0.0f }, { TEXT("HazeDensity"), 0.0f }, { TEXT("HazeLight"), 1.0f }, { TEXT("HazeRow"), 0.5f } };
	for (const TPair<const TCHAR*, float>& Value : Numbers)
	{
		G.Scalar(Value.Key, Value.Value);
	}

	// Unity's layout of a normal map: x in alpha, y in green
	UMaterialExpressionCustom* Bent = G.Code(TEXT("float2 E = Texture2DSample(BumpMap, BumpMapSampler, Uv * BumpMapST.xy + BumpMapST.zw).ag * 2 - 1;\n"
		"return float3(E, sqrt(1 - min(dot(E, E), 1)));"), CMOT_Float3);
	G.In(TEXT("Uv"), Uv);
	G.Texture(TEXT("BumpMap"), FlatNormal);
	G.Vector(TEXT("BumpMapST"), FLinearColor(1, 1, 0, 0));

	G.Material->bTangentSpaceNormal = false;
	UMaterialExpressionTransform* Mapped = G.Add<UMaterialExpressionTransform>();
	Mapped->Input.Connect(0, Bent);
	Mapped->TransformSourceType = TRANSFORMSOURCE_Tangent;
	Mapped->TransformType = TRANSFORM_World;
	G.Main = Main;
	G.In(TEXT("Mapped"), Mapped);

	UMaterialEditorOnlyData* Out = G.Material->GetEditorOnlyData();
	Out->BaseColor.Connect(0, Main);
	Out->EmissiveColor.Connect(1, Main);
	Out->Specular.Connect(2, Main);
	Out->Roughness.Connect(3, Main);
	Out->Normal.Connect(4, Main);
	if (bCutout)
	{
		// drawn where the texture's alpha (times the colour's, where the shader multiplies them) is not below the limit
		UMaterialExpressionCustom* Mask = G.Code(TEXT("return Texture2DSample(MainTex, MainTexSampler, Uv * MainTexST.xy + MainTexST.zw).a * lerp(Color.a, 1, Over) - Cut + 0.5;"), CMOT_Float1);
		G.In(TEXT("Uv"), Uv);
		G.Texture(TEXT("MainTex"), White);
		G.Vector(TEXT("MainTexST"), FLinearColor(1, 1, 0, 0));
		G.Vector(TEXT("Color"), FLinearColor(1, 1, 1, 1));
		G.Scalar(TEXT("Over"), 0.0f);
		G.Scalar(TEXT("Cut"), 0.5f);
		Out->OpacityMask.Connect(0, Mask);
	}
	return G.Save();
}
