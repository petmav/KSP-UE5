#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** kspcore_pause_menu: what PauseMenu.draw and its sub dialogs test (PauseMenu.cs:157), with the game's texts resolved. */
struct FKspPauseState
{
	bool bPaused = false;
	/** InputLockManager.IsUnlocked(ControlTypes.PAUSE). */
	bool bPauseUnlocked = false;
	/** Counts the frames in which GameSettings.PAUSE went up. */
	uint32 PauseKeySerial = 0;
	bool bRevertShown = false, bRevertEnabled = false, bRevertToLaunch = false;
	bool bLoadShown = false, bHasQuickSave = false;
	bool bSaveShown = false, bSaveEnabled = false;
	bool bMainMenuShown = false;
	/** ClearToSaveStatus; 0 = CLEAR. */
	int32 ClearToSave = 0;
	bool bCanRestart = false;
	bool bConfirmExit = false;
	FString Title, RevertAge, ExitAge;
};

/** The scene flow part of core's C ABI (kspcore_game.h, WP-UE-17): quicksave and quickload, revert, main menu, pause menu state. */
struct KSPCOREBRIDGE_API FKspSceneFlow
{
	static bool QuickSave(FKspSim& Sim);
	static bool QuickLoad(FKspSim& Sim);
	/** Resumes <save>/quicksave.sfs from any scene: queues the FLIGHT scene load. */
	static bool ResumeQuickSave(FKspSim& Sim, const FString& SaveName);
	static bool RevertToLaunch(FKspSim& Sim);
	/** HighLogic.LoadScene. */
	static bool LoadScene(FKspSim& Sim, int32 Scene);
	/** PauseMenu.saveAndExit to the main menu. */
	static bool ExitToMainMenu(FKspSim& Sim);
	/** FlightDriver.SetPause, applied by the next frame. */
	static void SetPause(FKspSim& Sim, bool bPaused);
	/** False outside a flight scene. */
	static bool PauseState(FKspSim& Sim, FKspPauseState& Out);
	/** HighLogic's scene events since the sim was made ("request:7", "switch:2>7", "loaded:7", "gui:7"), one per entry. */
	static TArray<FString> SceneEvents(FKspSim& Sim);
	/** Localizer.Format over the loaded game database. */
	static FString Localize(const TCHAR* Tag, const FString* Arg = nullptr);
};
