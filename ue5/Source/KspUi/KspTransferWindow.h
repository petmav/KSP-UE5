#pragma once

#include "CoreMinimal.h"
#include "KspTools.h"
#include "Widgets/SCompoundWidget.h"

class FKspHudAssets;
class SVerticalBox;

/** A click that becomes a command of core: Name "target" (A: body id), "position" (A: index), "recalculate", "cancel", "create", "warp",
 * "answer" (A: KSPCORE_TRANSFER_ANSWER_*), "close". */
DECLARE_DELEGATE_TwoParams(FKspTransferAction, FName, int32);

/**
 * The maneuver tool's window (WP-UE-63): ManeuverToolAppFrame of sharedassets0.assets (250 wide, the header, transfer type, position and
 * time rows, the input panel and the Create button with the departure time and delta-v) with its pull down list of launch windows
 * (ManeuverToolTopList) above, filled from core's view. Deviations: the side pane's drawing of the orbits is not made, its four boxes
 * (departure, delta-v, arrival, duration) are rows of the window; no alarm toggle; a warp button KSP does not have.
 *
 * Names: "close", "target_dropdown", "target_<body id>", "position_dropdown", "position_<n>", "time_ut", "time_offset", "time_long",
 * "time_secs", "windows_tab", "window_<body id>", "create", "warp", "cancel", "recalculate", "question_ok", "question_leave",
 * "question_cancel"; the window itself "TransferPanel". Text tags: tm_title, tm_type, tm_target, tm_position, tm_state, tm_error, tm_help,
 * tm_departure, tm_departure_dv, tm_arrival, tm_duration, tm_low, tm_high, tm_time, tm_dv, tm_question, tm_window_<body id>.
 */
class KSPUI_API SKspTransferWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SKspTransferWindow) {}
		SLATE_EVENT(FKspTransferAction, OnAction)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FKspHudAssets> InAssets);
	void Update(const FKspTransferView& View);
	const FKspTransferView& GetView() const { return Shown; }
	TSharedPtr<SWidget> Control(FName Name) const { return Controls.FindRef(Name); }
	/** Presses a button as a click does; false when there is none or it is disabled. */
	bool Press(FName Name);

private:
	void Rebuild();
	TSharedRef<SWidget> Button(FName Name, const FString& Label, TFunction<void()> Click, bool bEnabled = true, bool bSelected = false);
	TSharedRef<SWidget> Label(const FString& Value, float Size, FName TextTag = NAME_None, const FLinearColor& Colour = FLinearColor::White) const;
	TSharedRef<SWidget> Section(const FString& Value) const;
	TSharedRef<SWidget> Row(const FString& Name, TSharedRef<SWidget> Value) const;
	TSharedRef<SWidget> Panel(const TCHAR* Sprite, TSharedRef<SWidget> Content, float Padding) const;
	/** A toggled view of this widget alone: the next rebuild shows it. */
	void Toggle(bool& bFlag);

	TSharedPtr<FKspHudAssets> Assets;
	FKspTransferAction OnAction;
	FKspTransferView Shown;
	bool bBuilt = false, bDirty = false;
	bool bTimeOffset = false, bSeconds = false, bTargets = false, bPositions = false, bWindows = false;
	TSharedPtr<SVerticalBox> Rows;
	TMap<FName, TSharedPtr<SWidget>> Controls;
	TMap<FName, TFunction<void()>> Clicks;
};
