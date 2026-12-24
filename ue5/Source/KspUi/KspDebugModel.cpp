#include "KspDebugModel.h"

void FKspConsoleHistory::Add(const FString& Line)
{
	if (!Line.IsEmpty() && (Lines.IsEmpty() || Lines.Last() != Line))
	{
		Lines.Add(Line);
	}
	At = Lines.Num();
	Draft.Reset();
}

bool FKspConsoleHistory::Older(FString& InOut)
{
	if (At <= 0)
	{
		return false;
	}
	if (At == Lines.Num())
	{
		Draft = InOut;
	}
	InOut = Lines[--At];
	return true;
}

bool FKspConsoleHistory::Newer(FString& InOut)
{
	if (At >= Lines.Num())
	{
		return false;
	}
	InOut = ++At == Lines.Num() ? Draft : Lines[At];
	return true;
}

void FKspConsoleLog::Push(FKspConsoleLine Line)
{
	Lines.Add(MoveTemp(Line));
	if (Lines.Num() > Capacity)
	{
		Lines.RemoveAt(0, Lines.Num() - Capacity);
	}
	++Serial;
}

void FKspConsoleLog::Input(const FString& Line)
{
	Push({ TEXT("> ") + Line, KspConsoleStatus::Ok, true });
}

void FKspConsoleLog::Reply(const FKspConsoleReply& Reply)
{
	TArray<FString> Split;
	Reply.Text.ParseIntoArrayLines(Split, false);
	while (Split.Num() && Split.Last().IsEmpty())
	{
		Split.Pop();
	}
	if (Split.IsEmpty() && Reply.Status != KspConsoleStatus::Ok)
	{
		Split.Add(Reply.Status == KspConsoleStatus::Unknown ? TEXT("unknown command")
			: Reply.Status == KspConsoleStatus::BadArgs ? TEXT("arguments missing or not understood")
			: Reply.Status == KspConsoleStatus::Unavailable ? TEXT("unavailable")
			: Reply.Status == KspConsoleStatus::Refused ? TEXT("refused")
			: TEXT("failed"));
	}
	for (FString& Text : Split)
	{
		Push({ MoveTemp(Text), Reply.Status, false });
	}
}

namespace KspDebugModel
{
	// Contract.State as kspcore_debug.h lists it
	constexpr int32 Offered = 1, Active = 5;
	// ProtoCrewMember.RosterStatus
	constexpr int32 Dead = 2, Missing = 3;

	TArray<FKspDebugAction> ContractActions(const FKspDebugContract& Contract)
	{
		TArray<FKspDebugAction> Out;
		auto Add = [&Out, &Contract](const TCHAR* Label, const TCHAR* Verb)
		{
			Out.Add({ Label, FString::Printf(TEXT("/contract %s %d"), Verb, Contract.Index) });
		};
		if (Contract.bFinished)
		{
			Add(TEXT("remove"), TEXT("remove"));
			return Out;
		}
		if (Contract.State == Offered)
		{
			Add(TEXT("accept"), TEXT("accept"));
			if (Contract.bCanDecline)
			{
				Add(TEXT("decline"), TEXT("decline"));
			}
		}
		else if (Contract.State == Active)
		{
			Add(TEXT("complete"), TEXT("complete"));
			if (Contract.bCanCancel)
			{
				Add(TEXT("cancel"), TEXT("cancel"));
			}
		}
		return Out;
	}

	TArray<FKspDebugAction> KerbalActions(const FKspDebugKerbal& Kerbal)
	{
		TArray<FKspDebugAction> Out;
		if (Kerbal.Status == Dead || Kerbal.Status == Missing)
		{
			Out.Add({ TEXT("respawn"), TEXT("/kerbal respawn ") + Kerbal.Name });
		}
		Out.Add({ TEXT("remove"), TEXT("/kerbal remove ") + Kerbal.Name });
		return Out;
	}

	FString ContractStateName(int32 State)
	{
		static const TCHAR* const Names[] = { TEXT("Generated"), TEXT("Offered"), TEXT("OfferExpired"), TEXT("Declined"), TEXT("Cancelled"),
			TEXT("Active"), TEXT("Completed"), TEXT("DeadlineExpired"), TEXT("Failed"), TEXT("Withdrawn") };
		return State >= 0 && State < UE_ARRAY_COUNT(Names) ? FString(Names[State]) : FString::FromInt(State);
	}

	FString ContractPrestigeName(int32 Prestige)
	{
		return Prestige == 0 ? TEXT("Trivial") : Prestige == 1 ? TEXT("Significant") : Prestige == 2 ? TEXT("Exceptional") : TEXT("?");
	}

	FString KerbalStatusName(int32 Status)
	{
		return Status == 0 ? TEXT("Available") : Status == 1 ? TEXT("Assigned") : Status == Dead ? TEXT("Dead") : Status == Missing ? TEXT("Missing") : TEXT("?");
	}

	FString KerbalTypeName(int32 Type)
	{
		return Type == 0 ? TEXT("Crew") : Type == 1 ? TEXT("Applicant") : Type == 2 ? TEXT("Unowned") : Type == 3 ? TEXT("Tourist") : TEXT("?");
	}

	FString SwitchCaption(const FKspDebugValue& Value)
	{
		if (Value.Group == TEXT("gravity"))
		{
			return TEXT("hack gravity");
		}
		if (Value.Name == TEXT("biomesvisible"))
		{
			return Value.Name + TEXT(" (this shell draws no overlay yet)");
		}
		if (Value.Name == TEXT("middleclicksetposition"))
		{
			return Value.Name + TEXT(" (this shell sends no click yet)");
		}
		return Value.Name;
	}

	bool ParseNumber(const FString& Text, double& Out)
	{
		// sign, digits with at most one point, exponent: Atod alone would take "2x" as 2
		const FString Trimmed = Text.TrimStartAndEnd();
		const TCHAR* At = *Trimmed;
		auto Sign = [&At] { if (*At == '+' || *At == '-') { ++At; } };
		auto Digits = [&At] { int32 Count = 0; for (; FChar::IsDigit(*At); ++At) { ++Count; } return Count; };
		Sign();
		int32 Mantissa = Digits();
		if (*At == '.')
		{
			++At;
			Mantissa += Digits();
		}
		if (Mantissa == 0)
		{
			return false;
		}
		if (*At == 'e' || *At == 'E')
		{
			++At;
			Sign();
			if (Digits() == 0)
			{
				return false;
			}
		}
		const double Value = FCString::Atod(*Trimmed);
		if (*At != 0 || !FMath::IsFinite(Value))
		{
			return false;
		}
		Out = Value;
		return true;
	}

	FString FormatNumber(double Value)
	{
		return FString::Printf(TEXT("%.9g"), Value);
	}
}
