#pragma once

#include "CoreMinimal.h"
#include "KspView.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class STextBlock;
class SVerticalBox;

/** A pressed button of the part window: the item's module index and event name. */
DECLARE_DELEGATE_TwoParams(FKspPartEventPressed, int32, const FString&);

/**
 * The window of a part (WP-UE-14b): its title, the fields and buttons core lists for it this frame (kspcore_part_window, which applies
 * KSP's activity rules) and a close button. Items of a group sit under the group's title, which opens and closes them. Core has no call
 * that changes a field, so toggles and sliders are shown as their values. KSP's window art is not extracted: plain Slate.
 *
 * Text widgets carry tags for the tests: pw_title, pw_name_<module>_<name>, pw_value_<module>_<name>. Controls by name: close,
 * event_<module>_<name>, group_<group name>.
 */
class KSPUI_API SKspPartWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspPartWindow) {}
		SLATE_EVENT(FKspPartEventPressed, OnPressed)
		SLATE_EVENT(FSimpleDelegate, OnClosed)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudAssets* InAssets);
	/** Where the window's corner goes, as a fraction of the viewport. */
	void SetPosition(const FVector2D& Fraction) { Position = Fraction; }
	void Update(const FString& Title, const TArray<FKspPartWindowItem>& Items);

	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	bool IsPointerOver() const;
	/** The items drawn now: those of a closed group are not. */
	int32 ShownItems() const { return ShownCount; }

private:
	void Rebuild(const TArray<FKspPartWindowItem>& Items);
	TSharedRef<SWidget> TextButton(FName Name, const FString& Label, TFunction<void()> Click);

	const FKspHudAssets* Assets = nullptr;
	FKspPartEventPressed OnPressed;
	FSimpleDelegate OnClosed;
	FVector2D Position = FVector2D::ZeroVector;
	TSharedPtr<SBorder> Frame;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<SVerticalBox> Rows;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	/** The value texts, in the order of the items; null for a button or a hidden item. */
	TArray<TSharedPtr<STextBlock>> Values;
	/** Group name -> open. Kept while the window lives; a new group starts as core says. */
	TMap<FString, bool> OpenGroups;
	/** What the rows were built for: they are rebuilt only when it changes (a button must survive between down and up). */
	FString Key;
	int32 ShownCount = 0;
};
