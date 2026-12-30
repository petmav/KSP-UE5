#include "KspEngineSettings.h"

#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Misc/CoreMisc.h"

namespace
{
	int32 IntSetting(const TCHAR* Name)
	{
		return FCString::Atoi(*FKspGame::GetSetting(Name));
	}

	bool BoolSetting(const TCHAR* Name)
	{
		return FKspGame::GetSetting(Name) == TEXT("True");
	}

	void SetCvar(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, ECVF_SetByGameSetting);
		}
		else
		{
			UE_LOG(LogKspShell, Warning, TEXT("settings: no console variable %s"), Name);
		}
	}

	/** A window or Slate change would resize the automation run's own screen. */
	bool TouchesWindow()
	{
		return !GIsAutomationTesting && !GIsEditor && FApp::CanEverRender();
	}
}

void FKspEngineSettings::Apply(const FString& Name)
{
	if (Name == TEXT("SCREEN_RESOLUTION_WIDTH") || Name == TEXT("SCREEN_RESOLUTION_HEIGHT") || Name == TEXT("FULLSCREEN"))
	{
		ApplyWindow();
	}
	else if (Name == TEXT("SYNC_VBL"))
	{
		const int32 Vbl = IntSetting(TEXT("SYNC_VBL"));
		SetCvar(TEXT("r.VSync"), Vbl > 0 ? 1.0f : 0.0f);
		SetCvar(TEXT("rhi.SyncInterval"), float(FMath::Max(Vbl, 1)));
	}
	else if (Name == TEXT("FRAMERATE_LIMIT"))
	{
		SetCvar(TEXT("t.MaxFPS"), float(FMath::Max(IntSetting(TEXT("FRAMERATE_LIMIT")), 0)));
	}
	else if (Name == TEXT("TEXTURE_QUALITY"))
	{
		SetCvar(TEXT("r.MipMapLODBias"), float(FMath::Max(IntSetting(TEXT("TEXTURE_QUALITY")), 0)));
	}
	else if (Name == TEXT("SHADOWS_QUALITY"))
	{
		SetCvar(TEXT("r.Shadow.CSM.MaxCascades"), float(FMath::Max(IntSetting(TEXT("SHADOWS_QUALITY")), 0)));
	}
	else if (Name == TEXT("ANTI_ALIASING"))
	{
		// Unreal's own method comes back when it is on again: MSAA needs the forward renderer
		static int32 Project = -1;
		IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"));
		if (Variable && Project < 0)
		{
			Project = Variable->GetInt();
		}
		SetCvar(TEXT("r.AntiAliasingMethod"), IntSetting(TEXT("ANTI_ALIASING")) > 0 ? float(FMath::Max(Project, 0)) : 0.0f);
	}
	else if (Name == TEXT("UI_SCALE"))
	{
		UiScale = FCString::Atof(*FKspGame::GetSetting(TEXT("UI_SCALE")));
		if (TouchesWindow() && FSlateApplication::IsInitialized() && UiScale > 0.0f)
		{
			FSlateApplication::Get().SetApplicationScale(UiScale);
		}
	}
	else if (Name == TEXT("SIMULATE_IN_BACKGROUND"))
	{
		bSimulateInBackground = BoolSetting(TEXT("SIMULATE_IN_BACKGROUND"));
	}
	else if (Name != TEXT("MASTER_VOLUME"))
	{
		Unsupported.AddUnique(Name);
		return;
	}
	Applied.AddUnique(Name);
}

void FKspEngineSettings::ApplyWindow()
{
	Resolution = FIntPoint(IntSetting(TEXT("SCREEN_RESOLUTION_WIDTH")), IntSetting(TEXT("SCREEN_RESOLUTION_HEIGHT")));
	bFullscreen = BoolSetting(TEXT("FULLSCREEN"));
	if (TouchesWindow() && GEngine && Resolution.X > 0 && Resolution.Y > 0)
	{
		GEngine->Exec(nullptr, *FString::Printf(TEXT("r.SetRes %dx%d%s"), Resolution.X, Resolution.Y, bFullscreen ? TEXT("f") : TEXT("w")));
	}
}

void FKspEngineSettings::ApplyAll(bool bWindow)
{
	Applied.Reset();
	Unsupported.Reset();
	if (bWindow)
	{
		Apply(TEXT("SCREEN_RESOLUTION_WIDTH"));
	}
	for (const TCHAR* Name : { TEXT("SYNC_VBL"), TEXT("FRAMERATE_LIMIT"), TEXT("TEXTURE_QUALITY"), TEXT("SHADOWS_QUALITY"), TEXT("ANTI_ALIASING"), TEXT("UI_SCALE"),
		TEXT("SIMULATE_IN_BACKGROUND") })
	{
		Apply(Name);
	}
}
