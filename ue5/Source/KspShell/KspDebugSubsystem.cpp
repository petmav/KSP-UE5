#include "KspDebugSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "KspAudioSubsystem.h"
#include "KspDebug.h"
#include "KspInputDevice.h"
#include "KspSceneDirector.h"
#include "KspSimSubsystem.h"

namespace
{
	/** The pages follow the game while the window is open. */
	constexpr double DebugRefreshSeconds = 0.5;
}

bool UKspDebugSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKspDebugSubsystem::Deinitialize()
{
	Close();
	Window.Reset();
	Super::Deinitialize();
}

UKspSimSubsystem* UKspDebugSubsystem::Sim() const
{
	return GetWorld()->GetSubsystem<UKspSimSubsystem>();
}

bool UKspDebugSubsystem::IsLoading() const
{
	const UKspSceneDirector* Director = GetWorld()->GetSubsystem<UKspSceneDirector>();
	return Director && Director->GetState() == EKspShellState::Loading;
}

void UKspDebugSubsystem::Hook(FKspInputDevice& Device)
{
	Device.KeyboardCaptured = [This = TWeakObjectPtr<UKspDebugSubsystem>(this)]
	{
		return This.IsValid() && This->bOpen && This->Window && This->Window->HasTextFocus();
	};
	Device.ExtraUiHover = [This = TWeakObjectPtr<UKspDebugSubsystem>(this)]
	{
		return This.IsValid() && This->bOpen && This->Window && This->Window->IsPointerOver();
	};
}

void UKspDebugSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UKspSimSubsystem* Subsystem = Sim();
	if (!Subsystem || !Subsystem->GetSim())
	{
		Close();
		return;
	}
	if (FKspInputDevice* Input = Subsystem->GetInputDevice())
	{
		// every tick: a new sim has a new device
		Hook(*Input);
		const bool bToggle = (Input->TakeDebugToggles() & 1) != 0;
		const bool bEscape = Input->TakeDebugEscapes() > 0;
		if (bToggle)
		{
			Toggle();
		}
		else if (bEscape)
		{
			Close();
		}
	}
	if (!bOpen)
	{
		return;
	}
	// the viewport may appear after the window was opened
	if (!bInViewport && GEngine->GameViewport && GetWorld()->GetGameViewport() == GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 30);
		bInViewport = true;
		if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
		{
			bCursorWasShown = Controller->ShouldShowMouseCursor();
			Controller->SetShowMouseCursor(true);
		}
		Window->FocusInput();
	}
	SinceRefresh += DeltaTime;
	if (SinceRefresh >= DebugRefreshSeconds)
	{
		Refresh();
	}
}

void UKspDebugSubsystem::Open()
{
	UKspSimSubsystem* Subsystem = Sim();
	if (bOpen || !Subsystem || !Subsystem->GetSim())
	{
		return;
	}
	if (!Window)
	{
		Window = SNew(SKspDebugWindow)
			.OnRun_Lambda([this](const FString& Line)
			{
				// the console's own lines come from the input line, the others from a button of a page
				RunLine(Line, Window->GetPage() != EKspDebugPage::Console);
			})
			.OnSet_UObject(this, &UKspDebugSubsystem::SetValue)
			.OnPage_Lambda([this](EKspDebugPage) { Refresh(); })
			.OnClosed_UObject(this, &UKspDebugSubsystem::Close);
	}
	bOpen = true;
	Window->SetLog(Log);
	Refresh();
}

void UKspDebugSubsystem::Close()
{
	if (!bOpen)
	{
		return;
	}
	bOpen = false;
	if (bInViewport && GEngine && GEngine->GameViewport)
	{
		const bool bHadFocus = Window->HasTextFocus();
		GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
		if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
		{
			Controller->SetShowMouseCursor(bCursorWasShown);
		}
		if (bHadFocus && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
	bInViewport = false;
}

void UKspDebugSubsystem::RunLine(const FString& Line, bool bFromButton)
{
	UKspSimSubsystem* Subsystem = Sim();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	Log.Input(Line);
	FKspConsoleReply Reply;
	if (IsLoading())
	{
		Reply.Text = TEXT("unavailable while a scene loads");
	}
	else if (Core)
	{
		Reply = FKspDebug::Execute(*Core, Line);
	}
	Log.Reply(Reply);
	if (!Window)
	{
		return;
	}
	Window->SetLog(Log);
	if (bFromButton)
	{
		Window->SetStatus(Reply.Text, Reply.Status);
		if (UKspAudioSubsystem* Audio = GetWorld()->GetSubsystem<UKspAudioSubsystem>())
		{
			Audio->Cue(TEXT("KspUi.click"));
		}
	}
	Refresh();
}

void UKspDebugSubsystem::SetValue(const FString& Group, const FString& Name, double Value)
{
	UKspSimSubsystem* Subsystem = Sim();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	if (!Core || IsLoading())
	{
		return;
	}
	const int32 Result = FKspDebug::SetValue(*Core, Group, Name, Value);
	Window->SetStatus(Result == KspConsoleStatus::Ok ? Group + TEXT(" ") + Name + TEXT(" = ") + KspDebugModel::FormatNumber(Value)
		: Group + TEXT(" ") + Name + TEXT(": not set"), Result);
	if (UKspAudioSubsystem* Audio = GetWorld()->GetSubsystem<UKspAudioSubsystem>())
	{
		Audio->Cue(TEXT("KspUi.click"));
	}
	Refresh();
}

void UKspDebugSubsystem::Refresh()
{
	SinceRefresh = 0.0;
	UKspSimSubsystem* Subsystem = Sim();
	FKspSim* Core = Subsystem ? Subsystem->MutableSim() : nullptr;
	if (!bOpen || !Window || !Core)
	{
		return;
	}
	const bool bLoading = IsLoading();
	// without rows the matching console command says in core's words why there are none
	auto Why = [Core, bLoading](int32 Rows, const TCHAR* Line)
	{
		if (bLoading)
		{
			return FString(TEXT("unavailable while a scene loads"));
		}
		if (Rows > 0)
		{
			return FString();
		}
		const FKspConsoleReply Reply = FKspDebug::Execute(*Core, Line);
		return Reply.Status == KspConsoleStatus::Ok ? Reply.Text : TEXT("unavailable here: ") + Reply.Text;
	};
	switch (Window->GetPage())
	{
	case EKspDebugPage::Cheats:
	case EKspDebugPage::Physics:
	{
		const TArray<FKspDebugValue> Values = bLoading ? TArray<FKspDebugValue>() : FKspDebug::Values(*Core);
		Window->SetValues(Values, Why(Values.Num(), TEXT("/cheat")));
		break;
	}
	case EKspDebugPage::Contracts:
	{
		const TArray<FKspDebugContract> List = bLoading ? TArray<FKspDebugContract>() : FKspDebug::Contracts(*Core);
		Window->SetContracts(List, Why(List.Num(), TEXT("/contracts")));
		break;
	}
	case EKspDebugPage::Kerbals:
	{
		const TArray<FKspDebugKerbal> List = bLoading ? TArray<FKspDebugKerbal>() : FKspDebug::Kerbals(*Core);
		Window->SetKerbals(List, Why(List.Num(), TEXT("/kerbals")));
		break;
	}
	default:
		break;
	}
}
