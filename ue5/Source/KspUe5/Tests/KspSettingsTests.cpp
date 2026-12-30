// WP-UE-50: the settings screens. The main menu's screen is walked page by page, a key is rebound in the binding dialog with a key press
// of the input device, settings are changed, applied, reverted and reset; the game is started again and keeps them, and in the flight the
// new key works and the old one does not; the pause menu's small screen over that flight. Pictures of every main tab, the dialog, the
// layout question and the pause menu's screen go to Saved/Settings.

#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "KspEngineSettings.h"
#include "KspInputDevice.h"
#include "KspMenu.h"
#include "KspSceneDirector.h"
#include "KspSettings.h"
#include "KspSettingsMenu.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/SOverlay.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const FIntPoint SettingsViewSize(1280, 720);

	struct FSettingsFlow
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Sim = nullptr;
		UKspSceneDirector* Director = nullptr;

		explicit FSettingsFlow(FAutomationTestBase& InT)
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

		bool PumpState(EKspShellState State)
		{
			for (int32 I = 0; I < 900 && Director->GetState() != State; ++I)
			{
				Tick();
			}
			return T.TestTrue(TEXT("the shell reaches the state"), Director->GetState() == State);
		}

		void Down(const FKey& Key, int32 Frames = 2)
		{
			Sim->GetInputDevice()->KeyDown(Key);
			Tick(Frames);
		}

		void Up(const FKey& Key, int32 Frames = 2)
		{
			Sim->GetInputDevice()->KeyUp(Key);
			Tick(Frames);
		}

		void Tap(const FKey& Key)
		{
			Down(Key);
			Up(Key);
		}

		SKspSettings& Screen()
		{
			return *Director->GetSettings()->GetWidget();
		}

		bool Press(const FString& Name)
		{
			const bool bOk = Director->GetSettings() && Screen().Press(Name);
			T.TestTrue(FString::Printf(TEXT("the control %s is there and enabled"), *Name), bOk);
			Tick();
			return bOk;
		}

		/** The row of a setting on the shown page. */
		const FKspSettingsRow* Row(const TCHAR* Setting)
		{
			return Screen().GetView().Rows.FindByPredicate([Setting](const FKspSettingsRow& R) { return R.Setting == Setting; });
		}

		/** Clicks tabs and sub tabs until the setting's row is on the page. */
		bool GoTo(const TCHAR* Setting)
		{
			const TArray<FKspSettingsPage> Pages = Screen().GetView().Pages;
			for (int32 I = 0; I < Pages.Num(); ++I)
			{
				Screen().Press(FString::Printf(TEXT("tab_%d"), Pages[I].Tab));
				Screen().Press(FString::Printf(TEXT("page_%d"), I));
				if (Row(Setting))
				{
					Tick();
					return true;
				}
			}
			T.AddError(FString::Printf(TEXT("no page has a row for %s"), Setting));
			return false;
		}
	};

	/** A click at a fraction of a slider's width, as Slate delivers it. */
	bool ClickSlider(FSettingsFlow& F, const FString& Name, float Fraction)
	{
		const TSharedPtr<SWidget> Target = F.Screen().Control(FName(*Name));
		if (!Target)
		{
			F.T.AddError(FString::Printf(TEXT("no slider %s"), *Name));
			return false;
		}
		const TSharedRef<SWidget> Root = F.Screen().AsShared();
		Root->SlatePrepass(1.0f);
		TFunction<bool(const TSharedRef<SWidget>&, const FGeometry&, FGeometry&)> Find =
			[&Find, &Target](const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, FGeometry& Out)
		{
			if (&Widget.Get() == Target.Get())
			{
				Out = Geometry;
				return true;
			}
			FArrangedChildren Children(EVisibility::Visible);
			Widget->ArrangeChildren(Geometry, Children);
			for (int32 I = 0; I < Children.Num(); ++I)
			{
				if (Find(Children[I].Widget, Children[I].Geometry, Out))
				{
					return true;
				}
			}
			return false;
		};
		FGeometry Geometry;
		if (!Find(Root, FGeometry::MakeRoot(FVector2f(SettingsViewSize), FSlateLayoutTransform()), Geometry))
		{
			F.T.AddError(FString::Printf(TEXT("the slider %s is not laid out"), *Name));
			return false;
		}
		const FSlateRect Rect = Geometry.GetLayoutBoundingRect();
		const FVector2f At(FMath::Lerp(Rect.Left, Rect.Right, Fraction), (Rect.Top + Rect.Bottom) * 0.5f);
		const TSet<FKey> Held = { EKeys::LeftMouseButton };
		const FPointerEvent Click(0, At, At, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Target->OnMouseButtonDown(Geometry, Click);
		Target->OnMouseButtonUp(Geometry, Click);
		F.Tick();
		return true;
	}

	void Picture(FSettingsFlow& F, const FString& Name)
	{
		if (!FApp::CanEverRender())
		{
			return;
		}
		const TSharedRef<SOverlay> Screen = SNew(SOverlay);
		Screen->AddSlot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.05f, 0.08f, 0.12f, 1.0f))];
		Screen->AddSlot()[F.Screen().AsShared()];
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(SettingsViewSize.X, SettingsViewSize.Y, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)
		{
			Renderer.DrawWidget(Target.Get(), Screen, FVector2D(SettingsViewSize), 0.02f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		const FString File = FPaths::ProjectSavedDir() / TEXT("Settings") / Name + TEXT(".png");
		F.T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), SettingsViewSize.X, SettingsViewSize.Y)));
	}

	float Cvar(const TCHAR* Name)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		return Variable ? Variable->GetFloat() : -999.0f;
	}

	float Throttle(FSettingsFlow& F)
	{
		FKspHudData Hud;
		F.Sim->MutableSim()->ReadHud(Hud);
		return Hud.Flight.Throttle;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSettingsScreenTest, "KspUe5.Menu.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspSettingsScreenTest::RunTest(const FString&)
{
	const FString Repo = KspTestPaths::RepoRoot();
	FKspShellSession Session;
	Session.Config = KspTestPaths::MirrorGameConfig(TEXT("settings"));
	Session.Craft = FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	Session.SaveName = TEXT("settings");
	const FString Assets = FPaths::Combine(Repo, TEXT("ue5"), TEXT("GameAssets"));
	if (FPaths::DirectoryExists(Assets))
	{
		Session.Config.ExtractionRoot = Assets;
	}
	const FString Own = FPaths::GetPath(Session.Config.SavesDir);
	IFileManager::Get().DeleteDirectory(*Own, false, true);
	IFileManager::Get().MakeDirectory(*Session.Config.SavesDir, true);
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Session.Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	const float OldVsync = Cvar(TEXT("r.VSync")), OldFps = Cvar(TEXT("t.MaxFPS"));
	const FString File = FPaths::Combine(Own, TEXT("settings.cfg"));

	{
		FSettingsFlow F(*this);
		F.Sim->FixedFrameDt = 0.02;
		FString Error;
		if (!F.Director->Start(Session, Error))
		{
			AddError(FString::Printf(TEXT("scene director start failed: %s"), *Error));
			return false;
		}
		TestEqual(TEXT("the shell's settings file is beside the saves"), F.Sim->GetSettingsFile(), File);
		TestTrue(TEXT("the main menu has Settings"), F.Director->Press(UKspSceneDirector::Settings));
		F.Tick();
		if (!TestNotNull(TEXT("the settings screen"), F.Director->GetSettings()))
		{
			return false;
		}
		TestFalse(TEXT("the main menu is gone behind it"), F.Director->GetMenu().IsValid());

		// every tab and sub tab: rows, with titles from the dictionary
		const TArray<FKspSettingsPage> Pages = F.Screen().GetView().Pages;
		TestTrue(TEXT("several pages"), Pages.Num() >= 8);
		int32 Rows = 0, Tab = INDEX_NONE;
		for (int32 I = 0; I < Pages.Num(); ++I)
		{
			F.Screen().Press(FString::Printf(TEXT("tab_%d"), Pages[I].Tab));
			F.Screen().Press(FString::Printf(TEXT("page_%d"), I));
			if (Pages[I].SubTab < 0 || Pages[I].Tab != Tab)
			{
				Tab = Pages[I].Tab;
				Picture(F, FString::Printf(TEXT("tab%d_%d"), Pages[I].Tab, I));
			}
			else if (Pages[I].Window == TEXT("SettingsInput"))
			{
				Picture(F, FString::Printf(TEXT("tab%d_%d"), Pages[I].Tab, I));
			}
			const FKspSettingsView& View = F.Screen().GetView();
			if (Pages[I].SubTab < 0 || View.Page == I)
			{
				TestEqual(FString::Printf(TEXT("page %d is shown"), I), View.Page, I);
			}
			TestEqual(FString::Printf(TEXT("page %d: core's rows"), I), View.Rows.Num(), Pages[I].Rows);
			for (const FKspSettingsRow& Row : View.Rows)
			{
				TestFalse(TEXT("a title is localised"), Row.Title.StartsWith(TEXT("#autoLOC")));
			}
			Rows += View.Rows.Num();
			AddInfo(FString::Printf(TEXT("page %d: %s / %s, %s, %d rows"), I, *Pages[I].TabTitle, *Pages[I].SubTabTitle, *Pages[I].Window, View.Rows.Num()));
		}
		TestTrue(TEXT("hundreds of rows"), Rows > 200);

		// revert puts a moved slider back (it puts every row back, so it comes before the keys)
		if (F.GoTo(TEXT("MASTER_VOLUME")))
		{
			const double Volume = F.Row(TEXT("MASTER_VOLUME"))->Value;
			ClickSlider(F, TEXT("slider_MASTER_VOLUME"), 0.25f);
			TestTrue(TEXT("the volume slider moved"), FMath::Abs(F.Row(TEXT("MASTER_VOLUME"))->Value - Volume) > 0.2);
			F.Press(TEXT("revert"));
			TestEqual(TEXT("revert puts the volume back"), F.Row(TEXT("MASTER_VOLUME"))->Value, Volume, 1e-6);
		}
		// the binding dialog: full throttle from Z to J, pressed on the input device; staging gets K
		if (!F.GoTo(TEXT("THROTTLE_FULL")))
		{
			return false;
		}
		TestEqual(TEXT("full throttle is on Z"), F.Row(TEXT("THROTTLE_FULL"))->ValueText, FString(TEXT("Z")));
		F.Press(TEXT("key_THROTTLE_FULL_0"));
		TestTrue(TEXT("the dialog listens"), F.Director->GetSettings()->IsBinding());
		// a mouse button is never an assignment (SettingsInputBinding.UnbindableKeys)
		F.Tap(EKeys::LeftMouseButton);
		const FString Before = F.Screen().GetView().Binding.Current;
		F.Down(EKeys::J);
		F.Up(EKeys::J);
		TestNotEqual(TEXT("the dialog shows the new key"), F.Screen().GetView().Binding.Current, Before);
		TestTrue(TEXT("and it is J"), F.Screen().GetView().Binding.Current.Contains(TEXT("J")));
		Picture(F, TEXT("binding_dialog"));
		F.Press(TEXT("bind_accept"));
		TestFalse(TEXT("the dialog closed"), F.Director->GetSettings()->IsBinding());
		TestEqual(TEXT("full throttle reads J"), F.Row(TEXT("THROTTLE_FULL"))->ValueText, FString(TEXT("J")));
		// cancel keeps, clear empties
		F.Press(TEXT("key_THROTTLE_CUTOFF_0"));
		F.Tap(EKeys::N);
		F.Press(TEXT("bind_cancel"));
		TestEqual(TEXT("cancel keeps X"), F.Row(TEXT("THROTTLE_CUTOFF"))->ValueText, FString(TEXT("X")));
		F.Press(TEXT("key_THROTTLE_CUTOFF_1"));
		F.Press(TEXT("bind_clear"));
		F.Press(TEXT("bind_accept"));
		if (F.GoTo(TEXT("LAUNCH_STAGES")))
		{
			F.Press(TEXT("key_LAUNCH_STAGES_0"));
			F.Tap(EKeys::K);
			F.Press(TEXT("bind_accept"));
			TestEqual(TEXT("staging reads K"), F.Row(TEXT("LAUNCH_STAGES"))->ValueText, FString(TEXT("K")));
		}

		// an axis row: invert, and a click on the sensitivity slider
		const TArray<FKspSettingsPage> All = F.Screen().GetView().Pages;
		bool bAxis = false;
		for (int32 I = 0; I < All.Num() && !bAxis; ++I)
		{
			F.Screen().Press(FString::Printf(TEXT("tab_%d"), All[I].Tab));
			F.Screen().Press(FString::Printf(TEXT("page_%d"), I));
			const FKspSettingsRow* Axis = F.Screen().GetView().Rows.FindByPredicate([](const FKspSettingsRow& R) { return R.Kind == KspRow::AxisBinding && R.bEnabled; });
			if (!Axis)
			{
				continue;
			}
			bAxis = true;
			const FString Id = Axis->Setting.IsEmpty() ? FString::FromInt(Axis->Index) : Axis->Setting;
			const int32 Index = Axis->Index;
			const auto Find = [&F, Index] { return F.Screen().GetView().Rows.FindByPredicate([Index](const FKspSettingsRow& R) { return R.Index == Index; }); };
			const bool bInverted = Find()->bInverted[0];
			const float Sensitivity = Find()->Sensitivity[0];
			F.Press(TEXT("invert_") + Id + TEXT("_0"));
			TestEqual(TEXT("the axis inverts"), Find()->bInverted[0], !bInverted);
			ClickSlider(F, TEXT("sens_") + Id + TEXT("_0"), Sensitivity > 0.5f ? 0.2f : 0.9f);
			TestNotEqual(TEXT("the sensitivity slider moved"), Find()->Sensitivity[0], Sensitivity);
			F.Press(TEXT("axis_") + Id + TEXT("_0"));
			TestTrue(TEXT("the axis dialog opens"), F.Director->GetSettings()->IsBinding());
			Picture(F, TEXT("binding_dialog_axis"));
			F.Press(TEXT("bind_cancel"));
		}
		TestTrue(TEXT("an axis row"), bAxis);

		// a slider again, a choice and a toggle
		if (F.GoTo(TEXT("MASTER_VOLUME")))
		{
			ClickSlider(F, TEXT("slider_MASTER_VOLUME"), 0.25f);
		}
		if (F.GoTo(TEXT("SYNC_VBL")))
		{
			const FString Vsync = F.Row(TEXT("SYNC_VBL"))->ValueText;
			F.Press(TEXT("prev_SYNC_VBL"));
			TestNotEqual(TEXT("vertical sync changes"), F.Row(TEXT("SYNC_VBL"))->ValueText, Vsync);
			F.Press(TEXT("prev_FRAMERATE_LIMIT"));
			F.Press(TEXT("prev_ANTI_ALIASING"));
		}
		if (F.GoTo(TEXT("KERBIN_TIME")))
		{
			const double Was = F.Row(TEXT("KERBIN_TIME"))->Value;
			F.Press(TEXT("toggle_KERBIN_TIME"));
			TestNotEqual(TEXT("the toggle flips"), F.Row(TEXT("KERBIN_TIME"))->Value, Was);
		}
		TestFalse(TEXT("nothing is written before apply"), FPaths::FileExists(File));
		IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))->Set(1.0f, ECVF_SetByGameSetting);
		F.Press(TEXT("apply"));
		TestTrue(TEXT("apply writes the shell's file"), FPaths::FileExists(File));
		FString Written;
		FFileHelper::LoadFileToString(Written, *File);
		Written.ReplaceInline(TEXT("\r"), TEXT(""));
		TestTrue(TEXT("with the new key"), Written.Contains(TEXT("THROTTLE_FULL\n{\n\tprimary = J\n")));
		TestTrue(TEXT("the engine got vertical sync"), F.Sim->EngineSettings.Applied.Contains(TEXT("SYNC_VBL")));
		TestEqual(TEXT("r.VSync follows SYNC_VBL = 0"), Cvar(TEXT("r.VSync")), 0.0f);
		TestTrue(TEXT("the engine got the frame limit"), F.Sim->EngineSettings.Applied.Contains(TEXT("FRAMERATE_LIMIT")));
		// each of the game's four choices has its method; the run's own (none) comes back for the tests that follow
		const FString Chosen = FKspGame::GetSetting(TEXT("ANTI_ALIASING"));
		const TPair<const TCHAR*, float> Choices[] = { { TEXT("0"), 0.0f }, { TEXT("2"), 1.0f }, { TEXT("4"), 2.0f }, { TEXT("8"), 4.0f } };
		for (const TPair<const TCHAR*, float>& Choice : Choices)
		{
			TestTrue(TEXT("the setting is taken"), FKspGame::SetSetting(TEXT("ANTI_ALIASING"), Choice.Key));
			F.Sim->EngineSettings.Apply(TEXT("ANTI_ALIASING"));
			TestEqual(FString::Printf(TEXT("the method for %s samples"), Choice.Key), Cvar(TEXT("r.AntiAliasingMethod")), Choice.Value);
		}
		FKspGame::SetSetting(TEXT("ANTI_ALIASING"), Chosen);
		IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))->Set(0, ECVF_SetByCode);
		TestEqual(TEXT("t.MaxFPS follows"), Cvar(TEXT("t.MaxFPS")), FMath::Max(FCString::Atof(*FKspGame::GetSetting(TEXT("FRAMERATE_LIMIT"))), 0.0f));
		TestTrue(TEXT("the volume was applied"), FCString::Atof(*FKspGame::GetSetting(TEXT("MASTER_VOLUME"))) < 0.5f);
		TestTrue(TEXT("still open after apply"), F.Director->GetSettings() != nullptr);

		// reset asks first
		F.Press(TEXT("reset"));
		Picture(F, TEXT("reset_question"));
		F.Press(TEXT("reset_no"));
		TestNotNull(TEXT("no keeps the screen"), F.Director->GetSettings());

		// the keyboard layout page's question
		
		{
			const TArray<FKspSettingsPage> Again = F.Screen().GetView().Pages;
			for (int32 I = 0; I < Again.Num(); ++I)
			{
				F.Screen().Press(FString::Printf(TEXT("tab_%d"), Again[I].Tab));
				F.Screen().Press(FString::Printf(TEXT("page_%d"), I));
				const FKspSettingsRow* Apply = F.Screen().GetView().Rows.FindByPredicate([](const FKspSettingsRow& R) { return R.Kind == KspRow::LayoutApply && R.bEnabled; });
				if (Apply)
				{
					F.Press(TEXT("press_") + (Apply->Setting.IsEmpty() ? FString::FromInt(Apply->Index) : Apply->Setting));
					TestTrue(TEXT("the layout asks before it rebinds"), F.Screen().GetView().Popup != 0);
					Picture(F, TEXT("layout_question"));
					F.Press(TEXT("popup_no"));
					TestEqual(TEXT("no closes the question"), F.Screen().GetView().Popup, 0);
					break;
				}
			}
		}

		F.Press(TEXT("accept"));
		F.Tick(2);
		TestNull(TEXT("accept closes the screen"), F.Director->GetSettings());
		TestTrue(TEXT("and the main menu is back"), F.Director->GetState() == EKspShellState::MainMenu && F.Director->GetMenu().IsValid());
		F.Director->Shutdown();
	}

	// ---- the game started again: the file is read, the new keys fly the ship, the pause menu's screen --------------------------
	{
		FSettingsFlow F(*this);
		F.Sim->FixedFrameDt = 0.02;
		FString Error;
		if (!F.Director->Start(Session, Error))
		{
			AddError(FString::Printf(TEXT("second start failed: %s"), *Error));
			return false;
		}
		TestEqual(TEXT("the key survives a restart"), [] { TArray<int32, TInlineAllocator<2>> Codes; FKspSettings::KeyCodes(TEXT("THROTTLE_FULL"), Codes); return Codes.Num() ? Codes[0] : 0; }(), 106);
		TestTrue(TEXT("sandbox"), F.Director->Press(UKspSceneDirector::StartSandbox));
		if (!F.PumpState(EKspShellState::Flight))
		{
			return false;
		}
		F.Tick(20);
		const float Start = Throttle(F);
		F.Tap(EKeys::Z);
		TestEqual(TEXT("Z no longer gives full throttle"), Throttle(F), Start, 1e-6f);
		F.Tap(EKeys::J);
		TestEqual(TEXT("J does"), Throttle(F), 1.0f, 1e-6f);

		F.Tap(EKeys::Escape);
		for (int32 I = 0; I < 100 && F.Director->GetPauseDialog() != EKspPauseDialog::Menu; ++I)
		{
			F.Tick();
		}
		TestTrue(TEXT("the pause menu has Settings"), F.Director->Press(UKspSceneDirector::Settings));
		F.Tick(2);
		if (!TestNotNull(TEXT("the small screen"), F.Director->GetSettings()))
		{
			return false;
		}
		TestTrue(TEXT("it is MiniSettings"), F.Director->GetSettings()->IsMini() && F.Director->GetPauseDialog() == EKspPauseDialog::Settings);
		TestTrue(TEXT("volume, video and gameplay rows"), F.Screen().GetView().Rows.Num() > 30 && F.Screen().GetView().Sections.Num() >= 3);
		Picture(F, TEXT("pause_settings"));
		// the pause key closes it, back to the pause menu, and the game stays paused
		F.Tap(EKeys::Escape);
		F.Tick(2);
		TestNull(TEXT("Escape closes it"), F.Director->GetSettings());
		TestTrue(TEXT("back at the pause menu"), F.Director->GetPauseDialog() == EKspPauseDialog::Menu && F.Director->GetMenu().IsValid());

		F.Director->Press(UKspSceneDirector::Settings);
		F.Tick(2);
		if (!TestNotNull(TEXT("it opens again"), F.Director->GetSettings()))
		{
			return false;
		}
		ClickSlider(F, TEXT("slider_MUSIC_VOLUME"), 0.9f);
		const double Music = F.Row(TEXT("MUSIC_VOLUME")) ? F.Row(TEXT("MUSIC_VOLUME"))->Value : -1.0;
		F.Press(TEXT("accept"));
		F.Tick(3);
		TestNull(TEXT("accept closes"), F.Director->GetSettings());
		TestTrue(TEXT("back at the pause menu after accept"), F.Director->GetPauseDialog() == EKspPauseDialog::Menu);
		TestEqual(TEXT("the music volume was applied"), double(FCString::Atof(*FKspGame::GetSetting(TEXT("MUSIC_VOLUME")))), Music, 1e-5);
		F.Director->Press(UKspSceneDirector::Resume);
		F.Tick(3);

		// reset on the main screen's file: the defaults come back for the next game
		F.Director->Shutdown();
		if (!F.Director->Start(Session, Error) || !F.Director->Press(UKspSceneDirector::Settings))
		{
			AddError(TEXT("third start failed"));
			return false;
		}
		F.Tick();
		F.Press(TEXT("reset"));
		F.Press(TEXT("reset_yes"));
		F.Tick(2);
		TestNull(TEXT("reset closes the screen"), F.Director->GetSettings());
		TArray<int32, TInlineAllocator<2>> Codes;
		FKspSettings::KeyCodes(TEXT("THROTTLE_FULL"), Codes);
		TestEqual(TEXT("full throttle is Z again"), Codes.Num() ? Codes[0] : 0, 122);
		F.Director->Shutdown();
	}

	IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))->Set(OldVsync, ECVF_SetByGameSetting);
	IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))->Set(OldFps, ECVF_SetByGameSetting);
	return true;
}

#endif
