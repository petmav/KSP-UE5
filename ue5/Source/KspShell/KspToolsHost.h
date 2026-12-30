#pragma once

#include "CoreMinimal.h"
#include "KspEditorIcons.h"
#include "KspInventoryGrid.h"
#include "KspSim.h"
#include "KspTools.h"
#include "KspTransferWindow.h"

class FKspEvaHost;
class FKspHudAssets;
class SBorder;
class SOverlay;
class STextBlock;
class SVerticalBox;
class UKspPartAssets;
class UWorld;

/**
 * The maneuver tool, the inventories, the placement of a ground part and the EVA construction panel on screen (WP-UE-63), in the flight and,
 * for the inventories, in the editors. Core owns every rule; this host shows its views and sends what was clicked, between core's frames.
 * The inventory grids live in the part windows (PartInventory) and in the construction panel.
 *
 * A part is carried as KSP carries it (click, move, click) or dragged: a press picks it, a release over another slot puts it. With the
 * modifier key (Alt) the whole stack goes, without it one of a stack. A click or a drop beside every slot and window puts it back in flight
 * and throws it away in an editor, as the part list does there.
 */
class KSPSHELL_API FKspToolsHost
{
public:
	~FKspToolsHost() { Close(); }

	struct FContext
	{
		UWorld* World = nullptr;
		FKspSim* Sim = nullptr;
		TSharedPtr<FKspHudAssets> Assets;
		UKspPartAssets* Parts = nullptr;
		/** For screen messages; may be null. */
		FKspEvaHost* Eva = nullptr;
		bool bEditor = false;
		/** The editor: the name of the part it holds, "" for none. */
		FString EditorHeld;
		/** The editor holds something: a part with others on it too, which names no part for a slot. */
		bool bEditorHolds = false;
	};
	/** After core's frame: the clicks since the last call as calls, then what is shown. Assets null: everything is hidden. */
	void Update(const FContext& Context);
	void Close();
	bool IsPointerOver() const;

	/** The grids of a part's inventories (its own and those of its crew) for its window; null: it has none. Kept until a frame without it. */
	TSharedPtr<SWidget> PartInventory(uint32 PartId);
	/** The ghost of a ground part being placed, as a part state; false: none. */
	static bool Ghost(const FKspSim& Sim, FKspPartState& Out);
	static constexpr uint32 GhostId = 0xFFFFFFF0u;

	/** The transfer window as the app button opens and closes it. */
	void SetTransferOpen(bool bOpen) { Queue("app_transfer", bOpen ? 1 : 0); }
	void SetConstructionOpen(bool bOpen) { Queue("app_construction", bOpen ? 1 : 0); }
	TSharedPtr<SKspTransferWindow> TransferWindow() const { return Transfer; }
	/** The layer of the app buttons, the windows and the placement panel. */
	TSharedPtr<SWidget> Layer() const;
	/** Under every window, only while a part is carried: the drop beside them. */
	TSharedPtr<SWidget> Catcher() const { return CatcherWidget; }
	/** The carried part at the pointer, over everything. */
	TSharedPtr<SWidget> Cursor() const { return CursorWidget; }
	TSharedPtr<SKspInventoryGrid> PartGrid(uint32 PartId) const { return Grids.FindRef(PartId).Widget; }
	TSharedPtr<SKspInventoryGrid> ConstructionGrid() const { return ConstructionSlots; }
	/** A named button of the layer (the app strip, the windows, the placement and construction panels). */
	TSharedPtr<SWidget> Control(FName Name) const;
	bool Press(FName Name);
	const FKspHeldPart& Held() const { return HeldPart; }
	/** A part out of an inventory is on the pointer (one off the editor's part list is the editor's to drop). */
	bool Carries() const { return HeldPart.bHeld && !bEditorCarries; }
	const FKspConstructionState& Construction() const { return ConstructionState; }
	const FKspPlacement& Placement() const { return Placing; }
	const TArray<FKspInventory>& Containers() const { return Inventories; }
	const FKspEditorIcons& PartIcons() const { return Icons; }

private:
	struct FAction
	{
		FName Name;
		int32 A = 0;
		FKspSlotRef Slot;
		bool bModifier = false;
	};
	void Queue(FName Name, int32 A = 0, const FKspSlotRef& Slot = FKspSlotRef(), bool bModifier = false)
	{
		Actions.Add({ Name, A, Slot, bModifier });
	}
	void Apply(const FContext& Context);
	void SlotAction(const FContext& Context, const FAction& Action);
	void Outside(const FContext& Context);
	void Refused(const FContext& Context);
	void Build(const FContext& Context);
	void FillGrid(FKspInventoryGridData& Data, uint32 PartId) const;
	TSharedRef<SKspInventoryGrid> MakeGrid();
	const FSlateBrush* Picture(const FString& PartName);
	void Attach(const FContext& Context);
	void Detach();

	struct FGrid
	{
		TSharedPtr<SKspInventoryGrid> Widget;
		bool bUsed = false;
	};

	TArray<FAction> Actions;
	TArray<FKspInventory> Inventories;
	FKspHeldPart HeldPart;
	bool bEditorCarries = false;
	FKspTransferView TransferView;
	FKspPlacement Placing;
	FKspConstructionState ConstructionState;
	/** The slot a press picked from, for a release on another one. */
	TOptional<FKspSlotRef> DragFrom;
	TOptional<FKspSlotRef> Hovered;
	uint32 PlacerPartId = 0;
	bool bEditorMode = false, bEva = false;

	TMap<uint32, FGrid> Grids;
	TSharedPtr<FKspHudAssets> Assets;
	TSharedPtr<SKspTransferWindow> Transfer;
	TSharedPtr<SKspInventoryGrid> ConstructionSlots;
	TSharedPtr<SOverlay> LayerWidget;
	TSharedPtr<SBorder> ConstructionFrame, PlacementFrame, StripFrame;
	TSharedPtr<STextBlock> ConstructionLimit, PlacementState;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	TMap<FName, TPair<FName, int32>> Buttons;
	TSharedPtr<SWidget> CatcherWidget, CursorWidget;
	FKspEditorIcons Icons;
	TMap<FString, uint32> ModelIds;
	bool bInViewport = false;
};
