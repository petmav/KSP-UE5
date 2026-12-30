#pragma once

#include "CoreMinimal.h"
#include "KspMapExtras.h"
#include "KspNeedle.h"
#include "KspView.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SKspBurnBar;
class SHorizontalBox;
class SKspNavball;
class SKspSprite;
struct FKspHudSprite;
class SProgressBar;
class STextBlock;
class SOverlay;
class SVerticalBox;

/** A click that becomes one of core's commands (KspCommand::*, i0). */
DECLARE_DELEGATE_TwoParams(FKspHudCommand, int32, int32);

/**
 * The flight HUD (WP-UE-14, WP-UE-15): navball with the maneuver marker, speed display with its mode switch, altimeter drums with
 * ASL / AGL switch, vertical speed, throttle and G readouts, staging stack with per-stage delta-v / TWR / burn time and KSP's staging
 * icons, resource panel, screen messages, SAS / RCS toggles with their lamps and the SAS mode buttons. Every number and string shown comes from core's view-models (FKspHudData);
 * the HUD only formats and places them. Backgrounds are KSP's flight HUD sprites at their own pixel sizes; where they sit relative to
 * each other is this shell's layout (the canvas transforms are not extracted). Without the art the same layout has flat panels.
 * Text widgets carry tags (the automation tests read them): alt_mode, alt_digit_<drum>, alt_sign, alt_unit, vs_text,
 * speed_title, speed_text, heading, maneuver_readout, stage_current, stage_<n>, stage_dv_<n>, stage_twr_<n>, stage_burn_<n>,
 * dv_total, icon_<part id> (the grouped count; the icon's name when there is no atlas) with the picture iconimg_<part id>,
 * throttle_text, gee_text, res_name_<id>, res_amount_<id>, res_max_<id>, res_rate_<id>, msg_<index> (messages in the order of their last
 * post, newest last: ScreenMessages.cs:380), filter_count_<bit hex>, and of a mission (KspHudMission.cpp) mission_title, mission_score,
 * mission_objective_<index>, mission_heading, mission_message, mission_end_message, mission_end_score.
 *
 * The throttle, G force and vertical speed pointers (KspNeedle.h) take their ranges from the extraction; without it the numbers alone are
 * shown.
 *
 * With a maneuver node the burn panel right of the navball (KspHudBurn.cpp, WP-UE-14b) shows the burn gauge with the texts burn_time,
 * burn_node_time, burn_start, burn_percent and the buttons burn_minus, burn_plus, burn_extended_on / _off, burn_warp, burn_accept,
 * burn_dismiss. At the lower left (KspHudModes.cpp, WP-UE-14e) the buttons mode_staging, mode_docking, mode_map, mode_maneuver, and in the
 * docking mode dock_translate and dock_rotate with the lamps dock_lin, dock_rot. In the map the bar at the top left filters the vessel types: controls filter_<KspMapFilter bit in hex>.
 */
class KSPUI_API SKspHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspHud) {}
		SLATE_EVENT(FKspHudCommand, OnCommand)
		/** The button of the mission's message dialog was pressed. */
		SLATE_EVENT(FSimpleDelegate, OnMissionDialog)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	/** The altimeter has this many digit cells (the sprite's; core's drum count is the same placeholder). */
	static constexpr int32 DigitCells = 6;
	/** The pointers, null without the extraction's prefab values. */
	TSharedPtr<SKspNeedle> GetThrottleNeedle() const { return ThrottleNeedle; }
	TSharedPtr<SKspNeedle> GetGeeNeedle() const { return GeeNeedle; }
	TSharedPtr<SKspNeedle> GetVerticalSpeedNeedle() const { return VerticalSpeedNeedle; }
	/** The view-models of the frame just run. */
	void Update(const FKspHudData& Data);
	/**
	 * A running tutorial (WP-UE-57): its input locks (ControlTypes) grey the buttons of what they hold, and with a lesson the map view's
	 * navball is open or closed as its toggle says (MapNavball; unset: no lesson, the navball as always). Before Update.
	 */
	void SetLesson(uint64 InLocks, const TOptional<bool>& MapNavball);
	/** The camera is in the cockpit (WP-UE-66): the navball and what belongs to it are folded away (KSP's IVAEVACollapseGroups). Before Update. */
	void SetInside(bool bIn);
	/** The pointer is over one of the HUD's panels: the shell reports it as the UI hover lock of the input frame. */
	bool IsPointerOverUi() const;

	/** The panels that take the pointer, and the clickable controls, by name (buttons "speed", "altimeter", "sas", "rcs", "resource_mode", "sas_mode_<mode>"; panels "AltimeterPanel", "VerticalSpeedPanel", "NavballPanel", "TogglePanel", "GaugePanel", "SasPanel", "StagingPanel", "ResourcePanel", "ModePanel", "DockingPanel"). */
	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	/** The screen messages, updated with the HUD but not in it: the shell puts them over the part windows (KspScreenLayers.h). */
	TSharedRef<SWidget> GetMessageLayer() const { return MessageLayer.ToSharedRef(); }
	const FKspHudAssets& GetAssets() const { return *Assets; }
	/** SKspNavball::MarkerOffset of the HUD's navball. */
	bool NavMarkerOffset(int32 Index, FVector2f& Out) const;
	/** The navigated waypoint's marker (WP-UE-71). */
	void SetNavWaypoint(const FKspNavWaypoint& Waypoint);
	bool NavWaypointOffset(FVector2f& Out) const;
	const SKspBurnBar& GetBurnBar() const { return *BurnBar; }
	/** The mode button (0 staging, 1 docking, 2 map, 3 maneuver) is lit. */
	bool IsModeLit(int32 Index) const { return ModesLit[Index]; }
	/** The control gauges at the lower left and the atmosphere gauge under the altimeter (KspHudGauges.h). */
	TSharedPtr<class SKspControlGauges> GetControlGauges() const { return ControlGauges; }
	TSharedPtr<class SKspAtmosphereGauge> GetAtmosphereGauge() const { return AtmosphereGauge; }
	/** The filter button of a KspMapFilter bit shows its type as on. */
	bool IsFilterLit(int32 Bit) const;

private:
	/** A region that takes the pointer; its flat background shows only when Art (the sprite its content draws) is missing. */
	TSharedRef<SWidget> Panel(FName Name, const FString& Art, const FLinearColor& Fallback, float Padding, TSharedRef<SWidget> Content);
	TSharedRef<SWidget> Sprite(const FString& Name);
	TSharedRef<SWidget> BuildAltimeter();
	TSharedRef<SWidget> BuildNavball();
	TSharedRef<SWidget> Button(FName Name, int32 Command, int32 I0, TSharedRef<SWidget> Content);
	TSharedRef<STextBlock> Text(FName InTag, float Size, const FLinearColor& Color = FLinearColor::White, bool bBold = false);
	void RebuildStaging(const FKspStagingView& Staging);
	void UpdateFlight(const FKspFlightView& Flight);
	TSharedRef<SWidget> BuildModes();
	void UpdateModes(const FKspFlightUiView& Ui, bool bMapView);
	TSharedRef<SWidget> BuildBurn();
	void UpdateBurn(const FKspBurnView& Burn);
	TSharedRef<SWidget> BuildFilter();
	void UpdateFilter(bool bMapView, int32 Filter, const TMap<int32, int32>& Counts);
	TSharedRef<SWidget> BuildMission();
	TSharedRef<SWidget> BuildMissionDialog();
	void UpdateMission(const FKspMissionView& Mission);
	void RebuildResources(const TArray<FKspResourceRow>& Rows);
	void RebuildMessages(const TArray<FKspScreenMessage>& Messages);

	TSharedPtr<FKspHudAssets> Assets;
	FKspHudCommand OnCommand;
	FSimpleDelegate OnMissionDialog;
	/** The mission panel's objective list and the texts of the two mission dialogs. */
	TSharedPtr<SVerticalBox> ObjectiveBox;
	TSharedPtr<STextBlock> MissionTitle, MissionScore, DialogHeading, DialogMessage, DialogButtonText, EndMessage, EndScore;
	FString MissionKey;
	/** The end dialog of this asking was closed; the one now shown. */
	uint32 EndSerialClosed = 0, EndSerialShown = 0;
	/** Filter bit -> the number under its button. */
	TMap<int32, TSharedPtr<STextBlock>> FilterCountTexts;
	uint64 LessonLocks = 0;
	TOptional<bool> LessonNavball;
	bool bInside = false;
	TMap<FName, EVisibility> Folded;
	void ApplyLesson(bool bMapView);
	TSharedPtr<SKspNavball> Navball;
	TSharedPtr<STextBlock> AltMode, AltSign, AltUnit, VerticalSpeed, SpeedTitle, SpeedValue, Heading, Maneuver;
	TSharedPtr<SWidget> SinkLed;
	TArray<TSharedPtr<STextBlock>> AltDigits;
	TSharedPtr<SVerticalBox> StagingBox, ResourceBox;
	TSharedPtr<SHorizontalBox> SasBox;
	TSharedPtr<STextBlock> Throttle, Gee;
	TMap<FString, FKspRotationalGauge> RotationalGauges;
	TSharedPtr<SKspNeedle> ThrottleNeedle, GeeNeedle, VerticalSpeedNeedle;
	TSharedPtr<SKspNeedle> AddNeedle(const TSharedRef<SOverlay>& Cluster, const TCHAR* GameObject, const FVector2f& Centre, float RestAngle, float Inner,
		float Outer, const TCHAR* Sprite, float Width, const FLinearColor& Tint = FLinearColor::White);
	TSharedPtr<SWidget> SasLamp, RcsLamp;
	const FKspHudSprite* SasLampSprite = nullptr;
	FString SasKey;
	/** The mode buttons: plate and symbol, or a text where the pictures are missing. */
	TSharedPtr<SKspSprite> ModePlates[4], ModeSymbols[4], DockLamps[2];
	TSharedPtr<STextBlock> ModeTexts[4], DockTexts[2];
	bool ModesLit[4] = {};
	bool bMapShown = false;
	TSharedPtr<class SKspControlGauges> ControlGauges;
	TSharedPtr<class SKspAtmosphereGauge> AtmosphereGauge;
	TSharedPtr<SKspBurnBar> BurnBar;
	TSharedPtr<STextBlock> BurnTime, BurnNodeTime, BurnStart, BurnPercent;
	TSharedPtr<SHorizontalBox> BurnPercentRow;
	/** Filter bit -> the picture of its button. */
	TMap<int32, TSharedPtr<SWidget>> FilterPictures;
	/** The filter the pictures show; no filter has every bit. */
	int32 ShownFilter = -1;
	TSharedPtr<SWidget> MessageLayer;
	TSharedPtr<SVerticalBox> MessageBoxes[5];
	TArray<TSharedPtr<SWidget>> Panels;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	/** What the lists were last built for: they are rebuilt only when it changes (a button must survive between down and up). */
	FString StagingKey, ResourceKey, MessageKey;
	TArray<TSharedPtr<STextBlock>> ResourceAmounts, ResourceMaxes, ResourceRates;
	TArray<TSharedPtr<SProgressBar>> ResourceBars;
};
