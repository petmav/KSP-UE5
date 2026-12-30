// WP-UE-17 (ue5/DESIGN.md 2 and 6.1): the menu shell from the main menu into the flight, through quicksave, quickload, the pause
// menu, revert to launch and back to the menu, on the repository's GameData mirror. Menu buttons are pressed as clicks, keys go
// through the input device, the engine loop is the world's tick.

#include "KspAudioPlan.h"
#include "KspAudioSubsystem.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "KspEffectsView.h"
#include "KspFx.h"
#include "KspInputDevice.h"
#include "KspMenu.h"
#include "KspSceneDirector.h"
#include "KspView.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
struct FKspFlow
{
	FAutomationTestBase& T;
	FKspTestWorld World;
	UKspSimSubsystem* Sim = nullptr;
	UKspSceneDirector* Director = nullptr;

	explicit FKspFlow(FAutomationTestBase& InT)
		: T(InT)
	{
		Sim = World.World->GetSubsystem<UKspSimSubsystem>();
		Director = World.World->GetSubsystem<UKspSceneDirector>();
	}

	void Tick(int32 Frames = 1)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			World.Tick(0.02f);
		}
	}

	template <class FPredicate>
	bool Pump(const TCHAR* What, FPredicate Done, int32 MaxFrames = 600)
	{
		for (int32 I = 0; I < MaxFrames; ++I)
		{
			if (Done())
			{
				return true;
			}
			Tick();
		}
		T.AddError(FString::Printf(TEXT("%s: not reached in %d frames"), What, MaxFrames));
		return false;
	}

	bool PumpState(const TCHAR* What, EKspShellState State)
	{
		return Pump(What, [this, State] { return Director->GetState() == State; });
	}

	bool PumpDialog(const TCHAR* What, EKspPauseDialog Dialog)
	{
		return Pump(What, [this, Dialog] { return Director->GetPauseDialog() == Dialog; });
	}

	/** A tap as Slate delivers it, then the frames core needs to see both edges. */
	void TapKey(const FKey& Key)
	{
		Sim->GetInputDevice()->KeyDown(Key);
		Tick();
		Sim->GetInputDevice()->KeyUp(Key);
		Tick();
	}

	bool Enabled(FName Id) const
	{
		const TSharedPtr<SKspMenu> Menu = Director->GetMenu();
		const FKspMenuButton* Button = Menu ? Menu->FindButton(Id) : nullptr;
		return Button && Button->bEnabled;
	}

	bool Press(FName Id)
	{
		const bool bOk = Director->Press(Id);
		if (!bOk)
		{
			T.AddError(FString::Printf(TEXT("the button %s is not there or disabled"), *Id.ToString()));
		}
		return bOk;
	}

	bool OpenPauseMenu()
	{
		TapKey(EKeys::Escape);
		return PumpDialog(TEXT("pause menu"), EKspPauseDialog::Menu);
	}

	double Ut() const { return Sim->GetSim()->FrameState().Ut; }
	uint64 Hash() const { return Sim->GetSim()->SnapshotHash(); }
};

struct FKspFlightState
{
	double Ut = 0.0;
	uint64 Hash = 0;
	int32 Parts = 0;
	int32 Situation = 0;
	double Altitude = 0.0;
};

/** The staging stack as text: the current stage, then each stage's number and icons. Frames first: StageManager sorts in a coroutine. */
FString StagingText(FKspFlow& Flow, int32& OutCurrent)
{
	Flow.Tick(10);
	FKspHudData Hud;
	Flow.Sim->MutableSim()->ReadHud(Hud);
	OutCurrent = Hud.Staging.CurrentStage;
	FString Text = FString::Printf(TEXT("current %d, %d stages:"), Hud.Staging.CurrentStage, Hud.Staging.Stages.Num());
	for (const FKspStagingStage& Stage : Hud.Staging.Stages)
	{
		Text += FString::Printf(TEXT(" [%d:"), Stage.InverseStage);
		for (const FKspStagingIcon& Icon : Stage.Icons)
		{
			Text += FString::Printf(TEXT(" %s%s"), *Icon.Icon, Icon.bGrouped ? TEXT("+") : TEXT(""));
		}
		Text += TEXT("]");
	}
	return Text;
}

FKspFlightState ReadFlight(const FKspFlow& Flow)
{
	FKspFlightState State;
	State.Ut = Flow.Ut();
	State.Hash = Flow.Hash();
	State.Parts = Flow.Sim->GetSim()->Parts().Num();
	if (const FKspVesselState* Active = Flow.Sim->GetSim()->ActiveVessel())
	{
		State.Situation = Active->Situation;
		State.Altitude = Active->Altitude;
	}
	return State;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspShellSceneFlowTest, "KspUe5.Shell.SceneFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspShellSceneFlowTest::RunTest(const FString&)
{
	const FString Repo = KspTestPaths::RepoRoot();
	FKspShellSession Session;
	Session.Config = KspTestPaths::MirrorGameConfig(TEXT("sceneflow"));
	Session.Craft = FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	Session.SaveName = TEXT("flow");
	const FString Assets = FPaths::Combine(Repo, TEXT("ue5"), TEXT("GameAssets"));
	if (FPaths::DirectoryExists(Assets))
	{
		Session.Config.ExtractionRoot = Assets;
	}
	IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Session.Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}

	FKspFlow Flow(*this);
	if (!TestNotNull(TEXT("sim subsystem"), Flow.Sim) || !TestNotNull(TEXT("scene director"), Flow.Director))
	{
		return false;
	}
	// the scene is built in this headless run too, so that what a load releases and builds is exercised
	Flow.Sim->PresentOverride = true;
	Flow.Sim->FixedFrameDt = 0.02;
	// the mirror's sound files are empty: a silent clip stands in (as in KspEffectsTests.cpp), so that there are voices to pause and drop
	Flow.Sim->OnEffectsCreated = [](UKspEffectsView& View)
	{
		const TSharedRef<FKspClip> Clip = MakeShared<FKspClip>();   // synthetic: 0.25 s of silence
		Clip->SampleRate = 22050;
		Clip->Channels = 1;
		Clip->Pcm.SetNumZeroed(11024);
		View.StandInClip = Clip;
	};
	int32 LoadingScreens = 0;
	Flow.Director->LoadingScreenShown = [&LoadingScreens, &Flow]
	{
		if (Flow.Director->GetMenu() && Flow.Director->GetState() == EKspShellState::Loading)
		{
			++LoadingScreens;
		}
		return true;
	};
	int32 Quits = 0;
	Flow.Director->QuitRequested = [&Quits] { ++Quits; };
	FString Error;
	if (!Flow.Director->Start(Session, Error))
	{
		AddError(FString::Printf(TEXT("scene director start failed: %s"), *Error));
		return false;
	}

	// main menu
	TestTrue(TEXT("starts at the main menu"), Flow.Director->GetState() == EKspShellState::MainMenu);
	TestFalse(TEXT("no quicksave yet: resume is disabled"), Flow.Enabled(UKspSceneDirector::ResumeQuickSave));
	TestFalse(TEXT("a disabled button does nothing"), Flow.Director->Press(UKspSceneDirector::ResumeQuickSave));
	Flow.Tick(3);
	// the main menu's music (MusicLogic), where the extraction has the game's audio names
	const FString AudioMap = FPaths::Combine(Assets, TEXT("audio"), TEXT("audio_map.json"));
	FString MapText;
	TSharedPtr<FJsonObject> Map;
	if (FFileHelper::LoadFileToString(MapText, *AudioMap) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MapText), Map) && Map)
	{
		const UKspAudioSubsystem* Audio = Flow.World.World->GetSubsystem<UKspAudioSubsystem>();
		Flow.Tick(60);   // the menu's music needs several updates to start
		if (TestNotNull(TEXT("the audio subsystem"), Audio))
		{
			const FKspAudioSourceState& Music = Audio->GetFrame().Sources[KspAudioSource::Music1];
			TestTrue(TEXT("music plays in the main menu"), Music.bPlaying);
			TestEqual(TEXT("and it is the map's menu theme"), Music.Clip, Map->GetObjectField(TEXT("music"))->GetStringField(TEXT("menuTheme")));
		}
	}
	else
	{
		AddInfo(TEXT("no audio/audio_map.json: the menu music is not checked"));
	}
	Flow.Press(UKspSceneDirector::StartSandbox);
	TestTrue(TEXT("loading screen"), Flow.Director->GetState() == EKspShellState::Loading);
	if (!Flow.PumpState(TEXT("menu -> flight"), EKspShellState::Flight))
	{
		return false;
	}
	TestEqual(TEXT("one loading screen"), LoadingScreens, 1);
	TestFalse(TEXT("no menu in flight"), Flow.Director->GetMenu().IsValid());
	TestEqual(TEXT("Kerbal X"), Flow.Sim->GetSim()->Parts().Num(), 73);
	TestNotNull(TEXT("its parts are presented"), Flow.Sim->GetPartInstance(Flow.Sim->GetSim()->Parts()[0].Id));
	Flow.Tick(100);
	int32 Current = 0;
	const FString Direct = StagingText(Flow, Current);
	AddInfo(FString::Printf(TEXT("staging: %s"), *Direct));
	TestTrue(TEXT("menu start: the staging stack is built"), Current == 8);
	// the same stack (stage count and groups), and Space activates the next stage
	const auto CheckStaging = [this, &Flow, &Direct](const TCHAR* When)
	{
		int32 Before = 0, After = 0;
		TestEqual(FString::Printf(TEXT("%s: staging as after the menu start"), When), StagingText(Flow, Before), Direct);
		Flow.Tick(100);   // the keys do nothing until the loaded craft is off rails
		Flow.TapKey(EKeys::SpaceBar);
		StagingText(Flow, After);
		TestEqual(FString::Printf(TEXT("%s: Space activates the next stage"), When), After, Before - 1);
	};
	// F9 from here on brings the quicksaved flight back after a stage was fired
	const auto Quickload = [this, &Flow](const TCHAR* When)
	{
		Flow.Sim->GetInputDevice()->KeyDown(EKeys::F9);
		const bool bGone = Flow.Pump(When, [&Flow] { return Flow.Director->GetState() == EKspShellState::Loading; });
		Flow.Sim->GetInputDevice()->KeyUp(EKeys::F9);
		return bGone && Flow.PumpState(When, EKspShellState::Flight);
	};

	// F5: core's QuickSaveLoad through the input device; the state is the one of the frame that saved
	Flow.Sim->GetInputDevice()->KeyDown(EKeys::F5);
	Flow.Tick();
	const FKspFlightState Saved = ReadFlight(Flow);
	Flow.Sim->GetInputDevice()->KeyUp(EKeys::F5);
	Flow.Tick();
	TestTrue(TEXT("quicksave.sfs written"), FPaths::FileExists(FPaths::Combine(Session.Config.SavesDir, TEXT("flow"), TEXT("quicksave.sfs"))));
	Flow.Tick(150);
	TestTrue(TEXT("time passes"), Flow.Ut() > Saved.Ut + 2.0);

	// F9: the quickload comes back through the scene director
	const int32 Loads = Flow.Director->GetLoadCount();
	Flow.Sim->GetInputDevice()->KeyDown(EKeys::F9);
	const bool bAsked = Flow.Pump(TEXT("F9 asks for a load"), [&Flow] { return Flow.Director->GetState() == EKspShellState::Loading; });
	Flow.Sim->GetInputDevice()->KeyUp(EKeys::F9);
	// the state right after the load, before core runs a frame: what kspcore_scene_loaded restored
	FKspFlightState Loaded;
	int32 Seen = -1;
	if (!bAsked || !Flow.Pump(TEXT("F9 -> flight"), [&]
	{
		if (Flow.Director->GetLoadCount() > Loads && Seen < 0)
		{
			Loaded = ReadFlight(Flow);
			Seen = 1;
		}
		return Flow.Director->GetState() == EKspShellState::Flight;
	}))
	{
		return false;
	}
	TestEqual(TEXT("one load for F9"), Flow.Director->GetLoadCount(), Loads + 1);
	TestEqual(TEXT("quickload: UT as quicksaved"), Loaded.Ut, Saved.Ut);
	TestEqual(TEXT("quickload: parts as quicksaved"), Loaded.Parts, Saved.Parts);
	TestEqual(TEXT("quickload: situation as quicksaved"), Loaded.Situation, Saved.Situation);
	AddInfo(FString::Printf(TEXT("quicksaved state hash %016llx altitude %.9f, loaded state hash %016llx altitude %.9f"), Saved.Hash, Saved.Altitude,
		Loaded.Hash, Loaded.Altitude));

	CheckStaging(TEXT("after the quickload"));
	// the menu start itself: Space on the craft as quicksaved right after it
	if (!Quickload(TEXT("F9 after staging")))
	{
		return false;
	}
	int32 Restored = 0;
	TestEqual(TEXT("second quickload: staging as after the menu start"), StagingText(Flow, Restored), Direct);

	// the pause menu: it stops time, resume starts it again
	if (!Flow.OpenPauseMenu())
	{
		return false;
	}
	for (const FName Id : { UKspSceneDirector::Resume, UKspSceneDirector::Revert, UKspSceneDirector::Load, UKspSceneDirector::Save,
		UKspSceneDirector::MainMenu })
	{
		TestTrue(FString::Printf(TEXT("pause menu: %s is enabled on the pad"), *Id.ToString()), Flow.Enabled(Id));
	}
	const double PausedUt = Flow.Ut();
	Flow.Tick(50);
	TestEqual(TEXT("paused: time stands still"), Flow.Ut(), PausedUt);
	Flow.TapKey(EKeys::Escape);
	TestTrue(TEXT("Escape closes the menu"), Flow.Director->GetPauseDialog() == EKspPauseDialog::None);
	Flow.Tick(20);
	TestTrue(TEXT("unpaused: time runs"), Flow.Ut() > PausedUt + 0.2);
	Flow.OpenPauseMenu();
	Flow.Press(UKspSceneDirector::Resume);
	Flow.Tick(5);

	// Save and Load of the pause menu
	Flow.OpenPauseMenu();
	const double MenuSaveUt = Flow.Ut();
	Flow.Press(UKspSceneDirector::Save);
	Flow.Tick(60);
	Flow.OpenPauseMenu();
	Flow.Press(UKspSceneDirector::Load);
	if (!Flow.PumpState(TEXT("menu load -> flight"), EKspShellState::Flight))
	{
		return false;
	}
	TestTrue(TEXT("menu load: back at the menu save"), FMath::Abs(Flow.Ut() - MenuSaveUt) < 0.2);

	// revert to launch, with a Cancel first
	Flow.Tick(10);
	Flow.OpenPauseMenu();
	Flow.Press(UKspSceneDirector::Revert);
	TestTrue(TEXT("revert dialog"), Flow.Director->GetPauseDialog() == EKspPauseDialog::Revert);
	Flow.Press(UKspSceneDirector::Cancel);
	TestTrue(TEXT("cancel: back in the pause menu"), Flow.Director->GetPauseDialog() == EKspPauseDialog::Menu);
	Flow.Press(UKspSceneDirector::Revert);
	Flow.Press(UKspSceneDirector::RevertToLaunch);
	if (!Flow.PumpState(TEXT("revert -> flight"), EKspShellState::Flight))
	{
		return false;
	}
	// every flight scene takes its own launch state a few frames after it starts (FlightDriver.PostInit, FlightDriver.cs:376): after a
	// quickload on the pad, revert goes back to the loaded flight
	TestTrue(TEXT("reverted to the loaded flight's launch state"), Flow.Ut() >= MenuSaveUt && Flow.Ut() < MenuSaveUt + 1.0);
	TestEqual(TEXT("reverted: all parts"), Flow.Sim->GetSim()->Parts().Num(), 73);
	CheckStaging(TEXT("after the revert"));
	// the engines lit by that stage, at full throttle: their sounds play, and are silent while the pause menu is open
	const auto CountVoices = [&Flow](bool bSoundingOnly)
	{
		int32 Count = 0;
		if (const UKspEffectsView* Effects = Flow.Sim->GetEffects())
		{
			for (const TPair<uint64, FKspVoice>& Voice : Effects->Voices())
			{
				Count += !bSoundingOnly || (Voice.Value.bPlaying && !Voice.Value.bPaused) ? 1 : 0;
			}
		}
		return Count;
	};
	Flow.TapKey(EKeys::Z);
	Flow.Tick(20);
	TestTrue(TEXT("engine sounds play"), CountVoices(true) > 0);
	Flow.OpenPauseMenu();
	Flow.Tick(5);
	TestEqual(TEXT("pause menu: no sound plays"), CountVoices(true), 0);
	Flow.Press(UKspSceneDirector::Resume);
	Flow.Tick(5);
	TestTrue(TEXT("resumed: the sounds play again"), CountVoices(true) > 0);
	if (!Quickload(TEXT("F9 after the revert")))
	{
		return false;
	}

	// quit to the menu
	Flow.Tick(10);
	Flow.OpenPauseMenu();
	Flow.Press(UKspSceneDirector::MainMenu);
	TestTrue(TEXT("exit confirmation (SHOW_EXIT_TO_MENU_CONFIRMATION)"), Flow.Director->GetPauseDialog() == EKspPauseDialog::ExitConfirm);
	Flow.TapKey(EKeys::Escape);
	TestTrue(TEXT("Escape cancels the confirmation"), Flow.Director->GetPauseDialog() == EKspPauseDialog::Menu);
	Flow.Press(UKspSceneDirector::MainMenu);
	Flow.Press(UKspSceneDirector::ExitToMenu);
	if (!Flow.PumpState(TEXT("quit -> main menu"), EKspShellState::MainMenu))
	{
		return false;
	}
	Flow.Tick(3);
	TestEqual(TEXT("main menu: no sounds"), Flow.Sim->GetEffects() ? Flow.Sim->GetEffects()->Voices().Num() + Flow.Sim->GetEffects()->Plumes().Num() : 0, 0);
	TestEqual(TEXT("main menu: no parts"), Flow.Sim->GetSim()->Parts().Num(), 0);
	TestNull(TEXT("main menu: the flight HUD is gone"), Flow.Sim->GetHud().Get());
	TestNull(TEXT("main menu: the flight camera is gone"), Flow.Sim->GetCamera());

	// resume the quicksave from the menu, leave again, quit
	TestTrue(TEXT("resume is enabled"), Flow.Enabled(UKspSceneDirector::ResumeQuickSave));
	Flow.Press(UKspSceneDirector::ResumeQuickSave);
	if (!Flow.PumpState(TEXT("resume quicksave -> flight"), EKspShellState::Flight))
	{
		return false;
	}
	TestEqual(TEXT("resumed: the craft"), Flow.Sim->GetSim()->Parts().Num(), 73);
	TestTrue(TEXT("resumed: at the quicksave's time"), FMath::Abs(Flow.Ut() - MenuSaveUt) < 0.2);
	Flow.Tick(10);
	Flow.OpenPauseMenu();
	Flow.Press(UKspSceneDirector::MainMenu);
	Flow.Press(UKspSceneDirector::ExitToMenu);
	if (!Flow.PumpState(TEXT("quit -> main menu again"), EKspShellState::MainMenu))
	{
		return false;
	}
	Flow.Tick(3);
	Flow.Press(UKspSceneDirector::Quit);
	TestEqual(TEXT("quit"), Quits, 1);

	// HighLogic's events in WP-42's order: request, switch, level loaded, GUI ready for every load, nothing else
	// (flight, F9, F9, menu load, revert, F9, main menu, resume, main menu)
	TArray<FString> Expected;
	int32 From = KspScene::MainMenu;
	for (const int32 To : { 7, 7, 7, 7, 7, 7, 2, 7, 2 })
	{
		Expected.Add(FString::Printf(TEXT("request:%d"), To));
		Expected.Add(FString::Printf(TEXT("switch:%d>%d"), From, To));
		Expected.Add(FString::Printf(TEXT("loaded:%d"), To));
		Expected.Add(FString::Printf(TEXT("gui:%d"), To));
		From = To;
	}
	const TArray<FString> Events = FKspSceneFlow::SceneEvents(*Flow.Sim->MutableSim());
	TestEqual(TEXT("HighLogic events"), FString::Join(Events, TEXT(" ")), FString::Join(Expected, TEXT(" ")));
	TestEqual(TEXT("loading screens"), LoadingScreens, 9);
	TestEqual(TEXT("loads"), Flow.Director->GetLoadCount(), 9);

	Flow.Director->Shutdown();
	TestNull(TEXT("sim stopped"), Flow.Sim->GetSim());
	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
