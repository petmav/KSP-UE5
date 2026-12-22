// The sky's master materials (WP-UE-12). The game's shaders (Terrain/Scaled Planet, Emissive Multi Ramp Sunspots, the particle
// additive shader, AtmosphereFromGround) ship compiled, without source: these are stand-ins written from their property names and
// values. ue5/STATUS.md "Sky" lists what is approximate.
#include "KspCreateSkyMaterials.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSkyAtmosphereViewLuminance.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	/** An unlit material whose maths is one custom HLSL node. */
	struct FSkyGraph
	{
		UMaterial* Material = nullptr;
		UMaterialExpressionCustom* Custom = nullptr;

		explicit FSkyGraph(const TCHAR* Name)
		{
			UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
			Package->FullyLoad();
			Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
			Material->SetShadingModel(MSM_Unlit);
		}

		template <class T>
		T* Add()
		{
			T* Expression = NewObject<T>(Material);
			Material->GetExpressionCollection().AddExpression(Expression);
			return Expression;
		}

		UMaterialExpression* Scalar(const TCHAR* Name, float Default)
		{
			UMaterialExpressionScalarParameter* P = Add<UMaterialExpressionScalarParameter>();
			P->ParameterName = Name;
			P->DefaultValue = Default;
			return P;
		}

		UMaterialExpression* Vector(const TCHAR* Name, const FLinearColor& Default)
		{
			UMaterialExpressionVectorParameter* P = Add<UMaterialExpressionVectorParameter>();
			P->ParameterName = Name;
			P->DefaultValue = Default;
			return P;
		}

		UMaterialExpressionTextureSampleParameter2D* Texture(const TCHAR* Name, UTexture2D* Default, EMaterialSamplerType Sampler)
		{
			UMaterialExpressionTextureSampleParameter2D* T = Add<UMaterialExpressionTextureSampleParameter2D>();
			T->ParameterName = Name;
			T->Texture = Default;
			T->SamplerType = Sampler;
			return T;
		}

		/** Starts the custom node; inputs follow with In(). */
		void Code(const TCHAR* Hlsl)
		{
			Custom = Add<UMaterialExpressionCustom>();
			Custom->OutputType = CMOT_Float4;
			Custom->Code = Hlsl;
			Custom->Inputs.Reset();
		}

		void In(const TCHAR* Name, UMaterialExpression* Expression, int32 Pin = 0)
		{
			FCustomInput& Input = Custom->Inputs.AddDefaulted_GetRef();
			Input.InputName = Name;
			Input.Input.Connect(Pin, Expression);
		}

		/** The custom node's rgb is the emissive colour; its alpha the opacity of a translucent material. */
		bool Save(EBlendMode Blend)
		{
			Material->BlendMode = Blend;
			// with the rest of the scene, not in the separate translucency buffer: a scene capture of the scene colour has it too
			Material->TranslucencyPass = MTP_BeforeDOF;
			UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
			Out->EmissiveColor.Expression = Custom;
			Out->EmissiveColor.SetMask(1, 1, 1, 1, 0);
			Out->EmissiveColor.OutputIndex = 0;
			if (Blend == BLEND_Translucent)
			{
				Out->Opacity.Expression = Custom;
				Out->Opacity.SetMask(1, 0, 0, 0, 1);
			}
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

	/**
	 * A scaled planet: the game's colour map lit by the sun as a Lambert surface (the same radiance as the terrain below it gets from
	 * the directional light: albedo x lux / pi), with its normal map (Unity's layout, x in alpha and y in green), the scene's ambient,
	 * and for the RimAerial shaders a rim from the game's colour ramp.
	 */
	bool MakePlanet(const TCHAR* Name, EBlendMode Blend, UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal)
	{
		FSkyGraph G(Name);
		UMaterialExpressionTextureSampleParameter2D* Main = G.Texture(TEXT("_MainTex"), White, SAMPLERTYPE_Color);
		UMaterialExpressionTextureSampleParameter2D* Bump = G.Texture(TEXT("_BumpMap"), FlatNormal, SAMPLERTYPE_LinearColor);
		UMaterialExpressionTextureSampleParameter2D* Ramp = G.Texture(TEXT("_rimColorRamp"), White, SAMPLERTYPE_Color);
		// the normal in tangent space, then in world space
		G.Code(TEXT("float2 XY = float2(A, G) * 2 - 1; return float4(XY, sqrt(saturate(1 - dot(XY, XY))), 0);"));
		G.In(TEXT("A"), Bump, 4);
		G.In(TEXT("G"), Bump, 2);
		UMaterialExpressionCustom* Unpack = G.Custom;
		Unpack->OutputType = CMOT_Float3;
		UMaterialExpressionTransform* World = G.Add<UMaterialExpressionTransform>();
		World->Input.Connect(0, Unpack);
		World->TransformSourceType = TRANSFORMSOURCE_Tangent;
		World->TransformType = TRANSFORM_World;

		UMaterialExpressionCollectionParameter* Ambient = G.Add<UMaterialExpressionCollectionParameter>();
		Ambient->Collection = Collection;
		Ambient->ParameterName = TEXT("Ambient");
		Ambient->ParameterId = Collection->GetParameterId(TEXT("Ambient"));

		// the ramp is read along the sun's height at the surface point
		G.Code(TEXT("return float4(saturate(dot(Vn, SunDir.xyz) * 0.5 + 0.5), 0.5, 0, 0);"));
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("SunDir"), G.Vector(TEXT("SunDirection"), FLinearColor(1, 0, 0, 0)));
		UMaterialExpressionCustom* RampUv = G.Custom;
		RampUv->OutputType = CMOT_Float2;
		Ramp->Coordinates.Connect(0, RampUv);

		G.Code(TEXT("float3 L = normalize(SunDir.xyz);\n"
			"float Day = saturate(dot(Vn, L) * 4 + 0.25);\n"
			"float3 Albedo = Tex * Tint.rgb;\n"
			"float3 Colour = Albedo * (saturate(dot(Normal, L)) * saturate(dot(Vn, L) * 8 + 0.5) * Lux / 3.14159265 + Amb.rgb);\n"
			"float Edge = pow(saturate(1 - dot(Vn, V)), max(RimPower, 0.1));\n"
			"Colour += RampColour * Edge * RimBlend * Rim * Day * Lux / 3.14159265;\n"
			"return float4(Colour, Opacity);"));
		G.In(TEXT("Tex"), Main);
		G.In(TEXT("Tint"), G.Vector(TEXT("_Color"), FLinearColor::White));
		G.In(TEXT("Normal"), World);
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
		G.In(TEXT("SunDir"), G.Vector(TEXT("SunDirection"), FLinearColor(1, 0, 0, 0)));
		G.In(TEXT("Lux"), G.Scalar(TEXT("SunLux"), 10.0f));
		G.In(TEXT("Amb"), Ambient);
		G.In(TEXT("RampColour"), Ramp);
		G.In(TEXT("RimPower"), G.Scalar(TEXT("_rimPower"), 3.0f));
		G.In(TEXT("RimBlend"), G.Scalar(TEXT("_rimBlend"), 1.0f));
		G.In(TEXT("Rim"), G.Scalar(TEXT("RimStrength"), 0.0f));
		G.In(TEXT("Opacity"), G.Scalar(TEXT("FadeOpacity"), 1.0f));
		return G.Save(Blend);
	}

	bool MakeSky(UTexture2D* White)
	{
		FSkyGraph G(TEXT("M_KspSky"));
		// a sky material: the atmosphere in front of the stars comes from the SkyAtmosphere view luminance (0 without one)
		G.Material->bIsSky = true;
		G.Material->TwoSided = true;
		G.Code(TEXT("return float4(Stars * Fade.rgb + Air, 1);"));
		G.In(TEXT("Stars"), G.Texture(TEXT("_MainTex"), White, SAMPLERTYPE_Color));
		G.In(TEXT("Fade"), G.Vector(TEXT("GalaxyColor"), FLinearColor::White));
		G.In(TEXT("Air"), G.Add<UMaterialExpressionSkyAtmosphereViewLuminance>());
		return G.Save(BLEND_Opaque);
	}

	bool MakeSunSurface(UTexture2D* White, UTexture2D* Black, UTexture2D* FlatNormal)
	{
		FSkyGraph G(TEXT("M_KspSunSurface"));
		G.Code(TEXT("float3 Colour = lerp(C0.rgb, C1.rgb, Noise);\n"
			"Colour = lerp(Colour, Spot.rgb, saturate(Spots * SpotPower) * 0.5);\n"
			"Colour = lerp(Colour, Rim.rgb, pow(saturate(1 - dot(Vn, V)), max(RimPower, 0.1)));\n"
			"return float4(Colour * 4, 1);"));
		UMaterialExpressionTextureSampleParameter2D* Noise = G.Texture(TEXT("_NoiseMap"), FlatNormal, SAMPLERTYPE_LinearColor);
		G.In(TEXT("C0"), G.Vector(TEXT("_EmitColor0"), FLinearColor::White));
		G.In(TEXT("C1"), G.Vector(TEXT("_EmitColor1"), FLinearColor::White));
		G.In(TEXT("Noise"), Noise, 1);
		G.In(TEXT("Spot"), G.Vector(TEXT("_SunspotColor"), FLinearColor::Black));
		G.In(TEXT("Spots"), G.Texture(TEXT("_SunspotTex"), Black, SAMPLERTYPE_Color), 1);
		G.In(TEXT("SpotPower"), G.Scalar(TEXT("_SunspotPower"), 1.0f));
		G.In(TEXT("Rim"), G.Vector(TEXT("_RimColor"), FLinearColor::White));
		G.In(TEXT("RimPower"), G.Scalar(TEXT("_RimPower"), 1.3f));
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
		return G.Save(BLEND_Opaque);
	}

	/** Particles/Additive (Soft): texture x tint x 2 added. */
	bool MakeCorona(UTexture2D* Black)
	{
		FSkyGraph G(TEXT("M_KspCorona"));
		G.Material->TwoSided = true;
		G.Code(TEXT("return float4(Tex * Tint.rgb * TintA * 4, 1);"));
		G.In(TEXT("Tex"), G.Texture(TEXT("_MainTex"), Black, SAMPLERTYPE_Color));
		UMaterialExpression* Tint = G.Vector(TEXT("_TintColor"), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f));
		G.In(TEXT("Tint"), Tint);
		G.In(TEXT("TintA"), Tint, 4);
		return G.Save(BLEND_Additive);
	}

	/**
	 * The atmosphere of a planet seen from space: the shell mesh has the planet's radius, so its rim is brightened with the colour of
	 * the sky (the wavelengths of AtmosphereFromGround) on the day side.
	 */
	bool MakeRim()
	{
		FSkyGraph G(TEXT("M_KspAtmoRim"));
		// X is how close the view ray passes to the body's centre, in planet radii (from the shell point's normal; the shell's radius is Shell).
		// Thin haze over the disc rising to the limb, then fading to nothing at the shell's outer edge: no band with a hard rim
		G.Code(TEXT("float C = dot(Vn, V);\n"
			"float X = sqrt(saturate(1 - C * C)) * Shell;\n"
			"float Glow = X <= 1 ? pow(X, 12) : pow(saturate((Shell - X) / max(Shell - 1, 0.001)), 2);\n"
			"float Day = saturate(dot(Vn, normalize(SunDir.xyz)) * 2 + 0.3);\n"
			"return float4(float3(0.29, 0.48, 1.0) * Glow * Day * Lux / 3.14159265 * 0.15, 1);"));
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
		G.In(TEXT("SunDir"), G.Vector(TEXT("SunDirection"), FLinearColor(1, 0, 0, 0)));
		G.In(TEXT("Lux"), G.Scalar(TEXT("SunLux"), 10.0f));
		G.In(TEXT("Shell"), G.Scalar(TEXT("ShellScale"), 1.025f));
		return G.Save(BLEND_Additive);
	}
}

bool KspSkyMaterials::Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* Black, UTexture2D* FlatNormal)
{
	bool bOk = MakePlanet(TEXT("M_KspScaled"), BLEND_Opaque, Collection, White, FlatNormal);
	bOk &= MakePlanet(TEXT("M_KspScaledFade"), BLEND_Translucent, Collection, White, FlatNormal);
	bOk &= MakeSky(White);
	bOk &= MakeSunSurface(White, Black, FlatNormal);
	bOk &= MakeCorona(Black);
	bOk &= MakeRim();
	return bOk;
}
