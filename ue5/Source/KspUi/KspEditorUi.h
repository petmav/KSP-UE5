#pragma once

#include "CoreMinimal.h"
#include "KspEditor.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SEditableTextBox;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWrapBox;

/** Everything the editor screen's widgets show in a frame. */
struct FKspEditorUiData
{
	FKspEditorView View;
	FKspStagingView Staging;
	TArray<FKspEditorCategory> Categories;
	TArray<FKspEditorPartInfo> Parts;
	TArray<FKspEditorSeat> Seats;
	TArray<FKspEditorKerbal> Kerbals;
	TArray<FKspEditorConcern> Concerns;
	TArray<FString> Messages;
	FKspEditorActions Actions;
	/** Filled while the subassembly tab is open. */
	TArray<FKspEditorCraft> Subassemblies;
};

/** A dialog over the screen: a question with buttons, or the craft browser. */
struct FKspEditorDialog
{
	bool bOpen = false;
	FString Title, Message;
	/** Button id and label. */
	TArray<TPair<FName, FString>> Buttons;
	/** The craft browser's rows; a row asks "CraftLoad" (A = index, B = merge). */
	bool bBrowser = false;
	TArray<FKspEditorCraft> Crafts;
};

/** What the shell chose on the screen: the list's category, search and sorting, the open tab. */
struct FKspEditorUiState
{
	int32 Group = 0, Category = 0, Sort = 0;
	bool bDescending = false;
	FString Search;
	/** 0 parts, 1 crew, 2 engineer's report, 3 subassemblies. */
	int32 Tab = 0;
	/** The action group panel is open. */
	bool bActions = false;
	bool bCom = false, bCot = false, bCol = false;
	bool bDescription = false;
	/** A lesson is running: the player's category is shown whatever it holds. */
	bool bLesson = false;
};

/**
 * One action of the screen: Name and its arguments. Names: PartIcon (Text part name), ListClick, Mode (A), Symmetry (A 0 next, 1
 * previous, 2 radial/mirror), SymmetrySpace, AngleSnap, Undo, Redo, ShipName / Description (Text), New, Open, Save, Launch, Exit,
 * LaunchSite (Text), Group (A), Category (A group, B index), Search (Text), Sort (A), Tab (A), Overlay (A 0 CoM, 1 CoT, 2 CoL),
 * Descend, DescriptionToggle, StageAdd / StageRemove (A), StageMove (A part, B stage), CrewAssign (A part, B seat, Text kerbal),
 * CrewAction (A), Highlight (A part ids of concern B), Dialog (Text button id), CraftLoad (A index, B merge), Actions (open / close),
 * ActionGroup (A type, B flag), ActionAdd / ActionRemove (A part, B module, Text name), ActionReset (A part, 0 all), SubSave (Text name),
 * SubLoad / SubDelete (A index).
 */
using FKspEditorAction = TFunction<void(FName Name, int32 A, int32 B, const FString& Text)>;

/**
 * The editor screen (WP-UE-41): top bar (name, files, mass, cost, parts, launch, exit), part list with categories, search, sorting and
 * tooltips, crew and engineer's report, the tool bar (tools, symmetry, snap, undo, redo, CoM / CoT / CoL), the staging stack and the
 * dialogs. KSP's layout, KSP's button art where the extraction has it, plain Slate elsewhere. Every button is in Control(name) for
 * tests, text blocks carry tags (ed_mass, ed_cost, ed_parts, ed_name, stage_<n>, seat_<part>_<seat>).
 */
class KSPUI_API SKspEditorUi : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspEditorUi) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets, FKspEditorAction InAction);
	void Update(const FKspEditorUiData& Data, const FKspEditorUiState& State, const FKspEditorDialog& Dialog);
	/** The icon of a model id, or null: the tile then shows the part's title. */
	TFunction<const FSlateBrush*(uint32)> IconFor;
	/** No more calls of the action and of IconFor: their owner goes. */
	void Disconnect() { Action = nullptr; IconFor = nullptr; }
	/** Where the part window goes (above the panels). */
	TSharedPtr<class SOverlay> WindowLayer;

	bool IsPointerOverUi() const;
	/** A text field has the keyboard (KSPCORE_CMD_EDITOR_TEXT_FOCUS). */
	bool HasTextFocus() const;

	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	/** A click on a button, as the mouse would do it; false when there is none or it is disabled. */
	bool Press(FName Name);
	/** What the top bar and the staging list take, for windows the shell lays over the screen. TopKeep is in the editor's layer units
	 * (WindowLayer), RightKeep in the units of a screen-sized widget `AreaHeight` high. */
	static float TopKeep();
	static float RightKeep(float AreaHeight);
	/** The text of a tagged block, empty when there is none. */
	FString TextOf(FName Id) const;
	/** Button labels and part captions narrower on screen than their text wants; needs a painted screen (for tests). */
	TArray<FString> CutOffLabels() const;
	/** The part names the list shows now, in order. */
	const TArray<FString>& ShownParts() const { return ShownNames; }

private:
	TSharedRef<SWidget> Button(FName Name, const FString& Label, TFunction<void()> Click, float Size = 10.0f, bool bSelected = false, bool bEnabled = true);
	/** The part list, which takes a held part clicked on it. */
	TSharedRef<SWidget> ListDrop();
	TSharedRef<SWidget> ArtButton(FName Name, const FString& Sprite, const FVector2D& Size, const FString& Fallback, TFunction<void()> Click,
		bool bEnabled = true, const FString& ToolTip = FString());
	void Send(FName Name, int32 A = 0, int32 B = 0, const FString& Text = FString()) const;

	void RebuildCategories(const FKspEditorUiData& Data, const FKspEditorUiState& State);
	void RebuildParts(const FKspEditorUiData& Data);
	void RebuildStages(const FKspEditorUiData& Data);
	void RebuildCrew(const FKspEditorUiData& Data);
	void RebuildReport(const FKspEditorUiData& Data);
	void RebuildToolbar(const FKspEditorUiData& Data, const FKspEditorUiState& State);
	void RebuildDialog(const FKspEditorDialog& Dialog);
	void RebuildActions(const FKspEditorUiData& Data);
	void RebuildSubassemblies(const FKspEditorUiData& Data);

	TSharedPtr<FKspHudAssets> Assets;
	FKspEditorAction Action;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	TArray<FString> ShownNames;
	/** The buttons of a kind are dropped and made again when its section is rebuilt. */
	TMap<FName, FString> Keys;
	TMap<FString, TArray<FName>> Owned;
	FString Section;

	TSharedPtr<SBorder> TopBar, LeftPanel, RightPanel, ToolBar, DialogLayer, DescriptionBox;
	TSharedPtr<SVerticalBox> LeftBody, Categories, CrewBody, ReportBody, Stages, DialogBody;
	TSharedPtr<SWrapBox> PartGrid;
	TSharedPtr<SWidget> PartTab, CrewTab, ReportTab, SubTab;
	TSharedPtr<SBorder> ActionPanel;
	TSharedPtr<SVerticalBox> ActionGroups, ActionsIn, ActionsOf, SubBody;
	TSharedPtr<SEditableTextBox> SubName;
	/** The craft browser row whose details show. */
	int32 SelectedCraft = -1;
	TSharedPtr<class SHorizontalBox> Tools, TabRow;
	TSharedPtr<SEditableTextBox> NameBox, SearchBox, DescriptionText;
	TSharedPtr<STextBlock> FacilityText, MassText, CostText, PartsText, MessageText, SizeText, DeltaVText;
	FString ShownSearch, ShownName, ShownDescription;
	int32 SelectedSeatPart = 0, SelectedSeat = -1;
};
