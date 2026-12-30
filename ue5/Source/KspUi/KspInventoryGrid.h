#pragma once

#include "CoreMinimal.h"
#include "KspTools.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SVerticalBox;
struct FSlateBrush;

/** A slot of a container, by the names core knows it under. */
struct FKspSlotRef
{
	uint32 PartId = 0;
	FString Kerbal;
	int32 Slot = -1;

	bool operator==(const FKspSlotRef&) const = default;
};

namespace KspSlotEvent
{
	inline constexpr int32 Down = 0, Up = 1, Enter = 2, Leave = 3, Place = 4;
}

/** What a slot's mouse did: KspSlotEvent, and whether GameSettings.MODIFIER_KEY (Alt) was held. */
DECLARE_DELEGATE_ThreeParams(FKspSlotAction, const FKspSlotRef&, int32, bool);
/** The picture of a part by name; null while there is none. */
DECLARE_DELEGATE_RetVal_OneParam(const FSlateBrush*, FKspPartPicture, const FString&);

struct FKspInventoryGridData
{
	TArray<FKspInventory> Containers;
	/** The active kerbal's own inventory: its deployable parts have the place button. 0: nobody can place. */
	uint32 PlacerPartId = 0;
	/** The slot under the pointer while a part is held, and what core says the drop would make. */
	FKspSlotRef Hovered;
	FKspInventoryPreview Preview;
	bool bPreview = false;

	bool SameAs(const FKspInventoryGridData& O) const;
};

/**
 * The inventory grids of the part window and the construction panel (WP-UE-63): per container a heading, the slots in KSP's three columns
 * (UIPartActionInventory.cs's grid: cells of 70, spacing 4) with the part's picture, the stack count, the fill bar of a stack and the place
 * button, and the packed volume and mass bars with KSP's texts and colours. Everything shown is core's.
 *
 * Names: slots "slot_<part>_<kerbal>_<n>", place buttons "place_<part>_<kerbal>_<n>", containers "inv_<part>_<kerbal>"; text tags
 * "inv_title_<part>_<kerbal>", "inv_volume_...", "inv_mass_...", "qty_<part>_<kerbal>_<n>", "name_<part>_<kerbal>_<n>".
 */
class KSPUI_API SKspInventoryGrid : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspInventoryGrid) {}
		SLATE_EVENT(FKspSlotAction, OnSlot)
		SLATE_EVENT(FKspPartPicture, PictureFor)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	void Update(const FKspInventoryGridData& Data);
	const FKspInventoryGridData& GetData() const { return Shown; }
	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }

	static FName SlotName(const TCHAR* Prefix, const FKspSlotRef& Ref);

private:
	void Rebuild();
	TSharedRef<SWidget> SlotWidget(const FKspInventory& Container, const FKspInventorySlot& Part);
	TSharedRef<SWidget> Bar(const FString& Text, double Fraction, const FLinearColor& Colour, FName TextTag) const;

	TSharedPtr<FKspHudAssets> Assets;
	FKspSlotAction OnSlot;
	FKspPartPicture PictureFor;
	FKspInventoryGridData Shown;
	bool bBuilt = false;
	TSharedPtr<SVerticalBox> Rows;
	TMap<FName, TSharedPtr<SWidget>> Controls;
};
