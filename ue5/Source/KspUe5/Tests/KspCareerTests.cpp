// WP-UE-46: the career screens. The first tests are of the plain functions (no world, no core): what is enabled, what is written, in what
// order. The last drives the shell on the repository's GameData mirror: a new sandbox game, the space center, the tracking station and
// back to the main menu; the career sequence itself is proven by core's ctest capi.career_shell.

#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspDebug.h"
#include "KspHudAssets.h"
#include "KspPanel.h"
#include "KspCareerPanels.h"
#include "KspCareerShell.h"
#include "KspEditorScreen.h"
#include "KspMenu.h"
#include "KspSceneDirector.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace KspCareerPanels;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCareerRulesTest, "KspUe5.Career.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCareerRulesTest::RunTest(const FString& Parameters)
{
	// the modes and the extracted values
	TestEqual(TEXT("sandbox needs no career values"), ModeRefusal(KspMode::Sandbox, TEXT("missing")), FString());
	TestEqual(TEXT("career needs them"), ModeRefusal(KspMode::Career, TEXT("missing")), FString(TEXT("missing")));
	TestEqual(TEXT("science needs them"), ModeRefusal(KspMode::Science, TEXT("missing")), FString(TEXT("missing")));
	TestEqual(TEXT("career with them"), ModeRefusal(KspMode::Career, FString()), FString());
	TestFalse(TEXT("an unreadable save"), ModeRefusal(-1, FString()).IsEmpty());

	// save names
	const TArray<FString> Existing = { TEXT("Alpha") };
	TestEqual(TEXT("a good name"), SaveNameRefusal(TEXT("Space Program 2"), Existing), FString());
	for (const TCHAR* Bad : { TEXT(""), TEXT("   "), TEXT(" x"), TEXT("a/b"), TEXT("a\\b"), TEXT(".."), TEXT("a:b"), TEXT("alpha") })
	{
		TestFalse(FString::Printf(TEXT("refused name '%s'"), Bad), SaveNameRefusal(Bad, Existing).IsEmpty());
	}

	TestEqual(TEXT("rich text"), StripRichText(TEXT("<color=orange><b>Not enough Funds</b></color> < 5")), FString(TEXT("Not enough Funds < 5")));
	TestTrue(TEXT("landed on Kerbin"), CanRecover(KspVesselFlag::Landed, 1));
	TestTrue(TEXT("splashed on Kerbin"), CanRecover(KspVesselFlag::Splashed, 1));
	TestFalse(TEXT("landed on the Mun"), CanRecover(KspVesselFlag::Landed, 2));
	TestFalse(TEXT("flying"), CanRecover(0, 1));

	TArray<FKspSaveInfo> Saves = { { TEXT("b"), 0, 5.0 }, { TEXT("c"), 0, 9.0 }, { TEXT("a"), 0, 5.0 } };
	SortSaves(Saves);
	TestTrue(TEXT("newest first, then by name"), Saves[0].Folder == TEXT("c") && Saves[1].Folder == TEXT("a") && Saves[2].Folder == TEXT("b"));

	int32 Kind = 0, I0 = 0, I1 = 0;
	FString Text;
	TestTrue(TEXT("a command id"), ParseCommandId(CommandId(106, TEXT("a:b"), 3, 1), Kind, I0, I1, Text));
	TestTrue(TEXT("its parts"), Kind == 106 && I0 == 3 && I1 == 1 && Text == TEXT("a:b"));
	TestFalse(TEXT("not a command"), ParseCommandId(TEXT("close"), Kind, I0, I1, Text));

	// the buildings
	TestTrue(TEXT("the VAB opens"), BuildingRefusal(EBuilding::VehicleAssemblyBuilding, KspMode::Career, nullptr).IsEmpty());
	TestTrue(TEXT("the SPH opens"), BuildingRefusal(EBuilding::SpaceplaneHangar, KspMode::Career, nullptr).IsEmpty());
	TestFalse(TEXT("no research in sandbox"), BuildingRefusal(EBuilding::ResearchAndDevelopment, KspMode::Sandbox, nullptr).IsEmpty());
	TestEqual(TEXT("research in science"), BuildingRefusal(EBuilding::ResearchAndDevelopment, KspMode::Science, nullptr), FString());
	TestFalse(TEXT("no contracts in science"), BuildingRefusal(EBuilding::MissionControl, KspMode::Science, nullptr).IsEmpty());
	TestEqual(TEXT("tracking everywhere"), BuildingRefusal(EBuilding::TrackingStation, KspMode::Sandbox, nullptr), FString());
	FKspFacility Closed;
	Closed.bHasLevels = true;
	Closed.Status = TEXT("<color=orange>Destroyed</color>");
	TestEqual(TEXT("a closed building says why"), BuildingRefusal(EBuilding::LaunchPad, KspMode::Career, &Closed), FString(TEXT("Destroyed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCareerPanelsTest, "KspUe5.Career.Panels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCareerPanelsTest::RunTest(const FString& Parameters)
{
	// new game without the extracted values: career and science are greyed with the reason
	const FKspPanel New = NewGame(TEXT("x"), KspMode::Sandbox, TEXT("no file"), {});
	TestTrue(TEXT("sandbox"), New.Find(TEXT("mode:0")) && New.Find(TEXT("mode:0"))->bEnabled);
	TestTrue(TEXT("career greyed"), New.Find(TEXT("mode:1")) && !New.Find(TEXT("mode:1"))->bEnabled && New.Find(TEXT("mode:1"))->Reason == TEXT("no file"));
	TestTrue(TEXT("the reason is written"), New.Message.Contains(TEXT("no file")));

	const FKspPanel Load = LoadList({ { TEXT("career one"), KspMode::Career, 1.0 }, { TEXT("free"), KspMode::Sandbox, 0.0 } }, TEXT("no file"));
	TestTrue(TEXT("career save greyed"), Load.Find(TEXT("loadsave:career one")) && !Load.Find(TEXT("loadsave:career one"))->bEnabled);
	TestTrue(TEXT("sandbox save loads"), Load.Find(TEXT("loadsave:free")) && Load.Find(TEXT("loadsave:free"))->bEnabled);

	FKspScStatus Status;
	Status.Mode = KspMode::Career;
	Status.bHasFunds = Status.bHasScience = true;
	Status.Funds = 25000.0;
	const FKspPanel BarPanel = Bar(Status, TEXT("Y1, D01, 0:00"), {}, FString());
	TestTrue(TEXT("funds and date"), BarPanel.Title.Contains(TEXT("Funds 25000")) && BarPanel.Title.EndsWith(TEXT("Y1, D01, 0:00")));
	TestTrue(TEXT("upgrades in career"), BarPanel.Find(TEXT("upgrades")) != nullptr);
	Status.Mode = KspMode::Sandbox;
	Status.bHasFunds = Status.bHasScience = false;
	const FKspPanel Sandbox = Bar(Status, TEXT("d"), {}, FString());
	TestTrue(TEXT("sandbox shows the date alone"), Sandbox.Title == TEXT("d") && !Sandbox.Find(TEXT("upgrades")));

	// craft: an incompatible one cannot be launched, and says why
	TArray<FKspCraftRow> List;
	List.AddDefaulted();
	List[0].Path = TEXT("p/a.craft");
	List[0].bCanLaunch = true;
	List.AddDefaulted();
	List[1].Path = TEXT("p/b.craft");
	List[1].Error = TEXT("Contains locked or invalid parts");
	const FKspPanel Craft = Crafts(TEXT("LaunchPad"), List);
	TestTrue(TEXT("launchable"), Craft.Find(TEXT("launch:p/a.craft"))->bEnabled);
	TestTrue(TEXT("refused"), !Craft.Find(TEXT("launch:p/b.craft"))->bEnabled && Craft.Find(TEXT("launch:p/b.craft"))->Reason == List[1].Error);

	FKspLaunchCheck Check;
	Check.Type = TEXT("LaunchSiteClear");
	Check.bCanProceed = true;
	Check.Proceed = TEXT("go");
	TestTrue(TEXT("an occupied site cannot be launched over"), !LaunchCheck(Check).Find(TEXT("proceed")) && LaunchCheck(Check).Find(TEXT("abort")));
	Check.Type = TEXT("NoControlSources");
	TestTrue(TEXT("a warning can be passed"), LaunchCheck(Check).Find(TEXT("proceed")) != nullptr);

	FKspFacility Pad;
	Pad.Name = TEXT("LaunchPad");
	Pad.bHasLevels = true;
	Pad.MaxLevel = 2;
	Pad.UpgradeCost = 75000.0f;
	const FString Upgrade = CommandId(KspCareerCommand::FacilityUpgrade, TEXT("LaunchPad"));
	TestTrue(TEXT("too expensive"), !Facilities({ Pad }).Find(Upgrade)->bEnabled);
	Pad.bUpgradeEnabled = true;
	TestTrue(TEXT("affordable"), Facilities({ Pad }).Find(Upgrade)->bEnabled);

	const TArray<FKspRdNode> Nodes = { { 0, TEXT("start"), TEXT("Start"), 0, 1, 0 }, { 1, TEXT("basicRocketry"), TEXT("Basic Rocketry"), 5, 5, 5 },
		{ 3, TEXT("hidden"), TEXT("Hidden"), 1, 1, 1 } };
	const FKspPanel Tree = Research(Nodes, nullptr, 3.0f);
	TestTrue(TEXT("what can be researched comes first, hidden nodes are not listed"), Tree.Rows.Num() == 2 && Tree.Rows[0].Buttons[0].Id == TEXT("tech:basicRocketry"));

	FKspContractView Offers;
	Offers.Rows.AddDefaulted();
	Offers.Rows[0].Guid = TEXT("g");
	Offers.Rows[0].bCanAccept = true;
	Offers.bAcceptEnabled = false;
	const FString Accept = CommandId(KspCareerCommand::ContractAccept, TEXT("g"));
	TestFalse(TEXT("no slot left"), Contracts(Offers, 0, FString(), FString()).Find(Accept)->bEnabled);
	Offers.bAcceptEnabled = true;
	TestTrue(TEXT("a slot"), Contracts(Offers, 0, FString(), FString()).Find(Accept)->bEnabled);

	FKspTracking Tracking;
	Tracking.Rows.AddDefaulted();
	Tracking.Rows[0].VesselId = 7;
	Tracking.Rows[0].bSelected = true;
	Tracking.Refusals = { FString(), FString(), FString(), TEXT("not on Kerbin"), FString(), TEXT("no") };
	const FKspPanel Station = KspCareerPanels::Tracking(Tracking);
	TestTrue(TEXT("fly"), Station.Find(CommandId(KspCareerCommand::TrackingFly, FString(), 7))->bEnabled);
	TestFalse(TEXT("recover refused"), Station.Find(CommandId(KspCareerCommand::TrackingRecover, FString(), 7))->bEnabled);
	Tracking.ConfirmVessel = 7;
	TestTrue(TEXT("end asks"), KspCareerPanels::Tracking(Tracking).Find(CommandId(KspCareerCommand::TrackingEnd, FString(), 7, 1)) != nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCareerShellTest, "KspUe5.Career.Shell",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCareerShellTest::RunTest(const FString& Parameters)
{
	FKspShellSession Session;
	Session.Config = KspTestPaths::MirrorGameConfig(TEXT("career_test"));
	Session.Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness/inputs/Ships/VAB/Jumping Flea.craft"));
	IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);

	FKspTestWorld World;
	UKspSceneDirector* Director = World.World->GetSubsystem<UKspSceneDirector>();
	FString Error;
	if (!TestTrue(TEXT("shell starts"), Director->Start(Session, Error)))
	{
		AddError(Error);
		return false;
	}
	const auto WaitFor = [&World](TFunctionRef<bool()> Done)
	{
		for (int32 I = 0; I < 600 && !Done(); ++I)
		{
			World.Tick(0.02f);
		}
		return Done();
	};

	TestTrue(TEXT("new game entry"), Director->Press(UKspSceneDirector::NewGame));
	FKspCareerShell* Career = Director->GetCareer();
	TestTrue(TEXT("the new game window"), Career->GetScreen() == EKspCareerScreen::NewGame && Career->GetWindowPanel() != nullptr);
	TestTrue(TEXT("no name yet"), Career->Press(TEXT("create")) && Career->GetScreen() == EKspCareerScreen::NewGame);
	TestTrue(TEXT("sandbox"), Career->Press(TEXT("mode:0")));
	Career->SetName(TEXT("shell"));
	TestTrue(TEXT("start"), Career->Press(TEXT("create")));
	if (!TestTrue(TEXT("space center"), WaitFor([&]() { return Director->GetState() == EKspShellState::SpaceCenter && Career->GetBarPanel(); })))
	{
		return false;
	}
	TestTrue(TEXT("the pad's list"), Career->Press(FString::Printf(TEXT("open:%d"), int32(EBuilding::LaunchPad))));
	TestTrue(TEXT("a craft window"), Career->GetWindow() == EKspCareerWindow::Crafts && Career->GetWindowPanel());
	TestTrue(TEXT("closed"), Career->Press(TEXT("close")) && !Career->GetWindowPanel());
	TestEqual(TEXT("the pad has no music of its own"), Career->GetAudioFacility(), -1);
	TestTrue(TEXT("the Astronaut Complex"), Career->Press(FString::Printf(TEXT("open:%d"), int32(EBuilding::AstronautComplex))));
	TestEqual(TEXT("its music"), Career->GetAudioFacility(), 0);
	TestTrue(TEXT("closed"), Career->Press(TEXT("close")) && !Career->GetWindowPanel());
	TestEqual(TEXT("the space center's music"), Career->GetAudioFacility(), -1);

	// the VAB and back (WP-UE-41's screen)
	TestTrue(TEXT("the VAB"), Career->Press(FString::Printf(TEXT("open:%d"), int32(EBuilding::VehicleAssemblyBuilding))));
	if (!TestTrue(TEXT("the editor"), WaitFor([&]() { return Director->GetState() == EKspShellState::Editor && Director->GetEditor() && Director->GetEditor()->View().bValid; })))
	{
		return false;
	}
	TestTrue(TEXT("no career window over it"), Career->GetScreen() == EKspCareerScreen::None && !Career->GetWindowPanel() && !Career->GetBarPanel());
	TestTrue(TEXT("its exit"), Director->GetEditor()->Widget()->Press(TEXT("exit")));
	TestTrue(TEXT("the space center again"), WaitFor([&]() { return Director->GetState() == EKspShellState::SpaceCenter && Career->GetScreen() == EKspCareerScreen::SpaceCenter && Career->GetBarPanel(); }));

	TestTrue(TEXT("tracking station"), Career->Press(FString::Printf(TEXT("open:%d"), int32(EBuilding::TrackingStation))));
	TestTrue(TEXT("its list"), WaitFor([&]() { return Director->GetState() == EKspShellState::SpaceCenter && Career->GetScreen() == EKspCareerScreen::Tracking && Career->GetWindowPanel(); }));
	TestTrue(TEXT("leaves"), Career->Press(TEXT("leave")));
	TestTrue(TEXT("back"), WaitFor([&]() { return Director->GetState() == EKspShellState::SpaceCenter && Career->GetScreen() == EKspCareerScreen::SpaceCenter && Career->GetBarPanel(); }));

	TestTrue(TEXT("main menu"), Career->Press(TEXT("menu")));
	TestTrue(TEXT("at it"), WaitFor([&]() { return Director->GetState() == EKspShellState::MainMenu; }));
	TestTrue(TEXT("load list"), Director->Press(UKspSceneDirector::LoadGame));
	TestTrue(TEXT("holds the new save"), Career->GetWindowPanel() && Career->GetWindowPanel()->Find(TEXT("loadsave:shell")));
	TestTrue(TEXT("back to the menu"), Career->Press(TEXT("back")) && Director->GetMenu().IsValid());
	Director->Shutdown();
	return true;
}

// WP-FIX-30: a crew report in the grass near the pad: the experiment's window shows the game's text for that biome of its map (core reads
// GameAssets/biomes, or core/testdata/biomes beside the mirror).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCareerBiomeScienceTest, "KspUe5.Career.BiomeScience",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCareerBiomeScienceTest::RunTest(const FString& Parameters)
{
	FKspGame::Shutdown();
	FKspShellSession Session;
	Session.Config = KspTestPaths::MirrorGameConfig(TEXT("biome_science"));
	Session.Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness/inputs/Ships/VAB/Kerbal 1.craft"));
	Session.SaveName = TEXT("biome");
	const FString Assets = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
	if (FPaths::DirectoryExists(Assets))
	{
		Session.Config.ExtractionRoot = Assets;
	}
	IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);

	FKspTestWorld World;
	UKspSimSubsystem* Sim = World.World->GetSubsystem<UKspSimSubsystem>();
	UKspSceneDirector* Director = World.World->GetSubsystem<UKspSceneDirector>();
	Sim->PresentOverride = true;
	Sim->FixedFrameDt = 0.02;
	FString Error;
	if (!TestTrue(TEXT("shell starts"), Director->Start(Session, Error)))
	{
		AddError(Error);
		return false;
	}
	const auto Tick = [&World](int32 Frames)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			World.Tick(0.02f);
		}
	};
	Tick(3);
	TestTrue(TEXT("sandbox flight"), Director->Press(UKspSceneDirector::StartSandbox));
	for (int32 I = 0; I < 900 && Director->GetState() != EKspShellState::Flight; ++I)
	{
		Tick(1);
	}
	if (!TestTrue(TEXT("in flight"), Director->GetState() == EKspShellState::Flight))
	{
		return false;
	}
	Tick(150);
	// down the road from the pad: the grass west of the space center
	for (const TCHAR* Line : { TEXT("/cheat nocrashdamage on"), TEXT("/cheat unbreakablejoints on"), TEXT("/setposition Kerbin 0.0 -77.5 6") })
	{
		const FKspConsoleReply Reply = FKspDebug::Execute(*Sim->MutableSim(), Line);
		TestEqual(FString(Line) + TEXT(": ") + Reply.Text, Reply.Status, int32(KspConsoleStatus::Ok));
	}
	Tick(900);
	uint32 Pod = 0;
	int32 Module = -1;
	for (const FKspPartState& Part : Sim->GetSim()->Parts())
	{
		TArray<FKspPartWindowItem> Items;
		Sim->GetSim()->ReadPartWindow(Part.Id, Items);
		for (const FKspPartWindowItem& Item : Items)
		{
			if (Item.Name == TEXT("DeployExperiment") && Item.GuiName.Contains(TEXT("Crew Report")))
			{
				Pod = Part.Id;
				Module = Item.ModuleIndex;
			}
		}
	}
	if (!TestTrue(TEXT("the pod offers a crew report"), Module >= 0))
	{
		return false;
	}
	Sim->MutableSim()->PressPartEvent(Pod, Module, TEXT("DeployExperiment"));
	const FKspCareerShell* Career = Director->GetCareer();
	for (int32 I = 0; I < 200 && !Career->GetWindowPanel(); ++I)
	{
		Tick(1);
	}
	const FKspPanel* Panel = Career->GetWindowPanel();
	if (!TestNotNull(TEXT("the result window"), Panel))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("the window: %s | %s"), *Panel->Title, *Panel->Message));
	// KSP titles the window by the experiment; the place shows in the text (the game's own result for that subject)
	TestTrue(TEXT("the experiment and its result for this biome"), Panel->Title.Contains(TEXT("Crew Report")) && Panel->Message.Contains(TEXT("Grass")));
	if (FApp::CanEverRender() && FSlateApplication::IsInitialized())
	{
		const TSharedRef<FKspHudAssets> Art = MakeShared<FKspHudAssets>(Assets);
		const TSharedRef<SKspPanel> Widget = SNew(SKspPanel, *Panel, *Art).Place(EKspPanelPlace::Window);
		const FVector2D Size(1280.0, 720.0);
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor(0.05f, 0.08f, 0.1f);
		Target->InitCustomFormat(1280, 720, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)
		{
			Renderer.DrawWidget(Target.Get(), Widget, Size, 0.02f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		const FString File = FPaths::ProjectSavedDir() / TEXT("Career") / TEXT("biome_science.png");
		TestTrue(TEXT("picture"), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), 1280, 720)));
	}
	Director->Shutdown();
	// the other career tests start core with their own configuration
	FKspGame::Shutdown();
	return true;
}

#endif
