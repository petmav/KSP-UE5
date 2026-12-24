#pragma once

#include "CoreMinimal.h"
#include "KspDebug.h"

/**
 * What the debug window (WP-UE-58) decides, apart from how it looks: the input line's history, the console's output list and the commands
 * behind the buttons of the contract and kerbal pages. No widgets, no world.
 */

/** The lines typed before, walked with arrow up and arrow down. */
class KSPUI_API FKspConsoleHistory
{
public:
	/** A submitted line; an empty one or a repeat of the newest is not kept. The walk starts again below the newest. */
	void Add(const FString& Line);
	/** Arrow up: the next older line into InOut. False (InOut unchanged) at the oldest or without history. */
	bool Older(FString& InOut);
	/** Arrow down: the next newer line, at the end the text that was typed before arrow up. False below the newest. */
	bool Newer(FString& InOut);
	int32 Num() const { return Lines.Num(); }

private:
	TArray<FString> Lines;
	/** Index of the line shown; Lines.Num() = the line being typed. */
	int32 At = 0;
	FString Draft;
};

struct FKspConsoleLine
{
	FString Text;
	/** KspConsoleStatus of the answer; Ok for the echoed input. */
	int32 Status = KspConsoleStatus::Ok;
	bool bInput = false;
};

/** The console's output list, the oldest lines dropped beyond Capacity. */
class KSPUI_API FKspConsoleLog
{
public:
	static constexpr int32 Capacity = 500;

	void Input(const FString& Line);
	/** An answer of core; its text is split into lines. An answer without text and not Ok says why in words. */
	void Reply(const FKspConsoleReply& Reply);
	const TArray<FKspConsoleLine>& GetLines() const { return Lines; }
	/** Changes with every addition, also once the list is full. */
	uint32 GetSerial() const { return Serial; }

private:
	void Push(FKspConsoleLine Line);

	TArray<FKspConsoleLine> Lines;
	uint32 Serial = 0;
};

/** A button of a list row and the console line it runs. */
struct FKspDebugAction
{
	FString Label;
	FString Command;
};

namespace KspDebugModel
{
	/** ScreenContractExistingItem.cs:93 and :113: accept or complete, decline or cancel; a finished contract can be removed. */
	KSPUI_API TArray<FKspDebugAction> ContractActions(const FKspDebugContract& Contract);
	/** Respawn (dead or missing) and remove; neither is a button of KSP's own screen (WP-58b). */
	KSPUI_API TArray<FKspDebugAction> KerbalActions(const FKspDebugKerbal& Kerbal);
	KSPUI_API FString ContractStateName(int32 State);
	KSPUI_API FString ContractPrestigeName(int32 Prestige);
	KSPUI_API FString KerbalStatusName(int32 Status);
	KSPUI_API FString KerbalTypeName(int32 Type);
	/** A switch's caption; says so where core's switch needs a part of the shell that is not there. */
	KSPUI_API FString SwitchCaption(const FKspDebugValue& Value);
	/** A number of a physics global as typed; false when the text is not one. */
	KSPUI_API bool ParseNumber(const FString& Text, double& Out);
	KSPUI_API FString FormatNumber(double Value);
}
