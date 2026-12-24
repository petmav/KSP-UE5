// Draws the particles of the effects on the finished picture, in the values the screen shows (WP-UE-16e).
//
// KSP renders in gamma space: its particle shaders write display values and the graphics card adds and multiplies display values. Unreal's
// translucency blends linear light before the tone curve, where a thin layer over a bright background all but disappears. So the
// particles are not translucent meshes here: after the tone curve they are drawn onto the picture with the blend functions of the
// game's own shaders, hidden by the scene's depth and by the ocean (which the game draws with depth write, Unreal without).
#pragma once

#include "CoreMinimal.h"
#include "RHIResources.h"
#include "SceneViewExtension.h"

class UTexture2D;
class UWorld;

/** The blend functions and colour formulas of the game's particle shaders (KspFx.usf). */
enum class EKspFxBlend : uint8
{
	/** KSP/Particles/Additive, Legacy Shaders/Particles/Additive: 2 x vertex x tint x texture, Blend SrcAlpha One. */
	Additive,
	/** ... /Alpha Blended: the same colour, Blend SrcAlpha OneMinusSrcAlpha. */
	Alpha,
	/** ... /Additive (Soft): texture x vertex, times its own alpha, times the tint's rgb, Blend One OneMinusSrcColor. */
	AdditiveSoft,
	/** Legacy Shaders/Particles/Alpha Blended Premultiply: vertex x texture x the vertex's alpha, Blend One OneMinusSrcAlpha; no tint. */
	Premultiplied,
};

/** One billboard, in the layout the shader reads. Centre is relative to the batch's Base; Right and Top are half edges. UE cm. */
struct FKspFxQuad
{
	FVector3f Centre;
	FVector3f Right;
	FVector3f Top;
	/** The corner at -Right -Top, and the size of the texture area. */
	FVector2f Uv;
	FVector2f UvSize;
	/** Unity's Color32: display values, FColor's byte order. */
	FColor Color;
};
static_assert(sizeof(FKspFxQuad) == 56, "KspFx.usf reads this layout");

/** A texture as the shader needs it: the stored bytes, whether or not the texture is marked sRGB. Shared by the batches that use it. */
class KSPFXRENDER_API FKspFxTexture
{
public:
	/** Game thread. The texture has to have its resource (KspTexture::Create makes it) and keep it: no streaming. */
	static TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe> Make(UTexture2D* Texture);

	/** Render thread. Null: the texture has no data. */
	FShaderResourceViewRHIRef View;
};

/** The particles of one system: one draw call. */
struct FKspFxBatch
{
	/** World, UE cm. */
	FVector Base = FVector::ZeroVector;
	/** The middle of the particles' bounds, world: what Unity sorts transparent renderers by. */
	FVector Middle = FVector::ZeroVector;
	TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe> Texture;
	/** The material's texture, for readers on the game thread. */
	TWeakObjectPtr<UTexture2D> Source;
	FLinearColor Tint = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);
	EKspFxBlend Blend = EKspFxBlend::Alpha;
	/** Material.renderQueue: lower ones are drawn first, whatever the distance. */
	int32 Queue = 3000;
	/** Alpha blended only. Soft edges: the layer fades over 1 / InvFade cm in front of what is solid behind it; 0: a hard cut. */
	float InvFade = 0.0f;
	int32 First = 0, Num = 0;
};

/** How the alpha blended particles (the smoke) differ from the game's. 1 and 1: not at all. */
struct FKspFxSmokeLook
{
	/** Each layer covers as much as this many of the game's: alpha becomes 1 - (1 - alpha) ^ Density. */
	float Density = 1.0f;
	/** Each colour channel c becomes 1 - (1 - c) ^ Lift. */
	float Lift = 1.0f;
};

/** Everything the pass draws in one frame. */
struct FKspFxDrawList
{
	TArray<FKspFxQuad> Quads;
	TArray<FKspFxBatch> Batches;
	/** The sea of the body below, world, UE cm: hides what is under it from a camera above it. Radius 0: no sea is drawn. */
	FVector OceanCentre = FVector::ZeroVector;
	double OceanRadius = 0.0;

	/** Unity's order for transparent renderers: the material's queue, then the farthest first. */
	KSPFXRENDER_API void Sort(const FVector& Eye);
};

/** The pass, for every view of one world. */
class FKspFxViewExtension final : public FWorldSceneViewExtension
{
public:
	KSPFXRENDER_API FKspFxViewExtension(const FAutoRegister& AutoRegister, UWorld* World);

	/** Game thread: what the views drawn from now on show. Null: nothing. */
	KSPFXRENDER_API void Submit(TSharedPtr<const FKspFxDrawList, ESPMode::ThreadSafe> List, const FKspFxSmokeLook& Smoke = FKspFxSmokeLook());

	KSPFXRENDER_API virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Callbacks, bool bIsPassEnabled) override;

private:
	FScreenPassTexture Draw(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs) const;

	/** Render thread. */
	TSharedPtr<const FKspFxDrawList, ESPMode::ThreadSafe> Drawn;
	FKspFxSmokeLook SmokeLook;
};
