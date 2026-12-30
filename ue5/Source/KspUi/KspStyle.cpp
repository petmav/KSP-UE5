#include "KspStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"

namespace
{
	const FLinearColor Fill(0.030f, 0.040f, 0.055f, 0.97f);
	const FLinearColor Inner(0.012f, 0.017f, 0.025f, 1.0f);
	const FLinearColor Edge(0.16f, 0.22f, 0.30f, 1.0f);
	const FLinearColor Face(0.070f, 0.100f, 0.140f, 1.0f);
	const FLinearColor Over(0.130f, 0.190f, 0.270f, 1.0f);
	const FLinearColor Down(0.040f, 0.060f, 0.085f, 1.0f);
	const FLinearColor Bright(0.55f, 0.72f, 0.90f, 1.0f);

	FSlateRoundedBoxBrush Rounded(const FLinearColor& Colour, const FLinearColor& EdgeColour, float Radius = 4.0f)
	{
		return FSlateRoundedBoxBrush(Colour, Radius, EdgeColour, 1.0f);
	}
}

namespace KspStyle
{
	FLinearColor Dim() { return FLinearColor(0.0f, 0.0f, 0.0f, 0.5f); }
	FLinearColor Backdrop() { return FLinearColor(0.004f, 0.006f, 0.011f, 1.0f); }
	FLinearColor TitleText() { return Bright; }
	FLinearColor Text() { return FLinearColor(0.85f, 0.87f, 0.90f); }
	FLinearColor MutedText() { return FLinearColor(0.42f, 0.47f, 0.55f); }

	const FSlateBrush* Window()
	{
		static const FSlateRoundedBoxBrush Brush = Rounded(Fill, Edge, 6.0f);
		return &Brush;
	}

	const FSlateBrush* Box()
	{
		static const FSlateRoundedBoxBrush Brush = Rounded(Inner, Edge);
		return &Brush;
	}

	const FButtonStyle& Button()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(Rounded(Face, Edge))
			.SetHovered(Rounded(Over, Bright))
			.SetPressed(Rounded(Down, Bright))
			.SetDisabled(Rounded(Inner, Down))
			.SetNormalForeground(FSlateColor(Text()))
			.SetHoveredForeground(FSlateColor(FLinearColor::White))
			.SetPressedForeground(FSlateColor(FLinearColor::White))
			.SetDisabledForeground(FSlateColor(MutedText()))
			.SetNormalPadding(FMargin(0.0f))
			.SetPressedPadding(FMargin(0.0f, 1.0f, 0.0f, 0.0f));
		return Style;
	}

	const FCheckBoxStyle& CheckBox()
	{
		static const FCheckBoxStyle Style = []
		{
			// the engine's marks on this style's boxes
			FCheckBoxStyle Made = FCoreStyle::Get().GetWidgetStyle<FCheckBoxStyle>("Checkbox");
			Made.SetForegroundColor(FSlateColor(Text()));
			Made.SetBorderBackgroundColor(FSlateColor(Edge));
			return Made;
		}();
		return Style;
	}

	const FSliderStyle& Slider()
	{
		static const FSliderStyle Style = FSliderStyle()
			.SetNormalBarImage(Rounded(Inner, Edge, 2.0f))
			.SetHoveredBarImage(Rounded(Inner, Bright, 2.0f))
			.SetNormalThumbImage(FSlateRoundedBoxBrush(Bright, 3.0f, FVector2f(10.0f, 16.0f)))
			.SetHoveredThumbImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.0f, FVector2f(10.0f, 16.0f)))
			.SetBarThickness(6.0f);
		return Style;
	}

	const FScrollBarStyle& ScrollBar()
	{
		static const FScrollBarStyle Style = FScrollBarStyle()
			.SetNormalThumbImage(Rounded(Face, Edge))
			.SetHoveredThumbImage(Rounded(Over, Bright))
			.SetDraggedThumbImage(Rounded(Down, Bright))
			.SetVerticalBackgroundImage(Rounded(Inner, Down, 2.0f))
			.SetHorizontalBackgroundImage(Rounded(Inner, Down, 2.0f));
		return Style;
	}

	const FEditableTextBoxStyle& TextField()
	{
		static const FEditableTextBoxStyle Style = []
		{
			FEditableTextBoxStyle Made = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			Made.SetBackgroundImageNormal(Rounded(Inner, Edge));
			Made.SetBackgroundImageHovered(Rounded(Inner, Bright));
			Made.SetBackgroundImageFocused(Rounded(Inner, Bright));
			Made.SetBackgroundImageReadOnly(Rounded(Inner, Down));
			Made.SetBackgroundColor(FSlateColor(FLinearColor::White));
			Made.SetForegroundColor(FSlateColor(Text()));
			return Made;
		}();
		return Style;
	}
}
