#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"

/**
 * The shell's one window style: its own flat look (slate blue-grey boxes with a thin edge), not a copy of KSP's dialog skin. Screens take
 * the colours, brushes and widget styles from here instead of keeping their own. The styles live as long as the module.
 */
namespace KspStyle
{
	/** Behind a dialog: the scene, dimmed. */
	KSPUI_API FLinearColor Dim();
	/** A screen that hides the scene (main menu, loading screen). */
	KSPUI_API FLinearColor Backdrop();
	KSPUI_API FLinearColor TitleText();
	KSPUI_API FLinearColor Text();
	KSPUI_API FLinearColor MutedText();

	/** A window's frame: filled, with an edge. */
	KSPUI_API const FSlateBrush* Window();
	/** A box inside a window. */
	KSPUI_API const FSlateBrush* Box();

	KSPUI_API const FButtonStyle& Button();
	KSPUI_API const FCheckBoxStyle& CheckBox();
	KSPUI_API const FSliderStyle& Slider();
	KSPUI_API const FScrollBarStyle& ScrollBar();
	KSPUI_API const FEditableTextBoxStyle& TextField();
}
