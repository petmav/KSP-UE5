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

	/** The sprite over the rectangle: its top edge samples the larger v (Unity's convention). */
	void DrawSprite(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FKspHudSprite& Sprite, const FVector2f& Min,
		const FVector2f& Max, FColor Color)
	{
		const FVector2f Points[4] = { Min, FVector2f(Max.X, Min.Y), Max, FVector2f(Min.X, Max.Y) };
		const FVector2f Uv[4] = { FVector2f(Sprite.Uv.Min.X, Sprite.Uv.Max.Y), Sprite.Uv.Max, FVector2f(Sprite.Uv.Max.X, Sprite.Uv.Min.Y),
			Sprite.Uv.Min };
		Draw(Out, Layer, Geometry, Sprite.Texture, MakeArrayView(Points), MakeArrayView(Uv), { 0, 1, 2, 0, 2, 3 }, Color);
	}

	/**
	 * The sphere turned by Rotation, its x / y put at Centre scaled to Radius. Its triangles face inwards (the game looks into it from
	 * the far side), so the half drawn is the one towards +z, seen from inside: the labels read the right way round.
	 */
	void DrawSphere(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FKspHudMesh& Mesh, const FQuat4f& Rotation,
		const FVector2f& Centre, float Radius)
	{
		float Extent = 0.0f;
		for (const FVector3f& P : Mesh.Positions)
		{
			Extent = FMath::Max(Extent, P.Size());
		}
		if (Extent <= 0.0f)
		{
			return;
		}
		TArray<FVector2f> Points;
		TArray<FVector3f> Turned;
		TArray<SlateIndex> Indices;
		Points.Reserve(Mesh.Positions.Num());
		Turned.Reserve(Mesh.Positions.Num());
		for (const FVector3f& Position : Mesh.Positions)
		{
			const FVector3f P = Rotation.RotateVector(Position) / Extent;
			Turned.Add(P);
			Points.Add(Centre + FVector2f(P.X, -P.Y) * Radius);
		}
		for (int32 K = 0; K + 2 < Mesh.Indices.Num(); K += 3)
		{
			const uint32 A = Mesh.Indices[K], B = Mesh.Indices[K + 1], C = Mesh.Indices[K + 2];
			if ((Turned[A] + Turned[B] + Turned[C]).Z > 0.0f)
			{
				Indices.Add(A);
				Indices.Add(B);
				Indices.Add(C);
			}
		}
		// the extraction keeps Unity's UVs and row order (ue5/Tools/README.md "Conventions")
		Draw(Out, Layer, Geometry, Mesh.Texture, Points, Mesh.Uv, Indices, FColor::White);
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

void KspDrawSprite(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FKspHudSprite& Sprite, const FVector2f& Min,
	const FVector2f& Max, FColor Color)
{
	DrawSprite(Out, Layer, Geometry, Sprite, Min, Max, Color);
}

FString KspPlainText(const FString& Rich, FLinearColor& Color)
{
	const int32 At = Rich.Find(TEXT("<color=#"));
	if (At != INDEX_NONE && Rich.Len() >= At + 14)
	{
		Color = FLinearColor(FColor::FromHex(Rich.Mid(At + 8, 6)));
	}
	return KspPlainText(Rich);
}

FString KspPlainText(const FString& Rich)
{
	FString Out;
	Out.Reserve(Rich.Len());
	for (int32 I = 0; I < Rich.Len(); ++I)
	{
		if (Rich[I] == TEXT('<'))
		{
			const int32 End = Rich.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I);
			if (End != INDEX_NONE)
			{
				I = End;
				continue;
			}
		}
		Out.AppendChar(Rich[I]);
	}
	return Out;
}

void SKspNavball::SetView(const FKspNavballView& InView)
{
	View = InView;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SKspNavball::SetWaypoint(const FKspNavWaypoint& InWaypoint, const FKspHudSprite* InSprite)
{
	Waypoint = InWaypoint;
	WaypointSprite = InSprite;
	Invalidate(EInvalidateWidgetReason::Paint);
}

bool SKspNavball::WaypointOffset(FVector2f& Out) const
{
	Out = FVector2f(Waypoint.Position.X, -Waypoint.Position.Y) / 112.0f;
	return View.bValid && Waypoint.bActive && Waypoint.bVisible;
}

bool SKspNavball::MarkerOffset(int32 Index, FVector2f& Out) const
{
	if (Index == KspMarker::Count)
	{
		// core's positions are in navball units: VectorUnitScale 112 is the ball's radius (kspcore_view.h)
		Out = FVector2f(View.ManeuverVector.X, -View.ManeuverVector.Y) / 112.0f;
		return View.bValid && View.bManeuver && View.bManeuverVector;
	}
	if (!View.bValid || Index < 0 || Index > KspMarker::Count || !View.Markers[Index].bActive)
	{
		return false;
	}
	const FVector3f Direction = View.Markers[Index].LocalPosition.GetSafeNormal();
	Out = FVector2f(Direction.X, -Direction.Y);
	return true;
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
		DrawSphere(Out, Layer, Geometry, *Sphere, View.Rotation, Centre, Radius);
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
		FVector2f Offset;
		if (!MarkerOffset(I, Offset))
		{
			continue;
		}
		const FVector2f At = Centre + Offset * Radius;
		const uint8 Alpha = uint8(FMath::Clamp(Marker.Opacity, 0.0f, 1.0f) * 255.0f);
		const FKspHudSprite* Tile = Assets ? Assets->Marker(I) : nullptr;
		if (Tile)
		{
			// ASSUMPTION: a marker's tile is 0.4 of the ball's radius across (the marker objects' prefab scale is not extracted)
			const FVector2f Half(0.2f * Radius, 0.2f * Radius);
			DrawSprite(Out, Layer + 1, Geometry, *Tile, At - Half, At + Half, FColor(255, 255, 255, Alpha));
		}
		else
		{
			DrawDisc(Out, Layer + 1, Geometry, At, 5.0f, FColor(255, 220, 0, Alpha));
			FSlateDrawElement::MakeText(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2f(40.0f, 14.0f), FSlateLayoutTransform(At + FVector2f(6.0f, -7.0f))),
				FString(Labels[I]), FCoreStyle::GetDefaultFontStyle("Regular", 8), ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, Alpha / 255.0f));
		}
	}
	// NavBallBurnVector: the maneuver vector on the ball, or the arrow towards it when it is behind
	auto DrawManeuver = [&](const FVector3f& Local, const FKspHudSprite* Tile, const FQuat4f* Turn)
	{
		// core's positions are in navball units: VectorUnitScale 112 is the ball's radius (kspcore_view.h)
		const FVector2f At = Centre + FVector2f(Local.X, -Local.Y) * (Radius / 112.0f);
		const FVector2f Half(0.2f * Radius, 0.2f * Radius);
		if (!Tile)
		{
			DrawDisc(Out, Layer + 1, Geometry, At, 5.0f, FColor(60, 120, 255, 255));
		}
		else if (!Turn)
		{
			DrawSprite(Out, Layer + 1, Geometry, *Tile, At - Half, At + Half, FColor::White);
		}
		else
		{
			const FVector3f Up3 = Turn->RotateVector(FVector3f(0.0f, 1.0f, 0.0f));
			const FVector2f Up = FVector2f(Up3.X, -Up3.Y).GetSafeNormal();
			const FVector2f Right(-Up.Y, Up.X);
			const FVector2f Points[4] = { At + (Up - Right) * Half.X, At + (Up + Right) * Half.X, At + (Right - Up) * Half.X, At - (Up + Right) * Half.X };
			const FVector2f Uv[4] = { FVector2f(Tile->Uv.Min.X, Tile->Uv.Max.Y), Tile->Uv.Max, FVector2f(Tile->Uv.Max.X, Tile->Uv.Min.Y), Tile->Uv.Min };
			Draw(Out, Layer + 1, Geometry, Tile->Texture, MakeArrayView(Points), MakeArrayView(Uv), { 0, 1, 2, 0, 2, 3 }, FColor::White);
		}
	};
	if (View.bManeuver && View.bManeuverVector)
	{
		DrawManeuver(View.ManeuverVector, Assets ? Assets->ManeuverMarker() : nullptr, nullptr);
	}
	// NavWaypoint.cs: the waypoint's icon in its colour, above the other markers
	if (FVector2f Offset; WaypointOffset(Offset) && WaypointSprite)
	{
		const FVector2f At = Centre + Offset * Radius;
		const FVector2f Half(0.15f * Radius, 0.15f * Radius);
		FColor Tint = Waypoint.Color.ToFColor(true);
		Tint.A = uint8(FMath::Clamp(Waypoint.Opacity, 0.0f, 1.0f) * 255.0f);
		DrawSprite(Out, Layer + 2, Geometry, *WaypointSprite, At - Half, At + Half, Tint);
	}
	if (View.bManeuver && View.bManeuverArrow)
	{
		DrawManeuver(View.ManeuverArrowPosition, Assets ? Assets->ManeuverArrow() : nullptr, &View.ManeuverArrowRotation);
	}
	return Layer + 3;
}

int32 SKspSprite::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
	const FWidgetStyle& Style, bool bEnabled) const
{
	if (Sprite && Sprite->Texture)
	{
		const FBox2f Area = PictureArea(FVector2f(Geometry.GetLocalSize()));
		DrawSprite(Out, Layer, Geometry, *Sprite, Area.Min, Area.Max, FColor::White);
	}
	return Layer + 1;
}

FBox2f SKspSprite::PictureArea(const FVector2f& WidgetSize) const
{
	if (!bWholeCell || !Sprite || Sprite->Cell.X <= 0.0f || Sprite->Cell.Y <= 0.0f)
	{
		return FBox2f(FVector2f::ZeroVector, WidgetSize);
	}
	const FVector2f Scale = WidgetSize / Sprite->Cell;
	return FBox2f(Sprite->Trim * Scale, (Sprite->Trim + Sprite->Size) * Scale);
}

FVector2D SKspSprite::ComputeDesiredSize(float) const
{
	return !Sprite ? FVector2D::ZeroVector : FVector2D(bWholeCell ? Sprite->Cell : Sprite->Size);
}
