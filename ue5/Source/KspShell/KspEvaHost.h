#pragma once

#include "CoreMinimal.h"
#include "KspEvaHud.h"
#include "KspView.h"

class FKspHudAssets;
class FKspSim;
struct FKspInputFrame;

/**
 * The flight screen's part of kerbals outside (WP-UE-32): which hatch is under the pointer and what a click on it opens
 * (CrewHatchController.cs), the crew list with its EVA buttons, the question when a kerbal boards, KSP's key prompts and the refusals that core
 * only returns. Everything that happens is core's: this asks kspcore_eva_* and shows the answers. The keys themselves (walk, climb, jetpack,
 * lamp, board, grab) reach core with the input frame, where KSP's bindings are.
 */
class KSPSHELL_API FKspEvaHost
{
public:
	~FKspEvaHost() { Close(); }

	/** The input of the frame core runs next. */
	void HandleInput(const FKspInputFrame& Input, const FKspSim& Sim);
	/**
	 * After core's frame: the clicks since the last call as commands, then what is shown. Posted: core's screen messages of this frame. Assets:
	 * the HUD's, null hides everything. Dt: real seconds.
	 */
	void Update(UWorld* World, FKspSim& Sim, const FKspHudAssets* Assets, TConstArrayView<FKspScreenMessage> Posted, double Dt);
	void Close();
	bool IsPointerOver() const;

	/** The prompts and the refusals, for the HUD's message areas. */
	const TArray<FKspScreenMessage>& GetMessages() const { return Messages; }
	/** A line of the shell's own, shown for five seconds (ScreenMessages.PostScreenMessage). */
	void Say(const FString& Text);
	/** Takes a line of Say back: KSP replaces a message it posts again. */
	void Unsay(const FString& Text);
	/**
	 * The highlight of a part, false: none of this host's. The one whose hatch is under the pointer; while a kerbal is transferred those that
	 * can take it, and in another colour the full ones and its own (PartItemTransfer.cs:66-81).
	 */
	bool PartHighlight(uint32 PartId, FLinearColor& OutColour) const;
	/** A kerbal is being transferred to another part. */
	bool IsTransferring() const { return bTransfer; }
	const FKspCrewTransfer& GetTransfer() const { return Transfer; }
	/** As the Transfer button of the hatch's dialog, and as a click on a part while a transfer runs; done at the next Update. */
	void StartTransfer(uint32 PartId, const FString& Kerbal) { Starting.Emplace(PartId, Kerbal); }
	void PickPart(uint32 PartId) { Picked = PartId; }
	/** The part whose hatch is under the pointer (it is highlighted), 0: none. */
	uint32 GetHoveredPart() const { return HoverPart; }
	/** Highlighter.colorPartHighlightDefault (Highlighter.cs:231) times HighlighterLimit, GameSettings' 1 (GameSettings.cs:1142). */
	static FLinearColor HighlightColour() { return FLinearColor(0.0f, 1.0f, 0.0f, 1.0f); }
	/** The part whose hatch dialog is open, 0: none. */
	uint32 GetMenuPart() const { return MenuPart; }
	TSharedPtr<SKspEvaHud> GetWidget() const { return Widget; }
	/** The vessel of the last kerbal that left a ship by a click here, 0: none. */
	int32 GetLastKerbal() const { return LastKerbal; }

	/** As a click on the hatch: opens its dialog at a place of the viewport (fractions). */
	void OpenMenu(uint32 PartId, int32 Hatch, const FVector2D& Fraction, const FKspSim& Sim);
	/** The mode of the flight screen (KspFlightUi::*): another one closes the hatch's dialog (CrewHatchDialog.cs:98). */
	void SetFlightMode(int32 Mode)
	{
		MenuPart = Mode != FlightMode ? 0 : MenuPart;
		FlightMode = Mode;
	}
	/** As a click on an EVA button; done at the next Update. */
	void Leave(uint32 PartId, int32 CrewIndex, int32 Hatch) { Leaving.Add({ PartId, CrewIndex, Hatch }); }

private:
	struct FLeave
	{
		uint32 PartId = 0;
		int32 CrewIndex = 0;
		int32 Hatch = 0;
	};

	void RemoveWidget();
	FKspEvaCrewList MenuOf(const FKspSim& Sim, uint32 PartId) const;

	TSharedPtr<SKspEvaHud> Widget;
	/** The widget draws with these: a HUD made anew has others. */
	const FKspHudAssets* WidgetAssets = nullptr;
	bool bInViewport = false;
	FKspEvaHudData Data;

	uint32 HoverPart = 0;
	int32 HoverHatch = 0;
	/** The time the left button went down over a hatch, negative: none is waiting. */
	double ClickStart = -1.0;
	uint32 MenuPart = 0;
	int32 MenuHatch = 0;
	/** What closes the dialog when it changes (CrewHatchDialog.cs:91, CrewHatchController.cs:239). */
	int32 MenuVessel = 0, MenuSituation = 0, MenuCamera = 0;
	uint32 MenuParts = 0;
	int32 FlightMode = 0;

	TArray<FLeave> Leaving;
	TArray<TPair<uint32, FString>> Starting;
	/** A crew transfer: core's state of the last Update, the seconds it runs, and the part clicked since then. */
	FKspCrewTransfer Transfer;
	bool bTransfer = false;
	double TransferSeconds = 0.0;
	uint32 Picked = 0;
	/** The part under the pointer while a transfer runs, 0: none. */
	uint32 TransferHover = 0;
	TOptional<bool> Answer;
	int32 LastKerbal = 0;
	/** A refusal that core may have posted itself: known one frame later. */
	FString Refusal;
	TArray<TPair<FString, double>> Said;
	TArray<FKspScreenMessage> Messages;
};
