// WP-UE-57: the tutorials in the shell. The main menu's "Training" and "Scenarios" lists (ScenarioLoadDialog) are clicked, Basic Flight is
// played to its last page with clicks on the lesson's window and the game's keys, a scenario is started, left and resumed. Pictures of the
// lists, lesson pages and the map go to Saved/Shots/wpue57 (with -Render). The parts are the mirror's with core's reduced models; with
// -KspGameRoot the game copy's own.

#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspHud.h"
#include "KspInputDevice.h"
#include "KspInstructorView.h"
#include "KspMapView.h"
#include "KspMenu.h"
#include "KspRichText.h"
#include "KspSceneDirector.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "KspTrainingList.h"
#include "KspTutorialHost.h"
#include "KspTutorialWindow.h"
#include "KspSim.h"
#include "KspView.h"
#include "ShaderCompiler.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SOverlay.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const FIntPoint TutorialViewSize(1280, 720);

	struct FTutorialFlow
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Sim = nullptr;
		UKspSceneDirector* Director = nullptr;

		explicit FTutorialFlow(FAutomationTestBase& InT)
			: T(InT)
		{
			Sim = World.World->GetSubsystem<UKspSimSubsystem>();
			Director = World.World->GetSubsystem<UKspSceneDirector>();
		}

		bool Start(const TCHAR* Save)
		{
			FKspShellSession Session;
			Session.Config = KspTestPaths::MirrorGameConfig(Save);
			Session.Config.ReducedModelDir = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("core"), TEXT("tests"), TEXT("data"), TEXT("wp57"));
			const FKspGameConfig Game = UKspSimSubsystem::DefaultGameConfig();
			Session.Config.ExtractionRoot = Game.ExtractionRoot;
			FString Root;
			if (FParse::Value(FCommandLine::Get(), TEXT("KspGameRoot="), Root))
			{
				Session.Config.GameRoot = Root;
				Session.Config.ReducedModelDir.Reset();
			}
			Session.SaveName = TEXT("tutorials");
			IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);
			FString Error;
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Session.Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is held by someone else"));
				return false;
			}
			if (!Director->Start(Session, Error))
			{
				T.AddError(TEXT("the shell does not start: ") + Error);
				return false;
			}
			Sim->FixedFrameDt = 0.02;
			Sim->PresentOverride = true;
			Tick(3);
			return true;
		}

		void Tick(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames; ++I)
			{
				World.Tick(0.02f);
				// the loading screen waits for shaders, and ticks without one take no time at all
				if (GShaderCompilingManager && Director->GetState() == EKspShellState::Loading)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
			}
		}

		template <class FPredicate>
		bool Pump(const TCHAR* What, FPredicate Done, int32 MaxFrames = 900)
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

		void Tap(const FKey& Key)
		{
			Sim->GetInputDevice()->KeyDown(Key);
			Tick(3);
			Sim->GetInputDevice()->KeyUp(Key);
			Tick(3);
		}

		bool ClickMenu(FName Id)
		{
			const bool bOk = Director->Press(Id);
			T.TestTrue(FString::Printf(TEXT("the menu button %s"), *Id.ToString()), bOk);
			Tick();
			return bOk;
		}

		SKspTrainingList* List()
		{
			FKspTrainingMenu* Menu = Director->GetTraining();
			return Menu ? Menu->GetWidget().Get() : nullptr;
		}

		bool Click(const FString& Name)
		{
			SKspTrainingList* Shown = List();
			const bool bOk = Shown && Shown->Press(FName(*Name));
			T.TestTrue(FString::Printf(TEXT("the list's control %s"), *Name), bOk);
			Tick();
			return bOk;
		}

		FKspTutorialHost& Lesson() { return *Sim->GetTutorial(); }
		SKspTutorialWindow* Window() { return Sim->GetTutorial() ? Sim->GetTutorial()->GetWindow().Get() : nullptr; }
		FString Page() { return Window() ? Window()->GetWindow().Page : FString(); }

		/** Clicks the window's enabled button. */
		bool PressNext()
		{
			SKspTutorialWindow* Shown = Window();
			return Shown && Shown->Press(Shown->FindButton());
		}

		/** A widget over black, or the flight screen (map, HUD, lesson window) over black, to Saved/Shots/wpue57/<Name>.png. */
		void Picture(const TCHAR* Name, const TArray<TSharedRef<SWidget>>& Layers)
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			const TSharedRef<SOverlay> Screen = SNew(SOverlay);
			Screen->AddSlot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.02f, 0.03f, 0.05f, 1.0f))];
			for (const TSharedRef<SWidget>& Layer : Layers)
			{
				Screen->AddSlot()[Layer];
			}
			FWidgetRenderer Renderer(true);
			TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(TutorialViewSize.X, TutorialViewSize.Y, PF_B8G8R8A8, true);
			Target->UpdateResourceImmediate(true);
			for (int32 I = 0; I < 3; ++I)
			{
				Renderer.DrawWidget(Target.Get(), Screen, FVector2D(TutorialViewSize), 0.02f);
				FlushRenderingCommands();
			}
			TArray<FColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			const FString File = FPaths::ProjectSavedDir() / TEXT("Shots") / TEXT("wpue57") / FString(Name) + TEXT(".png");
			T.TestTrue(FString::Printf(TEXT("picture %s"), *File),
				FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), TutorialViewSize.X, TutorialViewSize.Y)));
		}

		void FlightPicture(const TCHAR* Name)
		{
			TArray<TSharedRef<SWidget>> Layers;
			if (Sim->GetSim()->Camera().bMapValid && Sim->GetMapView())
			{
				Layers.Add(Sim->GetMapView().ToSharedRef());
			}
			if (Sim->GetHud())
			{
				Layers.Add(Sim->GetHud().ToSharedRef());
			}
			if (Sim->GetTutorial()->GetWindow())
			{
				Layers.Add(Sim->GetTutorial()->GetWindow().ToSharedRef());
			}
			Picture(Name, Layers);
		}

		void ListPicture(const TCHAR* Name)
		{
			if (List())
			{
				Picture(Name, { List()->AsShared() });
			}
		}

		/** Escape, "Main menu", and its question when it asks. */
		bool LeaveToMenu()
		{
			Tap(EKeys::Escape);
			if (!Pump(TEXT("the pause menu"), [this] { return Director->GetPauseDialog() == EKspPauseDialog::Menu; }))
			{
				return false;
			}
			const bool bScenarioQuit = Director->GetMenu() && Director->GetMenu()->FindButton(UKspSceneDirector::QuitScenario);
			ClickMenu(bScenarioQuit ? UKspSceneDirector::QuitScenario : UKspSceneDirector::MainMenu);
			if (Director->GetPauseDialog() == EKspPauseDialog::ExitConfirm)
			{
				ClickMenu(UKspSceneDirector::ExitToMenu);
			}
			else if (Director->GetPauseDialog() == EKspPauseDialog::ExitWithoutSave)
			{
				ClickMenu(Director->GetMenu()->FindButton(UKspSceneDirector::LeaveAnyway) ? UKspSceneDirector::LeaveAnyway : UKspSceneDirector::Abandon);
			}
			return PumpState(TEXT("back at the main menu"), EKspShellState::MainMenu);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspTutorialListTest, "KspUe5.Tutorial.List",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspTutorialListTest::RunTest(const FString&)
{
	FTutorialFlow F(*this);
	if (!F.Start(TEXT("tutorial_list")))
	{
		return false;
	}
	// ---- the trainings
	F.ClickMenu(UKspSceneDirector::Training);
	SKspTrainingList* List = F.List();
	if (!TestNotNull(TEXT("the training list"), List))
	{
		return false;
	}
	TestEqual(TEXT("the trainings"), List->GetView().Entries.Num(), 14);
	TestTrue(TEXT("a training has no Restart"), !List->Control(TEXT("restart")).IsValid());
	TestTrue(TEXT("nothing selected: Start is grey"), List->Control(TEXT("load")) && !List->Control(TEXT("load"))->IsEnabled());
	F.ListPicture(TEXT("list_training_nothing"));
	F.Click(TEXT("entry_B_flightBasics"));
	List = F.List();
	const FKspTraining* Basics = List->GetView().Entries.FindByPredicate([](const FKspTraining& E) { return E.Name == TEXT("B_flightBasics"); });
	if (TestNotNull(TEXT("Basic Flight"), Basics))
	{
		TestTrue(TEXT("its lesson is there"), Basics->bSupported && !Basics->Title.IsEmpty() && !Basics->Title.StartsWith(TEXT("#")));
		TestTrue(TEXT("its description"), List->GetDescription().Len() > 40);
	}
	AddInfo(FString::Printf(TEXT("banner picture: %d"), int32(List->HasBannerPicture())));
	F.ListPicture(TEXT("list_training_basics"));
	const FKspTraining* Unported = List->GetView().Entries.FindByPredicate([](const FKspTraining& E) { return !E.bSupported; });
	if (Unported) // WP-57c: every stock lesson is ported; checked while one is not
	{
		const FString Name = Unported->Name;
		F.Click(TEXT("entry_") + Name);
		TestTrue(TEXT("it says so"), F.List()->GetDescription().Contains(TEXT("not there yet")));
		TestTrue(TEXT("and can be started"), F.List()->Control(TEXT("load")) && F.List()->Control(TEXT("load"))->IsEnabled());
		F.ListPicture(TEXT("list_training_unported"));
	}
	F.Click(TEXT("cancel"));
	TestTrue(TEXT("Cancel: the list is gone and the menu is back"), !F.List() && F.Director->GetState() == EKspShellState::MainMenu && F.Director->GetMenu());

	// ---- a scenario: started, left, resumed, restarted
	F.ClickMenu(UKspSceneDirector::Scenarios);
	if (!TestNotNull(TEXT("the scenario list"), F.List()))
	{
		return false;
	}
	// one entry per save the game data in use ships: 2 in the mirror, 16 in the whole game
	TArray<FString> Shipped;
	IFileManager::Get().FindFiles(Shipped, *FPaths::Combine(FKspGame::GetConfig().GameRoot, TEXT("saves"), TEXT("scenarios"), TEXT("*.sfs")), true, false);
	TestTrue(TEXT("the game data has scenarios"), Shipped.Num() >= 2);
	TestEqual(TEXT("the scenarios"), F.List()->GetView().Entries.Num(), Shipped.Num());
	const FString Scenario = F.List()->GetView().Entries[0].Name;
	F.Click(TEXT("entry_") + Scenario);
	TestTrue(TEXT("never started: Restart is grey"), F.List()->Control(TEXT("restart")) && !F.List()->Control(TEXT("restart"))->IsEnabled());
	F.ListPicture(TEXT("list_scenario"));
	F.Click(TEXT("load"));
	if (!F.PumpState(TEXT("the scenario's flight"), EKspShellState::Flight))
	{
		return false;
	}
	F.Tick(60);
	TestTrue(TEXT("a scenario has no lesson"), !F.Lesson().HasLesson() && !F.Window());
	if (!F.LeaveToMenu())
	{
		return false;
	}
	F.ClickMenu(UKspSceneDirector::Scenarios);
	F.Click(TEXT("entry_") + Scenario);
	const bool bResumable = F.List()->GetView().Entries[0].bResumable;
	TestTrue(TEXT("its resume folder exists"), bResumable);
	TestTrue(TEXT("Restart can be pressed"), F.List()->Control(TEXT("restart")) && F.List()->Control(TEXT("restart"))->IsEnabled());
	F.Click(TEXT("restart"));
	TestTrue(TEXT("KSP's question"), F.List()->IsAsking() && F.List()->Control(TEXT("restart_yes")).IsValid());
	TestTrue(TEXT("nothing else can be pressed"), !F.List()->Control(TEXT("load"))->IsEnabled());
	F.ListPicture(TEXT("list_scenario_restart"));
	F.Click(TEXT("restart_no"));
	TestTrue(TEXT("No: nothing stays selected"), !F.List()->IsAsking() && F.List()->GetSelected() == INDEX_NONE);
	F.Click(TEXT("entry_") + Scenario);
	F.Click(TEXT("restart"));
	F.Click(TEXT("restart_yes"));
	TestTrue(TEXT("Yes starts it again"), F.PumpState(TEXT("the scenario, restarted"), EKspShellState::Flight));
	F.Tick(20);
	if (!F.LeaveToMenu())
	{
		return false;
	}

	// ---- leaving a lesson in the middle, and an entry without a lesson
	F.ClickMenu(UKspSceneDirector::Training);
	F.Click(TEXT("entry_B_flightBasics"));
	F.Click(TEXT("load"));
	if (!F.PumpState(TEXT("the lesson's flight"), EKspShellState::Flight) || !F.Pump(TEXT("the window"), [&F] { return F.Window() != nullptr; }))
	{
		return false;
	}
	TestEqual(TEXT("its first page"), F.Page(), FString(TEXT("welcome")));
	F.Tick(30);
	// the title bar moves the window, as PopupDialog's drag panel does
	{
		SKspTutorialWindow& Window = *F.Window();
		const TSharedRef<SWidget> Bar = Window.TitleBar().ToSharedRef();
		const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(450.0, 30.0), FSlateLayoutTransform());
		const TSet<FKey> Held = { EKeys::LeftMouseButton };
		const auto Event = [&Held](const FVector2D& At)
		{
			return FPointerEvent(0, At, At, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		};
		const FVector2D Before = Window.Corner(FVector2D(TutorialViewSize));
		Bar->OnMouseButtonDown(Geometry, Event(FVector2D(900.0, 120.0)));
		Bar->OnMouseMove(Geometry, Event(FVector2D(600.0, 170.0)));
		Bar->OnMouseButtonUp(Geometry, Event(FVector2D(600.0, 170.0)));
		const FVector2D After = Window.Corner(FVector2D(TutorialViewSize));
		TestTrue(TEXT("dragged by 300 left and 50 down"), (After - Before).Equals(FVector2D(-300.0, 50.0), 0.5));
	}
	if (!F.LeaveToMenu())
	{
		return false;
	}
	TestTrue(TEXT("the lesson's window is gone"), !F.Window());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspTutorialBasicsTest, "KspUe5.Tutorial.BasicFlight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspTutorialBasicsTest::RunTest(const FString&)
{
	FTutorialFlow F(*this);
	if (!F.Start(TEXT("tutorial_basics")))
	{
		return false;
	}
	F.ClickMenu(UKspSceneDirector::Training);
	F.Click(TEXT("entry_B_flightBasics"));
	F.Click(TEXT("load"));
	if (!F.PumpState(TEXT("the lesson's flight"), EKspShellState::Flight) || !F.Pump(TEXT("the window"), [&F] { return F.Window() != nullptr; }))
	{
		return false;
	}

	FString Pages, Current;
	int32 PageFrames = 0, Frames = 0;
	bool bMapDone = false, bEmote = false, bLocksSeen = false, bPortrait = false;
	TSet<FString> Pictured;
	// the C test's player (capi_tutorial.c, pilot_basics): read, press the button, stage on the two pages that ask for it
	for (; Frames < 40000 && F.Director->GetState() == EKspShellState::Flight; ++Frames)
	{
		F.Tick();
		const FKspTutorialState& State = F.Lesson().GetState();
		if (!F.Window())
		{
			if (!Pages.IsEmpty() && !State.bActive)
			{
				break;   // the lesson has closed its window
			}
			continue;
		}
		const FString Page = F.Page();
		if (Page != Current)
		{
			Current = Page;
			PageFrames = 0;
			Pages += Page + TEXT("|");
			AddInfo(FString::Printf(TEXT("frame %d page %s: %s / %s; instructor %s %s [%s]; locks %llx"), Frames, *Page, *F.Window()->GetWindow().Title,
				*State.CharacterName, *State.Instructor, *State.AnimationClip,
				F.Lesson().GetInstructor() ? *F.Lesson().GetInstructor()->Playing() : TEXT("-"), State.Locked));
		}
		else
		{
			++PageFrames;
		}
		if (const UKspInstructorView* Instructor = F.Lesson().GetInstructor())
		{
			bPortrait |= Instructor->Brush() != nullptr;
			bEmote |= Instructor->Playing().Contains(TEXT("idle:0"));
		}
		// the portrait's own picture: what the window shows of the instructor
		if (PageFrames == 40 && Page == TEXT("welcome") && F.Lesson().GetInstructor() && F.Lesson().GetInstructor()->GetTarget() && FApp::CanEverRender())
		{
			FlushRenderingCommands();
			UTextureRenderTarget2D* Target = F.Lesson().GetInstructor()->GetTarget();
			TArray<FColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			int32 Lit = 0;
			for (FColor& Pixel : Pixels)
			{
				Lit += Pixel.R + Pixel.G + Pixel.B > 60 ? 1 : 0;
				Pixel.A = 255;
			}
			AddInfo(FString::Printf(TEXT("portrait: %d of %d pixels lit"), Lit, Pixels.Num()));
			TestTrue(TEXT("the portrait shows something"), Lit > Pixels.Num() / 10);
			FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("Shots") / TEXT("wpue57") / TEXT("portrait.png")),
				FImageView(Pixels.GetData(), Target->SizeX, Target->SizeY));
		}
		if (PageFrames == 40 && !Pictured.Contains(Page)
			&& (Page == TEXT("welcome") || Page == TEXT("yprdiag") || Page == TEXT("chuteColors") || Page == TEXT("readyToLaunch") || Page == TEXT("landed")))
		{
			Pictured.Add(Page);
			F.FlightPicture(*(TEXT("basics_") + Page));
		}
		// the grey buttons of what the lesson has locked
		if (State.Locked != 0 && F.Sim->GetHud() && PageFrames == 20)
		{
			const TSharedPtr<SWidget> Sas = F.Sim->GetHud()->Control(TEXT("sas"));
			if ((State.Locked & 0x20) && Sas)
			{
				bLocksSeen = true;
				TestTrue(TEXT("SAS locked: its button is grey"), !Sas->IsEnabled());
			}
		}
		if ((Page == TEXT("readyToLaunch") || Page == TEXT("readyChute")) && PageFrames == 45)
		{
			F.Tap(EKeys::SpaceBar);
		}
		else if (PageFrames >= 60 && PageFrames % 30 == 0)
		{
			F.PressNext();
		}
		// the map view with the window open, once, in the coast
		if (!bMapDone && (Page == TEXT("coastDown") || Page == TEXT("waitToSlow")) && PageFrames == 20)
		{
			bMapDone = true;
			F.Tap(EKeys::M);
			F.Tick(40);
			const bool bMap = F.Sim->GetSim()->Camera().bMapValid;
			AddInfo(FString::Printf(TEXT("map view: %d, locks %llx"), int32(bMap), F.Lesson().GetState().Locked));
			if (bMap)
			{
				const TSharedPtr<SWidget> Ball = F.Sim->GetHud()->Control(TEXT("NavballPanel"));
				const TSharedPtr<SWidget> Toggle = F.Sim->GetHud()->Control(TEXT("navball_toggle"));
				TestTrue(TEXT("the map has the navball button"), Toggle && Toggle->GetVisibility().IsVisible());
				const bool bOpen = F.Lesson().GetState().bNavballShown;
				TestEqual(TEXT("the navball is as the lesson has it"), Ball && Ball->GetVisibility().IsVisible(), bOpen);
				TestNotNull(TEXT("the window stays over the map"), F.Window());
				F.FlightPicture(TEXT("basics_map"));
				for (int32 Click = 0; Click < 2; ++Click)
				{
					const bool bWas = F.Lesson().GetState().bNavballShown;
					StaticCastSharedPtr<SButton>(Toggle)->SimulateClick();
					F.Tick(10);
					TestEqual(TEXT("command 451 opens and closes core's navball"), F.Lesson().GetState().bNavballShown, !bWas);
					TestEqual(TEXT("and the HUD's"), Ball && Ball->GetVisibility().IsVisible(), !bWas);
					F.FlightPicture(Click ? TEXT("basics_map_navball_again") : TEXT("basics_map_navball"));
				}
				F.Tap(EKeys::M);
				F.Tick(20);
				TestTrue(TEXT("back from the map"), !F.Sim->GetSim()->Camera().bMapValid);
			}
		}
	}
	TestEqual(TEXT("the pages of Basic Flight"), Pages,
		FString(TEXT("welcome|basic controls|yprdiag|PYRsummary|basicControlsSummary|staging|navball|altimeter|chuteColors|readyToLaunch|shipLaunched|"
			"readyChute|waitToSlow|coastDown|landed|")));
	TestTrue(TEXT("the lesson is completed"), F.Lesson().GetState().bCompleted);
	TestTrue(TEXT("its window is closed and the flight goes on"), !F.Window() && F.Director->GetState() == EKspShellState::Flight);
	AddInfo(FString::Printf(TEXT("%d frames, %d voice clips (last %s), portrait %d, emote %d, locks greyed %d, map tried %d"), Frames, F.Lesson().GetVoiceCount(),
		*F.Lesson().GetVoice(), int32(bPortrait), int32(bEmote), int32(bLocksSeen), int32(bMapDone)));
	TestTrue(TEXT("voice clips were played"), F.Lesson().GetVoiceCount() > 0);
	const FString Instructors = FPaths::Combine(F.Sim->DefaultGameConfig().ExtractionRoot, TEXT("instructors"), TEXT("models.json"));
	if (IFileManager::Get().FileExists(*Instructors))
	{
		TestTrue(TEXT("the instructor's picture and an emote"), bPortrait && bEmote);
	}
	F.Tick(30);
	TestTrue(TEXT("leaving after the lesson"), F.LeaveToMenu());
	return true;
}

#endif
