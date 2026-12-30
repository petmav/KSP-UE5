#pragma once

#include "CoreMinimal.h"

class FKspSim;

/** The active vessel's place in the communication network (kspcore_commnet_state). */
struct FKspCommNetState
{
	/** The scene has a network, and the active vessel a node in it. */
	bool bRunning = false, bHasVessel = false;
	bool bConnected = false, bConnectedHome = false, bPlasma = false;
	/** SignalStrength: 0 none, 1 red, 2 orange, 3 yellow, 4 green. */
	int32 Signal = 0;
	/** VesselControlState flags and Vessel.ControlLevel (0 none, 1 partial unmanned, 2 partial manned, 3 full). */
	int32 ControlState = 0, ControlLevel = 0;
	int32 Hops = 0, Stations = 0;
	double Strength = 0.0;
};

/** One link, ends relative to the dominant body's centre (UE axes and centimetres). */
struct FKspCommNetLine
{
	FVector From = FVector::ZeroVector, To = FVector::ZeroVector;
	double Strength = 0.0;
	/** HopType: 0 relay, 1 control point, 2 home. */
	int32 Kind = 0;
	bool bOnPath = false;
	FString FromName, ToName;
};

/** CommNet.CommNetUI.DisplayMode. */
namespace KspCommMode
{
	inline constexpr int32 None = 0, FirstHop = 1, Path = 2, VesselLinks = 3, Network = 4, Count = 5;
}

struct KSPCOREBRIDGE_API FKspCommNet
{
	/** The STATION blocks of the extraction; false with core's reason in FKspSim::LastError. */
	static bool SetStations(FKspSim& Sim, const FString& ConfigText);
	static FKspCommNetState State(const FKspSim& Sim);
	/** The difficulty values that bear on the signal (GameParameters / CommNetParams), written into the current game. Tests use it. */
	static bool SetModifiers(FKspSim& Sim, float Range, float Dsn, bool bRequireSignal);
	/** bPathOnly: the active vessel's control path, in order from the vessel; else every link of the network. */
	static void Lines(const FKspSim& Sim, bool bPathOnly, TArray<FKspCommNetLine>& Out);
};
