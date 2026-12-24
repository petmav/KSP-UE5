#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SButton;

/** One button of a panel. Id is what the click reports ("verb:rest", KspCareerPanels.h). */
struct FKspPanelButton
{
	FString Id;
	FString Label;
	bool bEnabled = true;
	/** Why it cannot be pressed (tooltip, and shown beside a disabled row button). */
	FString Reason;

	bool operator==(const FKspPanelButton&) const = default;
};

struct FKspPanelRow
{
	FString Text;
	FString Detail;
	TArray<FKspPanelButton> Buttons;

	bool operator==(const FKspPanelRow&) const = default;
};

/**
 * What a career window shows, as data: built by plain functions from core's values (KspCareerPanels.h), so that what is enabled and what is
 * written can be tested without a world, and drawn by SKspPanel.
 */
struct FKspPanel
{
	FString Title;
	FString Message;
	TArray<FKspPanelButton> Tabs;
	TArray<FKspPanelRow> Rows;
	TArray<FKspPanelButton> Footer;
	bool bTextEntry = false;
	FString TextHint;
	/** The text entry's value at the last rebuild. */
	FString Text;

	bool operator==(const FKspPanel&) const = default;

	/** The button of this id (tabs, rows, footer); null when there is none. */
	KSPUI_API const FKspPanelButton* Find(const FString& Id) const;
};

enum class EKspPanelPlace : uint8
{
	/** A window in the middle of the screen. */
	Window,
	/** The bar along the top: title, message and the tabs in one line. */
	Bar
};

DECLARE_DELEGATE_OneParam(FKspPanelClicked, const FString&);
DECLARE_DELEGATE_OneParam(FKspPanelText, const FString&);

/** A career window or the space center's bar in Slate's plain style with the game's font (the dialog skin's art is not extracted). */
class KSPUI_API SKspPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspPanel) : _Place(EKspPanelPlace::Window) {}
		SLATE_ARGUMENT(EKspPanelPlace, Place)
		/** Where the list starts (GetScroll of the panel this one replaces). */
		SLATE_ARGUMENT_DEFAULT(float, Scroll) = 0.0f;
		SLATE_EVENT(FKspPanelClicked, OnClicked)
		SLATE_EVENT(FKspPanelText, OnText)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FKspPanel& InPanel, const FKspHudAssets& Assets);

	const FKspPanel& GetPanel() const { return Panel; }
	/** Presses the button with this id as a click does; false when there is none or it is disabled. */
	bool Press(const FString& Id);
	/** The pointer is over the drawn box (not the screen around it). */
	bool IsPointerOver() const;
	/** How far the list is scrolled down. */
	float GetScroll() const;

private:
	TSharedRef<SWidget> MakeButton(const FKspPanelButton& Button, const FKspHudAssets& Assets);

	FKspPanel Panel;
	FKspPanelClicked OnClicked;
	FKspPanelText OnText;
	TSharedPtr<SWidget> Box;
	TSharedPtr<class SScrollBox> List;
	TMap<FString, TSharedPtr<SButton>> Widgets;
};
