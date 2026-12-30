#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * The flight information panels through the facade (WP-UE-43): kspcore_panels.h as plain data. Every call is for a running flight, between
 * frames; without one they return false and empty data. All texts are core's, localised.
 */

/** KSPCORE_CMD_* of kspcore_panels.h and the one of kspcore_interior.h the portraits send. */
namespace KspPanelCmd
{
	inline constexpr int32 KbResourceTab = 430;
	inline constexpr int32 KbResourceSort = 431;
	inline constexpr int32 ActionSetSelect = 432;
	inline constexpr int32 ActionSetStep = 433;
	inline constexpr int32 ActionEditor = 434;
	inline constexpr int32 TemperatureGauges = 435;
	inline constexpr int32 TemperatureOverlay = 436;
	inline constexpr int32 PortraitScroll = 437;
	inline constexpr int32 PortraitSlots = 438;
	inline constexpr int32 TimeWarpButton = 439;
	inline constexpr int32 ClockMode = 440;
}

/** KSPCORE_KB_ROW_*. */
namespace KspKbRow
{
	inline constexpr int32 Name = 0, Section = 1, Pair = 2, Text = 3, Box = 4, Flag = 5, Crew = 6, Signal = 7, Resource = 8;
}

/** KSPCORE_KB_APP_*. */
namespace KspKbApp
{
	inline constexpr int32 PlanetInfo = 1, PlanetParameters = 2, PlanetResources = 3, VesselInfo = 4, VesselCrew = 5, UnownedInfo = 6;
}

/** KSPCORE_KERBAL_*. */
namespace KspKerbalState
{
	inline constexpr int32 BailedOut = 0, Dead = 1, NoSignal = 2, Alive = 3;
}

struct FKspKbApp
{
	int32 Id = 0;
	FString Name, Title;

	bool operator==(const FKspKbApp&) const = default;
};

struct FKspKbRowData
{
	int32 Kind = 0;
	FString Label, Value, Extra, Icon;
	double Number = 0.0, Share = 0.0;

	bool operator==(const FKspKbRowData&) const = default;
};

struct FKspPortrait
{
	uint32 PartId = 0;
	FString Name, Role;
	int32 Level = 0, State = 0;
	bool bVisible = false, bButtons = false, bIvaEnabled = false, bEvaEnabled = false, bGee = false;
	float GeeFill = 0.0f;
	FString IvaTooltip, EvaTooltip, GeeTooltip;

	bool operator==(const FKspPortrait&) const = default;
};

struct FKspPortraitView
{
	int32 Mode = 0, Capacity = 0, MaxCapacity = 0, First = 0;
	bool bArrows = false, bLeft = false, bRight = false;
	bool bAdd = false, bRemove = false, bAddIdle = false, bRemoveIdle = false, bAddEnabled = false, bRemoveEnabled = false;
	TArray<FKspPortrait> Portraits;

	bool operator==(const FKspPortraitView&) const = default;
};

struct FKspTimeReadout
{
	bool bValid = false;
	int32 Mode = 0, RateIndex = 0, MaxRailsIndex = 0, ClockMode = 0, ClockColour = 0;
	float Rate = 1.0f;
	bool bHigh = false;
	FString Tooltips[8];
	FString ClockText, ClockButton, DateText;

	bool operator==(const FKspTimeReadout&) const = default;
};

struct FKspActionLauncher
{
	bool bValid = false, bAvailable = false, bEditShown = false, bEditorOpen = false;
	int32 Override = 0;
	FString OverrideText, EditText;
	TArray<FString> Buttons;

	bool operator==(const FKspActionLauncher&) const = default;
};

struct FKspGauge
{
	uint32 PartId = 0;
	bool bShown = false, bHighlight = false;
	float Value = 0.0f;
	FLinearColor Colour = FLinearColor::White, HighlightColour = FLinearColor::White;

	bool operator==(const FKspGauge&) const = default;
};

struct FKspTemperatureView
{
	bool bActive = false, bOverlay = false;
	int32 Mode = 0;
	TArray<FKspGauge> Gauges;
};

struct KSPCOREBRIDGE_API FKspPanels
{
	/** The focus of the map has these panels; false outside a shown map. */
	static bool Apps(const FKspSim& Sim, TArray<FKspKbApp>& Out);
	static void Panel(const FKspSim& Sim, int32 AppId, TArray<FKspKbRowData>& Out);
	static bool Portraits(const FKspSim& Sim, FKspPortraitView& Out);
	static bool Time(const FKspSim& Sim, FKspTimeReadout& Out);
	static bool Actions(const FKspSim& Sim, FKspActionLauncher& Out);
	static bool Temperature(const FKspSim& Sim, FKspTemperatureView& Out);
	/** KSPCORE_CMD_IVA_CAMERA for this kerbal. */
	static void IvaCamera(FKspSim& Sim, const FString& Kerbal);
};
