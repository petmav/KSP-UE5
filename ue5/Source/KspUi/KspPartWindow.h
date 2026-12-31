#pragma once

#include "CoreMinimal.h"
#include "KspEditor.h"
#include "KspView.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SProgressBar;
class SSlider;
class STextBlock;
class SVerticalBox;

/** A pressed button of the part window: the item's module index and event name. */
DECLARE_DELEGATE_TwoParams(FKspPartEventPressed, int32, const FString&);
/** A moved slider or pressed switch or cycle button: the item's module index, field name, the value it asks for (core snaps a slider's)
 * and whether it is a cycle's click, where every press counts and core ignores the value. */
DECLARE_DELEGATE_FourParams(FKspPartFieldChanged, int32, const FString&, double, bool);
/** A pressed flow toggle: the resource's name and the state it asks for. */
DECLARE_DELEGATE_TwoParams(FKspPartFlowPressed, const FString&, bool);
/** A pressed transfer button: the resource's name and KspTransfer::In, Out, or None for the stop button. */
DECLARE_DELEGATE_TwoParams(FKspPartTransferPressed, const FString&, int32);
/** A moved amount slider of the editor's window: the resource's name and the slider's position 0..1 (core snaps to tenths). */
DECLARE_DELEGATE_TwoParams(FKspPartAmountChanged, const FString&, double);
/** A moved slider of the colour picker (the lights' "colorChanger" field): the item's module index and the colour asked for. */
DECLARE_DELEGATE_TwoParams(FKspPartColourPicked, int32, const FLinearColor&);
/** A pressed variant of the editor's window: its index. */
DECLARE_DELEGATE_OneParam(FKspPartVariantPressed, int32);

/**
 * The window of a part (WP-UE-14b, -14d): its title (AvailablePart.title, UIPartActionWindow.cs:316-322), the fields and buttons core
 * lists for it this frame (kspcore_part_window, which applies KSP's activity rules) and a close button. Items of a group sit under the
 * group's title, which opens and closes them. A field the player can change (kspcore_part_field) is a switch showing its on / off text
 * (UIPartActionToggle.cs:64-86) or a slider under its value (UIPartActionFloatRange.cs:50-130); the slider shows what core returns.
 * Below them the part's resources, amounts written as UIPartActionResource.cs:69-90 does, long names shortened as :26-31 does, with
 * the flow toggle where core gives one, and the In / Out / Stop buttons while the resource can be moved between open windows
 * (UIPartActionResourceTransfer.cs). The window is moved by dragging it (UIPartActionWindow.cs:1941) and can be pinned (:1951). KSP's window
 * art is not extracted: plain Slate.
 *
 * The lights' colour (field "colorChanger", UIPartActionColorPicker.cs) and every colour control of core (KspPartControl::Color, the
 * fireworks') is a swatch that opens three sliders, red, green and blue, in place of KSP's hue field; the colour controls also get the
 * preset swatches (SetPresets, UIPartActionColorPicker.InitializeColourPresets). One picker is open at a time (CloseAllColorPickers).
 * A choice (KspPartControl::Choose, UIPartActionChooseOption) is a button with the chosen name that goes to the next one.
 *
 * Text widgets carry tags for the tests: pw_title, pw_name_<module>_<name>, pw_value_<module>_<name>, pr_name_<resource>,
 * pr_amount_<resource>, pr_flow_<resource>. Controls by name: close, pin, event_<module>_<name>, group_<group name>, flow_<resource>,
 * in_<resource>, out_<resource>, stop_<resource>, toggle_<module>_<name>, slider_<module>_<name>, colour_<module>_<name> (the swatch),
 * colour_r_<module>_<name>, colour_g_..., colour_b_..., preset_<number>_<module>_<name>, choose_<module>_<name>.
 */
class KSPUI_API SKspPartWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspPartWindow) {}
		SLATE_EVENT(FKspPartEventPressed, OnPressed)
		SLATE_EVENT(FKspPartFieldChanged, OnField)
		SLATE_EVENT(FKspPartFlowPressed, OnFlow)
		SLATE_EVENT(FKspPartTransferPressed, OnTransfer)
		/** The window has the pin, which keeps it open when another part is clicked. */
		SLATE_ARGUMENT_DEFAULT(bool, CanPin) { false };
		SLATE_EVENT(FSimpleDelegate, OnClosed)
		/** Bound in the editor only: the resource rows then have a slider. */
		SLATE_EVENT(FKspPartAmountChanged, OnAmount)
		SLATE_EVENT(FKspPartVariantPressed, OnVariant)
		SLATE_EVENT(FKspPartColourPicked, OnColour)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudAssets* InAssets);
	/** Where the window's corner goes, as a fraction of the viewport: the upper left one, or the upper right one. */
	void SetPosition(const FVector2D& Fraction, bool bInRightCorner = false)
	{
		Position = Fraction;
		bRightCorner = bInRightCorner;
		bBeside = false;
	}
	/** KSP's place for a window (UIPartActionWindow.cs:1901): beside the part, which is at a fraction of the viewport, and centred on its
	 * height. The place is worked out once, when the window has its size. */
	void SetBeside(const FVector2D& PartFraction, bool bRight)
	{
		Position = PartFraction;
		bBeside = true;
		bBesideRight = bRight;
		BesideTicks = 0;
	}
	bool IsRightOfPart() const { return bBesideRight; }
	/** The window stays below this height, in its own layer's units (the editor's top bar, whose numbers it would cover). */
	void SetTopKeep(float Height) { TopKeep = Height; }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	/** Moves the window as a drag of the mouse does; it stays in the viewport. */
	void DragBy(const FVector2D& Delta);
	bool IsPinned() const { return bPinned; }
	void Update(const FString& Title, const TArray<FKspPartWindowItem>& Items, const TArray<FKspPartResourceRow>& Resources);

	/** What the picker shows in the next Update: the colour of the part's lamp. */
	void SetColour(const FLinearColor& InColour) { Colour = InColour; }
	/** The preset colours of the colour controls, gamma values. */
	void SetPresets(const TArray<FLinearColor>& InPresets) { Presets = InPresets; }

	/** A widget under the rows: the part's inventory grids (WP-UE-63); null: none. */
	void SetExtra(const TSharedPtr<SWidget>& Widget);

	/** The variant selector of the next Update; empty: none. */
	void SetVariants(const TArray<FKspEditorVariant>& InVariants) { Variants = InVariants; }
	/** A move of a resource's amount slider, as the mouse would do it; false when the row has no slider. */
	bool SetAmount(const FString& Resource, double Fraction);

	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	bool IsPointerOver() const;
	/** The items drawn now: those of a closed group are not. */
	int32 ShownItems() const { return ShownCount; }

private:
	void Rebuild(const TArray<FKspPartWindowItem>& Items);
	void RebuildResources(const TArray<FKspPartResourceRow>& Resources);
	/** The swatch row and, when open, the sliders of a colour: the lights' field (bControl false) or a colour control. */
	void AddColourPicker(const FKspPartWindowItem& Item, const FString& Id, int32 Index, bool bControl);
	/** The colour of the item: the lamp's, or the control's 0xRRGGBB. */
	FLinearColor ColourOf(int32 Index) const;
	void Pick(int32 Index, const FLinearColor& New);
	/** The window's upper left corner in the viewport. */
	FVector2D Corner() const;
	TSharedRef<SWidget> TextButton(FName Name, const FString& Label, TFunction<void()> Click);

	const FKspHudAssets* Assets = nullptr;
	FKspPartEventPressed OnPressed;
	FKspPartFieldChanged OnField;
	FKspPartFlowPressed OnFlow;
	FKspPartTransferPressed OnTransfer;
	FSimpleDelegate OnClosed;
	FKspPartAmountChanged OnAmount;
	FKspPartVariantPressed OnVariant;
	FKspPartColourPicked OnColour;
	TArray<FKspEditorVariant> Variants;
	FLinearColor Colour = FLinearColor::White;
	/** ItemKey of the item whose picker is open, empty: none. */
	FString Picker;
	TArray<FLinearColor> Presets;
	/** The swatch of every colour control, by the item's index; null otherwise. */
	TArray<TSharedPtr<SBorder>> Swatches;
	/** Red, green, blue; null while no picker is open. */
	TSharedPtr<SSlider> ColourSliders[3];
	int32 PickerItem = INDEX_NONE;
	TSharedPtr<SBorder> Swatch;
	FVector2D Position = FVector2D::ZeroVector;
	bool bRightCorner = false;
	float TopKeep = 0.0f;
	bool bBeside = false, bBesideRight = true;
	int32 BesideTicks = 0;
	bool bPinned = false;
	TSharedPtr<STextBlock> PinText;
	TSharedPtr<SBorder> Frame;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<SVerticalBox> Rows;
	TSharedPtr<class SBox> ExtraBox;
	TWeakPtr<SWidget> Extra;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	/** The value texts, in the order of the items; null for a button or a hidden item. */
	TArray<TSharedPtr<STextBlock>> Values;
	/** In the order of the items: the slider of a field with a range, and every changeable field's control state of the last Update. */
	TArray<TSharedPtr<SSlider>> Sliders;
	TArray<FKspPartWindowItem> Fields;
	struct FResourceWidgets
	{
		TSharedPtr<STextBlock> Amount, Flow;
		TSharedPtr<SProgressBar> Bar;
		TSharedPtr<SSlider> Slider;
		bool bFlow = false;
	};
	/** In the order of the resource rows. */
	TArray<FResourceWidgets> ResourceRows;
	/** Group name -> open. Kept while the window lives; a new group starts as core says. */
	TMap<FString, bool> OpenGroups;
	/** What the rows were built for: they are rebuilt only when it changes (a button must survive between down and up). */
	FString Key;
	int32 ShownCount = 0;
};
