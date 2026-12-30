#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Widgets/SLeafWidget.h"

/**
 * A wrapped text with the TextMeshPro tags KSP's localisation puts into it (WP-UE-57): <color=name|#rrggbb[aa]> and <b>. Any other tag
 * (size, i, sprite) is left out and its text kept. Line breaks are '\n'.
 */
class KSPUI_API SKspRichText : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SKspRichText) : _Width(400.0f), _Color(FLinearColor::White) {}
		SLATE_ARGUMENT(FString, Text)
		/** The text wraps at this width, in Slate units. */
		SLATE_ARGUMENT(float, Width)
		SLATE_ARGUMENT(FSlateFontInfo, Font)
		SLATE_ARGUMENT(FSlateFontInfo, BoldFont)
		SLATE_ARGUMENT(FLinearColor, Color)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	/** Lays the text out again when it differs from the one shown. */
	void SetText(const FString& InText);
	/** The text as drawn: the tags gone. */
	FString PlainText() const;
	/** The colour of the run that holds this text, for tests. */
	bool ColorOf(const FString& Part, FLinearColor& Out) const;

	/** A colour as Unity writes it in a tag; false for a name it does not know. */
	static bool ParseColor(const FString& Value, FLinearColor& Out);

	virtual FVector2D ComputeDesiredSize(float LayoutScale) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	struct FRun
	{
		FString Text;
		FLinearColor Color;
		bool bBold = false;
		FVector2f At = FVector2f::ZeroVector;
	};

	void Layout();

	FString Raw;
	float Width = 400.0f;
	FSlateFontInfo Font, BoldFont;
	FLinearColor Color = FLinearColor::White;
	TArray<FRun> Runs;
	FVector2D Size = FVector2D::ZeroVector;
};
