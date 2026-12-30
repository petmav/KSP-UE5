#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SBox;
class SButton;

/** One of a ship's crew in a list. */
struct FKspEvaCrewRow
{
	uint32 PartId = 0;
	/** The number in the part's crew. */
	int32 Index = 0;
	FString Name;
	/** Under or beside the name: trait and level, or the part. */
	FString Detail;
	/** A tourist's button is grey (CrewHatchDialog.cs:184). */
	bool bCanLeave = true;

	bool operator==(const FKspEvaCrewRow&) const = default;
};

struct FKspEvaCrewList
{
	FString Title;
	/** A line under the title, or instead of the rows. */
	FString Note;
	TArray<FKspEvaCrewRow> Rows;

	bool operator==(const FKspEvaCrewList&) const = default;
};

struct FKspEvaHudData
{
	/** The ship's crew, bottom right; without rows it is not shown. */
	FKspEvaCrewList Crew;
	/** Beside the pointer; empty: none. Places are fractions of the viewport. */
	FString Tooltip;
	FVector2D Pointer = FVector2D::ZeroVector;
	/** The dialog of the hatch that was clicked. */
	bool bMenu = false;
	FKspEvaCrewList Menu;
	FVector2D MenuAt = FVector2D::ZeroVector;
	/** The question before the kerbal boards. */
	bool bQuestion = false;
	FString QuestionTitle, QuestionText, QuestionYes, QuestionNo;
};

/** Transfer pressed in the hatch's dialog: the part and the kerbal's name. */
DECLARE_DELEGATE_TwoParams(FKspCrewTransferPressed, uint32, const FString&);
/** EVA pressed: the part and the number in its crew. */
DECLARE_DELEGATE_ThreeParams(FKspEvaLeavePressed, uint32, int32, bool /* from the hatch's dialog */);
DECLARE_DELEGATE_OneParam(FKspEvaAnswer, bool);

/**
 * What the flight screen shows for kerbals outside (WP-UE-32): the crew of the ship with an EVA button each, the tooltip of the hatch
 * under the pointer, the dialog of a clicked hatch (CrewHatchDialog.cs), and the question when a kerbal boards
 * with experiments that do not fit (KerbalEVA.cs:6687). KSP keeps the crew in portraits at the bottom right; they are not there, so the list
 * is (own design). The dialogs' art is not extracted: plain Slate with the game's font.
 *
 * Buttons by name (Control): eva_<part>_<index>, menu_<index>, menu_move_<index>, board_yes, board_no, crew_fold. Texts carry the tags eva_title, eva_note,
 * eva_name_<part>_<index>, menu_title, menu_note, menu_name_<index>, eva_tooltip, board_title, board_text.
 */
class KSPUI_API SKspEvaHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspEvaHud) {}
		SLATE_EVENT(FKspEvaLeavePressed, OnLeave)
		SLATE_EVENT(FKspCrewTransferPressed, OnTransfer)
		SLATE_EVENT(FKspEvaAnswer, OnAnswer)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FKspHudAssets* InAssets);
	void Update(const FKspEvaHudData& Data);
	const FKspEvaHudData& GetData() const { return Shown; }

	/** Presses a button as a click does; false when it is not there or grey. */
	bool Press(FName Name);
	TSharedPtr<SButton> Control(FName Name) const { return Controls.FindRef(Name); }
	bool IsPointerOver() const;
	bool IsPointerOverMenu() const;
	bool IsCrewFolded() const { return bFolded; }

private:
	void BuildCrew();
	void BuildMenu();
	void BuildQuestion();
	TSharedRef<SWidget> Button(FName Name, const FString& Label, bool bEnabled, TFunction<void()> Click);
	TSharedRef<SWidget> Text(FName Name, const FString& Label, float Size, bool bBold, const FLinearColor& Color);
	TSharedRef<SWidget> CrewRow(const FKspEvaCrewRow& Row, FName ButtonName, FName TextName, bool bMenu);
	/** Where a box of this size goes that belongs beside a point, inside the viewport. */
	FMargin Beside(const FVector2D& Fraction, const TSharedPtr<SBorder>& Box) const;
	/** Shows or empties a panel; a closed one has no buttons. */
	static bool Open(const TSharedPtr<SBorder>& Box, bool bOpen);
	void Drop(const TCHAR* Prefix);

	const FKspHudAssets* Assets = nullptr;
	FKspEvaLeavePressed OnLeave;
	FKspCrewTransferPressed OnTransfer;
	FKspEvaAnswer OnAnswer;
	FKspEvaHudData Shown;
	bool bFolded = false;
	TSharedPtr<SBorder> CrewFrame, TipFrame, MenuFrame, QuestionFrame;
	TMap<FName, TSharedPtr<SButton>> Controls;
};
