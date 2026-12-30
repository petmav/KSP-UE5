#pragma once

#include "CoreMinimal.h"
#include "KspSceneFlow.h"
#include "Subsystems/WorldSubsystem.h"

#include "KspSceneDirector.generated.h"

class FKspCareerShell;
class FKspEditorScreen;
class FKspHudAssets;
class SKspLoadingScreen;
class SKspMenuScene;
class UKspMenuScene;
class UKspPartAssets;
class FKspSettingsMenu;
class FKspTrainingMenu;
class SKspMenu;
class SWidget;
class UKspSimSubsystem;
struct FKspMenuContent;

/** What the menu shell starts: the game data, the sandbox entry's craft and the save folder of both menu entries. */
struct FKspShellSession
{
	FKspGameConfig Config;
	FString Craft;
	FString Site = TEXT("LaunchPad");
	FString SaveName = TEXT("slice");
};

enum class EKspShellState : uint8
{
	/** No menu shell in this world (a -KspLaunch session, tests that drive the sim themselves). */
	Off,
	MainMenu,
	/** The loading screen: a scene is being torn down and built. */
	Loading,
	Flight,
	/** The VAB or the SPH (WP-UE-41). */
	Editor,
	/** The career screens of FKspCareerShell (WP-UE-46): the space center, the tracking station, a launch's pre-flight question. */
	SpaceCenter
};

/** Which dialog of the pause menu is open (PauseMenu.cs). */
enum class EKspPauseDialog : uint8
{
	None,
	Menu,
	/** "Reverting Flight" (PauseMenu.drawRevertOptions, PauseMenu.cs:559). */
	Revert,
	/** "Exit to Main Menu" (PauseMenu.ShowExitToMainConfirmation, PauseMenu.cs:687). */
	ExitConfirm,
	/** "Leaving Flight" (PauseMenu.drawExitWithoutSaveOptions, PauseMenu.cs:567): the game cannot be saved now. */
	ExitWithoutSave,
	/** MiniSettings (PauseMenu.cs:315) is open in the menu's place. */
	Settings
};

/**
 * The scene director of ue5/DESIGN.md 2 (WP-UE-17): the main menu, the loading screen between core's "scene load requested" event
 * and kspcore_scene_loaded, and the flight scene's pause menu. UKspSimSubsystem keeps owning the sim and the views; the director
 * starts the sim, answers its scene loads and shows the menus.
 *
 * A scene load: the loading screen goes up, one engine frame later the old scene's views are released, the next frame calls
 * kspcore_scene_loaded, core then runs FlightReadyFrames frames (terrain, parts, camera are built from them) and is held while the
 * materials compile; then the loading screen goes down.
 *
 * WP-UE-46: the space center, the tracking station and a launch's hidden editor are FKspCareerShell's (KspCareerShell.h); the director
 * hands them the scene and keeps the loading screen. Every other editor scene is FKspEditorScreen's (WP-UE-41).
 *
 * Command line: -KspMenu starts the shell at the main menu (-KspLaunch's -KspSite, -KspGameRoot, -KspReducedModels apply,
 * -KspCraft=<file> names the sandbox craft, default the stock Kerbal X). -KspMenuAuto=start|resume presses that entry by itself.
 */
UCLASS()
class KSPSHELL_API UKspSceneDirector : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The menu entries (design 6.1) and the pause menu's buttons, as SKspMenu ids. */
	static const FName StartSandbox;
	static const FName ResumeQuickSave;
	static const FName Quit;
	static const FName Resume;
	static const FName Revert;
	static const FName Load;
	static const FName Save;
	static const FName MainMenu;
	static const FName RevertToLaunch;
	static const FName Cancel;
	static const FName ExitToMenu;
	/** The pause menu's "Quit to main menu" of a game that cannot be resumed (the trainings). */
	static const FName QuitScenario;
	static const FName LeaveAnyway;
	static const FName Abandon;
	/** The main menu's two editor entries and the revert dialog's "Revert to VAB / SPH" (WP-UE-41). */
	static const FName OpenVab;
	static const FName OpenSph;
	static const FName RevertToEditor;
	// WP-UE-46: the main menu's game entries and the pause menu's ways out of a flight
	static const FName NewGame;
	static const FName LoadGame;
	static const FName ToSpaceCenter;
	static const FName RecoverVessel;
	/** The main menu's and the pause menu's "Settings" (WP-UE-50). */
	static const FName Settings;
	/** The main menu's "Training" and "Scenarios" (WP-UE-57). */
	static const FName Training;
	static const FName Scenarios;
	/** The menu scene's ids for its two stage buttons (MainMenu.startGame, cancelStartGame). */
	static const FName StartGame;
	static const FName BackStage;

	/** Core frames run behind the loading screen before the scene is shown: the level-loaded events come one frame after the load. */
	static constexpr int32 FlightReadyFrames = 3;

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UKspSceneDirector, STATGROUP_Tickables); }

	/** Starts the shell at the main menu: initialises core and creates the sim. */
	bool Start(const FKspShellSession& Session, FString& OutError);
	/** Removes the menus and stops the sim. */
	void Shutdown();

	/** The editor on screen; null outside the VAB / SPH. */
	FKspEditorScreen* GetEditor() const { return Editor.Get(); }
	/** Leaves the main menu for an editor (1 VAB, 2 SPH), with a craft file or as the click on the building does. */
	bool StartEditor(int32 Facility, const FString& CraftPath = FString());
	EKspShellState GetState() const { return State; }
	EKspPauseDialog GetPauseDialog() const { return PauseDialog; }
	/** The menu or loading screen shown now; null in an unpaused flight. */
	TSharedPtr<SKspMenu> GetMenu() const { return Menu; }
	/** The main menu's 3D scene while it is up (the extraction's, WP-UE-68) and its widget; null otherwise. */
	UKspMenuScene* GetMenuScene() const;
	TSharedPtr<SKspMenuScene> GetMenuSceneWidget() const { return SceneWidget; }
	/** The game's loading screen while it is up; null otherwise. */
	TSharedPtr<SKspLoadingScreen> GetLoadingScreen() const { return LoadingPicture; }
	/** Presses a button of the shown menu as a click does. */
	bool Press(FName Id);
	/** The settings screen on screen; null while none is open. */
	FKspSettingsMenu* GetSettings() const { return IsSettingsOpen() ? SettingsMenu.Get() : nullptr; }
	bool IsSettingsOpen() const;
	/** The training or scenario list on screen (WP-UE-57); null while none is open. */
	FKspTrainingMenu* GetTraining() const;
	/** The career screens; null while the shell is off. */
	FKspCareerShell* GetCareer() const { return Career.Get(); }
	/** Scene loads answered so far. */
	int32 GetLoadCount() const { return LoadCount; }
	/** Seconds from the last load request to the scene shown. */
	double GetLastLoadSeconds() const { return LastLoadSeconds; }
	/** Seconds from process start to the first flight scene shown; 0 before it. */
	double GetFirstFlightReadySeconds() const { return FirstFlightReadySeconds; }

	/** "Quit" of the main menu; unbound: the process exits. */
	TFunction<void()> QuitRequested;
	/** Screenshots of the command line's -KspMenuShots=<dir> session: one of the loading screen per load. */
	FString LoadingShot;
	/**
	 * Called once for every presented loading screen before the scene behind it is touched; returns false to wait another frame
	 * (screenshots of the loading screen).
	 */
	TFunction<bool()> LoadingScreenShown;

private:
	enum class ELoadStep : uint8
	{
		ShowScreen,
		Release,
		Build,
		Settle,
		Compile
	};

	UKspSimSubsystem& Sim() const;
	bool OnSceneRequested(int32 Scene);
	void TickLoading();
	void EnterScene();
	void TickFlight();
	/** Why: what went wrong on the way there, shown above the entries. */
	void ShowMainMenu(const FString& Why = FString());
	void ShowLoadingScreen();
	/** The loading screen's text; how many shaders are left at a first start, which can take minutes. */
	void SetLoadingText(const FString& Message);
	/** The shell is off because of an error (core did not start, or stopped): the reason, "Main menu" to start again, and "Quit". */
	void ShowProblem(const FString& Why);
	/** A pause menu command core refused: the reason, and the way back to the pause menu. */
	void ShowRefusal();
	/** The loading screen, then Call (null: core was asked already); back where it was when Call fails. */
	bool ChangeScene(TFunction<bool()> Call);
	void ShowPauseMenu();
	/** The main menu's screen, or the pause menu's small one over a flight. */
	void OpenSettings(bool bInMini);
	void CloseSettings();
	/** ScenarioSet: FKspTutorial::Trainings or Scenarios, over the main menu. */
	void OpenTraining(int32 Set);
	void CloseTraining();
	void ShowRevertDialog();
	void ShowExitConfirm();
	void ShowExitScenario();
	void ShowExitWithoutSave();
	void ClosePauseMenu();
	void OnClicked(FName Id);
	void SetMenu(const FKspMenuContent& Content);
	/** The menu into the game viewport, once there is one. */
	void AttachMenu();
	void RemoveMenu();
	bool HasQuickSaveFile() const;
	FString Text(const TCHAR* Tag, const FString* Arg = nullptr) const;
	void CheckFailed(bool bOk, const TCHAR* What) const;

	FKspShellSession Session;
	EKspShellState State = EKspShellState::Off;
	ELoadStep Step = ELoadStep::ShowScreen;
	EKspPauseDialog PauseDialog = EKspPauseDialog::None;
	/** SetPause was submitted: the menu is drawn once core is paused (PauseMenu.Display). */
	bool bOpeningPause = false;
	int32 TargetScene = -1;
	int32 SettleFrames = 0;
	int32 LoadCount = 0;
	uint32 PauseKeySerial = 0;
	double LoadStartSeconds = 0.0;
	/** The sim's frame count when the loading screen went up: core has to ask for a scene within the next ones (CheckLoadAnswer). */
	int64 LoadStartFrame = 0;
	bool CheckLoadAnswer();
	/** Shaders left at the last text of the loading screen, and when it was written. */
	int32 ShadersShown = 0;
	double ShadersShownSeconds = 0.0;
	double LastLoadSeconds = 0.0;
	double FirstFlightReadySeconds = 0.0;

	TSharedPtr<FKspEditorScreen> Editor;
	void CloseEditor();
	TSharedPtr<FKspHudAssets> Assets;

	void BeginStart(const FKspShellSession& Command);
	bool ShowMenuScene();
	void HideMenuScene();
	void TickMenuScene(float DeltaTime);

	UPROPERTY(Transient)
	TObjectPtr<UKspMenuScene> MenuScene;
	UPROPERTY(Transient)
	TObjectPtr<UKspPartAssets> MenuPartAssets;
	TSharedPtr<SKspMenuScene> SceneWidget, SceneInViewport;
	TSharedPtr<SKspLoadingScreen> LoadingPicture;
	/** A -KspMenu session waiting for its loading screen to be seen: the frames left. */
	int32 StartWait = 0;
	TOptional<FKspShellSession> Pending;
	TSharedPtr<SKspMenu> Menu;
	TSharedPtr<FKspCareerShell> Career;
	TSharedPtr<FKspSettingsMenu> SettingsMenu;
	TSharedPtr<FKspTrainingMenu> TrainingMenu;
	/** The widget in the game viewport (null in a world without one). */
	TSharedPtr<SWidget> InViewport;

	/** -KspEditor=VAB|SPH (and -KspEditorCraft=<file>): straight into the editor. */
	int32 AutoEditor = 0;
	FString AutoEditorCraft;
	// -KspMenuAuto and -KspMenuShots
	FString AutoEntry;
	FString ShotDir;
	int32 AutoFrames = 0;
	void TickAutomation();
};
