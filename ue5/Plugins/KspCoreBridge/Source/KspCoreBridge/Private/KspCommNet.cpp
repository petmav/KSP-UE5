#include "KspCommNet.h"
#include "KspCoreBridge.h"
#include "KspSim.h"
#include "kspcore/kspcore_commnet.h"

bool FKspCommNet::SetStations(FKspSim& Sim, const FString& ConfigText)
{
	if (!Sim.Handle)
	{
		return false;
	}
	const FTCHARToUTF8 Text(*ConfigText);
	FKspFpGuard Guard;
	return kspcore_commnet_set_stations(Sim.Handle, Text.Get()) == 0;
}

bool FKspCommNet::SetModifiers(FKspSim& Sim, float Range, float Dsn, bool bRequireSignal)
{
	if (!Sim.Handle)
	{
		return false;
	}
	kspcore_commnet_settings S;
	FMemory::Memzero(S);
	S.struct_size = sizeof(S);
	FKspFpGuard Guard;
	if (kspcore_commnet_get_settings(Sim.Handle, &S) != 0)
	{
		return false;
	}
	S.range_modifier = Range;
	S.dsn_modifier = Dsn;
	S.require_signal_for_control = bRequireSignal ? 1 : 0;
	return kspcore_commnet_set_settings(Sim.Handle, &S) == 0;
}

FKspCommNetState FKspCommNet::State(const FKspSim& Sim)
{
	FKspCommNetState Out;
	if (!Sim.Handle)
	{
		return Out;
	}
	kspcore_commnet_state S;
	FMemory::Memzero(S);
	S.struct_size = sizeof(S);
	FKspFpGuard Guard;
	if (kspcore_commnet_get_state(Sim.Handle, &S) != 0)
	{
		return Out;
	}
	Out.bRunning = S.running != 0;
	Out.bHasVessel = S.has_vessel != 0;
	Out.bConnected = S.connected != 0;
	Out.bConnectedHome = S.connected_home != 0;
	Out.bPlasma = S.in_plasma != 0;
	Out.Signal = S.signal;
	Out.ControlState = S.control_state;
	Out.ControlLevel = S.control_level;
	Out.Hops = S.hops;
	Out.Stations = S.stations;
	Out.Strength = S.strength;
	return Out;
}

void FKspCommNet::Lines(const FKspSim& Sim, bool bPathOnly, TArray<FKspCommNetLine>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const int32 Count = kspcore_commnet_get_lines(Sim.Handle, bPathOnly ? 1 : 0, nullptr, 0);
	if (Count <= 0)
	{
		return;
	}
	TArray<kspcore_commnet_line> Raw;
	Raw.SetNumZeroed(Count);
	const int32 Written = FMath::Min(Count, kspcore_commnet_get_lines(Sim.Handle, bPathOnly ? 1 : 0, Raw.GetData(), Count));
	Out.Reserve(Written);
	for (int32 I = 0; I < Written; ++I)
	{
		const kspcore_commnet_line& L = Raw[I];
		FKspCommNetLine& Line = Out.AddDefaulted_GetRef();
		Line.From = FKspAxis::PositionToUe(FVector(L.from[0], L.from[1], L.from[2]));
		Line.To = FKspAxis::PositionToUe(FVector(L.to[0], L.to[1], L.to[2]));
		Line.Strength = L.strength;
		Line.Kind = L.kind;
		Line.bOnPath = L.on_path != 0;
		Line.FromName = UTF8_TO_TCHAR(L.from_name);
		Line.ToName = UTF8_TO_TCHAR(L.to_name);
	}
}
