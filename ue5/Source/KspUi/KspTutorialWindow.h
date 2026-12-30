#pragma once

#include "CoreMinimal.h"
#include "KspTutorial.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SButton;
class SConstraintCanvas;
class SKspRichText;
class SVerticalBox;

/**
 * The lesson's window (WP-UE-57): TutorialScenario's PopupDialog in the skin "KSP window 1": title bar, the instructor's portrait and name,
 * then the page's items in core's order. It sits where MultiOptionDialog.dialogRect puts it and is moved by its title bar
 * (PopupDialog's DragPanel). Nothing in it takes the keyboard. The colours are the skin's (sharedassets0.assets, UISkinDefSO "KSP window 1").
 */
class KSPUI_API SKspTutorialWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspTutorialWindow) {}
		/** A page's button was pressed: the item's index. */
		SLATE_EVENT(TDelegate<void(int32)>, OnPress)
		/** The picture of an image item; null draws an empty box. */
		SLATE_EVENT(TDelegate<const FSlateBrush*(const FString&)>, Picture)
		/** The instructor's camera picture; null when there is none. */
		SLATE_ATTRIBUTE(const FSlateBrush*, Portrait)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);

	/** The frame's window: rebuilt when its serial or its item kinds change, else the live texts and buttons are updated. */
	void Update(const FKspTutorialWindow& Window, const FString& CharacterName);

	bool IsPointerOver() const;
	/** Presses the button of an item as a click does; false when the item is none or disabled. */
	bool Press(int32 Item);
	/** The index of the enabled button with this caption, else of the last enabled button (Next), else INDEX_NONE. */
	int32 FindButton(const FString& Caption = FString()) const;
	/** The texts as drawn, one line per item. */
	FString PlainText() const;
	/** The widget of an item (tests read its geometry). */
	TSharedPtr<SWidget> ItemWidget(int32 Item) const { return ItemWidgets.IsValidIndex(Item) ? ItemWidgets[Item] : nullptr; }
	TSharedPtr<SKspRichText> ItemText(int32 Item) const { return Texts.FindRef(Item); }
	TSharedPtr<SWidget> TitleBar() const { return Title; }
	TSharedPtr<SWidget> Panel() const { return Frame; }
	const FKspTutorialWindow& GetWindow() const { return Shown; }
	/** The window's top left corner in the widget's units, the player's drag included. */
	FVector2D Corner(const FVector2D& Area) const;
	/** A strip at the right of the screen that the window's own place keeps clear of (a drag may go into it); given the area's height. */
	void SetRightKeep(TFunction<float(float)> Keep) { RightKeep = MoveTemp(Keep); }
	/** The player has moved it. */
	FVector2D GetDrag() const { return Drag; }

	virtual void Tick(const FGeometry& Geometry, double Time, float Delta) override;

private:
	void Rebuild(const FString& CharacterName);
	static FString Key(const FKspTutorialWindow& Window);
	FString LineOf(int32 Item) const;

	TSharedPtr<FKspHudAssets> Assets;
	TDelegate<void(int32)> OnPress;
	TDelegate<const FSlateBrush*(const FString&)> Picture;
	TAttribute<const FSlateBrush*> Portrait;
	FKspTutorialWindow Shown;
	FString BuiltKey;
	TFunction<float(float)> RightKeep;
	TSharedPtr<SConstraintCanvas> Canvas;
	TSharedPtr<SBorder> Frame;
	TSharedPtr<SWidget> Title;
	TSharedPtr<SVerticalBox> Body;
	TArray<TSharedPtr<SWidget>> ItemWidgets;
	TMap<int32, TSharedPtr<SKspRichText>> Texts;
	TMap<int32, TSharedPtr<SButton>> Buttons;
	TArray<TSharedPtr<FSlateBrush>> ImageBrushes;
	FVector2D Drag = FVector2D::ZeroVector;
	FVector2D Area = FVector2D(1280.0, 720.0);
	bool bDragging = false;
	FVector2D DragStart = FVector2D::ZeroVector, DragAtStart = FVector2D::ZeroVector;
};
