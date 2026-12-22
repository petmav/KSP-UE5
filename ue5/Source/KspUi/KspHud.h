#pragma once

#include "CoreMinimal.h"
#include "KspView.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SBorder;
class SKspNavball;
class SProgressBar;
class STextBlock;
class SVerticalBox;

/** A click that becomes one of core's commands (KspCommand::*, i0). */
DECLARE_DELEGATE_TwoParams(FKspHudCommand, int32, int32);

/**
 * The flight HUD (WP-UE-14): navball, speed display with its mode switch, altimeter drums with ASL / AGL switch, vertical speed, staging
 * stack, resource panel, screen messages, SAS / RCS toggles. Every number and string shown comes from core's view-models (FKspHudData);
 * the HUD only formats and places them. Backgrounds are KSP's flight HUD sprites at their own pixel sizes; where they sit relative to
 * each other is this shell's layout (the canvas transforms are not extracted). Without the art the same layout has flat panels.
 * Text widgets carry tags (the automation tests read them): alt_mode, alt_digit_<drum>, alt_sign, alt_unit, vs_text,
 * speed_title, speed_text, heading, maneuver_readout, stage_current, stage_<n>, icon_<part id>, res_name_<id>, res_amount_<id>,
 * res_max_<id>, res_rate_<id>, msg_<index>.
 *
 * Not shown, because core has no value for it: the throttle and G gauges, the lit state and mode buttons of SAS / RCS, per-stage delta-v
 * and burn time, the staging icons' atlas cell (the icon's name is shown).
 */
class KSPUI_API SKspHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspHud) {}
		SLATE_EVENT(FKspHudCommand, OnCommand)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	/** The altimeter has this many digit cells (the sprite's; core's drum count is the same placeholder). */
	static constexpr int32 DigitCells = 6;
	/** The view-models of the frame just run. */
	void Update(const FKspHudData& Data);
	/** The pointer is over one of the HUD's panels: the shell reports it as the UI hover lock of the input frame. */
	bool IsPointerOverUi() const;

	/** The panels that take the pointer, and the clickable controls, by name (buttons "speed", "altimeter", "sas", "rcs", "resource_mode"; panels "AltimeterPanel", "VerticalSpeedPanel", "NavballPanel", "TogglePanel", "StagingPanel", "ResourcePanel"). */
	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	const FKspHudAssets& GetAssets() const { return *Assets; }

private:
	/** A region that takes the pointer; its flat background shows only when Art (the sprite its content draws) is missing. */
	TSharedRef<SWidget> Panel(FName Name, const FString& Art, const FLinearColor& Fallback, float Padding, TSharedRef<SWidget> Content);
	TSharedRef<SWidget> Sprite(const FString& Name);
	TSharedRef<SWidget> BuildAltimeter();
	TSharedRef<SWidget> BuildNavball();
	TSharedRef<SWidget> Button(FName Name, int32 Command, int32 I0, TSharedRef<SWidget> Content);
	TSharedRef<STextBlock> Text(FName InTag, float Size, const FLinearColor& Color = FLinearColor::White, bool bBold = false);
	void RebuildStaging(const FKspStagingView& Staging);
	void RebuildResources(const TArray<FKspResourceRow>& Rows);
	void RebuildMessages(const TArray<FKspScreenMessage>& Messages);

	TSharedPtr<FKspHudAssets> Assets;
	FKspHudCommand OnCommand;
	TSharedPtr<SKspNavball> Navball;
	TSharedPtr<STextBlock> AltMode, AltSign, AltUnit, VerticalSpeed, SpeedTitle, SpeedValue, Heading, Maneuver;
	TSharedPtr<SWidget> SinkLed;
	TArray<TSharedPtr<STextBlock>> AltDigits;
	TSharedPtr<SVerticalBox> StagingBox, ResourceBox;
	TSharedPtr<SVerticalBox> MessageBoxes[5];
	TArray<TSharedPtr<SWidget>> Panels;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	/** What the lists were last built for: they are rebuilt only when it changes (a button must survive between down and up). */
	FString StagingKey, ResourceKey, MessageKey;
	TArray<TSharedPtr<STextBlock>> ResourceAmounts, ResourceMaxes, ResourceRates;
	TArray<TSharedPtr<SProgressBar>> ResourceBars;
};
