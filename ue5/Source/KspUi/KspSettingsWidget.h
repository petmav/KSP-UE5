#pragma once

#include "CoreMinimal.h"
#include "KspSettings.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SButton;
class SSlider;
class STextBlock;

/** What the settings screen shows, read from core by FKspSettingsMenu (KspSettingsMenu.h). */
struct FKspSettingsView
{
	bool bMini = false;
	TArray<FKspSettingsPage> Pages;
	int32 Page = 0;
	TArray<FKspSettingsSection> Sections;
	TArray<FKspSettingsRow> Rows;
	FKspSettingsBinding Binding;
	/** KSPCORE_SETTINGS_POPUP_*, 0 none, with its text. */
	int32 Popup = 0;
	FString PopupText;
	/** The "are you sure" question before Reset. */
	bool bResetAsked = false;
	/** The screen's own texts by name (title, apply, accept, ...). */
	TMap<FName, FString> Labels;

	const FString& Label(const TCHAR* Name) const
	{
		static const FString None;
		const FString* Found = Labels.Find(FName(Name));
		return Found ? *Found : None;
	}
};

/** One thing the player did. Row is a screen-wide row index (or a page index for "page"), Variant 0 primary / 1 secondary. */
struct FKspSettingsAction
{
	FName Verb;
	int32 Row = INDEX_NONE;
	int32 Variant = 0;
	double Value = 0.0;
};

DECLARE_DELEGATE_OneParam(FKspSettingsActed, const FKspSettingsAction&);

/**
 * KSP's settings screen (SettingsScreen.cs) and the pause menu's MiniSettings in Slate (WP-UE-50): tabs, sub tabs, columns of sections
 * with rows by kind, the binding dialog, the layout popups and the reset question. It draws FKspSettingsView and reports actions; the
 * values are core's. The prefabs' window art is not extracted, so boxes and buttons are Slate's plain ones with the game's font.
 *
 * Controls have names for tests: "apply", "accept", "cancel", "revert", "reset", "reset_yes", "popup_yes", "bind_accept", "bind_mode_1",
 * "tab_<tab>", "page_<page>", and per row "<verb>_<setting>" (the row index where it has no setting): toggle_, slider_, prev_, next_,
 * press_, key_..._0/1, axis_..._0/1, invert_..._0/1, sens_..._0/1, dead_..._0/1.
 */
class KSPUI_API SKspSettings : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspSettings) {}
		SLATE_EVENT(FKspSettingsActed, OnAction)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<FKspHudAssets> InAssets);
	/** Draws the view; rebuilt only when its structure changes, so that a slider can be dragged. */
	void Update(const FKspSettingsView& View);

	const FKspSettingsView& GetView() const { return View; }
	/** A button by name (null when there is none or it is not shown). */
	TSharedPtr<SWidget> Control(FName Name) const;
	/** Presses a button as a click does; false when there is none or it is disabled. */
	bool Press(const FString& Name);
	/** The text shown under this name ("value_<setting>", "title_<setting>"), "" without one. */
	FString Shown(const FString& Name) const;

private:
	FString Structure(const FKspSettingsView& In) const;
	void Rebuild();
	void Refresh();
	TSharedRef<SWidget> BuildBody();
	TSharedRef<SWidget> BuildRow(const FKspSettingsRow& Row);
	TSharedRef<SWidget> BuildOverlay();
	TSharedRef<SWidget> Button(const FString& Name, const FString& Label, const FKspSettingsAction& Action, bool bEnabled = true, bool bLit = false,
		float Size = 11.0f);
	TSharedRef<SWidget> Slider(const FString& Name, const FKspSettingsAction& Action, double Value, double Min, double Max, double Step, bool bEnabled);
	TSharedRef<STextBlock> Text(const FString& Name, const FString& Value, float Size = 11.0f, bool bBold = false,
		const FLinearColor& Colour = FLinearColor::White, float Wrap = 0.0f);
	const FKspSettingsRow* FindRow(int32 Index) const;

	TSharedPtr<FKspHudAssets> Assets;
	FKspSettingsActed OnAction;
	FKspSettingsView View;
	FString Built;
	TSharedPtr<class SScrollBox> Scroll;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	TMap<FName, TSharedPtr<STextBlock>> Texts;
	struct FSliderValue
	{
		TSharedPtr<SSlider> Widget;
		FName Name;
		int32 Row = 0, Variant = 0;
		/** 0 the row's value, 1 sensitivity, 2 dead zone. */
		int32 Which = 0;
	};
	TArray<FSliderValue> Sliders;
};
