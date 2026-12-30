// The sky's master materials (WP-UE-12). The game's shaders (Terrain/Scaled Planet, Emissive Multi Ramp Sunspots, the particle
// additive shader, AtmosphereFromGround) ship compiled, without source: these are stand-ins written from their property names and
// values. ue5/STATUS.md "Sky" lists what is approximate.
#include "KspCreateSkyMaterials.h"
#include "KspMaterialLight.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionDDX.h"
#include "Materials/MaterialExpressionDDY.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSceneDepth.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionWorldPosition.h"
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
			Material->bComputeFogPerPixel = true;   // per vertex, whole triangles of the scaled planet stand out in their own haze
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
	 * The scaled planet over its own terrain (WP-UE-11c). It is drawn on a shell above the mountains, but the game shows it at its true
	 * radius: the maps are read where the line of sight meets the true sphere (every scaled mesh of the game is mapped by longitude and
	 * latitude, exactly), else its coasts slide against the terrain's. The ocean fades later than the land (PQS.planetFade against
	 * secondaryFades): what lies behind this pixel at sea level is water. Returns the opacity.
	 */
	UMaterialExpressionCustom* OverTerrain(FSkyGraph& G, UMaterialExpressionTextureSampleParameter2D* Main, UMaterialExpressionTextureSampleParameter2D* Bump)
	{
		UMaterialExpressionWorldPosition* Ray = G.Add<UMaterialExpressionWorldPosition>();
		Ray->WorldPositionShaderOffset = WPT_CameraRelativeNoOffsets;
		UMaterialExpression* Centre = G.Vector(TEXT("PlanetCentre"), FLinearColor(0, 0, -7.0e7f, 6.0e7f));   // from the camera, cm; w: the radius

		// the shell's direction and the true surface's, from the planet's centre
		G.Code(TEXT("return float4(normalize(Ray - Centre.xyz), 0);"));
		G.In(TEXT("Ray"), Ray);
		G.In(TEXT("Centre"), Centre, 5);
		UMaterialExpressionCustom* Shell = G.Custom;
		Shell->OutputType = CMOT_Float3;
		G.Code(TEXT("float3 C = Centre.xyz / Centre.w; float3 D = normalize(Ray); float B = dot(D, C);\n"
			"float Off2 = max(dot(C, C) - B * B, 0);\n"
			"return float4(normalize(D * (B - sqrt(max(1 - Off2, 0))) - C), 0);"));   // past the limb: the closest point
		G.In(TEXT("Ray"), Ray);
		G.In(TEXT("Centre"), Centre, 5);
		UMaterialExpressionCustom* True = G.Custom;
		True->OutputType = CMOT_Float3;
		UMaterialExpressionTransform* Local[2];
		for (int32 I = 0; I < 2; ++I)
		{
			Local[I] = G.Add<UMaterialExpressionTransform>();
			Local[I]->Input.Connect(0, I == 0 ? Shell : True);
			Local[I]->TransformSourceType = TRANSFORMSOURCE_World;
			Local[I]->TransformType = TRANSFORM_Local;
		}
		UMaterialExpressionTextureCoordinate* Uv = G.Add<UMaterialExpressionTextureCoordinate>();
		// u = 0.25 - longitude / 2 pi, v = 0.5 + latitude / pi (Unity's x, y, z are Y, Z, X here); only the difference is used
		G.Code(TEXT("float3 A = normalize(ShellDir), B = normalize(TrueDir);\n"
			"float2 Move = float2(atan2(A.x, A.y) - atan2(B.x, B.y), asin(clamp(B.z, -1, 1)) - asin(clamp(A.z, -1, 1))) / float2(6.28318531, 3.14159265);\n"
			"Move.x -= round(Move.x);\n"
			"return float4(Uv + Move * Weight, 0, 0);"));
		G.In(TEXT("ShellDir"), Local[0]);
		G.In(TEXT("TrueDir"), Local[1]);
		G.In(TEXT("Uv"), Uv);
		G.In(TEXT("Weight"), G.Scalar(TEXT("TrueSurface"), 0.0f));
		UMaterialExpressionCustom* Moved = G.Custom;
		Moved->OutputType = CMOT_Float2;
		UMaterialExpressionDDX* Dx = G.Add<UMaterialExpressionDDX>();
		UMaterialExpressionDDY* Dy = G.Add<UMaterialExpressionDDY>();
		Dx->Value.Connect(0, Uv);
		Dy->Value.Connect(0, Uv);
		for (UMaterialExpressionTextureSampleParameter2D* Sample : { Main, Bump })
		{
			Sample->Coordinates.Connect(0, Moved);
			Sample->MipValueMode = TMVM_Derivative;   // the moved coordinates jump at the date line, the mesh's own do not
			Sample->CoordinatesDX.Connect(0, Dx);
			Sample->CoordinatesDY.Connect(0, Dy);
		}

		G.Code(TEXT("float Height = length(Ray * (Behind / Depth) - Centre.xyz) - Centre.w;\n"   // cm above sea level of what is drawn behind
			// water is translucent and leaves no depth: it is there wherever the line of sight meets sea level before anything else
			"float3 C = Centre.xyz / Centre.w; float3 D = normalize(Ray); float B = dot(D, C); float Past = sqrt(max(dot(C, C) - B * B, 0));\n"
			"float Entry = B - sqrt(max(1 - Past * Past, 0));\n"
			"bool Wet = Past < 1 && length(Ray) / Centre.w * (Behind / Depth) > Entry;\n"
			"float Mine = lerp(Ocean, Land, Wet ? 0 : smoothstep(200, 2000, Height));\n"
			// the shell reaches past the planet's true edge: nothing there but the mountains that stand in front of the sky
			"float Edge = smoothstep(1, 1 + 2 * max(fwidth(Past), 1e-6), Past);\n"
			"return float4(Height > 5e6 && !Wet ? Mine * (1 - Edge * saturate(Weight * 1000)) : Mine, 0, 0, 0);"));
		G.In(TEXT("Ray"), Ray);
		G.In(TEXT("Behind"), G.Add<UMaterialExpressionSceneDepth>());
		G.In(TEXT("Depth"), G.Add<UMaterialExpressionPixelDepth>());
		G.In(TEXT("Centre"), Centre, 5);
		G.In(TEXT("Weight"), G.Scalar(TEXT("TrueSurface"), 0.0f));
		G.In(TEXT("Ocean"), G.Scalar(TEXT("OceanOpacity"), 1.0f));
		G.In(TEXT("Land"), G.Scalar(TEXT("FadeOpacity"), 1.0f));
		G.Custom->OutputType = CMOT_Float1;
		return G.Custom;
	}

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
		UMaterialExpressionCustom* Opacity = Blend == BLEND_Translucent ? OverTerrain(G, Main, Bump) : nullptr;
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

		auto Shared = [&G, Collection](const TCHAR* Parameter)
		{
			UMaterialExpressionCollectionParameter* P = G.Add<UMaterialExpressionCollectionParameter>();
			P->Collection = Collection;
			P->ParameterName = Parameter;
			P->ParameterId = Collection->GetParameterId(Parameter);
			return P;
		};

		// The rim as the game's "(RimAerial) Standard" computes it: the ramp is read along the direction of the light (0 on the whole day
		// side, growing past the terminator) at its upper edge; half a pixel in, because it wraps around.
		G.Code(TEXT("return float4(clamp(-dot(Vn, SunDir.xyz), 0.5 / 512, 1 - 0.5 / 512), 1, 0, 0);"));
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("SunDir"), G.Vector(TEXT("SunDirection"), FLinearColor(1, 0, 0, 0)));
		UMaterialExpressionCustom* RampUv = G.Custom;
		RampUv->OutputType = CMOT_Float2;
		Ramp->Coordinates.Connect(0, RampUv);

		G.Code(TEXT(KSP_LIGHT_MACROS "float3 L = normalize(SunDir.xyz);\n"
			"float3 Albedo = Tex * Tint.rgb;\n"
			"float Day = saturate(dot(Normal, L)) * saturate(dot(Vn, L) * 8 + 0.5);\n"
			"float Edge = pow(saturate(1 - dot(Vn, V)), max(RimPower, 0.1));\n"
			// added in gamma space, as displayed: in linear light a faint rim would outshine dark water
			"float3 Glow = pow(max(RampColour, 0), 1 / 2.2) * Edge * RimBlend * Rim;\n"
			// the game's light: its sum in gamma space (the scaled-space light has no horizon fade, Sun.cs:110), the rim added on top of it
			"if (Ambient.w > 0.5)\n"
			"	return float4(KSP_LIN(KSP_GAM(Tex) * pow(max(Tint.rgb, 0), 1 / 2.2) * (Ambient.rgb + Light.rgb * Day) + Glow) + Air * AirInFront, Opacity);\n"
			"float White = max(Lux, 0.001) / 3.14159265;\n"
			"float3 Colour = Albedo * (Day * White + Amb.rgb);\n"
			"Colour = pow(pow(max(Colour / White, 0), 1 / 2.2) + Glow, 2.2) * White;\n"
			"return float4(Colour + Air * AirInFront, Opacity);"));
		G.In(TEXT("Tex"), Main);
		G.In(TEXT("Tint"), G.Vector(TEXT("_Color"), FLinearColor::White));
		G.In(TEXT("Normal"), World);
		G.In(TEXT("Vn"), G.Add<UMaterialExpressionVertexNormalWS>());
		G.In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
		G.In(TEXT("SunDir"), G.Vector(TEXT("SunDirection"), FLinearColor(1, 0, 0, 0)));
		G.In(TEXT("Lux"), G.Scalar(TEXT("SunLux"), 10.0f));
		G.In(TEXT("Amb"), Shared(TEXT("Ambient")));
		G.In(TEXT("Ambient"), Shared(TEXT("AmbientGamma")));
		G.In(TEXT("Light"), Shared(TEXT("ScaledSunGamma")));
		G.In(TEXT("RampColour"), Ramp);
		G.In(TEXT("RimPower"), G.Scalar(TEXT("_rimPower"), 3.0f));
		G.In(TEXT("RimBlend"), G.Scalar(TEXT("_rimBlend"), 1.0f));
		G.In(TEXT("Rim"), G.Scalar(TEXT("RimStrength"), 0.0f));
		// another body in the daylight sky: the air in front of it, as for the stars, where the engine's haze is off (SetSurfaceHaze)
		G.In(TEXT("Air"), G.Add<UMaterialExpressionSkyAtmosphereViewLuminance>());
		G.In(TEXT("AirInFront"), G.Scalar(TEXT("AirInFront"), 0.0f));
		if (Opacity)
		{
			G.In(TEXT("Opacity"), Opacity);
		}
		else
		{
			G.In(TEXT("Opacity"), G.Scalar(TEXT("FadeOpacity"), 1.0f));
		}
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
