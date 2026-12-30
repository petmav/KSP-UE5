// The flight information panels (WP-UE-43): the running flight's widget against core's view models, its buttons pressed, the game's keys and the
// mouse through the shell's input device. With -Render also pictures, Saved/Panels/*.png (local only: game textures).
//   Scripts\test.ps1 -Filter KspUe5.Panels [-Render]

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspPanelsHost.h"
#include "KspPartWindowHost.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspCamera.h"
#include "KspCommNet.h"
#include "KspTestShot.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "KspDebug.h"
#include "KspMapView.h"
#include "KspView.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Engine/TextureRenderTarget2D.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspPanelsTest
{
	const FIntPoint ViewSize(1600, 900);

	void Texts(SWidget& Widget, TMap<FName, FString>& Out)
	{
		if (Widget.GetType() == FName("STextBlock") && !Widget.GetTag().IsNone())
		{
			Out.Add(Widget.GetTag(), static_cast<STextBlock&>(Widget).GetText().ToString());
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			Texts(Children->GetChildAt(I).Get(), Out);
		}
	}

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FString Save, QuickSave;
		FVector2D Mouse = FVector2D(0.0, 0.0);
		double Clock = 0.0;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight() { Shell->StopSim(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		SKspFlightPanels& Panels() const { return *Shell->GetPanelsHost()->GetWidget(); }
		const FKspFlightPanelsData& Data() const { return Panels().GetData(); }

		/** The stock craft flown, of harness/inputs/Ships/VAB. */
		const TCHAR* CraftName = TEXT("Kerbal X");
		/** The parts of the game copy (-KspGameRoot) where there is one, else the mirror's meshless ones. */
		bool bRealGame = false;
		bool bRealParts = false;

		bool Start(const TCHAR* InSave)
		{
			Save = InSave;
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(InSave);
			const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (FPaths::DirectoryExists(Extraction))
			{
				Config.ExtractionRoot = Extraction;
			}
			const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
			bRealParts = bRealGame && FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad")));
			if (bRealParts)
			{
				Config.GameRoot = Real.GameRoot;
				Config.ReducedModelDir.Reset();
			}
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			QuickSave = FPaths::Combine(Config.SavesDir, Save, TEXT("quicksave.sfs"));
			// the settings an earlier run left (F10 saves its mode): each run starts from the game's own
			IFileManager::Get().Delete(*FPaths::Combine(Config.SavesDir, TEXT(".."), TEXT("settings.cfg")), false, true, true);
			IFileManager::Get().Delete(*QuickSave, false, true, true);
			const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), FString(CraftName) + TEXT(".craft"));
			FString Error;
			if (!Shell->StartSandboxFlight(Config, Save, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(Error);
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				const bool bHover = Shell->GetPanelsHost()->IsPointerOver();
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, Mouse, true, bHover, float(Clock));
				return true;
			};
			Step(150);
			return T.TestTrue(TEXT("the panels are there"), Shell->GetSim() && Shell->GetPanelsHost()->GetWidget().IsValid());
		}

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
		}

		void Tap(const FKey& Key)
		{
			Shell->GetInputDevice()->KeyDown(Key);
			Step(2);
			Shell->GetInputDevice()->KeyUp(Key);
			Step(2);
		}

		/** A button of the panels, and the frames in which its command runs. */
		bool Press(const FString& Name)
		{
			const bool bPressed = T.TestTrue(FString::Printf(TEXT("the button %s"), *Name), Panels().Press(FName(*Name)));
			Step(3);
			return bPressed;
		}

		FString Text(const FString& Tag) const
		{
			TMap<FName, FString> All;
			Texts(Panels(), All);
			return All.FindRef(FName(*Tag));
		}

		/** The HUD and the panels over dark grey, as the viewport stacks them. */
		void Picture(const TCHAR* Name, const FSlateBrush* Behind = nullptr)
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			const TSharedRef<SOverlay> Screen = SNew(SOverlay);
			Screen->AddSlot()[SNew(SImage).Image(Behind ? Behind : FCoreStyle::Get().GetBrush("WhiteBrush"))
				.ColorAndOpacity(Behind ? FLinearColor::White : FLinearColor(0.03f, 0.04f, 0.05f, 1.0f))];
			const TSharedPtr<SKspMapView> Map = Shell->GetMapView();
			if (Map && Shell->GetSim()->Camera().bMapValid)
			{
				Screen->AddSlot()[Map.ToSharedRef()];
			}
			if (Shell->GetHud())
			{
				Screen->AddSlot()[Shell->GetHud().ToSharedRef()];
				Screen->AddSlot()[Shell->GetHud()->GetMessageLayer()];
			}
			Screen->AddSlot()[Shell->GetPanelsHost()->GetWidget().ToSharedRef()];
			FWidgetRenderer Renderer(true);
			TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(ViewSize.X, ViewSize.Y, PF_B8G8R8A8, true);
			Target->UpdateResourceImmediate(true);
			for (int32 I = 0; I < 3; ++I)   // fonts and textures arrive with the first draws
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
			const FString File = FPaths::ProjectSavedDir() / TEXT("Panels") / FString(Name) + TEXT(".png");
			T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
		}

		/** The first part (the pod) at 1800 K, through a quicksave. */
		bool HeatPod()
		{
			Tap(EKeys::F5);
			Step(5);
			FString Text;
			if (!T.TestTrue(TEXT("the quicksave"), FFileHelper::LoadFileToString(Text, *QuickSave)))
			{
				return false;
			}
			for (const TCHAR* Key : { TEXT("\ttemp = "), TEXT("\ttempExt = ") })
			{
				const int32 At = Text.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, Text.Find(TEXT("PART")));
				if (!T.TestTrue(TEXT("the pod's temperature in the save"), At != INDEX_NONE))
				{
					return false;
				}
				const int32 From = At + FCString::Strlen(Key);
				int32 End = Text.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
				End -= Text[End - 1] == TEXT('\r') ? 1 : 0;
				Text = Text.Left(From) + TEXT("1800") + Text.Mid(End);
			}
			if (!T.TestTrue(TEXT("resume"), FFileHelper::SaveStringToFile(Text, *QuickSave) && FKspSceneFlow::ResumeQuickSave(*Shell->MutableSim(), Save)))
			{
				return false;
			}
			Step(20);
			return true;
		}

		/** The 3D view from the player's camera with the screen's widgets over it. */
		void ScenePicture(const TCHAR* Name)
		{
			if (!FApp::CanEverRender() || !Shell->GetCamera())
			{
				return;
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			const AKspCamera* Player = Shell->GetCamera();
			Shot->Take(World.World, Player->GetActorLocation(), Player->GetActorRotation(),
				Sim().Camera().bMapValid ? double(AKspCamera::MapVerticalFov) : double(Sim().Camera().VerticalFov));
			const TArray<FColor> Seen = Shot->TakeFinal();
			UTexture2D* Behind = UTexture2D::CreateTransient(FKspShot::Width, FKspShot::Height, PF_B8G8R8A8);
			FMemory::Memcpy(Behind->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Seen.GetData(), Seen.Num() * sizeof(FColor));
			Behind->GetPlatformData()->Mips[0].BulkData.Unlock();
			Behind->UpdateResource();
			const TStrongObjectPtr<UTexture2D> Keep(Behind);
			FSlateBrush Brush;
			Brush.SetResourceObject(Behind);
			Brush.ImageSize = FVector2D(ViewSize);
			Picture(Name, &Brush);
		}
		TUniquePtr<FKspShot> Shot;

		/** A part that a click at this pixel hits, searched from the middle of the screen outwards. */
		bool FindPart(FVector2D& OutPixel, uint32& OutPart) const
		{
			for (int32 Y = 0; Y < 400; Y += 8)
			{
				for (int32 Sign : { -1, 1 })
				{
					const FVector2D Pixel(0.5 * ViewSize.X, 0.5 * ViewSize.Y + Sign * Y);
					if (const uint32 Part = FKspPartWindowHost::PickPart(Sim(), Pixel, FVector2D(ViewSize)))
					{
						OutPixel = Pixel;
						OutPart = Part;
						return true;
					}
				}
			}
			return false;
		}
	};
}
using namespace KspPanelsTest;

#define KSP_PANELS_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, \
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** The clock, the warp arrows and the crew portraits of a ship on the pad. */
KSP_PANELS_TEST(FKspPanelsTimeCrewTest, "KspUe5.Panels.TimeAndCrew")
bool FKspPanelsTimeCrewTest::RunTest(const FString&)
{
	FFlight F(*this);
	if (!F.Start(TEXT("panels_time")))
	{
		return false;
	}
	TestTrue(TEXT("a time readout"), F.Data().Time.bValid);
	TestEqual(TEXT("the clock shows core's text"), F.Text(TEXT("clock_text")).IsEmpty(), false);
	TestEqual(TEXT("mission time at first"), F.Data().Time.ClockMode, 0);
	const FString Mission = F.Data().Time.ClockText;
	const FString MissionLabel = F.Text(TEXT("clock_mode_label"));
	TestTrue(TEXT("the button names the clock"), !MissionLabel.IsEmpty());
	F.Press(TEXT("clock_mode"));
	TestEqual(TEXT("universal time after the button"), F.Data().Time.ClockMode, 1);
	TestTrue(TEXT("and the label follows"), F.Text(TEXT("clock_mode_label")) != MissionLabel);
	TestTrue(TEXT("another text"), F.Data().Time.ClockText != Mission);
	F.Press(TEXT("clock_mode"));
	TestEqual(TEXT("and back"), F.Data().Time.ClockMode, 0);
	F.Picture(TEXT("01_flight"));

	// the arrows: on the pad the lower rails rates are allowed
	F.Press(TEXT("warp_2"));
	F.Step(100);
	TestEqual(TEXT("the third arrow's rate"), F.Data().Time.RateIndex, 2);
	TestTrue(TEXT("its picture"), F.Panels().WarpPicture().EndsWith(TEXT("_2")));
	F.Picture(TEXT("02_warp"));
	F.Press(TEXT("warp_0"));
	F.Step(100);
	TestEqual(TEXT("real time again"), F.Data().Time.RateIndex, 0);
	// the game's own key moves the arrows too
	F.Tap(EKeys::Period);
	F.Step(50);
	TestEqual(TEXT("one step up by the key"), F.Data().Time.RateIndex, 1);
	F.Tap(EKeys::Comma);
	F.Step(50);

	const FKspPortraitView& Crew = F.Data().Portraits;
	if (!TestTrue(TEXT("portraits"), !Crew.Portraits.IsEmpty()))
	{
		return false;
	}
	const FKspPortrait First = Crew.Portraits[0];
	const FString Id = FString::Printf(TEXT("%u_%d"), First.PartId, F.Data().CrewIndex[0]);
	TestTrue(TEXT("the kerbal was found in the part's crew"), F.Data().CrewIndex[0] >= 0);
	TestEqual(TEXT("the name under the portrait"), F.Text(TEXT("eva_name_") + Id), First.Name);
	TestTrue(TEXT("its EVA button"), F.Panels().Control(FName(*(TEXT("eva_") + Id))).IsValid());
	if (Crew.bAdd || Crew.bAddIdle)
	{
		const int32 Capacity = Crew.Capacity;
		F.Press(Crew.bRemoveEnabled ? TEXT("portraits_remove") : TEXT("portraits_add"));
		TestTrue(TEXT("a slot more or less"), F.Data().Portraits.Capacity != Capacity);
	}
	const FVector Outside = F.Sim().Camera().Position;
	F.Press(TEXT("iva_") + Id);
	F.Step(20);
	TestTrue(TEXT("IVA: the camera went inside"), !F.Sim().Camera().Position.Equals(Outside, 50.0));
	return true;
}

/** A hot part has a temperature bar; F10 goes through the modes. */
KSP_PANELS_TEST(FKspPanelsTemperatureTest, "KspUe5.Panels.Temperature")
bool FKspPanelsTemperatureTest::RunTest(const FString&)
{
	FFlight F(*this);
	if (!F.Start(TEXT("panels_temp")))
	{
		return false;
	}
	TestTrue(TEXT("no bar on a cold ship"), F.Data().Gauges.IsEmpty());
	F.Tap(EKeys::F5);
	F.Step(5);
	FString Text;
	if (!TestTrue(TEXT("the quicksave"), FFileHelper::LoadFileToString(Text, *F.QuickSave)))
	{
		return false;
	}
	// the first part (the pod) hot: temp and tempExt
	for (const TCHAR* Key : { TEXT("\ttemp = "), TEXT("\ttempExt = ") })
	{
		const int32 At = Text.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, Text.Find(TEXT("PART")));
		if (!TestTrue(TEXT("the pod's temperature in the save"), At != INDEX_NONE))
		{
			return false;
		}
		const int32 From = At + FCString::Strlen(Key);
		int32 End = Text.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
		End -= Text[End - 1] == TEXT('\r') ? 1 : 0;
		Text = Text.Left(From) + TEXT("1800") + Text.Mid(End);
	}
	if (!TestTrue(TEXT("resume"), FFileHelper::SaveStringToFile(Text, *F.QuickSave) && FKspSceneFlow::ResumeQuickSave(*F.Shell->MutableSim(), F.Save)))
	{
		return false;
	}
	F.Step(20);
	FKspTemperatureView Core;
	TestTrue(TEXT("core's gauges"), FKspPanels::Temperature(F.Sim(), Core));
	int32 Shown = 0;
	for (const FKspGauge& Gauge : Core.Gauges)
	{
		Shown += Gauge.bShown ? 1 : 0;
	}
	TestTrue(TEXT("a bar over the hot part"), Shown >= 1);
	TestEqual(TEXT("one on the screen for each of core's"), F.Data().Gauges.Num(), Shown);
	if (!F.Data().Gauges.IsEmpty())
	{
		const FVector2D At = F.Data().Gauges[0].At;
		TestTrue(TEXT("on the screen"), At.X > 0.0 && At.X < 1.0 && At.Y > 0.0 && At.Y < 1.0);
	}
	F.Picture(TEXT("03_gauges"));
	const int32 Mode = Core.Mode;
	F.Tap(EKeys::F10);
	FKspPanels::Temperature(F.Sim(), Core);
	TestTrue(TEXT("F10 changes the mode"), Core.Mode != Mode);
	TestEqual(TEXT("bars only in a mode with bars"), F.Data().Gauges.IsEmpty(), (Core.Mode & 1) == 0);
	return true;
}

/** The action group button, the editor with a part picked by a click, a group and an action. */
KSP_PANELS_TEST(FKspPanelsActionsTest, "KspUe5.Panels.ActionGroups")
bool FKspPanelsActionsTest::RunTest(const FString&)
{
	FFlight F(*this);
	if (!F.Start(TEXT("panels_actions")) || !TestTrue(TEXT("the launcher"), F.Data().Actions.bAvailable))
	{
		return false;
	}
	TestFalse(TEXT("closed: no set buttons"), F.Panels().Control("action_edit").IsValid());
	F.Press(TEXT("action_app"));
	F.Press(TEXT("action_edit"));
	if (!TestTrue(TEXT("core's editor is open"), F.Data().Actions.bEditorOpen))
	{
		return false;
	}
	TestTrue(TEXT("the HUD is hidden"), F.Shell->GetHud()->GetVisibility() == EVisibility::Collapsed);
	F.Step(40);
	FVector2D Pixel;
	uint32 Part = 0;
	if (!TestTrue(TEXT("a part under the pointer"), F.FindPart(Pixel, Part)))
	{
		return false;
	}
	F.Mouse = Pixel;
	F.Step(2);
	F.Tap(EKeys::LeftMouseButton);
	TestTrue(TEXT("the click selected it"), F.Data().Editor.Selected.Contains(Part));
	TestTrue(TEXT("no part window"), F.Shell->GetPartWindow()->GetOpenParts().IsEmpty());
	// the first group of which the part has something to add
	FString Group, Action;
	for (const FKspEditorActionGroup& G : TArray<FKspEditorActionGroup>(F.Data().Editor.Groups))
	{
		F.Press(FString::Printf(TEXT("ag_%d_%d"), G.Type, G.Group));
		for (const FKspEditorActionItem& Item : F.Data().Editor.OfParts)
		{
			if (Item.Kind == 1 || Item.Kind == 2)
			{
				Action = FString::Printf(TEXT("%u_%d_%s"), Item.PartId, Item.ModuleIndex, *Item.Name);
				break;
			}
		}
		if (!Action.IsEmpty())
		{
			break;
		}
	}
	if (!TestTrue(TEXT("an action of the part"), !Action.IsEmpty()))
	{
		F.Picture(TEXT("04_actions"));
		return false;
	}
	const int32 Before = F.Data().Editor.InGroup.Num();
	F.Press(TEXT("aga_") + Action);
	TestTrue(TEXT("it is in the group"), F.Data().Editor.InGroup.Num() > Before);
	F.Picture(TEXT("04_actions"));
	F.Press(TEXT("agr_") + Action);
	TestEqual(TEXT("and out again"), F.Data().Editor.InGroup.Num(), Before);
	F.Press(TEXT("action_close"));
	TestFalse(TEXT("closed"), F.Data().Actions.bEditorOpen);
	TestTrue(TEXT("the HUD is back"), F.Shell->GetHud()->GetVisibility() != EVisibility::Collapsed);
	return true;
}

/** The map's panels of the ship, its crew and a planet. */
KSP_PANELS_TEST(FKspPanelsMapTest, "KspUe5.Panels.Map")
bool FKspPanelsMapTest::RunTest(const FString&)
{
	FFlight F(*this);
	if (!F.Start(TEXT("panels_map")))
	{
		return false;
	}
	TestTrue(TEXT("no panels in flight"), F.Data().Apps.IsEmpty());
	F.Tap(EKeys::M);
	F.Step(30);
	if (!TestTrue(TEXT("the map's panels"), F.Data().bMap && !F.Data().Apps.IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("no portraits over the map"), F.Data().Portraits.Portraits.IsEmpty());
	F.Press(FString::Printf(TEXT("kb_%d"), KspKbApp::VesselInfo));
	TestEqual(TEXT("the vessel panel is open"), F.Data().OpenApp, KspKbApp::VesselInfo);
	TestTrue(TEXT("it names the ship"), !F.Data().Rows.IsEmpty() && F.Text(TEXT("kb_label_0")).Contains(TEXT("Kerbal X")));
	F.Picture(TEXT("05_map_vessel"));
	F.Press(FString::Printf(TEXT("kb_%d"), KspKbApp::VesselCrew));
	TestTrue(TEXT("a crew row"), F.Data().Rows.ContainsByPredicate([](const FKspKbRowData& R) { return R.Kind == KspKbRow::Crew; }));
	F.Picture(TEXT("06_map_crew"));
	// Tab steps the focus until it is a planet
	for (int32 I = 0; I < 40 && !F.Data().Apps.ContainsByPredicate([](const FKspKbApp& A) { return A.Id == KspKbApp::PlanetInfo; }); ++I)
	{
		F.Tap(EKeys::Tab);
		F.Step(5);
	}
	if (!TestTrue(TEXT("a planet's panels"), F.Data().Apps.ContainsByPredicate([](const FKspKbApp& A) { return A.Id == KspKbApp::PlanetInfo; })))
	{
		return false;
	}
	F.Press(FString::Printf(TEXT("kb_%d"), KspKbApp::PlanetParameters));
	TestTrue(TEXT("parameter rows"), F.Data().Rows.ContainsByPredicate([](const FKspKbRowData& R) { return R.Kind == KspKbRow::Pair; }));
	F.Picture(TEXT("07_map_planet"));
	if (F.Data().Rows.ContainsByPredicate([](const FKspKbRowData& R) { return R.Kind == KspKbRow::Section; }))
	{
		const int32 Before = F.Data().Rows.Num();
		F.Press(TEXT("kb_section_0"));
		TestTrue(TEXT("a section folds, core's rows stay"), F.Panels().IsSectionFolded(0) && F.Data().Rows.Num() == Before);
	}
	F.Press(FString::Printf(TEXT("kb_%d"), KspKbApp::PlanetResources));
	F.Press(TEXT("kb_tab_2"));
	F.Press(TEXT("kb_sort_value"));
	F.Picture(TEXT("08_map_resources"));
	F.Tap(EKeys::M);
	F.Step(10);
	TestTrue(TEXT("gone in flight"), !F.Data().bMap && !F.Data().Portraits.Portraits.IsEmpty());
	return true;
}

/** CommNet in flight: a probe's signal display, the map's network lines and their modes, and the lock without contact. */
KSP_PANELS_TEST(FKspPanelsCommNetTest, "KspUe5.Panels.CommNet")
bool FKspPanelsCommNetTest::RunTest(const FString&)
{
	const FString Stations = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("commnet"), TEXT("commnet_stations.cfg")));
	if (!FPaths::FileExists(Stations))
	{
		AddWarning(TEXT("no commnet/commnet_stations.cfg (core/tools/wp39c/extract_commnet_homes.py): no network, nothing checked"));
		return true;
	}
	FFlight F(*this);
	F.CraftName = TEXT("Ion-Powered Space Probe");
	if (!F.Start(TEXT("panels_commnet")))
	{
		return false;
	}
	const auto Throttle = [&F]()
	{
		FKspHudData Hud;
		F.Shell->MutableSim()->ReadHud(Hud);
		return Hud.Flight.Throttle;
	};
	const auto Has = [&F](const TCHAR* Name) { return F.Panels().Control(Name).IsValid(); };
	const auto Sprite = [&F](const TCHAR* Name)
	{
		const TSharedPtr<SWidget> W = F.Panels().Control(Name);
		return W ? W->GetTag().ToString() : FString();
	};
	const auto NetLines = [&F]()
	{
		const TSharedPtr<SKspMapView> Map = F.Shell->GetMapView();
		int32 N = 0;
		for (const FKspMapLine& Line : Map->Lines())
		{
			N += Line.Tag.ToString().StartsWith(TEXT("commnet_")) ? 1 : 0;
		}
		return N;
	};

	// on the pad beside the space center
	TestTrue(TEXT("core runs the network"), F.Data().CommNet.bRunning);
	TestTrue(TEXT("connected"), F.Data().CommNet.bConnected);
	TestEqual(TEXT("a probe with full control"), Sprite(TEXT("signal_control")), FString(TEXT("Comm_Probe_Green")));
	TestTrue(TEXT("signal bars"), Has(TEXT("signal_bars")) && Sprite(TEXT("signal_bars")) != TEXT("Comm_Bars_None"));
	TestEqual(TEXT("the last hop is Kerbin"), Sprite(TEXT("signal_last_hop")), FString(TEXT("Comm_Kerbin")));
	F.Picture(TEXT("commnet_connected"));
	F.Tap(EKeys::Z);
	F.Step(10);
	TestTrue(TEXT("Z opens the throttle with contact"), Throttle() > 0.9f);
	F.Tap(EKeys::X);
	F.Step(10);
	TestTrue(TEXT("X closes it"), Throttle() < 0.01f);

	// the map's lines, and the mode button
	F.Tap(EKeys::M);
	F.Step(30);
	TestEqual(TEXT("the flight map starts with the path"), F.Data().CommMode, KspCommMode::Path);
	TestTrue(TEXT("a line on the map"), NetLines() > 0);
	F.Press(TEXT("signal_mode"));
	TestEqual(TEXT("then the vessel's links"), F.Data().CommMode, KspCommMode::VesselLinks);
	TestTrue(TEXT("lines"), NetLines() > 0);
	F.Press(TEXT("signal_mode"));
	TestEqual(TEXT("then the network"), F.Data().CommMode, KspCommMode::Network);
	TestTrue(TEXT("its lines"), NetLines() > 0);
	// from a high orbit, where a link is long enough to see
	const FKspConsoleReply Moved = FKspDebug::Execute(*F.Shell->MutableSim(), TEXT("/setorbit Kerbin 1500000 0 0 0 0 0 force"));
	TestTrue(*FString::Printf(TEXT("set orbit: %s"), *Moved.Text), Moved.Status == KspConsoleStatus::Ok);
	F.Step(60);
	for (int32 I = 0; I < 6; ++I)
	{
		F.Shell->GetInputDevice()->MouseWheel(-1.0f);
		F.Step(5);
	}
	F.Step(60);
	F.Picture(TEXT("commnet_map_network"));
	F.Press(TEXT("signal_mode"));
	TestEqual(TEXT("then none"), F.Data().CommMode, KspCommMode::None);
	TestEqual(TEXT("no line"), NetLines(), 0);
	F.Press(TEXT("signal_mode"));
	F.Press(TEXT("signal_mode"));
	F.Tap(EKeys::M);
	F.Step(30);

	// no antenna reaches anything: the probe takes no command
	TestTrue(TEXT("the difficulty values are taken"), FKspCommNet::SetModifiers(*F.Shell->MutableSim(), 1.0e-9f, 1.0e-9f, true));
	F.Step(100);
	TestFalse(TEXT("not connected"), F.Data().CommNet.bConnected);
	TestEqual(TEXT("the probe's red control icon"), Sprite(TEXT("signal_control")), FString(TEXT("Comm_Probe_Red")));
	const TSharedPtr<SWidget> Control = F.Panels().Control("signal_control");
	TestTrue(TEXT("whose tooltip says why"), Control && Control->GetToolTip() && !Control->GetToolTip()->IsEmpty());
	F.Tap(EKeys::Z);
	F.Step(10);
	TestTrue(TEXT("Z does nothing without contact"), Throttle() < 0.01f);
	F.Picture(TEXT("commnet_no_contact"));
	return true;
}

/** The panels over the 3D view: bar, rim and F11 colours of a hot part, the map's panels, and a pointer over a portrait. */
KSP_PANELS_TEST(FKspPanelsRealSceneTest, "KspUe5.Panels.RealScene")
bool FKspPanelsRealSceneTest::RunTest(const FString&)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FFlight F(*this);
	F.bRealGame = true;
	if (!F.Start(TEXT("panels_scene")))
	{
		return false;
	}
	AddInfo(F.bRealParts ? TEXT("the game's part models") : TEXT("no game copy: meshless stand-ins"));
	F.ScenePicture(TEXT("10_scene_pad"));

	{
		// a pointer over a portrait, routed by Slate as the operating system's would be
		const FKspPortraitView& Crew = F.Data().Portraits;
		if (!TestTrue(TEXT("portraits"), !Crew.Portraits.IsEmpty() && FSlateApplication::IsInitialized()))
		{
			return false;
		}
		const FString Id = FString::Printf(TEXT("%u_%d"), Crew.Portraits[0].PartId, F.Data().CrewIndex[0]);
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(ViewSize)).ScreenPosition(FVector2D::ZeroVector)
			.AutoCenter(EAutoCenter::None).CreateTitleBar(false).UseOSWindowBorder(false).SizingRule(ESizingRule::FixedSize)
			[F.Shell->GetPanelsHost()->GetWidget().ToSharedRef()];
		Slate.AddWindow(Window, true);
		ON_SCOPE_EXIT { Slate.DestroyWindowImmediately(Window); };
		const auto Draw = [&Slate]()
		{
			for (int32 I = 0; I < 3; ++I)
			{
				Slate.Tick();
				FlushRenderingCommands();
			}
		};
		Draw();
		const auto Centre = [&F](const FString& Name)
		{
			const TSharedPtr<SWidget> W = F.Panels().Control(FName(*Name));
			return W ? FVector2D(W->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f))) : FVector2D(-1.0, -1.0);
		};
		FVector2D At = FVector2D::ZeroVector;
		const auto Move = [&Slate, &At, &Draw](const FVector2D& To)
		{
			const FPointerEvent Event(0, To, At, TSet<FKey>(), FKey(), 0.0f, FModifierKeysState());
			At = To;
			Slate.ProcessMouseMoveEvent(Event);
			Draw();
		};
		const TSharedPtr<SWidget> Iva = F.Panels().Control(FName(*(TEXT("iva_") + Id)));
		const TSharedPtr<SWidget> Eva = F.Panels().Control(FName(*(TEXT("eva_") + Id)));
		const TSharedPtr<SWidget> Name = F.Panels().Control(FName(*(TEXT("portrait_") + Id)));
		if (!TestTrue(TEXT("the portrait and its buttons"), Iva && Eva && Name))
		{
			return false;
		}
		Move(FVector2D(5.0, 450.0));
		TestTrue(TEXT("no buttons with the pointer elsewhere"), Iva->GetVisibility() == EVisibility::Hidden && Eva->GetVisibility() == EVisibility::Hidden);
		Move(Centre(TEXT("portrait_") + Id));
		TestTrue(TEXT("IVA and EVA appear under the pointer"), Iva->GetVisibility() == EVisibility::Visible && Eva->GetVisibility() == EVisibility::Visible);
		TestTrue(TEXT("both have tooltips"), Iva->GetToolTip() && !Iva->GetToolTip()->IsEmpty() && Eva->GetToolTip() && !Eva->GetToolTip()->IsEmpty());
		F.ScenePicture(TEXT("14_scene_portrait_hover"));
		Draw();   // the picture's renderer painted the widgets: the window takes them back
		const FVector Outside = F.Sim().Camera().Position;
		Move(Centre(TEXT("iva_") + Id));
		TestTrue(TEXT("the pointer is on the IVA button"), Iva->IsHovered());
		const TSet<FKey> Left = { EKeys::LeftMouseButton };
		Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, At, At, Left, EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
		Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
		F.Step(20);
		TestTrue(TEXT("a real click: the camera went inside"), !F.Sim().Camera().Position.Equals(Outside, 50.0));
	}
	F.Step(10);

	F.Tap(EKeys::M);
	F.Step(30);
	F.Press(FString::Printf(TEXT("kb_%d"), KspKbApp::VesselInfo));
	F.ScenePicture(TEXT("13_scene_map"));
	F.Tap(EKeys::M);
	F.Step(30);

	// last: the pod does not survive this temperature for long. Farther out first, so that it is clear of the instruments
	for (int32 I = 0; I < 4; ++I)
	{
		F.Shell->GetInputDevice()->MouseWheel(-1.0f);
		F.Step(5);
	}
	F.Step(30);
	if (!F.HeatPod() || !TestTrue(TEXT("a bar over the hot part"), !F.Data().Gauges.IsEmpty()))
	{
		return false;
	}
	FKspTemperatureView Core;
	FKspPanels::Temperature(F.Sim(), Core);
	const FKspGaugePlace Bar = F.Data().Gauges[0];
	TestTrue(TEXT("the bar's point is on its part"),
		FKspPartWindowHost::PickPart(F.Sim(), Bar.At * FVector2D(ViewSize), FVector2D(ViewSize)) == Bar.PartId);
	TestTrue(TEXT("core wants the rim"), Core.Gauges.ContainsByPredicate([](const FKspGauge& G) { return G.bHighlight; }));
	F.ScenePicture(TEXT("11_scene_hot"));
	F.Tap(EKeys::F11);
	F.Step(10);
	FKspPanels::Temperature(F.Sim(), Core);
	TestTrue(TEXT("F11: the thermal overlay"), Core.bOverlay);
	F.ScenePicture(TEXT("12_scene_f11"));
	F.Tap(EKeys::F11);
	F.Step(10);

	return true;
}

/** Each anti-aliasing method over a ship in orbit, the origin shifting every step: what smears is for the eye (Saved/Panels/aa_*). */
KSP_PANELS_TEST(FKspAntiAliasingPictureTest, "KspUe5.Panels.AntiAliasing")
bool FKspAntiAliasingPictureTest::RunTest(const FString&)
{
	if (!NeedsRenderer(*this))
	{
		return true;
	}
	FFlight F(*this);
	F.bRealGame = true;
	if (!F.Start(TEXT("panels_aa")))
	{
		return false;
	}
	const FKspConsoleReply Moved = FKspDebug::Execute(*F.Shell->MutableSim(), TEXT("/setorbit Kerbin 700000 0 0 0 0 0 force"));
	TestTrue(*FString::Printf(TEXT("set orbit: %s"), *Moved.Text), Moved.Status == KspConsoleStatus::Ok);
	F.Step(100);
	IConsoleVariable* Method = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"));
	const int32 Was = Method->GetInt();
	ON_SCOPE_EXIT { Method->Set(Was, ECVF_SetByCode); };
	for (const int32 Value : { 0, 1, 2, 4 })
	{
		Method->Set(Value, ECVF_SetByCode);
		const AKspCamera* Player = F.Shell->GetCamera();
		FKspShot Shot(F.World.World);
		// a scene capture leaves anti-aliasing out unless asked: the pictures are to look as a player's view does
		Shot.Actor->GetCaptureComponent2D()->ShowFlags.SetAntiAliasing(true);
		Shot.Actor->GetCaptureComponent2D()->ShowFlags.SetTemporalAA(true);
		Shot.Take(F.World.World, Player->GetActorLocation(), Player->GetActorRotation(), double(F.Sim().Camera().VerticalFov));
		for (int32 I = 0; I < 30; ++I)
		{
			F.Step(1);
			Shot.Actor->SetActorLocationAndRotation(Player->GetActorLocation(), Player->GetActorRotation());
			F.World.World->SendAllEndOfFrameUpdates();
			Shot.TakeFinal();
		}
		TestTrue(TEXT("a picture"), Shot.SavePng(FPaths::ProjectSavedDir() / TEXT("Panels") / FString::Printf(TEXT("aa_%d.png"), Value)));
	}
	return true;
}

#endif
