#pragma once

#include "CoreMinimal.h"
#include "KspDebugModel.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SEditableTextBox;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWidgetSwitcher;

/** The window's pages. */
enum class EKspDebugPage : uint8 { Console, Cheats, Physics, Contracts, Kerbals };

DECLARE_DELEGATE_OneParam(FKspDebugRun, const FString& /*Line*/);
DECLARE_DELEGATE_ThreeParams(FKspDebugSet, const FString& /*Group*/, const FString& /*Name*/, double /*Value*/);
DECLARE_DELEGATE_OneParam(FKspDebugPageShown, EKspDebugPage);
DECLARE_DELEGATE(FKspDebugClosed);

/**
 * The debug window (Alt+F12, WP-UE-58): the console, the cheat switches and the physics, contract and kerbal screens over core's
 * kspcore_debug.h. The look is our own. It calls nothing of core: it shows what it is given and reports what was pressed.
 */
class KSPUI_API SKspDebugWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspDebugWindow) {}
		SLATE_EVENT(FKspDebugRun, OnRun)
		SLATE_EVENT(FKspDebugSet, OnSet)
		SLATE_EVENT(FKspDebugPageShown, OnPage)
		SLATE_EVENT(FKspDebugClosed, OnClosed)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);

	EKspDebugPage GetPage() const { return Page; }
	void ShowPage(EKspDebugPage InPage);

	/** The console's list; redrawn when its serial changed. */
	void SetLog(const FKspConsoleLog& Log);
	/** The cheats and physics pages; Note says why there are no rows. */
	void SetValues(const TArray<FKspDebugValue>& Values, const FString& Note);
	void SetContracts(const TArray<FKspDebugContract>& Contracts, const FString& Note);
	void SetKerbals(const TArray<FKspDebugKerbal>& Kerbals, const FString& Note);
	/** The line under the pages: the answer to the last button. */
	void SetStatus(const FString& Text, int32 Status);

	/** A text field of the window has the keyboard: no key may reach the ship. */
	bool HasTextFocus() const;
	void FocusInput();
	bool IsPointerOver() const;

	// the input line, for the history keys and for tests
	FString GetInputText() const;
	void SetInputText(const FString& Text);
	/** Enter in the input line. */
	void Submit();
	/** Arrow up (true) or down in the input line. */
	void Walk(bool bOlder);
	/** Presses the button with this name ("cheat_infinitepropellant", "contract_accept_0", "tab_kerbals"); false when there is none. */
	bool Press(FName Name);

private:
	TSharedRef<SWidget> Button(FName Name, const FString& Label, TFunction<void()> Click);
	TSharedRef<STextBlock> Label(const FString& Text, const FLinearColor& Color = FLinearColor::White);
	TSharedRef<SWidget> PageBox(TSharedPtr<SVerticalBox>& Rows);
	void Rows(SVerticalBox& Box, const TArray<FKspDebugAction>& Actions, const FString& Id, const FString& Text);

	FKspDebugRun OnRun;
	FKspDebugSet OnSet;
	FKspDebugPageShown OnPage;
	FKspDebugClosed OnClosed;

	EKspDebugPage Page = EKspDebugPage::Console;
	FKspConsoleHistory History;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TSharedPtr<SScrollBox> Output;
	TSharedPtr<SEditableTextBox> Input;
	TSharedPtr<SVerticalBox> Cheats, Physics, Contracts, Kerbals;
	TSharedPtr<STextBlock> Status;
	TSharedPtr<SWidget> Frame;
	TMap<FName, TFunction<void()>> Clicks;
	/** What each page was last built from: a page is rebuilt only on a change, so that a field being typed in stays. */
	FString CheatKey, PhysicsKey, ContractKey, KerbalKey;
	uint32 LogSerial = 0;
};
