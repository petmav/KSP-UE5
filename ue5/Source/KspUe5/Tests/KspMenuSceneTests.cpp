// WP-UE-68: the game's main menu scene, loading screens and dialog skin in the shell. With the extraction (ue5/GameAssets) the menu's
// areas are drawn and clicked with the mouse and keys as Slate delivers them; without it the plain menu. Pictures of every screen go to
// Saved/MenuScene for looking at.

#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspCareerPanels.h"
#include "KspCareerShell.h"
#include "KspEditorScreen.h"
#include "KspEditorUi.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspLoadingScreen.h"
#include "KspMenu.h"
#include "KspMenuScene.h"
#include "KspPartAssets.h"
#include "KspSceneDirector.h"
#include "KspSettingsMenu.h"
#include "KspSettingsWidget.h"
#include "KspSimSubsystem.h"
#include "KspStyle.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspTrainingList.h"
#include "KspTutorialHost.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
const FIntPoint ViewSize(1280, 720);

struct FKspMenuRun
{
	FAutomationTestBase& T;
	FKspTestWorld World;
	UKspSceneDirector* Director = nullptr;
	UKspSimSubsystem* Sim = nullptr;

	explicit FKspMenuRun(FAutomationTestBase& InT)
		: T(InT)
	{
		Director = World.World->GetSubsystem<UKspSceneDirector>();
		Sim = World.World->GetSubsystem<UKspSimSubsystem>();
	}

	void Tick(int32 Frames = 1)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			World.Tick(0.02f);
		}
	}

	bool Pump(const TCHAR* What, TFunctionRef<bool()> Done, int32 MaxFrames = 900)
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

	bool Start(const TCHAR* Saves)
	{
		const FString Repo = KspTestPaths::RepoRoot();
		FKspShellSession Session;
		Session.Config = KspTestPaths::MirrorGameConfig(Saves);
		Session.Craft = FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
		Session.SaveName = TEXT("menu");
		const FString Assets = FPaths::Combine(Repo, TEXT("ue5"), TEXT("GameAssets"));
		if (FPaths::DirectoryExists(Assets))
		{
			Session.Config.ExtractionRoot = Assets;
		}
		IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);
		if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Session.Config) && !FKspGame::Shutdown())
		{
			T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
			return false;
		}
		Sim->PresentOverride = true;
		Sim->FixedFrameDt = 0.02;
		FString Error;
		if (!Director->Start(Session, Error))
		{
			T.AddError(FString::Printf(TEXT("scene director start failed: %s"), *Error));
			return false;
		}
		Tick(3);
		return true;
	}

	/** The widgets over one another on black, as the screen stacks them; a PNG in Saved/MenuScene. */
	void Picture(const TCHAR* Name, TConstArrayView<TSharedPtr<SWidget>> Widgets)
	{
		if (!FApp::CanEverRender())
		{
			return;
		}
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		Tick(2);
		FlushRenderingCommands();
		const TSharedRef<SOverlay> Screen = SNew(SOverlay);
		for (const TSharedPtr<SWidget>& Widget : Widgets)
		{
			if (Widget)
			{
				Screen->AddSlot()[Widget.ToSharedRef()];
			}
		}
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(ViewSize.X, ViewSize.Y, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)
		{
			Renderer.DrawWidget(Target.Get(), Screen, FVector2D(ViewSize), 0.02f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		const FString File = FPaths::ProjectSavedDir() / TEXT("MenuScene") / FString(Name) + TEXT(".png");
		T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
	}

	/** The menu as the player has it: the scene, and the panel over it. */
	void MenuPicture(const TCHAR* Name, TSharedPtr<SWidget> Over = nullptr)
	{
		Picture(Name, { Director->GetMenuSceneWidget(), Director->GetMenu(), Over });
	}
};

/** A window holding widgets, to send the mouse and keys to them as the operating system would. */
struct FKspMenuWindow
{
	FSlateApplication& Slate = FSlateApplication::Get();
	TSharedRef<SWindow> Window;
	FVector2D At = FVector2D::ZeroVector;

	explicit FKspMenuWindow(const TSharedRef<SWidget>& Content)
		: Window(SNew(SWindow).ClientSize(FVector2D(ViewSize)).ScreenPosition(FVector2D::ZeroVector).AutoCenter(EAutoCenter::None)
			.CreateTitleBar(false).UseOSWindowBorder(false).SizingRule(ESizingRule::FixedSize)[Content])
	{
		Slate.AddWindow(Window, true);
		Draw();
	}
	~FKspMenuWindow() { Slate.DestroyWindowImmediately(Window); }

	void Draw()
	{
		for (int32 I = 0; I < 3; ++I)
		{
			Slate.Tick();
			FlushRenderingCommands();
		}
	}
	void Move(const FVector2D& To)
	{
		// Slate's own cursor too: it repeats that one's place after changes of the layout
		Slate.SetCursorPos(To);
		const FPointerEvent Event(0, To, At, TSet<FKey>(), FKey(), 0.0f, FModifierKeysState());
		At = To;
		Slate.ProcessMouseMoveEvent(Event);
		Draw();
	}
	void Click()
	{
		const TSet<FKey> Left = { EKeys::LeftMouseButton };
		Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, At, At, Left, EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
		Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
	}
	void Key(const FKey& Which)
	{
		const FKeyEvent Event(Which, FModifierKeysState(), 0, false, 0, 0);
		Slate.ProcessKeyDownEvent(Event);
		Slate.ProcessKeyUpEvent(Event);
		Draw();
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMenuGameLookTest, "KspUe5.Menu.GameLook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspMenuGameLookTest::RunTest(const FString&)
{
	const FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets")));
	if (!FPaths::FileExists(Art / TEXT("menu/scene.json")) || !FPaths::FileExists(Art / TEXT("skin/skin.json")))
	{
		AddInfo(TEXT("no menu extraction (ue5/Tools/extract_menu_assets.py): only the plain look is tested, KspUe5.Menu.PlainLook"));
		return true;
	}
	FKspMenuRun Run(*this);
	const double Before = FPlatformTime::Seconds();
	if (!Run.Start(TEXT("menu_look")))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("start to the main menu: %.2f s"), FPlatformTime::Seconds() - Before));
	UKspSceneDirector* Director = Run.Director;
	TestTrue(TEXT("the game's skin"), KspStyle::HasSkin());
	UKspMenuScene* Scene = Director->GetMenuScene();
	if (!TestNotNull(TEXT("the menu scene"), Scene) || !TestTrue(TEXT("its widget"), Director->GetMenuSceneWidget().IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("nothing missing in the scene"), Scene->GetMissing().IsEmpty());
	for (const FString& Missing : Scene->GetMissing())
	{
		AddWarning(TEXT("menu scene: ") + Missing);
	}
	TestTrue(TEXT("its entries are still the menu's buttons"), Director->GetMenu()->FindButton(UKspSceneDirector::NewGame) != nullptr);
	TestNull(TEXT("the missions of the expansions are left out"), Scene->FindLabel(TEXT("BaseMissions")));

	TStrongObjectPtr<UKspPartAssets> Parts(NewObject<UKspPartAssets>(GetTransientPackage()));
	for (const TCHAR* Area : { TEXT("MunScene"), TEXT("OrbitScene") })
	{
		const double T0 = FPlatformTime::Seconds();
		Scene->Show(*Parts, Area);
		AddInfo(FString::Printf(TEXT("%s: built in %.2f s"), Area, FPlatformTime::Seconds() - T0));
		if (!TestTrue(FString::Printf(TEXT("%s is shown"), Area), Scene->IsShown()))
		{
			return false;
		}
		TestTrue(TEXT("nothing missing"), Scene->GetMissing().IsEmpty());
		for (int32 Stage = 0; Stage < 2; ++Stage)
		{
			Scene->GoToStage(Stage);
			Run.Tick(400);
			Run.MenuPicture(*FString::Printf(TEXT("menu_%s_stage%d"), Area, Stage));
			const FKspMenuLabel* Start = Scene->FindLabel(TEXT("Start Game"));
			const FKspMenuLabel* Back = Scene->FindLabel(TEXT("Back"));
			if (TestTrue(TEXT("the labels"), Start && Back))
			{
				TestTrue(TEXT("DistanceFadeUI: this stage's entries are seen"), Scene->Alpha(Stage == 0 ? *Start : *Back) > 0.8f);
				TestTrue(TEXT("and the other stage's are not"), Scene->Alpha(Stage == 0 ? *Back : *Start) < 0.01f);
			}
		}
	}
	Scene->GoToStage(0);
	Run.Tick(400);

	if (FApp::CanEverRender() && FSlateApplication::IsInitialized())
	{
		const TSharedRef<SKspMenuScene> Widget = Director->GetMenuSceneWidget().ToSharedRef();
		FKspMenuWindow Window(Widget);
		const auto Centre = [&Widget, &Window](const TCHAR* Name)
		{
			FVector2D Out(-1.0, -1.0);
			Window.Draw();
			Widget->ScreenCentre(Name, Out);
			return Out;
		};
		const FVector2D StartAt = Centre(TEXT("Start Game"));
		const FGeometry& G = Widget->GetTickSpaceGeometry();
		AddInfo(FString::Printf(TEXT("Start Game at %s; widget at %s of %s, view %s, cached %s of %s"), *StartAt.ToString(), *FVector2D(G.GetAbsolutePosition()).ToString(),
			*FVector2D(G.GetLocalSize()).ToString(), *Scene->GetViewSize().ToString(), *FVector2D(Widget->GetCachedGeometry().GetAbsolutePosition()).ToString(),
			*FVector2D(Widget->GetCachedGeometry().GetLocalSize()).ToString()));
		Window.Move(StartAt);
		TestEqual(TEXT("the pointer on Start Game"), Widget->GetHovered(), FName(TEXT("Start Game")));
		Run.MenuPicture(TEXT("menu_hover_start"));
		Window.Draw();
		Window.Move(Centre(TEXT("Community")));
		TestTrue(TEXT("an entry that leads nowhere takes no pointer"), Widget->GetHovered().IsNone());
		Window.Move(Centre(TEXT("Start Game")));
		Window.Click();
		TestEqual(TEXT("a click on Start Game: the second stage"), Scene->GetStage(), 1);
		Run.Tick(400);
		Window.Move(Centre(TEXT("Back")));
		TestEqual(TEXT("the pointer on Back"), Widget->GetHovered(), FName(TEXT("Back")));
		Window.Click();
		TestEqual(TEXT("Back: the first stage"), Scene->GetStage(), 0);
		Run.Tick(400);

		// the keys: down to Settings, Enter
		Window.Move(FVector2D(1200.0, 100.0));
		Window.Click();
		Window.Key(EKeys::Down);
		TestEqual(TEXT("the first arrow takes the first entry"), Widget->GetHovered(), FName(TEXT("Start Game")));
		Window.Key(EKeys::Down);
		TestEqual(TEXT("the second goes down"), Widget->GetHovered(), FName(TEXT("Settings")));
		Window.Key(EKeys::Enter);
		TestTrue(TEXT("Enter opens the settings"), Director->IsSettingsOpen());
	}
	else
	{
		TestTrue(TEXT("settings"), Director->Press(UKspSceneDirector::Settings));
	}
	if (TestNotNull(TEXT("settings"), Director->GetSettings()))
	{
		Run.MenuPicture(TEXT("dialog_settings"), Director->GetSettings()->GetWidget());
		Director->GetSettings()->Cancel();
		Run.Tick(2);
	}
	Run.MenuPicture(TEXT("menu_after_settings"));

	// ---- the dialogs over the scene
	FKspCareerShell* Career = Director->GetCareer();
	TestTrue(TEXT("new game"), Director->Press(UKspSceneDirector::NewGame));
	Run.Tick(3);
	Run.MenuPicture(TEXT("dialog_newgame"), Career->GetWidget());
	TestTrue(TEXT("back"), Career->Press(TEXT("back")) || Career->Press(TEXT("cancel")));
	Run.Tick(3);
	TestTrue(TEXT("load game"), Director->Press(UKspSceneDirector::LoadGame));
	Run.Tick(3);
	Run.MenuPicture(TEXT("dialog_loadgame"), Career->GetWidget());
	TestTrue(TEXT("back"), Career->Press(TEXT("back")));
	Run.Tick(3);
	TestTrue(TEXT("training"), Director->Press(UKspSceneDirector::Training));
	Run.Tick(3);
	if (TestNotNull(TEXT("the training list"), Director->GetTraining()))
	{
		Run.MenuPicture(TEXT("dialog_training"), Director->GetTraining()->GetWidget());
		Director->GetTraining()->Cancelled();
		Run.Tick(3);
	}

	// ---- into the flight: the loading screen with a picture of the game's, the pause menu
	TestTrue(TEXT("the sandbox"), Director->Press(UKspSceneDirector::StartSandbox));
	TestNull(TEXT("the menu scene is gone"), Director->GetMenuScene());
	if (const TSharedPtr<SKspLoadingScreen> Loading = Director->GetLoadingScreen(); TestTrue(TEXT("a loading picture"), Loading.IsValid()))
	{
		TestTrue(TEXT("with a tip"), !Loading->GetTip().IsEmpty() && !Loading->GetTip().StartsWith(TEXT("#")));
		AddInfo(Loading->GetFile() + TEXT(": ") + Loading->GetTip());
		Loading->SetMessage(TEXT("Loading..."));
		Run.Picture(TEXT("loading"), { Director->GetMenu() });
	}
	const double LoadStart = FPlatformTime::Seconds();
	if (!Run.Pump(TEXT("menu -> flight"), [Director] { return Director->GetState() == EKspShellState::Flight; }))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("menu -> flight: %.2f s"), FPlatformTime::Seconds() - LoadStart));
	Run.Tick(3);
	TestFalse(TEXT("the loading picture is gone"), Director->GetLoadingScreen().IsValid());
	Run.Sim->GetInputDevice()->KeyDown(EKeys::Escape);
	Run.Tick();
	Run.Sim->GetInputDevice()->KeyUp(EKeys::Escape);
	if (Run.Pump(TEXT("the pause menu"), [Director] { return Director->GetPauseDialog() == EKspPauseDialog::Menu; }, 100))
	{
		Run.Picture(TEXT("dialog_pause"), { Director->GetMenu() });
		TestTrue(TEXT("to the menu"), Director->Press(UKspSceneDirector::MainMenu) && Director->Press(UKspSceneDirector::ExitToMenu));
	}
	if (Run.Pump(TEXT("back at the menu"), [Director] { return Director->GetState() == EKspShellState::MainMenu; }))
	{
		TestNotNull(TEXT("the scene again"), Director->GetMenuScene());
		Run.Tick(400);
		Run.MenuPicture(TEXT("menu_return"));
	}

	// ---- the VAB, and a career window at the space center
	TestTrue(TEXT("the VAB"), Director->Press(UKspSceneDirector::OpenVab));
	if (Run.Pump(TEXT("the editor"), [Director] { return Director->GetState() == EKspShellState::Editor && Director->GetEditor() != nullptr; }))
	{
		TestTrue(TEXT("no loading picture for a later load"), !Director->GetLoadingScreen().IsValid());
		Run.Tick(30);
		Run.Picture(TEXT("vab"), { Director->GetEditor()->Widget() });
		TestTrue(TEXT("its exit"), Director->GetEditor()->Widget()->Press(TEXT("exit")));
		Run.Tick(3);
		if (Career->Press(TEXT("leave")))
		{
			Run.Tick(3);
		}
	}
	if (Director->GetState() != EKspShellState::MainMenu)
	{
		Career->Press(TEXT("menu"));
	}
	if (Run.Pump(TEXT("menu again"), [Director] { return Director->GetState() == EKspShellState::MainMenu; }))
	{
		TestTrue(TEXT("new game"), Director->Press(UKspSceneDirector::NewGame));
		TestTrue(TEXT("career"), Career->Press(TEXT("mode:2")) || Career->Press(TEXT("mode:1")));
		Career->SetName(TEXT("menulook"));
		TestTrue(TEXT("start"), Career->Press(TEXT("create")));
		if (Run.Pump(TEXT("space center"), [Director, Career] { return Director->GetState() == EKspShellState::SpaceCenter && Career->GetBarPanel(); }))
		{
			TestTrue(TEXT("the Astronaut Complex"), Career->Press(FString::Printf(TEXT("open:%d"), int32(KspCareerPanels::EBuilding::AstronautComplex))));
			Run.Tick(3);
			Run.Picture(TEXT("career_window"), { Career->GetWidget() });
		}
	}
	Director->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMenuPlainLookTest, "KspUe5.Menu.PlainLook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspMenuPlainLookTest::RunTest(const FString&)
{
	// without the extraction: an empty directory in place of ue5/GameAssets, as a checkout without the game has it
	const FString Empty = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ksp") / TEXT("no_art"));
	IFileManager::Get().MakeDirectory(*Empty, true);
	const FString Command = FCommandLine::Get();
	FCommandLine::Set(*(FString::Printf(TEXT("-KspHudAssets=\"%s\" "), *Empty) + Command));
	ON_SCOPE_EXIT { FCommandLine::Set(*Command); };

	FKspMenuRun Run(*this);
	const double Before = FPlatformTime::Seconds();
	if (!Run.Start(TEXT("menu_plain")))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("start to the main menu without the game's files: %.2f s"), FPlatformTime::Seconds() - Before));
	UKspSceneDirector* Director = Run.Director;
	TestNull(TEXT("no menu scene"), Director->GetMenuScene());
	TestFalse(TEXT("the flat look"), KspStyle::HasSkin());
	if (TestTrue(TEXT("the plain menu"), Director->GetMenu().IsValid()))
	{
		TestTrue(TEXT("on its own backdrop, with all entries"), Director->GetMenu()->GetContent().bOpaque
			&& Director->GetMenu()->FindButton(UKspSceneDirector::NewGame) && !Director->GetMenu()->FindButton(UKspSceneDirector::StartGame));
		Run.Picture(TEXT("plain_menu"), { Director->GetMenu() });
	}
	TestTrue(TEXT("the sandbox"), Director->Press(UKspSceneDirector::StartSandbox));
	TestFalse(TEXT("no loading picture"), Director->GetLoadingScreen().IsValid());
	Run.Picture(TEXT("plain_loading"), { Director->GetMenu() });
	const double LoadStart = FPlatformTime::Seconds();
	Run.Pump(TEXT("menu -> flight"), [Director] { return Director->GetState() == EKspShellState::Flight; });
	AddInfo(FString::Printf(TEXT("menu -> flight without the game's files: %.2f s"), FPlatformTime::Seconds() - LoadStart));
	Director->Shutdown();
	return true;
}

#endif
