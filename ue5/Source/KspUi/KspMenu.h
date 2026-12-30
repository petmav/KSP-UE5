#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SButton;

/** One button of a menu panel. */
struct FKspMenuButton
{
	FName Id;
	FString Label;
	bool bEnabled = true;
	/** The column of the panel (PauseMenu.draw puts its buttons in two). */
	int32 Column = 0;
	/** Drawn by the main menu's 3D scene: no button in the panel; Press still takes it. */
	bool bInScene = false;
};

/** What a menu panel shows. */
struct FKspMenuContent
{
	/** The window's title; empty = none. */
	FString Title;
	/** The box under the title (the pause menu's game title). */
	FString SubTitle;
	/** A dialog's message; empty = none. */
	FString Message;
	TArray<FKspMenuButton> Buttons;
	/** The screen behind the panel is opaque (main menu, loading screen) instead of dimmed. */
	bool bOpaque = false;
	/** Over the main menu's 3D scene: nothing dims it and the panel is a small one in the lower right corner. */
	bool bOverScene = false;
	/** A screen of its own in place of the panel and its backdrop (the game's loading screen). */
	TSharedPtr<SWidget> Screen;
};

DECLARE_DELEGATE_OneParam(FKspMenuClicked, FName);

/**
 * A full-screen menu: the main menu, the pause menu, its confirmation dialogs and the loading screen (WP-UE-17).
 *
 * The text is in the extraction's font (FKspHudAssets::Font); frames and buttons are the shell's shared style (KspStyle.h).
 */
class KSPUI_API SKspMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspMenu) {}
		SLATE_EVENT(FKspMenuClicked, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FKspMenuContent& InContent, const FKspHudAssets& Assets);

	const FKspMenuContent& GetContent() const { return Content; }
	/** Presses the button with this id as a click does; false when there is none or it is disabled. */
	bool Press(FName Id);
	/** The button's definition, null when the menu has none of this id. */
	const FKspMenuButton* FindButton(FName Id) const;

private:
	FKspMenuContent Content;
	FKspMenuClicked OnClicked;
	TMap<FName, TSharedPtr<SButton>> Widgets;
};
