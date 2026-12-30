#pragma once

#include "KspCommNet.h"
#include "CoreMinimal.h"
#include "KspEditor.h"
#include "KspMapExtras.h"
#include "KspPanels.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SButton;
class SKspGaugeLayer;
class SVerticalBox;
class STextBlock;

/** A temperature bar at its part's place on the screen (fractions of the viewport). */
struct FKspGaugePlace
{
	uint32 PartId = 0;
	FVector2D At = FVector2D::ZeroVector;
	float Value = 0.0f;
	FLinearColor Colour = FLinearColor::White;

	bool operator==(const FKspGaugePlace&) const = default;
};

struct FKspFlightPanelsData
{
	FKspTimeReadout Time;
	FKspPortraitView Portraits;
	/** The number in the part's crew of each of Portraits.Portraits, -1: not found. */
	TArray<int32> CrewIndex;
	/** The picture of each of Portraits.Portraits' kerbals (WP-UE-66), null: none yet. */
	TArray<const FSlateBrush*> Faces;
	/** The camera is in the cockpit: the portraits and the action group button are folded away (KSP's IVAEVACollapseGroups). */
	bool bInside = false;
	FKspActionLauncher Actions;
	/** The action group editor's lists while Actions.bEditorOpen. */
	FKspEditorActions Editor;
	/** Nearest to the camera first. */
	TArray<FKspGaugePlace> Gauges;
	/** The map is shown: its information panels. OpenApp 0: none open. */
	bool bMap = false;
	TArray<FKspKbApp> Apps;
	int32 OpenApp = 0;
	TArray<FKspKbRowData> Rows;
	/** The planetary resource overlay (WP-UE-71): what is shown and how; its pixels are the sky's. */
	FString OverlayResource;
	bool bOverlay = false;
	int32 OverlayStyle = 0, OverlayColor = 0, OverlayCutoff = 0;
	/** CommNet: the active vessel's state, its control path from the vessel on, and the map's display mode (KspCommMode). */
	FKspCommNetState CommNet;
	TArray<FKspCommNetLine> CommPath;
	int32 CommMode = KspCommMode::Path;
};

/**
 * A click. Names: Command (A: KspPanelCmd, B: i0, C: i1), Eva (A part, B crew number), Iva (Text kerbal), KbApp (A app id, 0 closes),
 * ActionAdd / ActionRemove (A part, B module, Text name), ActionReset (A part), ActionGroup (A type, B flag). The resource sort is a
 * Command with its second value in Text ("1" ascending).
 */
DECLARE_DELEGATE_FourParams(FKspPanelsAction, FName, int32, int32, const FString&);

/**
 * The flight information panels (WP-UE-43, OPEN-WORK row 15): the warp arrows and clock at the top left (UITimeWarpController.cs,
 * METDisplay.cs), the crew portraits at the lower right (KerbalPortraitGallery.cs), the action group button at the right
 * (ActionGroupsApp.cs) with the editor's three columns, the map's information panels (KbApp_*.cs) and the temperature bars over the parts
 * (TemperatureGauge.cs). Everything shown is core's (FKspFlightPanelsData). Sizes and places of the clock, the portraits and the bars are the
 * prefabs' (KSP_x64_Data/sharedassets7.assets: UITimeWarpController 4275, METDisplay 4249, KerbalPortraitGallery 3269, KerbalPortrait 3195,
 * TemperatureGauge 3406); pictures are those of ui/flight_hud.json. A kerbal's face is not rendered: a plate with the game's kerbal symbol.
 *
 * Buttons by name (Control): warp_<0..7>, clock_mode, eva_<part>_<crew>, iva_<part>_<crew>, portraits_left / _right / _add / _remove,
 * action_app, action_set_<0..4>, action_edit, action_close, ag_<type>_<flag>, agr_* / aga_* / agreset_<part>, kb_<app id>, kb_section_<n>,
 * kb_tab_<0..2>, kb_sort_name, kb_sort_value. Panels by name: TimePanel, PortraitPanel, ActionPanel, ActionEditorPanel, KbPanel, and
 * portrait_<part>_<crew>. Text tags: clock_text, warp_rate, eva_name_<part>_<crew>, portrait_role_<part>_<crew>, portrait_state_<part>_<crew>,
 * action_override, kb_label_<n>, kb_value_<n>.
 */
class KSPUI_API SKspFlightPanels : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspFlightPanels) {}
		SLATE_EVENT(FKspPanelsAction, OnAction)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	void Update(const FKspFlightPanelsData& Data);
	const FKspFlightPanelsData& GetData() const { return Shown; }
	/** The button or panel of this name; null: not there. */
	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	/** Presses a button as a click does (one that shows under the pointer too); false when there is none, it is collapsed or disabled. */
	bool Press(FName Name);
	bool IsPointerOverUi() const;
	/** The temperature bars as last painted (their places). */
	const TArray<FKspGaugePlace>& Gauges() const { return Shown.Gauges; }
	/** The warp picture in use: its sprite's name. */
	const FString& WarpPicture() const { return WarpSpriteName; }
	bool IsSectionFolded(int32 Index) const { return Folded.Contains(Index); }

private:
	void Clicked(FName Action, int32 A, int32 B, const FString& Text);
	TSharedRef<SWidget> Button(FName Name, TSharedRef<SWidget> Content, bool bEnabled, const FString& Tip, FName Action, int32 A = 0, int32 B = 0,
		const FString& Text = FString());
	TSharedRef<SWidget> Label(const FString& Value, float Size, const FLinearColor& Colour = FLinearColor::White, bool bBold = false, FName InTag = NAME_None);
	TSharedRef<SWidget> Picture(const FString& Sprite);
	TSharedRef<SWidget> Plate(const FString& Value, float Size = 9.0f);
	void BuildTime();
	void UpdateTime();
	void UpdateSignal();
	void BuildPortraits();
	TSharedRef<SWidget> Portrait(const FKspPortrait& P, int32 Crew, const FSlateBrush* Face);
	void BuildActions();
	void BuildEditor();
	void BuildKb();
	void Drop(const TCHAR* Prefix);

	TSharedPtr<FKspHudAssets> Assets;
	FKspPanelsAction OnAction;
	FKspFlightPanelsData Shown;
	/** TimeFrame's Telemetry: the signal display (TelemetryUpdate). */
	TSharedPtr<SBorder> SignalFrame;
	TSharedPtr<SBorder> TimeFrame, PortraitFrame, ActionFrame, EditorFrame, KbFrame;
	TSharedPtr<SKspGaugeLayer> GaugeLayer;
	TSharedPtr<STextBlock> Clock, Rate;
	TSharedPtr<class SKspSprite> WarpArrows;
	FString WarpSpriteName;
	TSharedPtr<class SOverlay> TimeCluster;
	bool bActionPanelOpen = false;
	bool bAscending[2] = {};
	bool bBuilt = false;
	/** The information panels' folded sections, by their number from the top. */
	TSet<int32> Folded;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	TMap<FName, TSharedPtr<SButton>> Buttons;
};
