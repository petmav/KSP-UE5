#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"

/**
 * The shell's one window style. With the extraction's skin/ (ue5/Tools/extract_menu_assets.py) it is KSP's dialog skin: the sprites and
 * text colours of UISkinManager's default skin "KSP window 7" (UISkinManager.cs:69), and for the menus the window frame of
 * "MainMenuSkin" (MainMenu.guiSkinDef). Without the files it is the shell's own flat look (slate blue-grey boxes with a thin edge).
 * Screens take the colours, brushes and widget styles from here instead of keeping their own. The objects live as long as the module;
 * Load fills them anew, so a pointer a widget holds stays good.
 */
namespace KspStyle
{
	/** Takes the skin of an extraction folder (ue5/GameAssets); a folder without one, or an empty name, gives the flat look. */
	KSPUI_API void Load(const FString& ArtRoot);
	/** True when the game's sprites are in use. */
	KSPUI_API bool HasSkin();

	/** Behind a dialog: the scene, dimmed. */
	KSPUI_API FLinearColor Dim();
	/** A screen that hides the scene (main menu, loading screen); over the main menu's 3D scene it only dims it. */
	KSPUI_API FLinearColor Backdrop();
	/** The main menu's 3D scene is behind the shell's screens (or no longer): Backdrop() is taken when a screen is built. */
	KSPUI_API void SetSceneBehind(bool bBehind);
	KSPUI_API FLinearColor TitleText();
	KSPUI_API FLinearColor Text();
	KSPUI_API FLinearColor MutedText();

	/** A window's frame: filled, with an edge. */
	KSPUI_API const FSlateBrush* Window();
	/** The frame of the main menu's and the pause menu's windows. */
	KSPUI_API const FSlateBrush* MenuWindow();
	/** A box inside a window. */
	KSPUI_API const FSlateBrush* Box();

	KSPUI_API const FButtonStyle& Button();
	KSPUI_API const FCheckBoxStyle& CheckBox();
	KSPUI_API const FSliderStyle& Slider();
	KSPUI_API const FScrollBarStyle& ScrollBar();
	KSPUI_API const FEditableTextBoxStyle& TextField();
}
