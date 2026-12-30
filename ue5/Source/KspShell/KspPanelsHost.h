#pragma once

#include "CoreMinimal.h"
#include "KspFlightPanels.h"
#include "KspInputDevice.h"

class FKspEvaHost;
class FKspInteriorHost;
class FKspSim;
class UWorld;

/**
 * The flight information panels in a running flight (WP-UE-43): reads core's view models (kspcore_panels.h) every frame, hands them to
 * SKspFlightPanels and sends what was clicked. While core's action group editor is open a click on a part of the ship selects it
 * (ActionGroupsFlightController.cs).
 */
class FKspPanelsHost
{
public:
	~FKspPanelsHost() { Close(); }

	/** The input of the frame core runs next. */
	void HandleInput(const FKspInputFrame& Input, const FKspSim& Sim);
	/** After core's frame: the clicks since the last call, then what is shown. Assets: the HUD's, null hides everything. */
	void Update(UWorld* World, FKspSim& Sim, const TSharedPtr<FKspHudAssets>& Assets, FKspEvaHost* Eva);
	void Close();
	/** The cockpit view, for the portraits' pictures and what the panels fold away inside (WP-UE-66); null: none. */
	const FKspInteriorHost* Interior = nullptr;
	bool IsPointerOver() const { return Widget && Widget->IsPointerOverUi(); }
	/** Core's action group editor is open: the flight HUD is hidden and clicks select parts. */
	/** The map's CommNet display mode (KspCommMode); KSP's flight map starts with the path. */
	int32 GetCommMode() const { return CommMode; }
	bool IsEditorOpen() const { return bEditorOpen; }
	TSharedPtr<SKspFlightPanels> GetWidget() const { return Widget; }
	/** As a click on a part while the editor is open. */
	void PickPart(uint32 PartId, bool bAdd) { Picked.Emplace(PartId, bAdd); }

private:
	struct FClick
	{
		FName Name;
		int32 A = 0, B = 0;
		FString Text;
	};

	void Apply(FKspSim& Sim, FKspEvaHost* Eva);
	void Read(FKspSim& Sim, FKspFlightPanelsData& Data);
	void RemoveWidget();

	TSharedPtr<SKspFlightPanels> Widget;
	const FKspHudAssets* WidgetAssets = nullptr;
	bool bInViewport = false;
	bool bEditorOpen = false;
	TArray<FClick> Clicks;
	TArray<TPair<uint32, bool>> Picked;
	int32 OpenApp = 0;
	FKspMapOverlay Overlay;
	double ClickStart = -1.0;
	/** The crew of the parts with a portrait, for the number a kerbal has in its part. */
	TMap<FString, int32> CrewIndex;
	int32 CommMode = 2;
	FString CommMessage;
};
