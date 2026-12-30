#include "KspCreateMaterialsCommandlet.h"
#include "KspCreateHallMaterials.h"
#include "KspCreateSurfaceMaterials.h"
#include "KspCreateSkyMaterials.h"
#include "KspCreateSpaceMaterials.h"
#include "KspCreateAirMaterials.h"
#include "KspMaterialLight.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSquareRoot.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogKspCreateMaterials, Log, All);

namespace
{
	const TCHAR* Folder = TEXT("/Game/Ksp/Materials/");

	// output pins of a texture sample and of a vector parameter
	constexpr int32 PinRgb = 0, PinR = 1, PinG = 2, PinB = 3, PinA = 4;

	template <class T>
	T* NewAsset(const TCHAR* Name)
	{
		UPackage* Package = CreatePackage(*(FString(Folder) + Name));
		Package->FullyLoad();
		return NewObject<T>(Package, FName(Name), RF_Public | RF_Standalone);
	}

	bool SaveAsset(UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		const bool bOk = UPackage::SavePackage(Package, Asset, *Filename, Args);
		UE_LOG(LogKspCreateMaterials, Display, TEXT("Saved %s -> %s : %s"), *Package->GetName(), *Filename, bOk ? TEXT("OK") : TEXT("FAILED"));
		return bOk;
	}

	/** A 4 x 4 texture of one value: the default of a texture parameter. */
	UTexture2D* MakeDefaultTexture(const TCHAR* Name, const FColor& Value, bool bSrgb)
	{
		UTexture2D* Texture = NewAsset<UTexture2D>(Name);
		TArray<FColor> Pixels;
		Pixels.Init(Value, 16);
		Texture->Source.Init(4, 4, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = bSrgb;
		// uncompressed: a data texture must come back exactly
		Texture->CompressionSettings = bSrgb ? TC_EditorIcon : TC_VectorDisplacementmap;
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->PostEditChange();
		return Texture;
	}

	struct FGraph
	{
		UMaterial* Material;
		int32 Row = 0;

		template <class T>
		T* Add()
		{
			T* Expression = NewObject<T>(Material);
			Expression->MaterialExpressionEditorX = -400 - 220 * (Row % 6);
			Expression->MaterialExpressionEditorY = 120 * (Row / 6);
			++Row;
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

		UMaterialExpressionVectorParameter* Vector(const TCHAR* Name, const FLinearColor& Default)
		{
			UMaterialExpressionVectorParameter* P = Add<UMaterialExpressionVectorParameter>();
			P->ParameterName = Name;
			P->DefaultValue = Default;
			return P;
		}

		UMaterialExpression* Constant(float Value)
		{
			UMaterialExpressionConstant* C = Add<UMaterialExpressionConstant>();
			C->R = Value;
			return C;
		}

		UMaterialExpression* Texture(const TCHAR* Name, UTexture* Default, EMaterialSamplerType Sampler, UMaterialExpression* Uv)
		{
			UMaterialExpressionTextureSampleParameter2D* T = Add<UMaterialExpressionTextureSampleParameter2D>();
			T->ParameterName = Name;
			T->Texture = Default;
			T->SamplerType = Sampler;
			T->Coordinates.Connect(0, Uv);
			return T;
		}

		UMaterialExpression* Mul(UMaterialExpression* A, int32 PinOfA, UMaterialExpression* B, int32 PinOfB)
		{
			UMaterialExpressionMultiply* M = Add<UMaterialExpressionMultiply>();
			M->A.Connect(PinOfA, A);
			M->B.Connect(PinOfB, B);
			return M;
		}

		UMaterialExpression* Sum(UMaterialExpression* A, int32 PinOfA, UMaterialExpression* B, int32 PinOfB)
		{
			UMaterialExpressionAdd* S = Add<UMaterialExpressionAdd>();
			S->A.Connect(PinOfA, A);
			S->B.Connect(PinOfB, B);
			return S;
		}

		UMaterialExpression* Sub(UMaterialExpression* A, int32 PinOfA, UMaterialExpression* B, int32 PinOfB)
		{
			UMaterialExpressionSubtract* S = Add<UMaterialExpressionSubtract>();
			S->A.Connect(PinOfA, A);
			S->B.Connect(PinOfB, B);
			return S;
		}

		UMaterialExpression* Append(UMaterialExpression* A, int32 PinOfA, UMaterialExpression* B, int32 PinOfB)
		{
			UMaterialExpressionAppendVector* V = Add<UMaterialExpressionAppendVector>();
			V->A.Connect(PinOfA, A);
			V->B.Connect(PinOfB, B);
			return V;
		}
	};

	enum class EKind { Opaque, Masked, Translucent, Additive, Unlit, UnlitTranslucent };

	/**
	 * The lighting of KSP's part shaders (KSP/Bumped Specular and its family), written anew from the formulas of the user's copy, in the
	 * game's gamma space (x_g = the sRGB encoding of a sampled texture, colours as the .mu stores them):
	 *   C = MainTex * Color (rgba), times the vertex colour where the game's shader uses it; N from BumpMap; L to the sun; H = (V + L) / |..|
	 *   colour = C.rgb * (ambient + Lc * max(N.L, 0)) + pow(max(N.H, 0), Shininess * 128) * C.a * SpecColor * Lc
	 *            + (pow(1 - sat(N.V), falloff) * RimColor.rgb * RimColor.a + Temperature.rgb * Temperature.a + Emissive) * opacity
	 * Unreal adds light linearly, the game in gamma space: both the shadowed value (no sun term) and the lit one are computed here and
	 * converted (gamma 1 = SunUnit of radiance). The shadowed one is emissive; the difference goes into BaseColor divided by the N.L
	 * that Unreal's Lambert term multiplies it with, so a lit and an unshadowed pixel get the game's value and cast shadows still work.
	 */
	const TCHAR* PartShading = TEXT(
		KSP_LIGHT_MACROS
		"float3 T = Tex <= 0.0031308 ? Tex * 12.92 : 1.055 * pow(max(Tex, 1e-7), 1 / 2.4) - 0.055;\n"
		"float3 Te = Emi <= 0.0031308 ? Emi * 12.92 : 1.055 * pow(max(Emi, 1e-7), 1 / 2.4) - 0.055;\n"
		"float3 Sm = SpecMapRgb <= 0.0031308 ? SpecMapRgb * 12.92 : 1.055 * pow(max(SpecMapRgb, 1e-7), 1 / 2.4) - 0.055;\n"
		// _BurnColor multiplies the whole texture sample like _Color does (the part shaders' compiled fragment programs; WP-UE-48)
		"float4 C = float4(T * Col.rgb, TexA * Col.a) * Burn;\n"
		"float3 Vc = lerp(float3(1, 1, 1), Vertex, VertexTint);\n"
		"float Gloss = C.a * lerp(1, VertexA, VertexTint);\n"
		"float3 Diff = C.rgb * Vc * (1 - Mapped * max(Sm.r, max(Sm.g, Sm.b)));\n"
		"float3 n = normalize(Nrm);\n"
		"float NV = saturate(dot(n, V));\n"
		"float Fall = HighFalloff > 0 ? HighFalloff : RimFalloff;\n"
		"float3 Em = pow(max(1 - NV, 1e-6), Fall) * Rim.rgb * Rim.a * RimGlow + Temp.rgb * Temp.a * HeatGlow\n"
		"	+ Te * EmiColor.rgb * EmiColor.a + Sm * SpecTint * Mapped;\n"
		"float Cover = C.a * Opacity;\n"
		"float Facing = Fresnel > 0 ? pow(max(NV, 1e-6), Fresnel) : 1;\n"
		"float Raw = dot(n, Sun.xyz);\n"
		"float N = saturate(Raw);\n"
		"float NH = saturate(dot(n, normalize(V + Sun.xyz)));\n"
		"float Power = Shininess * 128, Amount = Gloss;\n"
		"float3 Light = float3(N, N, N), Ambient = Diff;\n"
		"if (Wrap > 0.5)\n"
		"{\n"
		"	Amount = TexA * Shininess; Power = Amount * 128;\n"
		"	Diff = T * Burn.rgb; Ambient = Diff;\n"
		"	Light = Raw * (1 - Col.rgb * 0.5) + Col.rgb * 0.5;\n"
		"}\n"
		"float3 Spec = Mapped > 0.5 ? float3(0, 0, 0) : pow(max(NH, 1e-6), Power) * Amount * SpecCol.rgb;\n"
		"float Unit = SunUnit, LF = saturate(Sun.w / SunUnit);\n"
		"float3 Lc = pow(max(LF, 1e-6), 1 / 2.2), Kl = LF;\n"
		"float3 A = pow(max(Amb.rgb, 0) / SunUnit, 1 / 2.2);\n"
		// the game's own ambient and sunlight (UKspSceneLight, KspMaterialLight.h): colour value 1 is a scene colour of 1, and the shadowed
		// value keeps the part of the sun that the game's shadows leave
		"bool Game = AmbG.w > 0.5;\n"
		"float Keep = 0;\n"
		"if (Game)\n"
		"{\n"
		"	Unit = 1; A = AmbG.rgb; Lc = SunG.rgb; Keep = Raw > 0.001 ? SunG.w : 0;\n"
		"	Kl = " KSP_LIGHT_SPAN ";\n"
		"	LF = max(Kl.r, max(Kl.g, Kl.b));\n"
		"}\n"
		"Em *= Masked > 0.5 ? Cover : Opacity;\n"
		"float3 FromSun = Lc * (Diff * Light + ((Raw > 0.001) ? Spec : float3(0, 0, 0)));\n"
		"float3 Base = min(Ambient * A + Em + Keep * FromSun, 1);\n"
		"float3 Lit = min(Ambient * A + Em + FromSun, 1);\n"
		"float3 E = pow(max(Base, 0), 2.2);\n"
		"float3 L = pow(max(Lit, 0), 2.2);\n"
		"if (Game) { E = KSP_LIN(Base); L = KSP_LIN(max(Lit, 0)); }\n"
		"float3 K = N * Kl;\n"
		"float3 Albedo;\n"
		"if (Raw > 0.001 && LF > 1e-4)\n"
		"{\n"
		"	Albedo = max(L - E, 0) / max(K, 1e-4);\n"
		"	Glow = (E + max(Albedo - 1, 0) * K) * Unit;\n"
		"	Albedo = min(Albedo, 1);\n"
		"}\n"
		"else\n"
		"{\n"
		// the sun gives nothing here: other lights see the surface's own colour
		"	Albedo = Game ? KSP_LIN(saturate(Diff)) : pow(max(Diff, 0), 2.2);\n"
		"	Glow = (Wrap > 0.5 ? L : E) * Unit;\n"
		"}\n"
		"Alpha = Masked > 0.5 ? Cover : Facing * Cover + (Fresnel >= 0 ? max(Spec.r, max(Spec.g, Spec.b)) * (Raw > 0.001 ? 1 : 0) * SpecAlpha : 0);\n"
		"float F0 = dot(Sm, float3(0.299, 0.587, 0.114));\n"
		"Specular = Mapped * saturate(pow(F0, 2.2) / 0.08);\n"   // this engine's Specular 1 is a reflectance of 0.08
		"Roughness = Mapped > 0.5 ? saturate(1 - Shininess) : 1;\n"
		"return Albedo;");

	/**
	 * One master material. Parameters (set per part material by UKspPartAssets from the .mu material chunk; colours and factors are the
	 * game's own numbers, gamma values):
	 *   MainTex, MainTexST (scale xy, offset zw), Color           _MainTex with its tiling, _Color (the additive masters: _TintColor)
	 *   BurnColor                                                _BurnColor (the charred heat shield)
	 *   BumpMap                                                  _BumpMap in Unity's normal-map layout: x in alpha, y in green
	 *   Emissive, EmissiveColor                                  _Emissive, _EmissiveColor
	 *   SpecColor (black: no highlight), Shininess               _SpecColor, _Shininess
	 *   Cutoff, Opacity, Fresnel, RimFalloff                     _Cutoff (alpha test), _Opacity, _Fresnel, _RimFalloff
	 *   VertexTint, Wrap, Mapped, SpecMap, SpecTint              what the shader does besides (see the rules in KspPartAssets)
	 *   HeatGlow, RimGlow                                        0 for shaders without _TemperatureColor / _RimColor
	 *   SpecAlpha                                                1: the highlight adds to the opacity (the transparent family)
	 * Custom primitive data of a part's mesh components (UKspSimSubsystem): 0-3 _TemperatureColor, 4-7 _RimColor, 8 _RimFalloff of a
	 * highlight (0: the material's). SunUnit is the radiance of the game's colour value 1 (SunLux / pi).
	 */
	UMaterial* MakeMaster(const TCHAR* Name, EKind Kind, UTexture2D* White, UTexture2D* Black, UTexture2D* FlatNormal, UMaterialParameterCollection* Collection)
	{
		UMaterial* Material = NewAsset<UMaterial>(Name);
		FGraph G{ Material };
		const bool bUnlit = Kind == EKind::Additive || Kind == EKind::Unlit || Kind == EKind::UnlitTranslucent;
		UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();

		// uv = uv0 * scale + offset
		UMaterialExpressionVectorParameter* St = G.Vector(TEXT("MainTexST"), FLinearColor(1.0f, 1.0f, 0.0f, 0.0f));
		UMaterialExpression* Uv = G.Sum(G.Mul(G.Add<UMaterialExpressionTextureCoordinate>(), 0, G.Append(St, PinR, St, PinG), 0), 0, G.Append(St, PinB, St, PinA), 0);

		UMaterialExpression* Main = G.Texture(TEXT("MainTex"), White, SAMPLERTYPE_Color, Uv);
		UMaterialExpressionVectorParameter* Color = G.Vector(TEXT("Color"), FLinearColor::White);
		UMaterialExpression* Opacity = G.Scalar(TEXT("Opacity"), 1.0f);
		UMaterialExpressionVectorParameter* BurnColor = G.Vector(TEXT("BurnColor"), FLinearColor::White);
		UMaterialExpression* Alpha = G.Mul(G.Mul(G.Mul(Main, PinA, Color, PinA), 0, BurnColor, PinA), 0, Opacity, 0);
		UMaterialExpression* EmissiveTexture = G.Texture(TEXT("Emissive"), Black, SAMPLERTYPE_Color, Uv);
		UMaterialExpressionVectorParameter* EmissiveColor = G.Vector(TEXT("EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		UMaterialExpression* MaskValue = Alpha;

		if (bUnlit)
		{
			Material->SetShadingModel(MSM_Unlit);
			auto Linear = [&G](UMaterialExpression* Colour) -> UMaterialExpression*
			{
				UMaterialExpressionPower* P = G.Add<UMaterialExpressionPower>();
				P->Base.Connect(PinRgb, Colour);
				P->Exponent.Connect(0, G.Constant(2.2f));
				return P;
			};
			UMaterialExpression* BaseColor = G.Mul(G.Mul(Main, PinRgb, Linear(Color), 0), 0, Linear(BurnColor), 0);
			UMaterialExpression* Emissive = G.Mul(G.Mul(EmissiveTexture, PinRgb, Linear(EmissiveColor), 0), 0, EmissiveColor, PinA);
			// an additive surface adds its colour scaled by its alpha
			UMaterialExpression* Lit = Kind == EKind::Additive ? G.Mul(BaseColor, 0, Alpha, 0) : BaseColor;
			Out->EmissiveColor.Connect(0, G.Sum(Lit, 0, Emissive, 0));
		}
		else
		{
			// normal = (a, g) * 2 - 1, z rebuilt
			UMaterialExpression* Bump = G.Texture(TEXT("BumpMap"), FlatNormal, SAMPLERTYPE_LinearColor, Uv);
			UMaterialExpression* Xy = G.Sub(G.Mul(G.Append(Bump, PinA, Bump, PinG), 0, G.Constant(2.0f), 0), 0, G.Constant(1.0f), 0);
			UMaterialExpressionDotProduct* Dot = G.Add<UMaterialExpressionDotProduct>();
			Dot->A.Connect(0, Xy);
			Dot->B.Connect(0, Xy);
			UMaterialExpressionOneMinus* OneMinus = G.Add<UMaterialExpressionOneMinus>();
			OneMinus->Input.Connect(0, Dot);
			UMaterialExpressionSaturate* Saturate = G.Add<UMaterialExpressionSaturate>();
			Saturate->Input.Connect(0, OneMinus);
			UMaterialExpressionSquareRoot* Z = G.Add<UMaterialExpressionSquareRoot>();
			Z->Input.Connect(0, Saturate);
			Out->Normal.Connect(0, G.Append(Xy, 0, Z, 0));

			UMaterialExpressionCustom* Code = G.Add<UMaterialExpressionCustom>();
			Code->OutputType = CMOT_Float3;
			Code->Code = PartShading;
			Code->Inputs.Reset();
			for (const TPair<const TCHAR*, ECustomMaterialOutputType>& Extra : { TPair<const TCHAR*, ECustomMaterialOutputType>(TEXT("Glow"), CMOT_Float3),
				TPair<const TCHAR*, ECustomMaterialOutputType>(TEXT("Alpha"), CMOT_Float1), TPair<const TCHAR*, ECustomMaterialOutputType>(TEXT("Specular"), CMOT_Float1),
				TPair<const TCHAR*, ECustomMaterialOutputType>(TEXT("Roughness"), CMOT_Float1) })
			{
				FCustomOutput& Output = Code->AdditionalOutputs.AddDefaulted_GetRef();
				Output.OutputName = Extra.Key;
				Output.OutputType = Extra.Value;
			}
			Code->RebuildOutputs();
			auto In = [Code](const TCHAR* InputName, UMaterialExpression* From, int32 Pin = 0)
			{
				FCustomInput& Input = Code->Inputs.AddDefaulted_GetRef();
				Input.InputName = InputName;
				Input.Input.Connect(Pin, From);
			};
			// a vector parameter's pin 5 is all four numbers
			constexpr int32 PinRgba = 5;
			In(TEXT("Tex"), Main, PinRgb);
			In(TEXT("TexA"), Main, PinA);
			In(TEXT("Col"), Color, PinRgba);
			In(TEXT("Burn"), BurnColor, PinRgba);
			UMaterialExpression* Vertex = G.Add<UMaterialExpressionVertexColor>();
			In(TEXT("Vertex"), Vertex, PinRgb);
			In(TEXT("VertexA"), Vertex, PinA);
			In(TEXT("Emi"), EmissiveTexture, PinRgb);
			In(TEXT("EmiColor"), EmissiveColor, PinRgba);
			UMaterialExpression* SpecMap = G.Texture(TEXT("SpecMap"), Black, SAMPLERTYPE_Color, Uv);
			In(TEXT("SpecMapRgb"), SpecMap, PinRgb);
			In(TEXT("SpecCol"), G.Vector(TEXT("SpecColor"), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f)), PinRgba);
			In(TEXT("Shininess"), G.Scalar(TEXT("Shininess"), 0.4f));
			In(TEXT("Opacity"), Opacity);
			In(TEXT("Fresnel"), G.Scalar(TEXT("Fresnel"), 0.0f));
			In(TEXT("RimFalloff"), G.Scalar(TEXT("RimFalloff"), 0.1f));
			In(TEXT("VertexTint"), G.Scalar(TEXT("VertexTint"), 0.0f));
			In(TEXT("Wrap"), G.Scalar(TEXT("Wrap"), 0.0f));
			In(TEXT("Mapped"), G.Scalar(TEXT("Mapped"), 0.0f));
			In(TEXT("SpecTint"), G.Scalar(TEXT("SpecTint"), 0.05f));
			In(TEXT("HeatGlow"), G.Scalar(TEXT("HeatGlow"), 1.0f));
			In(TEXT("RimGlow"), G.Scalar(TEXT("RimGlow"), 1.0f));
			In(TEXT("SpecAlpha"), G.Scalar(TEXT("SpecAlpha"), 0.0f));
			In(TEXT("Masked"), G.Constant(Kind == EKind::Masked ? 1.0f : 0.0f));
			In(TEXT("SunUnit"), G.Scalar(TEXT("SunUnit"), 10.0f / UE_PI));
			auto Primitive = [&G](const TCHAR* ParameterName, int32 Index)
			{
				UMaterialExpressionVectorParameter* P = G.Vector(ParameterName, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
				P->bUseCustomPrimitiveData = true;
				P->PrimitiveDataIndex = uint8(Index);
				return P;
			};
			In(TEXT("Temp"), Primitive(TEXT("TemperatureColor"), 0), PinRgba);
			In(TEXT("Rim"), Primitive(TEXT("RimColor"), 4), PinRgba);
			UMaterialExpressionScalarParameter* HighFalloff = G.Add<UMaterialExpressionScalarParameter>();
			HighFalloff->ParameterName = TEXT("HighlightFalloff");
			HighFalloff->DefaultValue = 0.0f;
			HighFalloff->bUseCustomPrimitiveData = true;
			HighFalloff->PrimitiveDataIndex = 8;
			In(TEXT("HighFalloff"), HighFalloff);
			UMaterialExpressionCollectionParameter* Ambient = G.Add<UMaterialExpressionCollectionParameter>();
			Ambient->Collection = Collection;
			Ambient->ParameterName = TEXT("Ambient");
			Ambient->ParameterId = Collection->GetParameterId(TEXT("Ambient"));
			In(TEXT("Amb"), Ambient);
			UMaterialExpressionCollectionParameter* Sun = G.Add<UMaterialExpressionCollectionParameter>();
			Sun->Collection = Collection;
			Sun->ParameterName = TEXT("Sun");
			Sun->ParameterId = Collection->GetParameterId(TEXT("Sun"));
			In(TEXT("Sun"), Sun);
			for (const TPair<const TCHAR*, const TCHAR*>& Value : { TPair<const TCHAR*, const TCHAR*>(TEXT("AmbG"), TEXT("AmbientGamma")),
				TPair<const TCHAR*, const TCHAR*>(TEXT("SunG"), TEXT("SunGamma")) })
			{
				UMaterialExpressionCollectionParameter* P = G.Add<UMaterialExpressionCollectionParameter>();
				P->Collection = Collection;
				P->ParameterName = Value.Value;
				P->ParameterId = Collection->GetParameterId(Value.Value);
				In(Value.Key, P);
			}
			In(TEXT("Nrm"), G.Add<UMaterialExpressionPixelNormalWS>());
			In(TEXT("V"), G.Add<UMaterialExpressionCameraVectorWS>());
			Out->BaseColor.Connect(0, Code);
			Out->EmissiveColor.Connect(1, Code);
			Out->Specular.Connect(3, Code);
			Out->Roughness.Connect(4, Code);
			MaskValue = G.Add<UMaterialExpressionComponentMask>();
			UMaterialExpressionComponentMask* CoverOf = Cast<UMaterialExpressionComponentMask>(MaskValue);
			CoverOf->Input.Connect(2, Code);
			CoverOf->R = true;
			Alpha = CoverOf;
			if (Kind == EKind::Translucent)
			{
				Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
			}
		}

		switch (Kind)
		{
		case EKind::Masked:
			Material->BlendMode = BLEND_Masked;
			Material->OpacityMaskClipValue = 0.5f;
			// drawn where opacity * the texture's alpha > Cutoff (KSP/Alpha/Cutoff)
			Out->OpacityMask.Connect(0, G.Sum(G.Sub(MaskValue, 0, G.Scalar(TEXT("Cutoff"), 0.5f), 0), 0, G.Constant(0.5f), 0));
			break;
		case EKind::Translucent:
		case EKind::UnlitTranslucent:
			Material->BlendMode = BLEND_Translucent;
			Out->Opacity.Connect(0, Alpha);
			break;
		case EKind::Additive:
			Material->BlendMode = BLEND_Additive;
			break;
		default:
			break;
		}
		// the scenery draws repeated objects as instances (WP-UE-13)
		Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);
		Material->PostEditChange();
		return Material;
	}
}

namespace
{
	/** A custom node that ends in KSP_LIGHT_SURFACE: base colour and emissive of a matt surface under the scene's light. */
	struct FLitCode
	{
		UMaterialExpressionCustom* Code;

		FLitCode(FGraph& G, UMaterialParameterCollection* Collection, const TCHAR* Hlsl)
		{
			Code = G.Add<UMaterialExpressionCustom>();
			Code->OutputType = CMOT_Float3;
			Code->Code = Hlsl;
			Code->Inputs.Reset();
			FCustomOutput& Glow = Code->AdditionalOutputs.AddDefaulted_GetRef();
			Glow.OutputName = TEXT("Glow");
			Glow.OutputType = CMOT_Float3;
			Code->RebuildOutputs();
			In(TEXT("Nrm"), G.Add<UMaterialExpressionPixelNormalWS>());
			for (const TPair<const TCHAR*, const TCHAR*>& Value : { TPair<const TCHAR*, const TCHAR*>(TEXT("Amb"), TEXT("Ambient")),
				TPair<const TCHAR*, const TCHAR*>(TEXT("Sun"), TEXT("Sun")), TPair<const TCHAR*, const TCHAR*>(TEXT("AmbG"), TEXT("AmbientGamma")),
				TPair<const TCHAR*, const TCHAR*>(TEXT("SunG"), TEXT("SunGamma")) })
			{
				UMaterialExpressionCollectionParameter* P = G.Add<UMaterialExpressionCollectionParameter>();
				P->Collection = Collection;
				P->ParameterName = Value.Value;
				P->ParameterId = Collection->GetParameterId(Value.Value);
				In(Value.Key, P);
			}
		}

		void In(const TCHAR* Name, UMaterialExpression* From, int32 Pin = 0)
		{
			FCustomInput& Input = Code->Inputs.AddDefaulted_GetRef();
			Input.InputName = Name;
			Input.Input.Connect(Pin, From);
		}

		void Connect(UMaterialEditorOnlyData* Out)
		{
			Out->BaseColor.Connect(0, Code);
			Out->EmissiveColor.Connect(1, Code);
		}
	};

	/**
	 * The terrain master: the PQS vertex colour (the colour maps of the stock mod stack, gamma values) as the surface colour, fully
	 * rough, under the scene's light. For bodies whose terrain material is not extracted (M_KspGround has the textured ground).
	 */
	UMaterial* MakeTerrainMaster(UMaterialParameterCollection* Collection)
	{
		UMaterial* Material = NewAsset<UMaterial>(TEXT("M_KspTerrain"));
		FGraph G{ Material };
		UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
		FLitCode Code(G, Collection, TEXT(
			KSP_LIGHT_MACROS
			"float3 C = Colour;\n"
			"if (AmbG.w < 0.5) { C = pow(max(C, 0), 2.2); Glow = C * Amb.rgb; return C; }\n"
			KSP_LIGHT_SURFACE));
		Code.In(TEXT("Colour"), G.Add<UMaterialExpressionVertexColor>(), PinRgb);
		Code.Connect(Out);
		Out->Roughness.Connect(0, G.Constant(1.0f));
		Out->Specular.Connect(0, G.Constant(0.0f));
		Material->PostEditChange();
		return Material;
	}
}

namespace
{
	/**
	 * The stand-in for "KSP/Scenery/Diffuse Ground KSC" (WP-UE-13): grass blended into tarmac by the mask, lit like the other masters.
	 * The shader's source is not available; the inputs are its material's, their combination is inferred: grass at UV0 x tiling (near
	 * tiling, fading to the far one with the camera distance), tarmac and mask on the second UV set, mask red = tarmac.
	 */
	UMaterial* MakeSceneryGroundMaster(UTexture2D* White, UTexture2D* BlackLinear, UMaterialParameterCollection* Collection)
	{
		UMaterial* Material = NewAsset<UMaterial>(TEXT("M_KspSceneryGround"));
		FGraph G{ Material };
		UMaterialEditorOnlyData* Out = Material->GetEditorOnlyData();
		UMaterialExpression* Uv0 = G.Add<UMaterialExpressionTextureCoordinate>();
		UMaterialExpressionTextureCoordinate* Uv1 = G.Add<UMaterialExpressionTextureCoordinate>();
		Uv1->CoordinateIndex = 1;

		UMaterialExpression* Near = G.Texture(TEXT("NearGrass"), White, SAMPLERTYPE_Color, G.Mul(Uv0, 0, G.Scalar(TEXT("NearTiling"), 0.3f), 0));
		UMaterialExpression* Far = G.Texture(TEXT("FarGrass"), White, SAMPLERTYPE_Color, G.Mul(Uv0, 0, G.Scalar(TEXT("FarTiling"), 0.01f), 0));
		UMaterialExpressionSaturate* Fade = G.Add<UMaterialExpressionSaturate>();
		UMaterialExpressionDivide* Ratio = G.Add<UMaterialExpressionDivide>();
		Ratio->A.Connect(0, G.Add<UMaterialExpressionPixelDepth>());
		Ratio->B.Connect(0, G.Scalar(TEXT("FarDistance"), 10000.0f));
		Fade->Input.Connect(0, Ratio);

		UMaterialExpressionVectorParameter* St = G.Vector(TEXT("TarmacST"), FLinearColor(1.0f, 1.0f, 0.0f, 0.0f));
		UMaterialExpression* TarmacUv = G.Sum(G.Mul(Uv1, 0, G.Append(St, PinR, St, PinG), 0), 0, G.Append(St, PinB, St, PinA), 0);
		UMaterialExpression* Tarmac = G.Texture(TEXT("Tarmac"), White, SAMPLERTYPE_Color, TarmacUv);
		UMaterialExpression* Mask = G.Texture(TEXT("BlendMask"), BlackLinear, SAMPLERTYPE_LinearColor, Uv1);
		Mask->Desc = TEXT("red: tarmac");

		// the textures come in as linear light, the tints raised to 2.2 (UKspSceneryView); the game mixes and tints display values
		FLitCode Code(G, Collection, TEXT(
			KSP_LIGHT_MACROS
			"if (AmbG.w < 0.5)\n"
			"{\n"
			"	float3 B = lerp(lerp(Near, Far, Fade) * GrassTint, Tarmac * TarmacTint, Mask);\n"
			"	Glow = B * Amb.rgb;\n"
			"	return B;\n"
			"}\n"
			"float3 C = lerp(lerp(KSP_GAM(Near), KSP_GAM(Far), Fade) * pow(max(GrassTint, 0), 1 / 2.2), KSP_GAM(Tarmac) * pow(max(TarmacTint, 0), 1 / 2.2), Mask);\n"
			KSP_LIGHT_SURFACE));
		Code.In(TEXT("Near"), Near, PinRgb);
		Code.In(TEXT("Far"), Far, PinRgb);
		Code.In(TEXT("Fade"), Fade);
		Code.In(TEXT("GrassTint"), G.Vector(TEXT("GrassColor"), FLinearColor::White), PinRgb);
		Code.In(TEXT("Tarmac"), Tarmac, PinRgb);
		Code.In(TEXT("TarmacTint"), G.Vector(TEXT("TarmacColor"), FLinearColor::White), PinRgb);
		Code.In(TEXT("Mask"), Mask, PinR);
		Code.Connect(Out);
		Out->Roughness.Connect(0, G.Constant(0.9f));
		Out->Specular.Connect(0, G.Constant(0.0f));
		Material->SetMaterialUsage(MATUSAGE_InstancedStaticMeshes);
		Material->PostEditChange();
		return Material;
	}
}

UKspCreateMaterialsCommandlet::UKspCreateMaterialsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UKspCreateMaterialsCommandlet::Main(const FString& Params)
{
	bool bOk = true;
	UTexture2D* White = MakeDefaultTexture(TEXT("T_KspWhite"), FColor(255, 255, 255, 255), true);
	UTexture2D* Black = MakeDefaultTexture(TEXT("T_KspBlack"), FColor(0, 0, 0, 255), true);
	// Unity's normal-map layout of the flat normal: x (alpha) = y (green) = 0.5
	UTexture2D* FlatNormal = MakeDefaultTexture(TEXT("T_KspFlatNormal"), FColor(128, 128, 128, 128), false);
	bOk &= SaveAsset(White);
	bOk &= SaveAsset(Black);
	bOk &= SaveAsset(FlatNormal);

	UMaterialParameterCollection* Collection = NewAsset<UMaterialParameterCollection>(TEXT("MPC_Ksp"));
	FCollectionVectorParameter Ambient;
	Ambient.ParameterName = TEXT("Ambient");
	Ambient.Id = FGuid(0x4B535031, 0x416D6269, 0x656E7400, 0x00000001);   // fixed: regenerating must not orphan the materials' references
	Ambient.DefaultValue = FLinearColor(0.1f, 0.1f, 0.1f, 1.0f);
	Collection->VectorParameters.Add(Ambient);
	FCollectionVectorParameter Sun;   // UKspSkyView: the way to the sun, and what a white surface facing it gives back (lux / pi)
	Sun.ParameterName = TEXT("Sun");
	Sun.Id = FGuid(0x4B535031, 0x53756E00, 0x00000000, 0x00000002);
	Sun.DefaultValue = FLinearColor(0.0f, 0.0f, 1.0f, 3.0f);
	Collection->VectorParameters.Add(Sun);
	FCollectionVectorParameter Air;   // UKspSkyView: x = _heightDensityAtViewer, how much of the haze is left at the camera's height
	Air.ParameterName = TEXT("Air");
	Air.Id = FGuid(0x4B535031, 0x41697200, 0x00000000, 0x00000003);
	Air.DefaultValue = FLinearColor(1.0f, 0.0f, 0.0f, 0.0f);
	Collection->VectorParameters.Add(Air);
	// UKspSceneLight (WP-UE-11e, 11f): the game's own gamma-space ambient, sunlight (w: the part of it that a shadow leaves) and unfaded
	// sunlight. AmbientGamma.w is the switch every material reads: 1 with the game's light, else 0 and none of the three is used
	const TPair<const TCHAR*, FLinearColor> Light[] = { { TEXT("AmbientGamma"), FLinearColor(0.35f, 0.35f, 0.35f, 0.0f) },
		{ TEXT("SunGamma"), FLinearColor(0.9f, 0.9f, 0.9f, 0.25f) }, { TEXT("ScaledSunGamma"), FLinearColor(0.9f, 0.9f, 0.9f, 1.0f) } };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Light); ++I)
	{
		FCollectionVectorParameter P;
		P.ParameterName = Light[I].Key;
		P.Id = FGuid(0x4B535031, 0x4C697400, 0x00000000, 0x00000010 + I);
		P.DefaultValue = Light[I].Value;
		Collection->VectorParameters.Add(P);
	}
	Collection->PostEditChange();
	bOk &= SaveAsset(Collection);

	const TPair<const TCHAR*, EKind> Masters[] = {
		{ TEXT("M_KspOpaque"), EKind::Opaque },
		{ TEXT("M_KspMasked"), EKind::Masked },
		{ TEXT("M_KspTranslucent"), EKind::Translucent },
		{ TEXT("M_KspAdditive"), EKind::Additive },
		{ TEXT("M_KspUnlit"), EKind::Unlit },
		{ TEXT("M_KspUnlitTranslucent"), EKind::UnlitTranslucent },
	};
	for (const TPair<const TCHAR*, EKind>& Master : Masters)
	{
		bOk &= SaveAsset(MakeMaster(Master.Key, Master.Value, White, Black, FlatNormal, Collection));
	}
	bOk &= SaveAsset(MakeTerrainMaster(Collection));
	// the ground's blend mask is data, sampled linear: its default has to be a linear texture too, or the material does not compile
	UTexture2D* BlackLinear = MakeDefaultTexture(TEXT("T_KspBlackLinear"), FColor(0, 0, 0, 255), false);
	bOk &= SaveAsset(BlackLinear);
	bOk &= SaveAsset(MakeSceneryGroundMaster(White, BlackLinear, Collection));
	bOk &= KspSkyMaterials::Create(Collection, White, Black, FlatNormal);   // the sky masters (WP-UE-12)
	bOk &= KspSurfaceMaterials::CreateOcean(Collection, FlatNormal);   // water and textured ground (WP-UE-11c)
	bOk &= KspSurfaceMaterials::CreateGround(Collection, FlatNormal);
	bOk &= KspSpaceMaterials::Create(Collection, White, FlatNormal);   // asteroids and comets (WP-UE-61)
	UTexture2D* WhiteLinear = MakeDefaultTexture(TEXT("T_KspWhiteLinear"), FColor(255, 255, 255, 255), false);
	bOk &= SaveAsset(WhiteLinear);
	bOk &= KspSurfaceMaterials::CreateGroundZoom(Collection, WhiteLinear, FlatNormal);   // the ground of the other bodies (WP-UE-64)
	bOk &= KspSurfaceMaterials::CreateScatter(Collection, WhiteLinear, FlatNormal, false);   // trees, grass and rocks (WP-UE-11d)
	bOk &= KspSurfaceMaterials::CreateScatter(Collection, WhiteLinear, FlatNormal, true);
	bOk &= KspHallMaterials::Create(White, Black, BlackLinear);   // the editor halls (WP-UE-47)
	bOk &= KspAirMaterials::Create(WhiteLinear);   // reentry flames and vapour (WP-UE-65)
	return bOk ? 0 : 1;
}
