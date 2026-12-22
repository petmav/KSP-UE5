#include "KspNavball.h"

#include "Framework/Application/SlateApplication.h"
#include "KspHudAssets.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace
{
	/** Draws triangles in the widget's local space. Brush null: untextured. */
	void Draw(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FSlateBrush* Brush, TConstArrayView<FVector2f> Points,
		TConstArrayView<FVector2f> Uv, const TArray<SlateIndex>& Indices, FColor Color)
	{
		if (Indices.IsEmpty() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
			Brush ? *Brush : *FCoreStyle::Get().GetBrush("WhiteBrush"));
		const FSlateRenderTransform& Transform = Geometry.ToPaintGeometry().GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(Points.Num());
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Points[I], Uv.IsValidIndex(I) ? Uv[I] : FVector2f::ZeroVector, Color));
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
	}

	/** A mesh turned by Rotation, its x / y put at Centre scaled by PixelsPerUnit; only triangles facing the viewer (+z). */
	void DrawMesh(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FKspHudMesh& Mesh, const FQuat4f& Rotation,
		const FVector2f& Centre, float PixelsPerUnit, FColor Color, bool bSphere)
	{
		TArray<FVector2f> Points, Uv;
		TArray<FVector3f> Turned;
		TArray<SlateIndex> Indices;
		Points.Reserve(Mesh.Positions.Num());
		Uv.Reserve(Mesh.Positions.Num());
		Turned.Reserve(Mesh.Positions.Num());
		for (int32 I = 0; I < Mesh.Positions.Num(); ++I)
		{
			const FVector3f P = Rotation.RotateVector(Mesh.Positions[I] * Mesh.Scale);
			Turned.Add(P);
			Points.Add(Centre + FVector2f(P.X, -P.Y) * PixelsPerUnit);
			// the extraction keeps Unity's UVs and row order (ue5/Tools/README.md "Conventions")
			Uv.Add(Mesh.Uv[I] * Mesh.UvScale + Mesh.UvOffset);
		}
		for (int32 K = 0; K + 2 < Mesh.Indices.Num(); K += 3)
		{
			const uint32 A = Mesh.Indices[K], B = Mesh.Indices[K + 1], C = Mesh.Indices[K + 2];
			if (!bSphere || (Turned[A] + Turned[B] + Turned[C]).Z > 0.0f)
			{
				Indices.Add(A);
				Indices.Add(B);
				Indices.Add(C);
			}
		}
		Draw(Out, Layer, Geometry, Mesh.Texture, Points, Uv, Indices, Color);
	}

	void DrawDisc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Centre, float Radius, FColor Color)
	{
		constexpr int32 Segments = 64;
		TArray<FVector2f> Points{ Centre };
		TArray<SlateIndex> Indices;
		for (int32 I = 0; I <= Segments; ++I)
		{
			const float A = 2.0f * UE_PI * float(I) / float(Segments);
			Points.Add(Centre + FVector2f(FMath::Cos(A), FMath::Sin(A)) * Radius);
			if (I < Segments)
			{
				Indices.Append({ 0, SlateIndex(I + 1), SlateIndex(I + 2) });
			}
		}
		Draw(Out, Layer, Geometry, nullptr, Points, {}, Indices, Color);
	}
}

void SKspNavball::SetView(const FKspNavballView& InView)
{
	View = InView;
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SKspNavball::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bEnabled) const
{
	if (!View.bValid)
	{
		return Layer;
	}
	const FVector2f Size = FVector2f(Geometry.GetLocalSize());
	const FVector2f Centre = Size * 0.5f;
	const float Radius = 0.5f * FMath::Min(Size.X, Size.Y);

	const FKspHudMesh* Sphere = Assets ? Assets->Navball() : nullptr;
	if (Sphere && Sphere->Texture)
	{
		float Extent = 0.0f;
		for (const FVector3f& P : Sphere->Positions)
		{
			Extent = FMath::Max(Extent, (P * Sphere->Scale).Size());
		}
		DrawMesh(Out, Layer, Geometry, *Sphere, View.Rotation, Centre, Extent > 0.0f ? Radius / Extent : 0.0f, FColor::White, true);
	}
	else
	{
		DrawDisc(Out, Layer, Geometry, Centre, Radius, FColor(60, 60, 60, 230));
	}

	// markers: core's position on the unit ball (its length is NavBall's vectorUnitScale), core's activity and opacity
	static const TCHAR* const Labels[KspMarker::Count] = { TEXT("PRO"), TEXT("RET"), TEXT("NML"), TEXT("ANT"), TEXT("RIN"), TEXT("ROUT"),
		TEXT("TGT"), TEXT("ATGT") };
	for (int32 I = 0; I < KspMarker::Count; ++I)
	{
		const FKspNavMarker& Marker = View.Markers[I];
		if (!Marker.bActive)
		{
			continue;
		}
		const FVector3f Direction = Marker.LocalPosition.GetSafeNormal();
		const FVector2f At = Centre + FVector2f(Direction.X, -Direction.Y) * Radius;
		const uint8 Alpha = uint8(FMath::Clamp(Marker.Opacity, 0.0f, 1.0f) * 255.0f);
		const FKspHudMesh* Mesh = Assets ? Assets->Marker(I) : nullptr;
		if (Mesh && Mesh->Texture)
		{
			float Extent = 0.0f;
			for (const FVector3f& P : Mesh->Positions)
			{
				Extent = FMath::Max(Extent, FVector2f(P.X * Mesh->Scale.X, P.Y * Mesh->Scale.Y).GetAbsMax());
			}
			// ASSUMPTION: a marker is 1/6 of the ball's radius across (the prefab's scales are relative to a canvas that is not extracted)
			DrawMesh(Out, Layer + 1, Geometry, *Mesh, FQuat4f::Identity, At, Extent > 0.0f ? Radius / 6.0f / Extent : 0.0f, FColor(255, 255, 255, Alpha),
				false);
		}
		else
		{
			DrawDisc(Out, Layer + 1, Geometry, At, 5.0f, FColor(255, 220, 0, Alpha));
			FSlateDrawElement::MakeText(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2f(40.0f, 14.0f), FSlateLayoutTransform(At + FVector2f(6.0f, -7.0f))),
				FString(Labels[I]), FCoreStyle::GetDefaultFontStyle("Regular", 8), ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, Alpha / 255.0f));
		}
	}
	return Layer + 3;
}
