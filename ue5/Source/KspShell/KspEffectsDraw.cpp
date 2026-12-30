// The drawing half of the effects (WP-UE-16e): every live particle as a billboard in one list, which KspFxRender draws onto the tone mapped
// picture with the game's own blend functions. Order as Unity's: by material queue, then the systems from far to near.
#include "KspEffectsView.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "KspPartAssets.h"
#include "KspSim.h"
#include "KspTexture.h"
#include "Misc/App.h"
#include "Misc/Paths.h"

static TAutoConsoleVariable<int32> CVarKspEffects(TEXT("ksp.Effects"), 1, TEXT("0: flames, smoke and sparks are simulated but not drawn."));

// The game's own smoke trail is a faint grey (about .025 of cover per layer). Unreal's tone curve shows a sunlit surface of grey c at about
// 1 - (1 - c)^2, so smoke in the game's display values looks dirty beside it.
static TAutoConsoleVariable<float> CVarKspSmokeDensity(TEXT("ksp.SmokeDensity"), 6.0f,
	TEXT("Smoke covers as if there were this many times the game's particles. 1: as the game. 6: chosen by eye, a trail that can be seen."));
static TAutoConsoleVariable<float> CVarKspSmokeLift(TEXT("ksp.SmokeLift"), 2.0f,
	TEXT("In sunlight a smoke colour c becomes 1 - (1 - c) ^ this, as Unreal's tone curve lifts the surfaces around it. 1: as the game."));

namespace
{
	/** The blend of a material by the name of its Unity shader. */
	EKspFxBlend BlendOf(const FString& Shader)
	{
		return Shader.Contains(TEXT("Premultiply")) ? EKspFxBlend::Premultiplied : Shader.Contains(TEXT("Additive (Soft)")) ? EKspFxBlend::AdditiveSoft : Shader.Contains(TEXT("Additive")) ? EKspFxBlend::Additive : EKspFxBlend::Alpha;
	}

	/** The colour gradient of KSPParticleEmitter.SetupProperties: five keys at 0, .25, .5, .75, 1. */
	FLinearColor PlumeColor(const FKspEffectModel& M, float T)
	{
		const float X = FMath::Clamp(T, 0.0f, 1.0f) * 4.0f;
		const int32 K = FMath::Min(3, int32(X));
		return FMath::Lerp(M.ColorAnimation[K], M.ColorAnimation[K + 1], X - K);
	}

	/** Tile of a sheet, its frames left to right from the top row; v = 0 is the bottom, as Unity's. The corner and size of the area. */
	void TileArea(int32 Tile, int32 TilesX, int32 TilesY, const FVector2D& Scale, const FVector2D& Offset, FKspFxQuad& Out)
	{
		const FVector2D Cell(1.0 / TilesX, 1.0 / TilesY);
		const FVector2D Corner((Tile % TilesX) * Cell.X, 1.0 - (Tile / TilesX + 1) * Cell.Y);
		Out.Uv = FVector2f(Corner * Scale + Offset);
		Out.UvSize = FVector2f(Cell * Scale);
	}
}

void UKspEffectsView::AddBatch(int32 First, const FVector& Base, UTexture2D* Texture, const FString& Shader, const FLinearColor& Tint, int32 Queue, float InvFade)
{
	if (List->Quads.Num() == First)
	{
		return;
	}
	TSharedPtr<const FKspFxTexture, ESPMode::ThreadSafe>* View = TextureViews.Find(Texture);
	if (!View && FApp::CanEverRender())
	{
		View = &TextureViews.Add(Texture, FKspFxTexture::Make(Texture));
	}
	FKspFxBatch& Batch = List->Batches.AddDefaulted_GetRef();
	Batch.Base = Base;
	Batch.Texture = View ? *View : nullptr;
	Batch.Source = Texture;
	Batch.Tint = Tint;
	Batch.Blend = BlendOf(Shader);
	Batch.Queue = Queue;
	Batch.InvFade = InvFade / float(FKspAxis::CmPerMetre);
	Batch.First = First;
	Batch.Num = List->Quads.Num() - First;
	FBox3f Bounds(ForceInit);
	for (int32 I = First; I < List->Quads.Num(); ++I)
	{
		const FKspFxQuad& Q = List->Quads[I];
		const FVector3f Half = Q.Right.GetAbs() + Q.Top.GetAbs();
		Bounds += FBox3f(Q.Centre - Half, Q.Centre + Half);
	}
	Batch.Middle = Base + FVector(Bounds.GetCenter());
}

void UKspEffectsView::Submit(UWorld* World, const FKspEffectsFrame& Frame)
{
	if (!World)
	{
		return;
	}
	List->Sort(Frame.Camera.GetLocation());
	List->OceanCentre = Frame.OceanCentre;
	List->OceanRadius = Frame.OceanRadius;
	SmokeSun = Frame.bGameLight ? 0.0f : Frame.SunFactor;
	if (!Renderer && FApp::CanEverRender())
	{
		Renderer = FSceneViewExtensions::NewExtension<FKspFxViewExtension>(World);
	}
	Resubmit();
}

FKspFxSmokeLook UKspEffectsView::SmokeLook() const
{
	FKspFxSmokeLook Look;
	Look.Density = FMath::Max(0.0f, CVarKspSmokeDensity.GetValueOnGameThread());
	Look.Lift = FMath::Lerp(1.0f, FMath::Max(0.0f, CVarKspSmokeLift.GetValueOnGameThread()), SmokeSun);
	return Look;
}

void UKspEffectsView::Resubmit()
{
	if (!Renderer)
	{
		return;
	}
	Renderer->Submit(CVarKspEffects.GetValueOnGameThread() != 0 ? List : nullptr, SmokeLook());
}

void UKspEffectsView::DrawPlume(const FKspPlume& Plume, const FKspEffectsFrame& Frame, UKspPartAssets& Assets)
{
	if (!Plume.Model || Plume.Particles.IsEmpty() || Frame.bHidden)
	{
		return;
	}
	const FKspEffectModel& M = *Plume.Model;
	UTexture2D* Texture = Assets.GetTexture(M.Texture, false);
	if (!Texture)
	{
		Warn(TEXT("texture|") + M.Texture, FString::Printf(TEXT("particle texture '%s' is not in the game data: nothing is drawn"), *M.Texture));
		return;
	}
	const FVector Base = Plume.Emitter.GetLocation();
	const FVector Eye = Frame.Camera.GetLocation();
	const FQuat View = Frame.Camera.GetRotation();
	const FVector Up = (Base + Frame.Origin).GetSafeNormal();
	const double SizePerDistance = double(M.MaxParticleSize) * 2.0 * FMath::Tan(FMath::DegreesToRadians(Frame.VerticalFovDegrees) * 0.5);
	const int32 Tiles = M.TileX * M.TileY;
	const int32 First = List->Quads.Num();
	for (const FKspParticle& P : Plume.Particles)
	{
		const float T = P.Age / P.Life;
		const FVector Centre = M.bUseWorldSpace ? P.Position - Frame.Origin : Plume.Emitter.TransformPosition(FKspAxis::PositionToUe(P.Position));
		// SizeOverLifetime: an ease-in-out from 1 to (1 + sizeGrow) ^ the middle of the energy range
		const float Grow = M.SizeGrow == 0.0f ? 1.0f
			: FMath::Lerp(1.0f, FMath::Pow(1.0f + M.SizeGrow, 0.5f * (Plume.State.MinEnergy + Plume.State.MaxEnergy)), FMath::SmoothStep(0.0f, 1.0f, T));
		double Size = double(P.Size) * Grow * FKspAxis::CmPerMetre;
		if (M.MaxParticleSize > 0.0f)
		{
			Size = FMath::Min(Size, SizePerDistance * FVector::Dist(Eye, Centre));
		}
		FVector Right = View.GetRightVector(), Top = View.GetUpVector();
		double HalfRight = 0.5 * Size, HalfTop = 0.5 * Size;
		if (M.RenderMode == 3)   // stretched along the velocity
		{
			const FVector Velocity = M.bUseWorldSpace ? P.Velocity : Plume.Emitter.TransformVectorNoScale(FKspAxis::PositionToUe(P.Velocity));
			Top = Velocity.GetSafeNormal();
			Right = FVector::CrossProduct(Top, Centre - Eye).GetSafeNormal();
			HalfTop = 0.5 * (Size * M.LengthScale + Velocity.Size() * M.VelocityScale);
		}
		else
		{
			if (M.RenderMode == 4)   // horizontal billboard: in the plane of the ground
			{
				Up.FindBestAxisVectors(Right, Top);
			}
			else if (M.RenderMode == 5)   // vertical billboard
			{
				Top = Up;
				Right = FVector::CrossProduct(Top, Centre - Eye).GetSafeNormal();
			}
			const FQuat Spin(FVector::CrossProduct(Right, Top).GetSafeNormal(), FMath::DegreesToRadians(P.Rotation));
			Right = Spin.RotateVector(Right);
			Top = Spin.RotateVector(Top);
		}
		FKspFxQuad& Q = List->Quads.AddDefaulted_GetRef();
		Q.Centre = FVector3f(Centre - Base);
		Q.Right = FVector3f(Right * HalfRight);
		Q.Top = FVector3f(Top * HalfTop);
		TileArea(Tiles > 1 ? FMath::Clamp(int32(T * Tiles), 0, Tiles - 1) : 0, M.TileX, M.TileY, M.TextureScale, M.TextureOffset, Q);
		FLinearColor Color(M.Color.R, M.Color.G, M.Color.B, M.bDoesAnimateColor ? 1.0f : M.Color.A);
		if (M.bDoesAnimateColor)
		{
			Color *= PlumeColor(M, T);
		}
		Q.Color = Color.ToFColor(false);
	}
	AddBatch(First, Base, Texture, M.Shader, M.Tint, 3000, 1.0f);
}

UTexture2D* UKspEffectsView::GetFxTexture(const FString& File)
{
	TObjectPtr<UTexture2D>& Texture = FxTextures.FindOrAdd(File);
	if (!Texture)
	{
		Texture = KspTexture::LoadFile(File, true, TA_Wrap, TA_Wrap);
	}
	if (!Texture)
	{
		Warn(File, FString::Printf(TEXT("particle texture %s cannot be read: nothing is drawn"), *File));
	}
	return Texture;
}

void UKspEffectsView::DrawGlow(const FKspGuestGlow& Glow, const FKspEffectsFrame& Frame)
{
	if (Frame.bHidden)
	{
		return;
	}
	if (UTexture2D* Texture = GetFxTexture(Glow.Texture))
	{
		const int32 First = List->Quads.Num();
		FKspFxQuad& Q = List->Quads.AddDefaulted_GetRef();
		Q.Centre = FVector3f::ZeroVector;
		Q.Right = FVector3f(Glow.Right);
		Q.Top = FVector3f(Glow.Top);
		Q.Uv = FVector2f::ZeroVector;
		Q.UvSize = FVector2f(1.0f, 1.0f);
		Q.Color = FColor::White;
		AddBatch(First, Glow.Location, Texture, Glow.Shader, FLinearColor::White, Glow.Queue, 0.0f);
	}
}

void UKspEffectsView::DrawSystem(const FKspLegacySystem& System, const FKspEffectsFrame& Frame)
{
	const double Before = FPlatformTime::Seconds();
	const FKspParticleDef& Def = *System.Def;
	const int32 Count = System.Sim.Particles.Num();
	if (Count == 0 || !System.bRendererOn || Frame.bHidden)
	{
		return;
	}
	if (Def.Material.Texture.IsEmpty())
	{
		Warn(Def.Prefab, FString::Printf(TEXT("prefab %s has no particle texture: nothing is drawn"), *Def.Prefab));
		return;
	}
	UTexture2D* Texture = GetFxTexture(FPaths::Combine(System.Directory.IsEmpty() ? Library->GetDirectory() : System.Directory, Def.Material.Texture));
	if (!Texture)
	{
		return;
	}

	const FVector Base = System.Location;
	const FVector Eye = Frame.Camera.GetLocation();
	const FVector ViewRight = Frame.Camera.GetRotation().GetRightVector(), ViewUp = Frame.Camera.GetRotation().GetUpVector();
	const double SizePerDistance = double(Def.MaxParticleSize) * 2.0 * FMath::Tan(FMath::DegreesToRadians(Frame.VerticalFovDegrees) * 0.5);

	// back to front for the systems that sort by distance
	TArray<TPair<double, int32>> Order;
	Order.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector Centre = System.Sim.PositionOf(System.Sim.Particles[I], System.Step) - Frame.Origin;
		Order.Emplace(Def.SortMode == 1 ? -FVector::DistSquared(Eye, Centre) : 0.0, I);
	}
	if (Def.SortMode == 1)
	{
		Order.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	}
	const int32 First = List->Quads.Num();
	for (const TPair<double, int32>& At : Order)
	{
		const FKspShurikenParticle& P = System.Sim.Particles[At.Value];
		const FVector Centre = System.Sim.PositionOf(P, System.Step) - Frame.Origin;
		FVector2D Size = System.Sim.SizeOf(P, System.Step.Scale) * FKspAxis::CmPerMetre;
		if (Def.MaxParticleSize > 0.0f)
		{
			const double Limit = SizePerDistance * FVector::Dist(Eye, Centre);
			const double Largest = FMath::Max(Size.X, Size.Y);
			if (Largest > Limit)
			{
				Size *= Limit / Largest;
			}
		}
		double Sine = 0.0, Cosine = 1.0;
		FMath::SinCos(&Sine, &Cosine, double(P.Rotation));
		FKspFxQuad& Q = List->Quads.AddDefaulted_GetRef();
		Q.Centre = FVector3f(Centre - Base);
		// positive rotation turns the billboard clockwise on the screen
		Q.Right = FVector3f((ViewRight * Cosine - ViewUp * Sine) * (0.5 * Size.X));
		Q.Top = FVector3f((ViewUp * Cosine + ViewRight * Sine) * (0.5 * Size.Y));
		TileArea(System.Sim.FrameOf(P), Def.TilesX, Def.TilesY, Def.Material.Scale, Def.Material.Offset, Q);
		Q.Color = System.Sim.ColorOf(P).ToFColor(false);
	}
	AddBatch(First, Base, Texture, Def.Material.Shader, System.Tint, Def.Material.Queue, Def.Material.InvFade);
	Cost.DrawMs += (FPlatformTime::Seconds() - Before) * 1000.0;
}
