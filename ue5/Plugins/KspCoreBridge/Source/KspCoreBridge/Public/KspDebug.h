#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** KSPCORE_CONSOLE_* (kspcore_debug.h). */
namespace KspConsoleStatus
{
	inline constexpr int32 Ok = 0;
	inline constexpr int32 Unknown = 1;
	inline constexpr int32 BadArgs = 2;
	inline constexpr int32 Unavailable = 3;
	inline constexpr int32 Refused = 4;
	inline constexpr int32 Failed = -1;
}

struct FKspConsoleReply
{
	int32 Status = KspConsoleStatus::Unavailable;
	FString Text;
};

struct FKspConsoleCommand
{
	FString Name, Help;
};

/** kspcore_debug_value: group "cheat", "gravity" or "physics". */
struct FKspDebugValue
{
	FString Group, Name;
	bool bSwitch = false;
	double Value = 0.0, Original = 0.0;
};

/** kspcore_debug_contract. */
struct FKspDebugContract
{
	FString Type, Title;
	int32 Index = 0;
	bool bFinished = false, bCanDecline = false, bCanCancel = false;
	/** Contract.State. */
	int32 State = 0;
	int32 Prestige = 0;
};

/** kspcore_debug_kerbal. */
struct FKspDebugKerbal
{
	FString Name, Trait;
	int32 Type = 0, Status = 0, Gender = 0, Level = 0;
	bool bBadass = false, bVeteran = false;
	double Experience = 0.0, Courage = 0.0, Stupidity = 0.0;
};

/** The debug console and the Alt+F12 screens of core's C ABI (kspcore_debug.h, WP-58a / 58b). A sim without a game answers Unavailable. */
struct KSPCOREBRIDGE_API FKspDebug
{
	static FKspConsoleReply Execute(FKspSim& Sim, const FString& Line);
	static TArray<FKspConsoleCommand> Commands(FKspSim& Sim);
	/** CheatOptions as KSPCORE_CHEAT_* bits. */
	static uint32 Cheats(FKspSim& Sim);
	static TArray<FKspDebugValue> Values(FKspSim& Sim);
	/** KspConsoleStatus. */
	static int32 SetValue(FKspSim& Sim, const FString& Group, const FString& Name, double Value);
	static TArray<FKspDebugContract> Contracts(FKspSim& Sim);
	static TArray<FKspDebugKerbal> Kerbals(FKspSim& Sim);
};
