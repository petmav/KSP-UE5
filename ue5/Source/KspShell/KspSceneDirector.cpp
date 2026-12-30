#include "KspSceneDirector.h"
#include "KspSettingsMenu.h"
#include "KspTutorial.h"
#include "KspTutorialHost.h"
#include "KspCareerPanels.h"
#include "KspCareerShell.h"

#include "Engine/Engine.h"
#include "KspEditor.h"
#include "KspEditorScreen.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "KspHudAssets.h"
#include "Framework/Application/SlateApplication.h"
#include "KspInputDevice.h"
#include "KspLoadingScreen.h"
#include "KspMenuScene.h"
#include "KspPartAssets.h"
#include "KspStyle.h"
#include "KspMenu.h"
#include "KspShell.h"
#include "KspSimSubsystem.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "UnrealClient.h"

const FName UKspSceneDirector::StartSandbox(TEXT("StartSandbox"));
const FName UKspSceneDirector::ResumeQuickSave(TEXT("ResumeQuickSave"));
const FName UKspSceneDirector::Quit(TEXT("Quit"));
const FName UKspSceneDirector::Resume(TEXT("Resume"));
const FName UKspSceneDirector::Revert(TEXT("Revert"));
const FName UKspSceneDirector::Load(TEXT("Load"));
const FName UKspSceneDirector::Save(TEXT("Save"));
const FName UKspSceneDirector::MainMenu(TEXT("MainMenu"));
const FName UKspSceneDirector::StartGame(TEXT("StartGame"));
const FName UKspSceneDirector::BackStage(TEXT("BackStage"));
const FName UKspSceneDirector::RevertToLaunch(TEXT("RevertToLaunch"));
const FName UKspSceneDirector::Cancel(TEXT("Cancel"));
const FName UKspSceneDirector::ExitToMenu(TEXT("ExitToMenu"));
const FName UKspSceneDirector::QuitScenario(TEXT("QuitScenario"));
const FName UKspSceneDirector::LeaveAnyway(TEXT("LeaveAnyway"));
const FName UKspSceneDirector::Abandon(TEXT("Abandon"));
const FName UKspSceneDirector::OpenVab(TEXT("OpenVab"));
const FName UKspSceneDirector::OpenSph(TEXT("OpenSph"));
const FName UKspSceneDirector::RevertToEditor(TEXT("RevertToEditor"));
const FName UKspSceneDirector::NewGame(TEXT("NewGame"));
const FName UKspSceneDirector::LoadGame(TEXT("LoadGame"));
const FName UKspSceneDirector::ToSpaceCenter(TEXT("ToSpaceCenter"));
const FName UKspSceneDirector::RecoverVessel(TEXT("RecoverVessel"));
const FName UKspSceneDirector::Settings(TEXT("Settings"));
const FName UKspSceneDirector::Training(TEXT("Training"));
const FName UKspSceneDirector::Scenarios(TEXT("Scenarios"));

namespace
{
	FString ArtDirectory()
	{
		FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		FParse::Value(FCommandLine::Get(), TEXT("KspHudAssets="), Art);
		return Art;
	}
}

bool UKspSceneDirector::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

UKspSimSubsystem& UKspSceneDirector::Sim() const
{
	return *GetWorld()->GetSubsystem<UKspSimSubsystem>();
}

void UKspSceneDirector::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	const TCHAR* CommandLine = FCommandLine::Get();
	FString EditorName;
	FParse::Value(CommandLine, TEXT("KspEditor="), EditorName);
	if (!FParse::Param(CommandLine, TEXT("KspMenu")) && EditorName.IsEmpty())
	{
		return;
	}
	if (!EditorName.IsEmpty())
	{
		AutoEditor = EditorName == TEXT("SPH") ? 2 : 1;
		FParse::Value(CommandLine, TEXT("KspEditorCraft="), AutoEditorCraft);
	}
	const FString Repo = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
	FKspShellSession Command;
	Command.Config = UKspSimSubsystem::DefaultGameConfig();
	FParse::Value(CommandLine, TEXT("KspReducedModels="), Command.Config.ReducedModelDir);
	FParse::Value(CommandLine, TEXT("KspSite="), Command.Site);
	Command.Craft = TEXT("harness/inputs/Ships/VAB/Kerbal X.craft");
	FParse::Value(CommandLine, TEXT("KspCraft="), Command.Craft);
	if (FPaths::IsRelative(Command.Craft))
	{
		Command.Craft = FPaths::Combine(Repo, Command.Craft);
	}
	FParse::Value(CommandLine, TEXT("KspMenuAuto="), AutoEntry);
	FParse::Value(CommandLine, TEXT("KspMenuShots="), ShotDir);
	if (!AutoEditorCraft.IsEmpty() && FPaths::IsRelative(AutoEditorCraft))
	{
		AutoEditorCraft = FPaths::Combine(Repo, AutoEditorCraft);
	}
	// the game's loading picture first, then the start (which reads the game's data and draws nothing meanwhile)
	Assets = MakeShared<FKspHudAssets>(ArtDirectory());
	LoadingPicture = FApp::CanEverRender() ? SKspLoadingScreen::Make(ArtDirectory(), *Assets, nullptr) : nullptr;
	if (LoadingPicture)
	{
		Pending = Command;
		StartWait = 4;
		FKspMenuContent Content;
		Content.Screen = LoadingPicture;
		SetMenu(Content);
		return;
	}
	BeginStart(Command);
}

void UKspSceneDirector::BeginStart(const FKspShellSession& Command)
{
	FString Error;
	if (!Start(Command, Error))
	{
		UE_LOG(LogKspShell, Error, TEXT("-KspMenu failed: %s"), *Error);
		ShowProblem(Error);
	}
	else if (AutoEditor != 0)
	{
		StartEditor(AutoEditor, AutoEditorCraft);
	}
}

bool UKspSceneDirector::Start(const FKspShellSession& InSession, FString& OutError)
{
	Shutdown();
	Session = InSession;
	if (!Sim().StartSim(Session.Config, OutError))
	{
		return false;
	}
	Sim().SceneLoadHandler = [this](int32 Scene) { return OnSceneRequested(Scene); };
	Assets = MakeShared<FKspHudAssets>(ArtDirectory());
	FKspCareerHost Host;
	Host.ShowMainMenu = [this]() { ShowMainMenu(); };
	Host.HideMainMenu = [this]() { RemoveMenu(); };
	Host.ChangeScene = [this](TFunction<bool()> Call) { return ChangeScene(MoveTemp(Call)); };
	Career = MakeShared<FKspCareerShell>(Sim(), Assets.ToSharedRef(), Session, MoveTemp(Host));
	LoadCount = 0;
	FirstFlightReadySeconds = 0.0;
	Sim().ApplyStartupSettings();
	MenuScene = NewObject<UKspMenuScene>(this);
	if (MenuScene->Load(ArtDirectory(), FPaths::ConvertRelativePathToFull(FPaths::Combine(Session.Config.DataDir, TEXT(".."), TEXT(".."))), [this](const FString& Tag) { return Text(*Tag); }))
	{
		// entries of parts of the game this shell has nothing of: the expansions' missions and their shop
		MenuScene->GetLabels().RemoveAll([](const FKspMenuLabel& L)
		{
			return L.Name == TEXT("BaseMissions") || L.Name == TEXT("BuySerenity") || L.Name == TEXT("BuyMakingHistory")
				|| L.Name == TEXT("PlayMissions") || L.Name == TEXT("MissionBuilder");
		});
	}
	ShowMainMenu();
	return true;
}

void UKspSceneDirector::CloseEditor()
{
	if (Editor)
	{
		if (UWorld* World = GetWorld())
		{
			if (UKspSimSubsystem* Subsystem = World->GetSubsystem<UKspSimSubsystem>())
			{
				Subsystem->SceneView = nullptr;
			}
		}
		Editor.Reset();
	}
}

void UKspSceneDirector::Shutdown()
{
	TrainingMenu.Reset();
	SettingsMenu.Reset();
	CloseEditor();
	RemoveMenu();
	HideMenuScene();
	MenuScene = nullptr;
	Pending.Reset();
	if (Career)
	{
		Sim().SceneView = nullptr;
		Career.Reset();
	}
	Assets.Reset();
	if (State != EKspShellState::Off)
	{
		State = EKspShellState::Off;
		PauseDialog = EKspPauseDialog::None;
		bOpeningPause = false;
		Sim().SceneLoadHandler = nullptr;
		Sim().bHold = false;
		Sim().StopSim();
	}
}

void UKspSceneDirector::Deinitialize()
{
	// the sim subsystem stops its own sim; it may be gone already
	TrainingMenu.Reset();
	SettingsMenu.Reset();
	CloseEditor();
	RemoveMenu();
	HideMenuScene();
	if (Career)
	{
		if (UKspSimSubsystem* Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UKspSimSubsystem>() : nullptr)
		{
			Subsystem->SceneView = nullptr;
		}
		Career.Reset();
	}
	Assets.Reset();
	State = EKspShellState::Off;
	Super::Deinitialize();
}

void UKspSceneDirector::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	AttachMenu();   // the viewport may appear after the menu
	if (Pending)
	{
		if (--StartWait <= 0)
		{
			const FKspShellSession Command = *Pending;
			Pending.Reset();
			BeginStart(Command);
			LoadingPicture.Reset();
		}
		return;
	}
	if (LoadingPicture && State != EKspShellState::Loading)
	{
		LoadingPicture.Reset();
	}
	if (State == EKspShellState::Off)
	{
		return;
	}
	if (!Sim().GetSim())
	{
		const FString Why = FKspSim::LastError();
		UE_LOG(LogKspShell, Error, TEXT("scene director: the sim stopped: %s"), *Why);
		Shutdown();
		ShowProblem(Why);
		return;
	}
	if (IsSettingsOpen())
	{
		if (Sim().bHold)
		{
			Sim().PumpCapturedInput();
		}
		SettingsMenu->Tick();
	}
	if (State == EKspShellState::Loading && TargetScene >= 0)
	{
		TickLoading();
	}
	else if (State == EKspShellState::Loading && !CheckLoadAnswer())
	{
		return;
	}
	else if (State == EKspShellState::Flight)
	{
		TickFlight();
	}
	if (Career && State != EKspShellState::Loading && Sim().GetSim())
	{
		Career->Tick(DeltaTime);
	}
	if (!AutoEntry.IsEmpty() || !ShotDir.IsEmpty())
	{
		TickAutomation();
	}
	TickMenuScene(DeltaTime);
}

// ---- scene loads --------------------------------------------------------------------------------------------------------------

bool UKspSceneDirector::OnSceneRequested(int32 Scene)
{
	if (State != EKspShellState::Loading)
	{
		ShowLoadingScreen();   // asked by core (F9) or by a button that has not put the screen up
	}
	if (Career)
	{
		Career->Close();   // also a load core asked for by itself (a recovery, the tracking station's "Fly")
	}
	TargetScene = Scene;
	Step = ELoadStep::ShowScreen;
	Sim().bHold = true;
	return true;
}

void UKspSceneDirector::TickLoading()
{
	// what is pressed at the loading screen (and what was typed in the menu before it) reaches neither the frames core runs behind it nor the scene
	if (FKspInputDevice* Device = Sim().GetInputDevice())
	{
		Device->Forget();
	}
	switch (Step)
	{
	case ELoadStep::ShowScreen:
		// this frame shows the loading screen; the next ones block on the work
		if (LoadingScreenShown && !LoadingScreenShown())
		{
			return;
		}
		Step = ELoadStep::Release;
		return;
	case ELoadStep::Release:
		CloseEditor();
		Sim().SceneView = nullptr;
		Sim().ReleaseSceneViews(true);
		Step = ELoadStep::Build;
		return;
	case ELoadStep::Build:
	{
		const double T0 = FPlatformTime::Seconds();
		// the scenes that are not a flight have a view of their own, there before the scene's first placement: the career screens', or the editor's.
		// The editor scene a launch from the space center goes through is not shown and stays with the career screens
		const bool bCareerScene = TargetScene == KspScene::SpaceCenter || TargetScene == KspScene::TrackStation
			|| (TargetScene == KspScene::Editor && Career->IsLaunching());
		Sim().SceneView = bCareerScene ? Career.Get() : nullptr;
		if (TargetScene == KspScene::Editor && !bCareerScene)
		{
			Editor = MakeShared<FKspEditorScreen>(Sim());
			Sim().SceneView = Editor.Get();
		}
		if (!Sim().CompleteSceneLoad(TargetScene))
		{
			return;   // the sim has stopped; the next tick shuts the shell down
		}
		++LoadCount;
		UE_LOG(LogKspShell, Log, TEXT("scene director: kspcore_scene_loaded(%d) took %.2f s"), TargetScene, FPlatformTime::Seconds() - T0);
		Sim().bHold = false;
		SettleFrames = 0;
		Step = ELoadStep::Settle;
		// their screens come up behind the loading screen, so that the scenery's materials are compiled before it goes
		if (TargetScene == KspScene::SpaceCenter)
		{
			Career->EnterSpaceCenter();
		}
		else if (TargetScene == KspScene::TrackStation)
		{
			Career->EnterTracking();
		}
		return;
	}
	case ELoadStep::Settle:
		// level-loaded and GUI-ready come with the frames after the load, in the main menu as in flight
		if (++SettleFrames >= FlightReadyFrames)
		{
			if (TargetScene == KspScene::Editor && Career->IsLaunching())
			{
				// a launch from the space center: nothing of the editor is shown; its pre-flight checks may ask
				LastLoadSeconds = FPlatformTime::Seconds() - LoadStartSeconds;
				State = EKspShellState::SpaceCenter;
				TargetScene = -1;
				RemoveMenu();
				Career->LaunchFromEditor();
				return;
			}
			if (TargetScene != KspScene::Flight && TargetScene != KspScene::Editor && TargetScene != KspScene::SpaceCenter && TargetScene != KspScene::TrackStation)
			{
				LastLoadSeconds = FPlatformTime::Seconds() - LoadStartSeconds;
				ShowMainMenu();
				return;
			}
			Sim().bHold = true;
			Step = ELoadStep::Compile;
		}
		return;
	case ELoadStep::Compile:
		// a material draws as the engine's grey default until its shaders exist
		if (FApp::CanEverRender() && GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
		{
			// a first start waits here for minutes: say so, or it looks like a hang
			const int32 Left = GShaderCompilingManager->GetNumRemainingJobs();
			const double Now = FPlatformTime::Seconds();
			if (Left > 0 && Left != ShadersShown && Now - ShadersShownSeconds > 1.0)
			{
				ShadersShown = Left;
				ShadersShownSeconds = Now;
				SetLoadingText(FString::Printf(TEXT("Preparing shaders, %d left. This happens once."), Left));
			}
			return;
		}
		EnterScene();
		return;
	}
}

bool UKspSceneDirector::CheckLoadAnswer()
{
	// core asks for the scene in the first frames after the call that put the loading screen up. If it never does (a refusal inside a frame), nothing
	// else would end the loading screen
	constexpr int64 Frames = 300;
	constexpr double Seconds = 20.0;
	if (Sim().bHold || Sim().GetFrameCount() - LoadStartFrame < Frames || FPlatformTime::Seconds() - LoadStartSeconds < Seconds)
	{
		return true;
	}
	const FString Why = TEXT("The game did not ask for the next scene. ") + FKspSim::LastError();
	UE_LOG(LogKspShell, Error, TEXT("scene director: %s"), *Why);
	Shutdown();
	ShowProblem(Why);
	return false;
}

void UKspSceneDirector::EnterScene()
{
	Sim().bHold = false;
	const int32 Scene = TargetScene;
	TargetScene = -1;
	if (Scene != KspScene::Flight)
	{
		State = Scene == KspScene::Editor ? EKspShellState::Editor : EKspShellState::SpaceCenter;
		PauseDialog = EKspPauseDialog::None;
		bOpeningPause = false;
		RemoveMenu();
		LastLoadSeconds = FPlatformTime::Seconds() - LoadStartSeconds;
		if (State == EKspShellState::Editor)
		{
			UE_LOG(LogKspShell, Log, TEXT("editor ready: %.2f s after the load request"), LastLoadSeconds);
		}
		return;
	}
	State = EKspShellState::Flight;
	PauseDialog = EKspPauseDialog::None;
	bOpeningPause = false;
	FKspPauseState Pause;
	PauseKeySerial = FKspSceneFlow::PauseState(*Sim().MutableSim(), Pause) ? Pause.PauseKeySerial : 0;
	RemoveMenu();
	Career->EnterFlight();
	const double Now = FPlatformTime::Seconds();
	LastLoadSeconds = Now - LoadStartSeconds;
	if (FirstFlightReadySeconds == 0.0)
	{
		FirstFlightReadySeconds = Now - GStartTime;
		UE_LOG(LogKspShell, Log, TEXT("flight ready: %.2f s after process start (%.2f s after the load request)"), FirstFlightReadySeconds,
			LastLoadSeconds);
	}
	else
	{
		UE_LOG(LogKspShell, Log, TEXT("flight ready: %.2f s after the load request"), LastLoadSeconds);
	}
}

// ---- flight: the pause menu ---------------------------------------------------------------------------------------------------

void UKspSceneDirector::TickFlight()
{
	FKspPauseState Pause;
	if (!FKspSceneFlow::PauseState(*Sim().MutableSim(), Pause))
	{
		return;
	}
	// PauseMenu.Update (PauseMenu.cs:123): the PAUSE key opens the menu, closes it, and cancels the exit confirmation
	if (Pause.PauseKeySerial != PauseKeySerial)
	{
		PauseKeySerial = Pause.PauseKeySerial;
		if (PauseDialog == EKspPauseDialog::Settings)
		{
			if (IsSettingsOpen())
			{
				SettingsMenu->Cancel();
			}
		}
		else if (PauseDialog == EKspPauseDialog::None)
		{
			if (!bOpeningPause && !Pause.bPaused && Pause.bPauseUnlocked)
			{
				// PauseMenu.Display (PauseMenu.cs:83)
				FKspSceneFlow::SetPause(*Sim().MutableSim(), true);
				bOpeningPause = true;
			}
		}
		else if (PauseDialog == EKspPauseDialog::ExitConfirm)
		{
			ShowPauseMenu();
		}
		else if (PauseDialog == EKspPauseDialog::Menu)
		{
			ClosePauseMenu();
		}
	}
	if (bOpeningPause && Pause.bPaused)
	{
		bOpeningPause = false;
		ShowPauseMenu();
	}
}

void UKspSceneDirector::ShowPauseMenu()
{
	FKspPauseState Pause;
	if (!FKspSceneFlow::PauseState(*Sim().MutableSim(), Pause))
	{
		return;
	}
	// PauseMenu.draw (PauseMenu.cs:157). The entries whose scene or dialog the shell does not have (tracking station) are not in
	// the list; missions and scenarios have their own. "Space Center" (PauseMenu.cs:261) has no leave-without-saving here: it is disabled
	// while the game cannot be saved. "Recover vessel" is the altimeter's button in KSP (Vessel.IsRecoverable, Vessel.cs:679).
	FKspMenuContent Content;
	Content.Title = Text(TEXT("#autoLOC_360479"));
	Content.SubTitle = Pause.Title;
	Content.Buttons.Add({ Resume, Text(TEXT("#autoLOC_360539")), true, 0 });
	if (Pause.bRevertShown)
	{
		Content.Buttons.Add({ Revert, Text(TEXT("#autoLOC_360545")), Pause.bRevertEnabled, 0 });
	}
	if (Pause.bLoadShown)
	{
		// KSP opens its load browser here; the slice loads the quicksave
		Content.Buttons.Add({ Load, Text(TEXT("#autoLOC_360553")), Pause.bHasQuickSave, 0 });
	}
	if (Pause.bSaveShown)
	{
		// KSP asks for a name here; the slice saves the quicksave
		Content.Buttons.Add({ Save, Text(Pause.bSaveEnabled ? TEXT("#autoLOC_360569") : TEXT("#autoLOC_8004249")), Pause.bSaveEnabled, 0 });
	}
	const bool bSafe = Pause.ClearToSave == 0;
	// core's main_menu_shown is off only in a SCENARIO_NON_RESUMABLE game (the trainings); their saves also switch off the space center
	// (PauseMenu.cs: CanLeaveToSpaceCenter), and they have no vessel to recover
	if (Pause.bMainMenuShown)
	{
		Content.Buttons.Add({ ToSpaceCenter, Text(TEXT("#autoLOC_360586")) + (bSafe ? TEXT("") : TEXT(" (not possible now)")), bSafe, 1 });
	}
	const FKspSim& Running = *Sim().GetSim();
	const FKspVesselState* Active = Running.ActiveVessel();
	if (Pause.bMainMenuShown && Active && KspCareerPanels::CanRecover(Active->Flags, Running.FrameState().DominantBodyId))
	{
		// core saves the game on this way too, and refuses it as the one above
		Content.Buttons.Add({ RecoverVessel, FString(TEXT("Recover vessel")) + (bSafe ? TEXT("") : TEXT(" (not possible now)")), bSafe, 1 });
	}
	Content.Buttons.Add({ Settings, Text(TEXT("#autoLOC_360624")), true, 1 });
	if (Pause.bMainMenuShown)
	{
		Content.Buttons.Add({ MainMenu, Text(TEXT("#autoLOC_360644")), true, 1 });
	}
	else
	{
		Content.Buttons.Add({ QuitScenario, Text(TEXT("#autoLOC_360632")), true, 1 });
	}
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::Menu;
}

void UKspSceneDirector::ShowRevertDialog()
{
	FKspPauseState Pause;
	if (!FKspSceneFlow::PauseState(*Sim().MutableSim(), Pause))
	{
		return;
	}
	// PauseMenu.drawRevertOptions (PauseMenu.cs:559) and drawStockRevertOptions (:471)
	FKspMenuContent Content;
	Content.Title = Text(TEXT("#autoLOC_360548"));
	Content.Message = Text(TEXT("#autoLOC_360683"));
	if (Pause.bRevertToLaunch)
	{
		Content.Buttons.Add({ RevertToLaunch, Text(TEXT("#autoLOC_360687"), &Pause.RevertAge), true, 0 });
	}
	// PauseMenu.drawStockRevertOptions (PauseMenu.cs:482-505): back to the building the craft came from
	int32 Facility = 0;
	if (FKspEditor::CanRevert(*Sim().MutableSim(), Facility))
	{
		Content.Buttons.Add({ RevertToEditor, Text(Facility == 2 ? TEXT("#autoLOC_360710") : TEXT("#autoLOC_360700"), &Pause.RevertAge), true, 0 });
	}
	Content.Buttons.Add({ Cancel, Text(TEXT("#autoLOC_360725")), true, 0 });
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::Revert;
}

void UKspSceneDirector::ShowExitConfirm()
{
	// PauseMenu.ShowExitToMainConfirmation (PauseMenu.cs:687); its "don't show again" writes settings.cfg and is left out
	FKspMenuContent Content;
	Content.Title = Text(TEXT("#autoLOC_360837"));
	Content.Message = Text(TEXT("#autoLOC_360836"));
	Content.Buttons.Add({ Cancel, Text(TEXT("#autoLOC_360725")), true, 0 });
	Content.Buttons.Add({ ExitToMenu, Text(TEXT("#autoLOC_360837")), true, 1 });
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::ExitConfirm;
}

void UKspSceneDirector::ShowExitScenario()
{
	// PauseMenu's "LeaveScenario" dialog and drawExitScenarioOptions
	FKspMenuContent Content;
	Content.Title = Text(TEXT("#autoLOC_7000034"));
	Content.Message = Text(TEXT("#autoLOC_360812"));
	Content.Buttons.Add({ Cancel, Text(TEXT("#autoLOC_360725")), true, 0 });
	Content.Buttons.Add({ ExitToMenu, Text(TEXT("#autoLOC_360815")), true, 1 });
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::ExitConfirm;
}

void UKspSceneDirector::ShowExitWithoutSave()
{
	FKspPauseState Pause;
	if (!FKspSceneFlow::PauseState(*Sim().MutableSim(), Pause))
	{
		return;
	}
	// PauseMenu.drawExitWithoutSaveOptions (PauseMenu.cs:567), by ClearToSaveStatus
	static const TCHAR* const Warnings[] = { nullptr, TEXT("#autoLOC_360742"), TEXT("#autoLOC_360747"), TEXT("#autoLOC_360757"),
		TEXT("#autoLOC_360752"), TEXT("#autoLOC_360762"), TEXT("#autoLOC_360767") };
	FKspMenuContent Content;
	Content.Title = Text(TEXT("#autoLOC_7000033"));
	if (Pause.ClearToSave > 0 && Pause.ClearToSave < UE_ARRAY_COUNT(Warnings))
	{
		Content.Message = Text(Warnings[Pause.ClearToSave]) + TEXT("\n\n");
	}
	if (Pause.bCanRestart)
	{
		Content.Message += Text(TEXT("#autoLOC_360774"), &Pause.ExitAge);
		Content.Buttons.Add({ LeaveAnyway, Text(TEXT("#autoLOC_360779")), true, 0 });
	}
	else
	{
		Content.Message += Text(TEXT("#autoLOC_360788")).Replace(TEXT("<color=orange>"), TEXT("")).Replace(TEXT("</color>"), TEXT(""));
		Content.Buttons.Add({ Abandon, Text(TEXT("#autoLOC_360791")), true, 0 });
	}
	Content.Buttons.Add({ Cancel, Text(TEXT("#autoLOC_360821")), true, 0 });
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::ExitWithoutSave;
}

void UKspSceneDirector::ClosePauseMenu()
{
	// PauseMenu.Close (PauseMenu.cs:100)
	PauseDialog = EKspPauseDialog::None;
	RemoveMenu();
	FKspSceneFlow::SetPause(*Sim().MutableSim(), false);
}

// ---- main menu, loading screen ------------------------------------------------------------------------------------------------

bool UKspSceneDirector::HasQuickSaveFile() const
{
	return FPaths::FileExists(FPaths::Combine(Session.Config.SavesDir, Session.SaveName, TEXT("quicksave.sfs")));
}

void UKspSceneDirector::ShowMainMenu(const FString& Why)
{
	// with the extraction, the game's menu scene with its 3D entries (the shell's own beside them); without it a plain panel of entries
	const bool bScene = ShowMenuScene();
	FKspMenuContent Content;
	Content.bOpaque = !bScene;
	Content.bOverScene = bScene;
	Content.Message = Why;
	Content.Buttons.Add({ StartSandbox, TEXT("Start pad-to-orbit sandbox"), true, 0 });
	Content.Buttons.Add({ Training, Text(TEXT("#autoLOC_7001035")), true, 0, bScene });
	Content.Buttons.Add({ Scenarios, Text(TEXT("#autoLOC_7001034")), true, 0, bScene });
	Content.Buttons.Add({ OpenVab, TEXT("Vehicle Assembly Building"), true, 0 });
	Content.Buttons.Add({ OpenSph, TEXT("Spaceplane Hangar"), true, 0 });
	Content.Buttons.Add({ NewGame, TEXT("New game"), true, 0, bScene });
	Content.Buttons.Add({ LoadGame, TEXT("Load game"), true, 0, bScene });
	Content.Buttons.Add({ ResumeQuickSave, TEXT("Resume quicksave"), HasQuickSaveFile(), 0 });
	Content.Buttons.Add({ Settings, Text(TEXT("#autoLOC_900734")), true, 0, bScene });
	Content.Buttons.Add({ Quit, TEXT("Quit"), true, 0, bScene });
	if (bScene)
	{
		Content.Buttons.Add({ StartGame, TEXT("Start game"), true, 0, true });
		Content.Buttons.Add({ BackStage, TEXT("Back"), true, 0, true });
	}
	CloseSettings();
	CloseTraining();
	if (Career)
	{
		Career->Close();
	}
	State = EKspShellState::MainMenu;
	PauseDialog = EKspPauseDialog::None;
	TargetScene = -1;
	Sim().bHold = true;   // no scene to run; at a cold start there is no game either
	SetMenu(Content);
	TickMenuScene(0.0f);   // the first picture
}

bool UKspSceneDirector::IsSettingsOpen() const
{
	return SettingsMenu && SettingsMenu->IsOpen();
}

void UKspSceneDirector::OpenSettings(bool bInMini)
{
	SettingsMenu = MakeShared<FKspSettingsMenu>(Sim(), Assets.ToSharedRef());
	SettingsMenu->Closed = [this, bInMini]
	{
		if (bInMini)
		{
			ShowPauseMenu();
		}
		else
		{
			// SettingsScreen.OnCloseWindow loads the main menu
			ShowMainMenu();
		}
	};
	RemoveMenu();
	if (!SettingsMenu->Open(bInMini))
	{
		CheckFailed(false, TEXT("opening the settings"));
		if (bInMini)
		{
			ShowRefusal();
		}
		else
		{
			ShowMainMenu(FKspSim::LastError());
		}
		return;
	}
	if (bInMini)
	{
		PauseDialog = EKspPauseDialog::Settings;
	}
}

void UKspSceneDirector::CloseSettings()
{
	if (SettingsMenu)
	{
		SettingsMenu->Close();
	}
}

FKspTrainingMenu* UKspSceneDirector::GetTraining() const
{
	return TrainingMenu && TrainingMenu->IsOpen() ? TrainingMenu.Get() : nullptr;
}

void UKspSceneDirector::OpenTraining(int32 Set)
{
	TrainingMenu = MakeShared<FKspTrainingMenu>(Sim(), Assets.ToSharedRef());
	TrainingMenu->Cancelled = [this] { ShowMainMenu(); };
	TrainingMenu->Start = [this](int32 InSet, const FString& Name, bool bRestart)
	{
		// the screen goes up now, core's request arrives with the next frame (MainMenu.OnScenarioLoadPipelineFinished)
		const FString Entry = Name;
		ShowLoadingScreen();
		Sim().bHold = false;
		if (!FKspTutorial::Start(*Sim().MutableSim(), InSet, Entry, bRestart))
		{
			CheckFailed(false, TEXT("starting the training"));
			ShowMainMenu(FKspSim::LastError());
		}
	};
	RemoveMenu();
	if (!TrainingMenu->Open(Set))
	{
		CheckFailed(false, TEXT("reading the training list"));
		ShowMainMenu(FKspSim::LastError());
	}
}

void UKspSceneDirector::CloseTraining()
{
	if (TrainingMenu)
	{
		TrainingMenu->Close();
	}
}

void UKspSceneDirector::ShowLoadingScreen()
{
	CloseSettings();
	CloseTraining();
	State = EKspShellState::Loading;
	PauseDialog = EKspPauseDialog::None;
	bOpeningPause = false;
	HideMenuScene();
	TargetScene = -1;   // until core asks for one
	// the game's pictures for the load that reads the data (LoadingScreen); between scenes KSP shows a plain buffer screen
	LoadingPicture = LoadCount == 0 && Assets ? SKspLoadingScreen::Make(ArtDirectory(), *Assets, [this](const FString& Tag) { return Text(*Tag); }) : nullptr;
	LoadStartSeconds = FPlatformTime::Seconds();
	LoadStartFrame = Sim().GetFrameCount();
	ShadersShown = 0;
	SetLoadingText(FString());
	if (FKspInputDevice* Device = Sim().GetInputDevice())
	{
		Device->Forget();
	}
}

void UKspSceneDirector::SetLoadingText(const FString& Message)
{
	FKspMenuContent Content;
	Content.bOpaque = true;
	Content.Title = TEXT("Loading...");
	Content.Message = Message;
	if (LoadingPicture)
	{
		LoadingPicture->SetMessage(Message.IsEmpty() ? Content.Title : Message);
		Content.Screen = LoadingPicture;
	}
	SetMenu(Content);
}

void UKspSceneDirector::ShowProblem(const FString& Why)
{
	SettingsMenu.Reset();
	if (!Assets)
	{
		Assets = MakeShared<FKspHudAssets>(ArtDirectory());
	}
	FKspMenuContent Content;
	Content.bOpaque = true;
	Content.Title = TEXT("The game stopped");
	Content.Message = (Why.IsEmpty() ? FString(TEXT("No reason was given.")) : Why) + TEXT("\n\nThe log has more: ue5/Saved/Logs.");
	Content.Buttons.Add({ MainMenu, TEXT("Main menu"), true, 0 });
	Content.Buttons.Add({ Quit, TEXT("Quit"), true, 0 });
	SetMenu(Content);
}

void UKspSceneDirector::ShowRefusal()
{
	FKspMenuContent Content;
	Content.Title = TEXT("Not possible");
	Content.Message = FKspSim::LastError();
	Content.Buttons.Add({ Cancel, Text(TEXT("#autoLOC_360725")), true, 0 });
	SetMenu(Content);
	PauseDialog = EKspPauseDialog::Revert;
}

bool UKspSceneDirector::ChangeScene(TFunction<bool()> Call)
{
	const EKspShellState Was = State;
	ShowLoadingScreen();
	Sim().bHold = false;
	if (!Call || Call())
	{
		return true;
	}
	CheckFailed(false, TEXT("changing the scene"));
	if (Was == EKspShellState::MainMenu)
	{
		ShowMainMenu(FKspSim::LastError());
	}
	else
	{
		State = Was;
		RemoveMenu();
	}
	return false;
}

void UKspSceneDirector::OnClicked(FName Id)
{
	if (Id == Quit)
	{
		if (QuitRequested)
		{
			QuitRequested();
		}
		else
		{
			FPlatformMisc::RequestExit(false, TEXT("KspMainMenu"));
		}
		return;
	}
	if (Id == StartGame || Id == BackStage)
	{
		if (MenuScene && MenuScene->IsShown())
		{
			MenuScene->GoToStage(Id == StartGame ? 1 : 0);
		}
		return;
	}
	if (State == EKspShellState::Off)
	{
		// ShowProblem's "Main menu": from the start
		if (Id == MainMenu)
		{
			const FKspShellSession Again = Session;
			FString Error;
			if (!Start(Again, Error))
			{
				ShowProblem(Error);
			}
		}
		return;
	}
	if (!Sim().MutableSim())
	{
		return;   // it stopped in this frame; the next tick says so
	}
	FKspSim& Core = *Sim().MutableSim();
	if (Id == Training || Id == Scenarios)
	{
		OpenTraining(Id == Training ? FKspTutorial::Trainings : FKspTutorial::Scenarios);
	}
	else if (Id == Settings)
	{
		OpenSettings(State == EKspShellState::Flight);
	}
	else if (Id == StartSandbox || Id == ResumeQuickSave)
	{
		// the screen goes up now, core's request arrives with the next frame
		ShowLoadingScreen();
		Sim().bHold = false;
		const bool bOk = Id == StartSandbox ? Core.NewSandboxGame(Session.SaveName) && Core.LaunchCraft(Session.Craft, Session.Site)
		                                    : FKspSceneFlow::ResumeQuickSave(Core, Session.SaveName);
		if (!bOk)
		{
			CheckFailed(bOk, TEXT("starting the flight"));
			ShowMainMenu(FKspSim::LastError());
		}
	}
	else if (Id == OpenVab || Id == OpenSph)
	{
		StartEditor(Id == OpenSph ? 2 : 1);
	}
	else if (Id == RevertToEditor)
	{
		if (FKspEditor::Revert(Core))
		{
			ShowLoadingScreen();
			Sim().bHold = false;
		}
		else
		{
			CheckFailed(false, TEXT("revert to the editor"));
			ShowRefusal();
		}
	}
	else if (Id == NewGame || Id == LoadGame)
	{
		RemoveMenu();
		if (Id == NewGame)
		{
			Career->OpenNewGame();
		}
		else
		{
			Career->OpenLoadList();
		}
	}
	else if (Id == ToSpaceCenter || Id == RecoverVessel)
	{
		// the pause goes first, then the command; core asks for the space center scene
		ClosePauseMenu();
		Core.SubmitCommand(Id == ToSpaceCenter ? KspCareerCommand::ExitToSpaceCenter : KspCareerCommand::RecoverVessel, 0);
	}
	else if (Id == Resume)
	{
		ClosePauseMenu();
	}
	else if (Id == Revert)
	{
		ShowRevertDialog();
	}
	else if (Id == Cancel)
	{
		ShowPauseMenu();
	}
	else if (Id == RevertToLaunch || Id == Load)
	{
		// the game stays paused until the scene goes (the reloaded flight starts unpaused)
		const bool bOk = Id == Load ? FKspSceneFlow::QuickLoad(Core) : FKspSceneFlow::RevertToLaunch(Core);
		if (bOk)
		{
			ShowLoadingScreen();
		}
		else
		{
			CheckFailed(bOk, TEXT("reload"));
			ShowRefusal();
		}
	}
	else if (Id == Save)
	{
		// a refusal by KSP's rules (falling, on a ladder, moving over the ground) is an answer, not a fault: the player reads KSP's screen message
		if (!FKspSceneFlow::QuickSave(Core))
		{
			UE_LOG(LogKspShell, Display, TEXT("scene director: no quicksave: %s"), *FKspSim::LastError());
		}
		ClosePauseMenu();
	}
	else if (Id == MainMenu)
	{
		FKspPauseState Pause;
		if (!FKspSceneFlow::PauseState(Core, Pause))
		{
			return;
		}
		if (Pause.ClearToSave != 0)
		{
			ShowExitWithoutSave();
		}
		else if (Pause.bConfirmExit)
		{
			ShowExitConfirm();
		}
		else
		{
			OnClicked(ExitToMenu);
		}
	}
	else if (Id == QuitScenario)
	{
		ShowExitScenario();
	}
	else if (Id == ExitToMenu || Id == Abandon || Id == LeaveAnyway)
	{
		const bool bOk = Id == LeaveAnyway ? FKspSceneFlow::LoadScene(Core, KspScene::MainMenu) : FKspSceneFlow::ExitToMainMenu(Core);
		if (bOk)
		{
			ShowLoadingScreen();
		}
		else
		{
			CheckFailed(bOk, TEXT("leaving the flight"));
			ShowRefusal();
		}
	}
}

bool UKspSceneDirector::StartEditor(int32 Facility, const FString& CraftPath)
{
	if (State != EKspShellState::MainMenu)
	{
		return false;
	}
	FKspSim& Core = *Sim().MutableSim();
	ShowLoadingScreen();
	Sim().bHold = false;
	// the sandbox entry's game and save folder: crafts stay in <save>/Ships
	const bool bOk = Core.NewSandboxGame(Session.SaveName) && FKspEditor::Open(Core, Facility, CraftPath.IsEmpty() ? -1 : 2, CraftPath);
	if (!bOk)
	{
		CheckFailed(bOk, TEXT("opening the editor"));
		ShowMainMenu(FKspSim::LastError());
	}
	return bOk;
}

bool UKspSceneDirector::Press(FName Id)
{
	const TSharedPtr<SKspMenu> Shown = Menu;
	return Shown && Shown->Press(Id);
}

void UKspSceneDirector::SetMenu(const FKspMenuContent& Content)
{
	RemoveMenu();
	Menu = SNew(SKspMenu, Content, *Assets).OnClicked(FKspMenuClicked::CreateUObject(this, &UKspSceneDirector::OnClicked));
	AttachMenu();   // in this frame, or the picture behind an opaque menu would flash up between two of them
}

void UKspSceneDirector::AttachMenu()
{
	if (!Menu || InViewport || !GEngine || !GEngine->GameViewport || GetWorld()->GetGameViewport() != GEngine->GameViewport)
	{
		return;
	}
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (!Controller)
	{
		return;   // it takes the input mode
	}
	InViewport = Menu;
	GEngine->GameViewport->AddViewportWidgetContent(InViewport.ToSharedRef(), 20);
	Controller->SetShowMouseCursor(true);
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Controller->SetInputMode(Mode);
}

void UKspSceneDirector::RemoveMenu()
{
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
	}
	InViewport.Reset();
	Menu.Reset();
}

// ---- the main menu's scene -----------------------------------------------------------------------------------------------------

UKspMenuScene* UKspSceneDirector::GetMenuScene() const
{
	return MenuScene && MenuScene->IsShown() ? MenuScene.Get() : nullptr;
}

bool UKspSceneDirector::ShowMenuScene()
{
	if (!MenuScene || !MenuScene->IsLoaded())
	{
		KspStyle::SetSceneBehind(false);
		return false;
	}
	if (!MenuScene->IsShown())
	{
		if (!MenuPartAssets)
		{
			MenuPartAssets = NewObject<UKspPartAssets>(this);
		}
		MenuScene->Show(*MenuPartAssets);
		if (!MenuScene->IsShown())
		{
			KspStyle::SetSceneBehind(false);
			return false;
		}
		SceneWidget = SNew(SKspMenuScene, MenuScene.Get()).OnClicked(FKspMenuLabelClicked::CreateWeakLambda(this, [this](FName Label)
		{
			// the menu scene's entries and what they do here; a press goes through the panel as a test's does, so the same rules hold
			const FName Id = Label == TEXT("Start Game") ? StartGame : Label == TEXT("Back") ? BackStage : Label == TEXT("Settings") ? Settings
				: Label == TEXT("Quit") ? Quit : Label == TEXT("Continue Game") ? LoadGame : Label == TEXT("New Game") ? NewGame
				: Label == TEXT("Training") ? Training : Label == TEXT("Scenarios") ? Scenarios : FName();
			// not while a dialog stands over the scene
			if (Menu && !Id.IsNone())
			{
				Menu->Press(Id);
			}
		}));
		// nothing of this shell answers these
		for (const TCHAR* Name : { TEXT("Community"), TEXT("Addons"), TEXT("Credits"), TEXT("Merch") })
		{
			if (FKspMenuLabel* Label = MenuScene->FindLabel(Name))
			{
				Label->bEnabled = false;
			}
		}
	}
	KspStyle::SetSceneBehind(true);
	return true;
}

void UKspSceneDirector::HideMenuScene()
{
	if (SceneInViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(SceneInViewport.ToSharedRef());
	}
	SceneInViewport.Reset();
	SceneWidget.Reset();
	if (MenuScene)
	{
		MenuScene->Hide();
	}
	KspStyle::SetSceneBehind(false);
}

void UKspSceneDirector::TickMenuScene(float DeltaTime)
{
	if (!SceneWidget)
	{
		return;
	}
	if (State != EKspShellState::MainMenu && State != EKspShellState::Off)
	{
		HideMenuScene();
		return;
	}
	FVector2D Size(1920.0, 1080.0);
	const bool bViewport = GEngine && GEngine->GameViewport && GetWorld()->GetGameViewport() == GEngine->GameViewport;
	if (bViewport)
	{
		FVector2D View;
		GEngine->GameViewport->GetViewportSize(View);
		if (View.X >= 16.0 && View.Y >= 16.0)
		{
			Size = View;
		}
		if (!SceneInViewport && GetWorld()->GetFirstPlayerController())
		{
			SceneInViewport = SceneWidget;
			GEngine->GameViewport->AddViewportWidgetContent(SceneInViewport.ToSharedRef(), 1);
			FSlateApplication::Get().SetKeyboardFocus(SceneWidget, EFocusCause::SetDirectly);
		}
	}
	MenuScene->Tick(DeltaTime, Size.IntPoint());
}

FString UKspSceneDirector::Text(const TCHAR* Tag, const FString* Arg) const
{
	return FKspSceneFlow::Localize(Tag, Arg);
}

void UKspSceneDirector::CheckFailed(bool bOk, const TCHAR* What) const
{
	if (!bOk)
	{
		UE_LOG(LogKspShell, Error, TEXT("scene director: %s failed: %s"), What, *FKspSim::LastError());
	}
}

// ---- command-line session ----------------------------------------------------------------------------------------------------

// -KspMenuAuto presses the menu entry. -KspMenuShots=<dir> flies the tour of WP-UE-17's screenshots: main menu, loading screen,
// quicksave (F5), quickload (F9), the flight after it, the pause menu; then quits. Keys go the way real ones do, through the device.
void UKspSceneDirector::TickAutomation()
{
	const bool bTour = !ShotDir.IsEmpty();
	const auto Shot = [this](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::Combine(ShotDir, FString::Printf(TEXT("wpue17_%s.png"), Name)), true, false);
		UE_LOG(LogKspShell, Log, TEXT("menu tour: screenshot %s"), Name);
	};
	if (bTour && !LoadingScreenShown)
	{
		LoadingScreenShown = [this, Shot, Frames = 0]() mutable
		{
			if (LoadCount != 0)
			{
				return true;
			}
			if (++Frames == 10)
			{
				Shot(TEXT("loading"));
			}
			return Frames >= 30;
		};
	}
	const auto Tap = [this](const FKey& Key)
	{
		if (FKspInputDevice* Device = Sim().GetInputDevice())
		{
			Device->KeyDown(Key);
			Device->KeyUp(Key);
		}
	};
	if (State == EKspShellState::MainMenu && LoadCount == 0 && !AutoEntry.IsEmpty())
	{
		if (++AutoFrames == 60 && bTour)
		{
			Shot(TEXT("menu"));
		}
		else if (AutoFrames >= (bTour ? 90 : 2))
		{
			AutoFrames = 0;
			Press(AutoEntry == TEXT("resume") ? ResumeQuickSave : StartSandbox);
		}
		return;
	}
	if (!bTour || State != EKspShellState::Flight)
	{
		return;
	}
	++AutoFrames;
	if (LoadCount == 1)
	{
		if (AutoFrames == 120)
		{
			Tap(EKeys::F5);
		}
		else if (AutoFrames == 240)
		{
			Tap(EKeys::F9);
			AutoFrames = 0;
		}
	}
	else if (LoadCount == 2)
	{
		// the counter starts again at the reload (it was reset when F9 went in)
		if (AutoFrames == 120)
		{
			Shot(TEXT("after_quickload"));
		}
		else if (AutoFrames == 150)
		{
			Tap(EKeys::Escape);
		}
		else if (AutoFrames == 240)
		{
			Shot(TEXT("pause"));
		}
		else if (AutoFrames == 270)
		{
			FPlatformMisc::RequestExit(false, TEXT("KspMenuShots"));
		}
	}
}
