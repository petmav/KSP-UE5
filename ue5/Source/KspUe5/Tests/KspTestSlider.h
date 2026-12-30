// A click on a slider of a part window, for the tests (WP-UE-48, shared with the editor's since WP-UE-62).
#pragma once

#include "CoreMinimal.h"
#include "Input/Events.h"
#include "KspPartWindow.h"
#include "Layout/ArrangedChildren.h"

namespace KspTestSlider
{
	inline bool GeometryOf(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const SWidget* Target, FGeometry& Out)
	{
		if (&Widget.Get() == Target)
		{
			Out = Geometry;
			return true;
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 I = 0; I < Children.Num(); ++I)
		{
			if (GeometryOf(Children[I].Widget, Children[I].Geometry, Target, Out))
			{
				return true;
			}
		}
		return false;
	}

	/** A left click on a slider of the window, `Fraction` along it. */
	inline bool ClickSlider(SKspPartWindow& Window, const TSharedPtr<SWidget>& Slider, double Fraction, const FIntPoint& View)
	{
		if (!Slider)
		{
			return false;
		}
		Window.SlatePrepass(1.0f);
		FGeometry Geometry;
		if (!GeometryOf(Window.AsShared(), FGeometry::MakeRoot(FVector2D(View), FSlateLayoutTransform()), Slider.Get(), Geometry))
		{
			return false;
		}
		const FVector2D Local = Geometry.GetLocalSize();
		const FVector2D At = Geometry.LocalToAbsolute(FVector2D(FMath::Clamp(Fraction * Local.X, 0.5, Local.X - 0.5), 0.5 * Local.Y));
		const FPointerEvent Down(0, At, At, TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Slider->OnMouseButtonDown(Geometry, Down);
		Slider->OnMouseButtonUp(Geometry, Down);
		return true;
	}
}
