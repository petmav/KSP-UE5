#include "KspDebug.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_game.h"

static_assert(KspConsoleStatus::Ok == KSPCORE_CONSOLE_OK && KspConsoleStatus::Unknown == KSPCORE_CONSOLE_UNKNOWN &&
	KspConsoleStatus::BadArgs == KSPCORE_CONSOLE_BAD_ARGS && KspConsoleStatus::Unavailable == KSPCORE_CONSOLE_UNAVAILABLE &&
	KspConsoleStatus::Refused == KSPCORE_CONSOLE_REFUSED && KspConsoleStatus::Failed == KSPCORE_CONSOLE_FAILED);

// named: the module is compiled as one unit with the other bridge sources and their helpers
namespace KspDebugBridge
{
	/** Calls a kspcore_debug_* list function twice: the count, then the rows. The strings live until the next call, so Convert copies. */
	template <class TRow, class TOut, class TRead, class TConvert>
	TArray<TOut> Rows(TRead Read, TConvert Convert)
	{
		TArray<TRow> Raw;
		Raw.SetNumZeroed(int32(Read(nullptr, size_t(0))));
		Raw.SetNum(FMath::Min(Raw.Num(), int32(Read(Raw.GetData(), size_t(Raw.Num())))));
		TArray<TOut> Out;
		Out.Reserve(Raw.Num());
		for (const TRow& Row : Raw)
		{
			Out.Add(Convert(Row));
		}
		return Out;
	}
}

FKspConsoleReply FKspDebug::Execute(FKspSim& Sim, const FString& Line)
{
	FKspFpGuard Guard;
	FKspConsoleReply Reply;
	if (!Sim.Handle)
	{
		return Reply;
	}
	const char* Text = "";
	Reply.Status = kspcore_console_execute(Sim.Handle, TCHAR_TO_UTF8(*Line), &Text);
	Reply.Text = UTF8_TO_TCHAR(Text);
	if (Reply.Text.IsEmpty() && Reply.Status != KspConsoleStatus::Ok)
	{
		Reply.Text = UTF8_TO_TCHAR(kspcore_last_error());
	}
	return Reply;
}

TArray<FKspConsoleCommand> FKspDebug::Commands(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return KspDebugBridge::Rows<kspcore_console_command, FKspConsoleCommand>(
		[&Sim](kspcore_console_command* Out, size_t Capacity) { return kspcore_console_commands(Sim.Handle, Out, Capacity); },
		[](const kspcore_console_command& Row) { return FKspConsoleCommand{ UTF8_TO_TCHAR(Row.name), UTF8_TO_TCHAR(Row.help) }; });
}

uint32 FKspDebug::Cheats(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle ? kspcore_cheats(Sim.Handle) : 0u;
}

TArray<FKspDebugValue> FKspDebug::Values(FKspSim& Sim)
{
	FKspFpGuard Guard;
	// a sim without a game answers 0 rows (the call would set the error text)
	if (!Sim.Handle || kspcore_game_current_scene(Sim.Handle) < 0)
	{
		return {};
	}
	return KspDebugBridge::Rows<kspcore_debug_value, FKspDebugValue>(
		[&Sim](kspcore_debug_value* Out, size_t Capacity) { return kspcore_debug_values(Sim.Handle, Out, Capacity); },
		[](const kspcore_debug_value& Row)
		{
			return FKspDebugValue{ UTF8_TO_TCHAR(Row.group), UTF8_TO_TCHAR(Row.name), Row.is_switch != 0, Row.value, Row.original };
		});
}

int32 FKspDebug::SetValue(FKspSim& Sim, const FString& Group, const FString& Name, double Value)
{
	FKspFpGuard Guard;
	return Sim.Handle ? kspcore_debug_set_value(Sim.Handle, TCHAR_TO_UTF8(*Group), TCHAR_TO_UTF8(*Name), Value) : KspConsoleStatus::Unavailable;
}

TArray<FKspDebugContract> FKspDebug::Contracts(FKspSim& Sim)
{
	FKspFpGuard Guard;
	if (!Sim.Handle || kspcore_game_current_scene(Sim.Handle) < 0)
	{
		return {};
	}
	return KspDebugBridge::Rows<kspcore_debug_contract, FKspDebugContract>(
		[&Sim](kspcore_debug_contract* Out, size_t Capacity) { return kspcore_debug_contracts(Sim.Handle, Out, Capacity); },
		[](const kspcore_debug_contract& Row)
		{
			FKspDebugContract Out;
			Out.Type = UTF8_TO_TCHAR(Row.type);
			Out.Title = UTF8_TO_TCHAR(Row.title);
			Out.Index = Row.index;
			Out.bFinished = Row.finished != 0;
			Out.bCanDecline = Row.can_decline != 0;
			Out.bCanCancel = Row.can_cancel != 0;
			Out.State = Row.state;
			Out.Prestige = Row.prestige;
			return Out;
		});
}

TArray<FKspDebugKerbal> FKspDebug::Kerbals(FKspSim& Sim)
{
	FKspFpGuard Guard;
	if (!Sim.Handle || kspcore_game_current_scene(Sim.Handle) < 0)
	{
		return {};
	}
	return KspDebugBridge::Rows<kspcore_debug_kerbal, FKspDebugKerbal>(
		[&Sim](kspcore_debug_kerbal* Out, size_t Capacity) { return kspcore_debug_kerbals(Sim.Handle, Out, Capacity); },
		[](const kspcore_debug_kerbal& Row)
		{
			FKspDebugKerbal Out;
			Out.Name = UTF8_TO_TCHAR(Row.name);
			Out.Trait = UTF8_TO_TCHAR(Row.trait);
			Out.Type = Row.type;
			Out.Status = Row.status;
			Out.Gender = Row.gender;
			Out.Level = Row.level;
			Out.bBadass = Row.badass != 0;
			Out.bVeteran = Row.veteran != 0;
			Out.Experience = Row.experience;
			Out.Courage = Row.courage;
			Out.Stupidity = Row.stupidity;
			return Out;
		});
}
