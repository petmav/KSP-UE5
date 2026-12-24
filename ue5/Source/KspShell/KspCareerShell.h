#pragma once

#include "CoreMinimal.h"
#include "KspCareer.h"
#include "KspCareerPanels.h"
#include "KspSimSubsystem.h"

class FKspHudAssets;
class SOverlay;
class SKspPanel;
struct FKspShellSession;

/** The camera over the space center: it circles the launch area (KSP's own camera circles the SpaceCenter scene the same way). */
namespace KspSpaceCenterCamera
{
	struct FPose
	{
		FVector Position;
		FQuat Rotation;
	};
	/** Metres. */
	inline constexpr double MinDistance = 50.0, MaxDistance = 5000.0, MinPitch = 5.0, MaxPitch = 85.0;
	/** Focus and Position in UE centimetres; Up and North unit vectors at the focus; angles in degrees, distance in metres. */
	KSPSHELL_API FPose Orbit(const FVector& Focus, const FVector& Up, const FVector& North, double YawDegrees, double PitchDegrees, double Distance);
}

/** The career screen shown (EKspShellState::SpaceCenter and the main menu's two windows). */
enum class EKspCareerScreen : uint8
{
	None,
	NewGame,
	LoadGame,
	SpaceCenter,
	Tracking,
	/** The hidden editor of a launch: nothing, or a pre-flight check that asks. */
	Launch,
	Flight
};

/** The window open at the space center. */
enum class EKspCareerWindow : uint8
{
	None,
	Crafts,
	Facilities,
	Research,
	Contracts,
	Crew,
	Administration,
	Recovery
};

/** What the career screens need of the scene director. */
struct FKspCareerHost
{
	/** Back to the director's main menu (no scene load). */
	TFunction<void()> ShowMainMenu;
	/** The director's main menu goes: a career window takes its place. */
	TFunction<void()> HideMainMenu;
	/** The loading screen, then Call (null: core was asked already). False when Call failed; the director stays where it was. */
	TFunction<bool(TFunction<bool()> Call)> ChangeScene;
};

/**
 * The career screens of the shell (WP-UE-46): new game and load, the space center with its building windows, the tracking station, the
 * launch through core's hidden editor, and the dialogs of a flight and of a recovery. The decisions are KspCareerPanels' plain functions;
 * the core calls are FKspCareer's. As the sim subsystem's scene view it places nothing of core's and lets the space center be drawn.
 */
class KSPSHELL_API FKspCareerShell : public IKspSceneView, public TSharedFromThis<FKspCareerShell>
{
public:
	FKspCareerShell(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets, const FKspShellSession& Session, FKspCareerHost InHost);
	virtual ~FKspCareerShell() override;

	/** Why science and career games cannot be played; empty when the extracted career values are there. */
	const FString& GetPrefabProblem() const { return PrefabProblem; }

	// the director's calls
	void OpenNewGame();
	void OpenLoadList();
	void EnterSpaceCenter();
	void EnterTracking();
	void EnterFlight();
	/** The hidden editor is loaded and settled: the launch. */
	void LaunchFromEditor();
	/** No career screen (the director's own menus): the widgets go. */
	void Close();
	void Tick(float DeltaTime);

	EKspCareerScreen GetScreen() const { return Screen; }
	/**
	 * A launch from the space center is on its way through core's hidden editor: an editor scene load that comes now is not for an editor
	 * screen (at the merge with the editor scene of WP-UE-41, the director makes its editor only when this is false).
	 */
	bool IsLaunching() const { return bLaunching; }
	/**
	 * The building whose own music plays (kspcore_audio.h KSPCORE_AUDIO_FACILITY_*: 0 Astronaut Complex, 1 Research and Development,
	 * 2 Mission Control, 3 Administration); -1: no building screen is open.
	 */
	int32 GetAudioFacility() const { return AudioFacility; }
	EKspCareerWindow GetWindow() const { return Window; }
	/** The window's (or the menu window's) and the bar's panels as drawn; null when not shown. */
	const FKspPanel* GetWindowPanel() const;
	const FKspPanel* GetBarPanel() const;
	/** Presses a button of the shown window or bar as a click does. */
	bool Press(const FString& Id);
	/** The new game's name field. */
	void SetName(const FString& Value) { Name = Value; }

	// IKspSceneView
	virtual void BeforeFrame(const FKspInputFrame& Input, double Dt) override;
	virtual void Place() override;
	virtual bool IsPointerOverUi() const override;

private:
	void OnClicked(const FString& Id);
	void Refresh();
	/** Tells UKspAudioSubsystem which building's screen is open, when that has changed. */
	void UpdateMusic();
	bool BuildWindow(FKspPanel& Out);
	void Show(TSharedPtr<SKspPanel>& Widget, const FKspPanel* Panel, EKspPanelPlace Place);
	void AttachToViewport();
	void DetachFromViewport();
	void OpenBuilding(int32 Building);
	/** Leaves the screen for a scene Call asks core for; false when core refuses: the screen comes back with the reason. */
	bool Leave(TFunction<bool()> Call);
	void Launch(const FString& CraftPath);
	void AnswerLaunch(bool bProceed);
	void AfterLaunch(EKspLaunchResult Result);
	void AbortLaunch(const FString& Why);
	void CreateGame();
	void LoadSave(const FString& Folder);
	bool GiveCareerValues(FKspSim& Core) const;
	void ReadSaves(TArray<FKspSaveInfo>& Out) const;
	TArray<FKspFacility> ReadFacilities() const;
	FKspSim& Core() const;

	UKspSimSubsystem& Sim;
	TSharedRef<FKspHudAssets> Assets;
	FKspCareerHost Host;
	FString SavesDir;
	FString PrefabText;
	FString PrefabProblem;

	EKspCareerScreen Screen = EKspCareerScreen::None;
	EKspCareerWindow Window = EKspCareerWindow::None;
	int32 AudioFacility = -1;

	// new game, load
	FString Name;
	int32 Mode = KspMode::Career;
	FString CreateRefusal;
	TArray<FKspSaveInfo> Saves;

	// the space center's windows
	FString Site;
	TArray<FKspCraftRow> CraftList;
	FString SelectedTech;
	int32 ContractTab = 0;
	FString DetailsGuid;
	TMap<FString, float> Commitments;
	bool bShowResult = false;
	FString Notice;
	bool bScienceOption = false;

	// the launch
	FKspLaunchCheck Check;
	bool bCheckShown = false;
	bool bLaunching = false;
	/** Frames until the editor is left after a refused launch (core takes the abort in its own frames). */
	int32 LeaveEditorFrames = 0;

	// the camera over the space center
	double Yaw = 45.0, Pitch = 25.0, Distance = 800.0;

	TSharedPtr<SOverlay> Root;
	TSharedPtr<SKspPanel> WindowWidget;
	TSharedPtr<SKspPanel> BarWidget;
	bool bInViewport = false;
};
