#include "KspSceneFlow.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"

bool FKspSceneFlow::QuickSave(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_quicksave(Sim.Handle) == 1;
}

bool FKspSceneFlow::QuickLoad(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_quickload(Sim.Handle) == 1;
}

bool FKspSceneFlow::ResumeQuickSave(FKspSim& Sim, const FString& SaveName)
{
	FKspFpGuard Guard;
	Sim.ApplyCommStations();
	return Sim.Handle && kspcore_game_resume_flight(Sim.Handle, TCHAR_TO_UTF8(*SaveName), "quicksave") == 1;
}

bool FKspSceneFlow::RevertToLaunch(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_revert_to_launch(Sim.Handle) == 1;
}

bool FKspSceneFlow::LoadScene(FKspSim& Sim, int32 Scene)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_load_scene(Sim.Handle, Scene) == 1;
}

bool FKspSceneFlow::ExitToMainMenu(FKspSim& Sim)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_game_exit_to_main_menu(Sim.Handle) == 1;
}

void FKspSceneFlow::SetPause(FKspSim& Sim, bool bPaused)
{
	Sim.SubmitCommand(KSPCORE_CMD_PAUSE, bPaused ? 1 : 0);
}

bool FKspSceneFlow::PauseState(FKspSim& Sim, FKspPauseState& Out)
{
	FKspFpGuard Guard;
	kspcore_pause_menu Menu;
	FMemory::Memzero(Menu);
	Menu.struct_size = sizeof(Menu);
	if (!Sim.Handle || kspcore_game_current_scene(Sim.Handle) != KSPCORE_SCENE_FLIGHT || kspcore_game_pause_menu(Sim.Handle, &Menu) != 1)
	{
		return false;
	}
	Out.bPaused = Menu.paused != 0;
	Out.bPauseUnlocked = Menu.pause_unlocked != 0;
	Out.PauseKeySerial = Menu.pause_key_serial;
	Out.bRevertShown = Menu.revert_shown != 0;
	Out.bRevertEnabled = Menu.revert_enabled != 0;
	Out.bRevertToLaunch = Menu.revert_to_launch != 0;
	Out.bLoadShown = Menu.load_shown != 0;
	Out.bHasQuickSave = Menu.has_quicksave != 0;
	Out.bSaveShown = Menu.save_shown != 0;
	Out.bSaveEnabled = Menu.save_enabled != 0;
	Out.bMainMenuShown = Menu.main_menu_shown != 0;
	Out.ClearToSave = Menu.clear_to_save;
	Out.bCanRestart = Menu.can_restart != 0;
	Out.bConfirmExit = Menu.confirm_exit != 0;
	Out.Title = UTF8_TO_TCHAR(Menu.title);
	Out.RevertAge = UTF8_TO_TCHAR(Menu.revert_age);
	Out.ExitAge = UTF8_TO_TCHAR(Menu.exit_age);
	return true;
}

TArray<FString> FKspSceneFlow::SceneEvents(FKspSim& Sim)
{
	FKspFpGuard Guard;
	TArray<FString> Lines;
	if (Sim.Handle)
	{
		const FString Text = UTF8_TO_TCHAR(kspcore_game_scene_events(Sim.Handle));
		Text.ParseIntoArrayLines(Lines);
	}
	return Lines;
}

FString FKspSceneFlow::Localize(const TCHAR* Tag, const FString* Arg)
{
	FKspFpGuard Guard;
	const FTCHARToUTF8 TagUtf8(Tag);
	const char* Text = Arg ? kspcore_game_localize(TagUtf8.Get(), TCHAR_TO_UTF8(**Arg)) : kspcore_game_localize(TagUtf8.Get(), nullptr);
	// the dictionary keeps the file's escapes
	return FString(UTF8_TO_TCHAR(Text)).Replace(TEXT("\\n"), TEXT("\n"));
}
