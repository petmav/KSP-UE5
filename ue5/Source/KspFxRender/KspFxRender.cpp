#include "KspFxRender.h"

#include "Engine/Texture2D.h"
#include "GlobalShader.h"
#include "FXRenderingUtils.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PipelineStateCache.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderCore.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"

DECLARE_GPU_STAT_NAMED(KspParticles, TEXT("KSP particles"));

class FKspFxRenderModule final : public IModuleInterface
{
	virtual void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/Ksp"), FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders"))));
	}
};
IMPLEMENT_MODULE(FKspFxRenderModule, KspFxRender)

namespace
{
	bool Supported(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
}

class FKspFxVS final : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FKspFxVS);
	SHADER_USE_PARAMETER_STRUCT(FKspFxVS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FKspFxQuad>, Quads)
		SHADER_PARAMETER(uint32, FirstQuad)
		SHADER_PARAMETER(FVector3f, Base)
		SHADER_PARAMETER(FMatrix44f, RelativeToClip)
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return Supported(Parameters); }
};
IMPLEMENT_GLOBAL_SHADER(FKspFxVS, "/Ksp/KspFx.usf", "MainVS", SF_Vertex);

class FKspFxPS final : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FKspFxPS);
	SHADER_USE_PARAMETER_STRUCT(FKspFxPS, FGlobalShader);
	class FSoft : SHADER_PERMUTATION_BOOL("KSP_SOFT");
	using FPermutationDomain = TShaderPermutationDomain<FSoft>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureShaderParameters, SceneTextures)
		SHADER_PARAMETER_SRV(Texture2D, MainTex)
		SHADER_PARAMETER_SAMPLER(SamplerState, MainTexSampler)
		SHADER_PARAMETER(FVector4f, Tint)
		SHADER_PARAMETER(FVector4f, ToDepth)
		SHADER_PARAMETER(FIntPoint, LastDepth)
		SHADER_PARAMETER(FVector4f, Ocean)
		SHADER_PARAMETER(float, InvFade)
		SHADER_PARAMETER(float, Density)
		SHADER_PARAMETER(float, Lift)
		SHADER_PARAMETER(uint32, Premultiplied)
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return Supported(Parameters); }
};
IMPLEMENT_GLOBAL_SHADER(FKspFxPS, "/Ksp/KspFx.usf", "MainPS", SF_Pixel);

class FKspFxConvertPS final : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FKspFxConvertPS);
	SHADER_USE_PARAMETER_STRUCT(FKspFxConvertPS, FGlobalShader);
	class FToDisplay : SHADER_PERMUTATION_BOOL("KSP_TO_DISPLAY");
	using FPermutationDomain = TShaderPermutationDomain<FToDisplay>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Picture)
		SHADER_PARAMETER(FIntPoint, PictureOffset)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return Supported(Parameters); }
};
IMPLEMENT_GLOBAL_SHADER(FKspFxConvertPS, "/Ksp/KspFx.usf", "ConvertPS", SF_Pixel);

BEGIN_SHADER_PARAMETER_STRUCT(FKspFxPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FKspFxVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FKspFxPS::FParameters, PS)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe> FKspFxTexture::Make(UTexture2D* Texture)
{
	check(IsInGameThread());
	FTextureResource* Resource = Texture ? Texture->GetResource() : nullptr;
	if (!Resource)
	{
		return nullptr;
	}
	const TSharedRef<FKspFxTexture, ESPMode::ThreadSafe> Made = MakeShared<FKspFxTexture, ESPMode::ThreadSafe>();
	ENQUEUE_RENDER_COMMAND(KspFxTexture)([Made, Resource](FRHICommandListImmediate& RHICmdList)
	{
		if (FRHITexture* Rhi = Resource->GetTexture2DRHI())
		{
			// the game samples and filters the stored values (gamma space): no sRGB decoding
			Made->View = RHICmdList.CreateShaderResourceView(Rhi, FRHIViewDesc::CreateTextureSRV().SetDimensionFromTexture(Rhi).SetDisableSRGB(true));
		}
	});
	return Made;
}

void FKspFxDrawList::Sort(const FVector& Eye)
{
	Batches.StableSort([&Eye](const FKspFxBatch& A, const FKspFxBatch& B)
	{
		return A.Queue != B.Queue ? A.Queue < B.Queue : FVector::DistSquared(Eye, A.Middle) > FVector::DistSquared(Eye, B.Middle);
	});
}

FKspFxViewExtension::FKspFxViewExtension(const FAutoRegister& AutoRegister, UWorld* World)
	: FWorldSceneViewExtension(AutoRegister, World)
{
}

void FKspFxViewExtension::Submit(TSharedPtr<const FKspFxDrawList, ESPMode::ThreadSafe> List, const FKspFxSmokeLook& Smoke)
{
	check(IsInGameThread());
	ENQUEUE_RENDER_COMMAND(KspFxSubmit)([This = StaticCastSharedRef<FKspFxViewExtension>(AsShared()), List = MoveTemp(List), Smoke](FRHICommandListImmediate&) mutable
	{
		This->Drawn = MoveTemp(List);
		This->SmokeLook = Smoke;
	});
}

void FKspFxViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Callbacks, bool bIsPassEnabled)
{
	// without particles the tone curve writes straight to the screen, as before
	if (Pass == EPostProcessingPass::Tonemap && Drawn && !Drawn->Batches.IsEmpty())
	{
		Callbacks.Add(FPostProcessingPassDelegate::CreateSP(this, &FKspFxViewExtension::Draw));
	}
}

FScreenPassTexture FKspFxViewExtension::Draw(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs) const
{
	const FScreenPassTexture Picture = FScreenPassTexture::CopyFromSlice(GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	const FKspFxDrawList& List = *Drawn;
	if (!Inputs.SceneTextures.SceneTextures)
	{
		return Picture;
	}
	RDG_EVENT_SCOPE_STAT(GraphBuilder, KspParticles, "KspParticles %d in %d", List.Quads.Num(), List.Batches.Num());
	RDG_GPU_STAT_SCOPE(GraphBuilder, KspParticles);
	const FGlobalShaderMap* Shaders = GetGlobalShaderMap(View.GetFeatureLevel());

	// The picture holds display values when the view's target asks for them (gamma 2.2: the window). A target that wants linear values
	// (an sRGB typed or float render target) is drawn on by way of a display valued copy.
	const FRenderTarget* Target = View.Family->RenderTarget;
	const bool bLinear = Target && FMath::IsNearlyEqual(Target->GetDisplayGamma(), 1.0f);
	auto Convert = [&GraphBuilder, &View, Shaders](const FScreenPassTexture& From, const FScreenPassTexture& To, bool bToDisplay)
	{
		FKspFxConvertPS::FPermutationDomain Which;
		Which.Set<FKspFxConvertPS::FToDisplay>(bToDisplay);
		FKspFxConvertPS::FParameters* Parameters = GraphBuilder.AllocParameters<FKspFxConvertPS::FParameters>();
		Parameters->Picture = From.Texture;
		Parameters->PictureOffset = From.ViewRect.Min - To.ViewRect.Min;
		Parameters->RenderTargets[0] = FRenderTargetBinding(To.Texture, ERenderTargetLoadAction::ELoad);
		FPixelShaderUtils::AddFullscreenPass(GraphBuilder, Shaders, RDG_EVENT_NAME("KspParticlesConvert"), TShaderMapRef<FKspFxConvertPS>(Shaders, Which),
			Parameters, To.ViewRect);
	};
	FScreenPassTexture Canvas = Picture;
	if (bLinear)
	{
		const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(Picture.Texture->Desc.Extent, PF_A2B10G10R10, FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);
		Canvas.Texture = GraphBuilder.CreateTexture(Desc, TEXT("KspParticlesPicture"));
		Convert(Picture, Canvas, true);
	}

	const FVector ToRelative = View.ViewMatrices.GetPreViewTranslation();
	const FIntRect DepthRect = UE::FXRenderingUtils::GetRawViewRectUnsafe(View);
	FKspFxPassParameters* Pass = GraphBuilder.AllocParameters<FKspFxPassParameters>();
	Pass->VS.Quads = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder, TEXT("KspParticles"), sizeof(FKspFxQuad), List.Quads.Num(),
		List.Quads.GetData(), List.Quads.Num() * sizeof(FKspFxQuad)));
	Pass->VS.RelativeToClip = FMatrix44f(View.ViewMatrices.GetTranslatedViewMatrix() * View.ViewMatrices.GetViewToClipNoAA());
	Pass->PS.SceneTextures = Inputs.SceneTextures;
	Pass->PS.MainTexSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
	const FVector2f Scale(FVector2f(DepthRect.Size()) / FVector2f(Canvas.ViewRect.Size()));
	Pass->PS.ToDepth = FVector4f(Scale.X, Scale.Y, DepthRect.Min.X - Canvas.ViewRect.Min.X * Scale.X, DepthRect.Min.Y - Canvas.ViewRect.Min.Y * Scale.Y);
	Pass->PS.LastDepth = DepthRect.Max - FIntPoint(1, 1);
	const FVector ToSea = List.OceanCentre + ToRelative;
	Pass->PS.Ocean = FVector4f(FVector3f(ToSea), List.OceanRadius > 0.0 ? float(ToSea.SizeSquared() - FMath::Square(List.OceanRadius)) : 0.0f);
	Pass->RenderTargets[0] = FRenderTargetBinding(Canvas.Texture, ERenderTargetLoadAction::ELoad);

	GraphBuilder.AddPass(RDG_EVENT_NAME("KspParticlesDraw"), Pass, ERDGPassFlags::Raster,
		[Pass, Shaders, ToRelative, Rect = Canvas.ViewRect, Held = Drawn, Smoke = SmokeLook](FRDGAsyncTask, FRHICommandList& RHICmdList)
	{
		RHICmdList.SetViewport(float(Rect.Min.X), float(Rect.Min.Y), 0.0f, float(Rect.Max.X), float(Rect.Max.Y), 1.0f);
		const TShaderMapRef<FKspFxVS> VertexShader(Shaders);
		FGraphicsPipelineStateInitializer State;
		RHICmdList.ApplyCachedRenderTargets(State);
		State.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();   // Cull Off
		State.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();   // the shader compares with the scene's depth
		State.PrimitiveType = PT_TriangleList;
		State.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
		State.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
		int32 Set = INDEX_NONE;
		for (const FKspFxBatch& Batch : Held->Batches)
		{
			FRHIShaderResourceView* Texture = Batch.Texture ? Batch.Texture->View.GetReference() : nullptr;
			if (!Texture || Batch.Num <= 0)
			{
				continue;
			}
			FKspFxPS::FPermutationDomain Which;
			Which.Set<FKspFxPS::FSoft>(Batch.Blend == EKspFxBlend::AdditiveSoft);
			const TShaderMapRef<FKspFxPS> PixelShader(Shaders, Which);
			if (Set != int32(Batch.Blend))
			{
				// the game writes no alpha (ColorMask RGB)
				State.BlendState = Batch.Blend == EKspFxBlend::Additive ? TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_One>::GetRHI()
					: Batch.Blend == EKspFxBlend::Alpha ? TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI()
					: Batch.Blend == EKspFxBlend::Premultiplied ? TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI()
														: TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceColor>::GetRHI();
				State.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				SetGraphicsPipelineState(RHICmdList, State, 0);
				Set = int32(Batch.Blend);
			}
			FKspFxVS::FParameters VS = Pass->VS;
			VS.FirstQuad = Batch.First;
			VS.Base = FVector3f(Batch.Base + ToRelative);
			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), VS);
			FKspFxPS::FParameters PS = Pass->PS;
			PS.MainTex = Texture;
			PS.Tint = FVector4f(Batch.Tint);
			const bool bSmoke = Batch.Blend == EKspFxBlend::Alpha;
			PS.InvFade = bSmoke ? Batch.InvFade : 0.0f;
			PS.Density = bSmoke ? Smoke.Density : 1.0f;
			PS.Lift = bSmoke ? Smoke.Lift : 1.0f;
			PS.Premultiplied = Batch.Blend == EKspFxBlend::Premultiplied ? 1 : 0;
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PS);
			RHICmdList.SetStreamSource(0, nullptr, 0);
			RHICmdList.DrawPrimitive(0, 2, Batch.Num);
		}
	});

	if (bLinear)
	{
		Convert(Canvas, Picture, false);
	}
	if (Inputs.OverrideOutput.IsValid())
	{
		// the last pass of the view has to end in the view's own target
		AddDrawTexturePass(GraphBuilder, View, Picture, Inputs.OverrideOutput);
		return Inputs.OverrideOutput;
	}
	return Picture;
}
