#pragma once

#include "CoreMinimal.h"
#include "KspTutorial.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SButton;

/** What the list shows. */
struct FKspTrainingView
{
	/** ScenarioSet.displayDescription. */
	FString Header;
	TArray<FKspTraining> Entries;
	/** A scenario list: the Restart button (ScenarioLoadDialog.OnSelectionChanged: a training has none). */
	bool bScenarios = false;
	/** The dialog's texts by name: select_title, select_text, start, resume, restart, cancel, restart_title, restart_text, yes, no. */
	TMap<FName, FString> Labels;
};

DECLARE_DELEGATE_TwoParams(FKspTrainingStart, const FString& /*Name*/, bool /*bRestart*/);

/**
 * The main menu's training and scenario list (WP-UE-57): ScenarioLoadDialog, a 540 wide window with the list at the left and the banner,
 * title and description at the right (the prefab's layout), and the dialog's question before a restart.
 */
class KSPUI_API SKspTrainingList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspTrainingList) {}
		SLATE_EVENT(FKspTrainingStart, OnStart)
		SLATE_EVENT(FSimpleDelegate, OnCancel)
		/** The banner's picture of an entry; null when there is none. */
		SLATE_EVENT(TDelegate<const FSlateBrush*(const FString&)>, Banner)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspTrainingView& InView, TSharedRef<FKspHudAssets> InAssets);

	const FKspTrainingView& GetView() const { return View; }
	/** The selected entry's index, INDEX_NONE: none. */
	int32 GetSelected() const { return Selected; }
	bool IsAsking() const { return bAsking; }
	/** The control's widget: entry_<name>, load, cancel, restart, restart_yes, restart_no. */
	TSharedPtr<SWidget> Control(FName Name) const;
	/** Presses a control as a click does; false when it is not there or disabled. */
	bool Press(FName Name);
	/** The description and the note under it, as drawn. */
	FString GetDescription() const;
	bool HasBannerPicture() const { return BannerBrush.GetResourceObject() != nullptr; }

private:
	void Rebuild();
	void Select(int32 Index);
	void Add(FName Name, const TSharedRef<SButton>& Button);

	FKspTrainingView View;
	FKspTrainingStart OnStart;
	FSimpleDelegate OnCancel;
	TDelegate<const FSlateBrush*(const FString&)> Banner;
	TSharedPtr<FKspHudAssets> Assets;
	int32 Selected = INDEX_NONE;
	bool bAsking = false;
	FSlateBrush BannerBrush;
	FString Description;
	TMap<FName, TSharedPtr<SButton>> Controls;
};
