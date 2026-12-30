// The maneuver tool, the inventories, ground part placement and the construction panel (WP-UE-63): real Slate mouse events on the shell's
// widgets (and the game's keys through the input device), checked against core's answer. With -Render also pictures, Saved/Tools/*.png
// (local only: game textures).
//   Scripts\test.ps1 -Filter KspUe5.Tools [-Render]

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspCamera.h"
#include "KspEditor.h"
#include "KspEditorScreen.h"
#include "KspEditorUi.h"
#include "KspEva.h"
#include "KspHud.h"
#include "KspInputDevice.h"
#include "KspMapView.h"
#include "KspPanels.h"
#include "KspPanelsHost.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspSceneDirector.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestSave.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspTools.h"
#include "KspToolsHost.h"
#include "KspView.h"
#include "Misc/AutomationTest.h"
#include "ShaderCompiler.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspToolsTest
{
	const FIntPoint ViewSize(1600, 900);

	void Texts(SWidget& Widget, TMap<FName, FString>& Out)
	{
		if (Widget.GetVisibility() == EVisibility::Collapsed)
		{
			return;
		}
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

	/** A Slate window that holds the screen's widgets as the viewport stacks them, and the pointer over it. */
	struct FStage
	{
		TSharedRef<SOverlay> Screen = SNew(SOverlay);
		TSharedPtr<SWindow> Window;
		FVector2D At = FVector2D::ZeroVector;
		/** The widgets, bottom first; asked anew before each use. */
		TFunction<TArray<TSharedPtr<SWidget>>()> Layers;
		TArray<TSharedPtr<SWidget>> Held;

		~FStage()
		{
			if (Window && FSlateApplication::IsInitialized())
			{
				Screen->ClearChildren();
				FSlateApplication::Get().DestroyWindowImmediately(Window.ToSharedRef());
			}
		}

		void Draw()
		{
			FSlateApplication& Slate = FSlateApplication::Get();
			const TArray<TSharedPtr<SWidget>> Now = Layers();
			if (!Window)
			{
				Window = SNew(SWindow).ClientSize(FVector2D(ViewSize)).ScreenPosition(FVector2D::ZeroVector).AutoCenter(EAutoCenter::None)
					.CreateTitleBar(false).UseOSWindowBorder(false).SizingRule(ESizingRule::FixedSize)[Screen];
				Slate.AddWindow(Window.ToSharedRef(), true);
			}
			if (Now != Held)
			{
				Held = Now;
				Screen->ClearChildren();
				for (const TSharedPtr<SWidget>& Widget : Held)
				{
					if (Widget)
					{
						Screen->AddSlot()[Widget.ToSharedRef()];
					}
				}
			}
			for (int32 I = 0; I < 3; ++I)
			{
				Slate.Tick();
				FlushRenderingCommands();
			}
		}

		void Move(const FVector2D& To)
		{
			FSlateApplication& Slate = FSlateApplication::Get();
			Slate.SetCursorPos(To);
			const FPointerEvent Event(0, To, At, TSet<FKey>(), FKey(), 0.0f, FModifierKeysState());
			At = To;
			Slate.ProcessMouseMoveEvent(Event);
		}

		static FModifierKeysState Modifiers(bool bAlt)
		{
			return FModifierKeysState(false, false, false, false, bAlt, false, false, false, false);
		}

		void Down(bool bAlt = false)
		{
			const TSet<FKey> Left = { EKeys::LeftMouseButton };
			FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, At, At, Left, EKeys::LeftMouseButton, 0.0f, Modifiers(bAlt)));
		}

		void Up(bool bAlt = false)
		{
			FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, Modifiers(bAlt)));
		}

		static FVector2D Centre(const SWidget& Widget)
		{
			return FVector2D(Widget.GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		}
	};

	/** The widgets over the 3D view (or over a plain grey) into Saved/Tools/<name>.png. */
	void Render(FAutomationTestBase& T, const TSharedRef<SWidget>& Screen, const TCHAR* Name, const FSlateBrush* Behind)
	{
		const TSharedRef<SOverlay> All = SNew(SOverlay);
		All->AddSlot()[SNew(SImage).Image(Behind ? Behind : FCoreStyle::Get().GetBrush("WhiteBrush"))
			.ColorAndOpacity(Behind ? FLinearColor::White : FLinearColor(0.03f, 0.04f, 0.05f, 1.0f))];
		All->AddSlot()[Screen];
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(ViewSize.X, ViewSize.Y, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)
		{
			Renderer.DrawWidget(Target.Get(), All, FVector2D(ViewSize), 0.02f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		const FString File = FPaths::ProjectSavedDir() / TEXT("Tools") / FString(Name) + TEXT(".png");
		T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
	}

	UTexture2D* Texture(const TArray<FColor>& Seen)
	{
		UTexture2D* Behind = UTexture2D::CreateTransient(FKspShot::Width, FKspShot::Height, PF_B8G8R8A8);
		FMemory::Memcpy(Behind->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Seen.GetData(), Seen.Num() * sizeof(FColor));
		Behind->GetPlatformData()->Mips[0].BulkData.Unlock();
		Behind->UpdateResource();
		return Behind;
	}

	/** The mirror's configuration, with the game copy's parts and the extraction where they are. */
	FKspGameConfig Config(const TCHAR* Save, bool& bOutRealParts)
	{
		FKspGameConfig Out = KspTestPaths::MirrorGameConfig(Save);
		const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		if (FPaths::DirectoryExists(Extraction))
		{
			Out.ExtractionRoot = Extraction;
		}
		const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
		bOutRealParts = FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad")));
		if (bOutRealParts)
		{
			Out.GameRoot = Real.GameRoot;
			Out.ReducedModelDir.Reset();
		}
		return Out;
	}

	FString KerbalX()
	{
		return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	}

	/** What a test does in either scene: frames, clicks on the tools' widgets and pictures. */
	struct FDriver
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FStage Stage;
		double Clock = 0.0;
		TUniquePtr<FKspShot> Shot;
		bool bRealParts = false;

		explicit FDriver(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		FKspToolsHost& Tools() const { return *Shell->GetToolsHost(); }

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
		}

		/** The widget of this name in the tools, the part windows' grids or the construction panel. */
		TSharedPtr<SWidget> Find(FName Name) const
		{
			if (const TSharedPtr<SWidget> Widget = Tools().Control(Name))
			{
				return Widget;
			}
			for (const FKspInventory& In : Tools().Containers())
			{
				if (const TSharedPtr<SKspInventoryGrid> Grid = Tools().PartGrid(In.PartId))
				{
					if (const TSharedPtr<SWidget> Widget = Grid->Control(Name))
					{
						return Widget;
					}
				}
			}
			return Tools().ConstructionGrid() && Tools().Construction().bOpen ? Tools().ConstructionGrid()->Control(Name) : nullptr;
		}

		bool Point(FName Name)
		{
			Stage.Draw();
			const TSharedPtr<SWidget> Widget = Find(Name);
			if (!T.TestTrue(FString::Printf(TEXT("the widget %s is there"), *Name.ToString()), Widget.IsValid()))
			{
				return false;
			}
			const FVector2D At = FStage::Centre(*Widget);
			Stage.Move(At);
			Step(2);
			Stage.Draw();
			return true;
		}

		/** A real click: the pointer onto the widget, the button down and up. */
		bool Click(FName Name, bool bAlt = false)
		{
			if (!Point(Name))
			{
				return false;
			}
			Stage.Down(bAlt);
			Stage.Up(bAlt);
			Step(3);
			return true;
		}

		/** A drag: down on one widget, moved, up on another. */
		bool Drag(FName From, FName To, bool bAlt = false)
		{
			if (!Point(From))
			{
				return false;
			}
			Stage.Down(bAlt);
			Step(3);
			if (!Point(To))
			{
				return false;
			}
			Stage.Up(bAlt);
			Step(3);
			return true;
		}

		void ClickAt(const FVector2D& Place)
		{
			Stage.Draw();
			Stage.Move(Place);
			Stage.Down();
			Stage.Up();
			Step(3);
		}

		FString Text(const TCHAR* Tag)
		{
			Stage.Draw();
			TMap<FName, FString> All;
			Texts(*Stage.Screen, All);
			return All.FindRef(FName(Tag));
		}

		const FKspInventory* Container(uint32 PartId, const FString& Kerbal) const
		{
			return Tools().Containers().FindByPredicate([&](const FKspInventory& I) { return I.PartId == PartId && I.Kerbal == Kerbal; });
		}

		/** Core's answer now, not the host's copy. */
		TArray<FKspInventory> Core() const
		{
			TArray<FKspInventory> Out;
			FKspTools::Inventories(Sim(), Out);
			return Out;
		}

		static FName Slot(const FKspInventory& In, int32 N) { return SKspInventoryGrid::SlotName(TEXT("slot"), { In.PartId, In.Kerbal, N }); }

		static int32 SlotOf(const FKspInventory& In, const TCHAR* Part)
		{
			return In.Slots.IndexOfByPredicate([Part](const FKspInventorySlot& S) { return S.PartName == Part; });
		}
		static int32 Empty(const FKspInventory& In, int32 After = -1)
		{
			for (int32 I = After + 1; I < In.Slots.Num(); ++I)
			{
				if (In.Slots[I].PartName.IsEmpty())
				{
					return I;
				}
			}
			return INDEX_NONE;
		}

		/** The player's camera into a brush behind the next picture. */
		void Picture(const TCHAR* Name, const FVector* Eye = nullptr, const FRotator* Look = nullptr)
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			// the part pictures are captured a few a frame, and only once their shaders exist
			UKspSceneDirector* Director = World.World->GetSubsystem<UKspSceneDirector>();
			for (const double From = FPlatformTime::Seconds(); FPlatformTime::Seconds() - From < 30.0;)
			{
				if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
				Step(2);
				const bool bEditor = Director && Director->GetEditor() && Director->GetEditor()->Icons().Pending() > 0;
				if (!bEditor && Tools().PartIcons().Pending() == 0)
				{
					break;
				}
			}
			Stage.Draw();
			FSlateBrush Brush;
			TStrongObjectPtr<UTexture2D> Keep;
			if (Shell->GetCamera())
			{
				if (!Shot)
				{
					Shot = MakeUnique<FKspShot>(World.World);
				}
				const AKspCamera* Player = Shell->GetCamera();
				const bool bMap = Sim().Camera().bValid && Sim().Camera().bMapValid;
				Shot->Take(World.World, Eye ? *Eye : Player->GetActorLocation(), Look ? *Look : Player->GetActorRotation(),
					bMap ? double(AKspCamera::MapVerticalFov) : double(Sim().Camera().VerticalFov));
				Keep.Reset(Texture(Shot->TakeFinal()));
				Brush.SetResourceObject(Keep.Get());
				Brush.ImageSize = FVector2D(ViewSize);
			}
			const TArray<TSharedPtr<SWidget>> Layers = Stage.Layers();
			Stage.Screen->ClearChildren();
			Stage.Held.Reset();
			const TSharedRef<SOverlay> All = SNew(SOverlay);
			for (const TSharedPtr<SWidget>& Widget : Layers)
			{
				if (Widget)
				{
					All->AddSlot()[Widget.ToSharedRef()];
				}
			}
			Render(T, All, Name, Keep ? &Brush : nullptr);
			All->ClearChildren();
			Stage.Draw();
		}
	};

	/** A flight of Kerbal X on the pad, with the flight screen's widgets on the stage. */
	struct FFlight : FDriver
	{
		FString Save, QuickSave;

		using FDriver::FDriver;
		~FFlight() { Shell->StopSim(); }

		void UseStage()
		{
			Stage.Layers = [this]()
			{
				TArray<TSharedPtr<SWidget>> Out;
				if (const TSharedPtr<SKspMapView> Map = Shell->GetMapView(); Map && Shell->GetSim()->Camera().bMapValid)
				{
					Out.Add(Map);
				}
				Out.Add(Shell->GetHud());
				Out.Add(Tools().Catcher());
				for (uint32 Id : Shell->GetPartWindow()->GetOpenParts())
				{
					Out.Add(Shell->GetPartWindow()->GetWindow(Id));
				}
				Out.Add(Tools().Layer());
				Out.Add(Tools().Cursor());
				return Out;
			};
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, FVector2D::ZeroVector, true, Tools().IsPointerOver(), float(Clock));
				return true;
			};
		}

		bool Start(const TCHAR* InSave, const TCHAR* Craft = nullptr)
		{
			Save = InSave;
			const FKspGameConfig Game = Config(InSave, bRealParts);
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Game) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			QuickSave = FPaths::Combine(Game.SavesDir, Save, TEXT("quicksave.sfs"));
			IFileManager::Get().DeleteDirectory(*Game.SavesDir, false, true);
			FString Error;
			if (!Shell->StartSandboxFlight(Game, Save, Craft ? FPaths::Combine(FPaths::GetPath(KerbalX()), Craft) : KerbalX(), TEXT("LaunchPad"), Error))
			{
				T.AddError(Error);
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			UseStage();
			Step(150);
			return T.TestTrue(TEXT("the tools are there"), Shell->GetSim() && Tools().Layer().IsValid());
		}

		void Tap(const FKey& Key)
		{
			Shell->GetInputDevice()->KeyDown(Key);
			Step(2);
			Shell->GetInputDevice()->KeyUp(Key);
			Step(2);
		}
	};
}
using namespace KspToolsTest;

#define KSP_TOOLS_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, \
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** The maneuver tool: refused on the pad, then in a 200 km orbit the Mun chosen with the mouse, the node made and the warp to it. */
KSP_TOOLS_TEST(FKspToolsTransferTest, "KspUe5.Tools.Transfer")
bool FKspToolsTransferTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		return true;
	}
	FFlight F(*this);
	// a craft without launch clamps: their part keeps the vessel "landed" wherever the save puts it
	if (!F.Start(TEXT("tools_transfer"), TEXT("Kerbal 1.craft")))
	{
		return false;
	}
	const auto View = [&F]() { FKspTransferView Out; FKspTools::Transfer(F.Sim(), Out); return Out; };
	TestTrue(TEXT("available in a sandbox game"), View().bAvailable);
	TestFalse(TEXT("closed"), View().bOpen);
	F.Click("tool_transfer");
	F.Step(10);
	if (!TestTrue(TEXT("the button opens core's tool"), View().bOpen))
	{
		return false;
	}
	TestTrue(TEXT("on the pad there is no transfer"), View().bErrorState);
	TestEqual(TEXT("and the window says so"), F.Text(TEXT("tm_error")), View().ErrorText);
	F.Picture(TEXT("00_transfer_pad"));
	F.Click("close");
	TestFalse(TEXT("closed again"), View().bOpen);

	// the same ship in a circular 200 km orbit of Kerbin
	F.Tap(EKeys::F5);
	F.Step(5);
	FString Text;
	if (!TestTrue(TEXT("the quicksave"), FFileHelper::LoadFileToString(Text, *F.QuickSave)))
	{
		return false;
	}
	const TMap<FString, FString> Vessel = { { TEXT("sit"), TEXT("ORBITING") }, { TEXT("landed"), TEXT("False") }, { TEXT("landedAt"), TEXT("") },
		{ TEXT("displaylandedAt"), TEXT("") } };
	const TMap<FString, FString> Orbit = { { TEXT("SMA"), TEXT("800000") }, { TEXT("ECC"), TEXT("0") }, { TEXT("INC"), TEXT("0") }, { TEXT("LPE"), TEXT("0") },
		{ TEXT("LAN"), TEXT("0") }, { TEXT("MNA"), TEXT("0") }, { TEXT("REF"), TEXT("1") } };
	if (!TestTrue(TEXT("the orbit"), FFileHelper::SaveStringToFile(KspTestSave::EditFirstVessel(Text, Vessel, Orbit), *F.QuickSave) &&
			FKspSceneFlow::ResumeQuickSave(*F.Shell->MutableSim(), F.Save)))
	{
		return false;
	}
	F.Step(150);
	TestTrue(TEXT("in orbit"), F.Sim().ActiveVessel() && F.Sim().ActiveVessel()->Altitude > 150000.0);
	F.Click("tool_transfer");
	F.Step(10);
	if (!TestTrue(TEXT("open in orbit"), View().bOpen && !View().bErrorState))
	{
		return false;
	}
	F.Click("windows_tab");
	for (const FKspTransferTarget& Target : View().Targets)
	{
		if (Target.Label.Contains(TEXT("Duna")))
		{
			TestEqual(TEXT("the window list's start time"), F.Text(*FString::Printf(TEXT("tm_window_%d"), Target.BodyId)), Target.WindowStart);
		}
	}
	F.Picture(TEXT("01_transfer_windows"));
	F.Click("windows_tab");

	int32 Mun = -1;
	for (const FKspTransferTarget& Target : View().Targets)
	{
		Mun = Target.Label.EndsWith(TEXT("Mun")) ? Target.BodyId : Mun;
	}
	F.Click("target_dropdown");
	F.Picture(TEXT("02_transfer_targets"));
	F.Click(FName(*FString::Printf(TEXT("target_%d"), Mun)));
	TestEqual(TEXT("core searches for the chosen body"), View().TargetBody, Mun);
	for (int32 I = 0; I < 3000 && View().bRunning; ++I)
	{
		F.Step(10);
	}
	F.Step(5);
	const FKspTransferView Result = View();
	if (!TestEqual(TEXT("the search completes"), Result.State, KspTransferState::Complete))
	{
		return false;
	}
	TestTrue(TEXT("a Hohmann from 200 km to the Mun"), Result.DepartureDv > 750.0 && Result.DepartureDv < 900.0);
	TestEqual(TEXT("the delta-v shown is core's"), F.Text(TEXT("tm_dv")), Result.DepartureDvText);
	TestEqual(TEXT("the departure shown is core's"), F.Text(TEXT("tm_departure")), Result.DepartureText);
	TestEqual(TEXT("the duration"), F.Text(TEXT("tm_duration")), Result.DurationText);
	F.Picture(TEXT("03_transfer_mun"));
	F.Click("time_offset");
	TestEqual(TEXT("from now"), F.Text(TEXT("tm_time")), View().DepartureOffsetText);
	F.Click("time_secs");
	TestTrue(TEXT("in seconds"), F.Text(TEXT("tm_time")).EndsWith(TEXT("s")));
	F.Click("time_long");
	F.Click("time_ut");

	F.Click("create");
	F.Step(10);
	if (View().Question != 0)
	{
		F.Click("question_ok");
		F.Step(10);
	}
	TestTrue(TEXT("Create: core has the node"), View().bNodeCreated);
	F.Tap(EKeys::M);
	F.Step(60);
	F.Picture(TEXT("04_transfer_map_node"));
	F.Tap(EKeys::M);
	F.Step(30);

	const double Departure = View().DepartureUt;
	const double Before = View().TimeToDeparture;
	F.Click("warp");
	for (int32 I = 0; I < 1000 && View().TimeToDeparture > 200.0; ++I)
	{
		F.Step(5);
	}
	for (int32 I = 0; I < 400; ++I)
	{
		F.Step(1);
	}
	const double Left = View().TimeToDeparture;
	TestTrue(FString::Printf(TEXT("warped to the window: %.0f s before, %.0f s left"), Before, Left), Left > 0.0 && Left < 200.0 && View().DepartureUt == Departure);
	return true;
}

/**
 * The inventories: in the VAB the pod's and the seats' grids filled from the part list, a stack split and thrown away; the launched craft's
 * grids with drag and drop and click-carry, then a kerbal outside takes the lamp, puts it on the ground and picks it up again.
 */
KSP_TOOLS_TEST(FKspToolsInventoryTest, "KspUe5.Tools.Inventory")
bool FKspToolsInventoryTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		return true;
	}
	FDriver F(*this);
	UKspSceneDirector* Director = F.World.World->GetSubsystem<UKspSceneDirector>();
	FKspShellSession Session;
	Session.Config = Config(TEXT("tools_inventory"), F.bRealParts);
	Session.Craft = KerbalX();
	Session.SaveName = TEXT("tools_inventory");
	IFileManager::Get().DeleteDirectory(*Session.Config.SavesDir, false, true);
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Session.Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	F.Shell->PresentOverride = true;
	F.Shell->FixedFrameDt = 0.02;
	F.Shell->PointerOverride = FVector2D(800.0, 450.0);
	FString Error;
	if (!Director->Start(Session, Error))
	{
		AddError(Error);
		return false;
	}
	const auto Pump = [&](const TCHAR* What, TFunctionRef<bool()> Done, int32 Limit = 1500)
	{
		for (int32 I = 0; I < Limit; ++I)
		{
			if (Done())
			{
				return true;
			}
			// the loading screen waits for the new scene's shaders, which a test that only ticks its world does not collect
			if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
			F.Step();
		}
		AddError(FString::Printf(TEXT("%s: not reached"), What));
		return false;
	};
	if (!TestTrue(TEXT("the editor starts"), Director->StartEditor(1)) ||
		!Pump(TEXT("the VAB"), [&] { return Director->GetState() == EKspShellState::Editor && Director->GetEditor() && Director->GetEditor()->View().bValid; }))
	{
		return false;
	}
	FKspEditorScreen& Editor = *Director->GetEditor();
	TestTrue(TEXT("Kerbal X loads"), FKspEditor::LoadCraft(*F.Shell->MutableSim(), KerbalX(), false));
	F.Step(60);
	const FKspEditorPart* PodPart = Editor.View().Parts.FindByPredicate([](const FKspEditorPart& P) { return P.Name == TEXT("mk1-3pod"); });
	if (!TestNotNull(TEXT("the pod"), PodPart))
	{
		return false;
	}
	const uint32 EditorPod = PodPart->Id;
	const FKspPartState* State = F.Sim().Parts().FindByPredicate([EditorPod](const FKspPartState& P) { return P.Id == EditorPod; });
	if (!TestNotNull(TEXT("its place"), State))
	{
		return false;
	}
	F.Stage.Layers = [&Editor]() { return TArray<TSharedPtr<SWidget>>{ Editor.Widget() }; };

	// a short right click on the pod: its window with the grids
	{
		const FKspSceneCamera& Camera = Editor.Camera();
		const FVector Local = Camera.Rotation.UnrotateVector(State->Position - Camera.Position);
		const double Tangent = FMath::Tan(FMath::DegreesToRadians(double(Camera.VerticalFov)) * 0.5);
		const double Aspect = 16.0 / 9.0;
		F.Shell->PointerOverride = FVector2D((Local.Y / (Local.X * Tangent * Aspect) + 1.0) * 0.5 * 1280.0, (1.0 - Local.Z / (Local.X * Tangent)) * 0.5 * 720.0);
		F.Step(4);
		F.Shell->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
		F.Step(2);
		F.Shell->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
		F.Step(5);
		F.Shell->PointerOverride = FVector2D(1100.0, 600.0);
		F.Step(2);
	}
	if (!TestEqual(TEXT("the pod's window"), Editor.PartWindowId(), EditorPod) ||
		!TestTrue(TEXT("with inventory grids"), F.Tools().PartGrid(EditorPod).IsValid()))
	{
		return false;
	}
	TArray<FKspInventory> All = F.Core();
	TArray<FString> Kerbals;
	for (const FKspInventory& In : All)
	{
		if (In.PartId == EditorPod && !In.Kerbal.IsEmpty())
		{
			Kerbals.Add(In.Kerbal);
		}
	}
	const FKspInventory* PodIn = F.Container(EditorPod, FString());
	if (!TestNotNull(TEXT("the pod's own inventory"), PodIn) || !TestEqual(TEXT("and the three seats'"), Kerbals.Num(), 3))
	{
		return false;
	}
	const FKspInventory Pod = *PodIn;

	// the cargo tab of the part list
	const FKspEditorUiData& Data = Editor.UiData();
	const FKspEditorCategory* Cargo = Data.Categories.FindByPredicate([](const FKspEditorCategory& C) { return C.Title.Contains(TEXT("Cargo")) || C.Name.Contains(TEXT("Cargo")); });
	if (!TestNotNull(TEXT("the cargo category"), Cargo))
	{
		return false;
	}
	TestTrue(TEXT("its tab"), Editor.Widget()->Press(FName(*FString::Printf(TEXT("cat_%d_%d"), Cargo->Group, Cargo->Index))));
	F.Step(20);
	const auto Take = [&](const TCHAR* Part)
	{
		TestTrue(FString::Printf(TEXT("the list's %s"), Part), Editor.Widget()->Press(FName(*(FString(TEXT("icon_")) + Part))));
		F.Step(5);
		return TestTrue(TEXT("the editor holds it"), Editor.View().bHeld);
	};
	const auto Count = [&](const FString& Kerbal, const TCHAR* Part)
	{
		int32 N = 0;
		for (const FKspInventory& In : F.Core())
		{
			if (In.PartId == EditorPod && In.Kerbal == Kerbal)
			{
				for (const FKspInventorySlot& S : In.Slots)
				{
					N += S.PartName == Part ? S.Quantity : 0;
				}
			}
		}
		return N;
	};

	const int32 LampSlot = FDriver::Empty(Pod);
	if (!TestTrue(TEXT("an empty slot"), LampSlot != INDEX_NONE) || !Take(TEXT("groundLight1")))
	{
		return false;
	}
	F.Click(FDriver::Slot(Pod, LampSlot));
	TestEqual(TEXT("a click into a slot: the lamp is in the pod"), Count(FString(), TEXT("groundLight1")), 1);
	TestFalse(TEXT("the editor let go"), Editor.View().bHeld);
	TestFalse(TEXT("nothing is carried"), F.Tools().Held().bHeld);

	const int32 KitSlot = FDriver::Empty(Pod, LampSlot);
	if (!TestTrue(TEXT("another empty slot"), KitSlot != INDEX_NONE) || !Take(TEXT("evaRepairKit")))
	{
		return false;
	}
	F.Click(FDriver::Slot(Pod, KitSlot), true);   // Alt: the stack is filled
	const int32 Full = Count(FString(), TEXT("evaRepairKit"));
	TestTrue(FString::Printf(TEXT("a filled stack (%d)"), Full), Full > 1);
	TestEqual(TEXT("its count on the slot"), F.Text(*SKspInventoryGrid::SlotName(TEXT("qty"), { Pod.PartId, Pod.Kerbal, KitSlot }).ToString()),
		FString::FromInt(Full));

	// split: one of the stack to another slot
	const int32 OtherSlot = FDriver::Empty(Pod, KitSlot);
	F.Click(FDriver::Slot(Pod, KitSlot));
	TestTrue(TEXT("one is carried"), F.Tools().Held().bHeld && F.Tools().Held().Quantity == 1);
	F.Point(FDriver::Slot(Pod, OtherSlot));
	TestEqual(TEXT("the carried kit at the pointer"), F.Tools().Held().PartName, FString(TEXT("evaRepairKit")));
	F.Picture(TEXT("10_vab_split_carrying"));
	F.Click(FDriver::Slot(Pod, OtherSlot));
	TestFalse(TEXT("put down"), F.Tools().Held().bHeld);
	All = F.Core();
	const FKspInventory* After = All.FindByPredicate([&](const FKspInventory& I) { return I.PartId == EditorPod && I.Kerbal.IsEmpty(); });
	TestTrue(TEXT("two stacks"), After && After->Slots[KitSlot].Quantity == Full - 1 && After->Slots[OtherSlot].Quantity == 1);

	// throw away: carried, then a click beside everything: between the part list and the part's window
	F.Click(FDriver::Slot(Pod, OtherSlot));
	TestTrue(TEXT("carried again"), F.Tools().Held().bHeld);
	F.ClickAt(FVector2D(550.0, 300.0));
	TestFalse(TEXT("thrown away"), F.Tools().Held().bHeld);
	TestEqual(TEXT("one kit less"), Count(FString(), TEXT("evaRepairKit")), Full - 1);
	F.Picture(TEXT("11_vab_pod_window"));

	// drag and drop into the first kerbal's pockets and back
	const FKspInventory* FirstIn = F.Container(EditorPod, Kerbals[0]);
	if (!TestNotNull(TEXT("the first kerbal's"), FirstIn))
	{
		return false;
	}
	const FKspInventory First = *FirstIn;
	const int32 Pocket = FDriver::Empty(First);
	if (Pocket != INDEX_NONE)
	{
		F.Drag(FDriver::Slot(Pod, KitSlot), FDriver::Slot(First, Pocket), true);
		TestEqual(TEXT("dragged to the kerbal"), Count(Kerbals[0], TEXT("evaRepairKit")), Full - 1);
		F.Drag(FDriver::Slot(First, Pocket), FDriver::Slot(Pod, KitSlot), true);
		TestEqual(TEXT("and back"), Count(FString(), TEXT("evaRepairKit")), Full - 1);
	}

	// ---- launch ------------------------------------------------------------------------------------------------------------
	F.Stage.Layers = []() { return TArray<TSharedPtr<SWidget>>(); };
	F.Stage.Draw();
	TestTrue(TEXT("launch"), Editor.Widget()->Press("launch"));
	F.Step(10);
	if (Director->GetEditor() && Director->GetEditor()->Dialog().bOpen)
	{
		Director->GetEditor()->Widget()->Press("dialog_proceed");
	}
	if (!Pump(TEXT("the flight"), [&] { return Director->GetState() == EKspShellState::Flight && F.Shell->GetSim() && F.Shell->GetToolsHost() && F.Tools().Layer(); }, 3000))
	{
		return false;
	}
	F.Stage.Layers = [&F]()
	{
		TArray<TSharedPtr<SWidget>> Out{ F.Shell->GetHud(), F.Tools().Catcher() };
		for (uint32 Id : F.Shell->GetPartWindow()->GetOpenParts())
		{
			Out.Add(F.Shell->GetPartWindow()->GetWindow(Id));
		}
		Out.Add(F.Tools().Layer());
		Out.Add(F.Tools().Cursor());
		return Out;
	};
	F.Shell->PointerOverride = FVector2D(800.0, 450.0);
	F.Step(200);
	All = F.Core();
	const FKspInventory* FlightPod = All.FindByPredicate([](const FKspInventory& I) { return I.Kerbal.IsEmpty() && I.PartName == TEXT("mk1-3pod"); });
	if (!TestNotNull(TEXT("the launched pod's inventory"), FlightPod))
	{
		return false;
	}
	const uint32 PodId = FlightPod->PartId;
	TestTrue(TEXT("holds what the VAB put in"), FDriver::SlotOf(*FlightPod, TEXT("groundLight1")) != INDEX_NONE && FDriver::SlotOf(*FlightPod, TEXT("evaRepairKit")) != INDEX_NONE);
	F.Shell->GetPartWindow()->Open(PodId, FVector2D(0.03, 0.08));
	F.Step(10);
	if (!TestTrue(TEXT("the pod's window has grids"), F.Tools().PartGrid(PodId).IsValid()))
	{
		return false;
	}
	const FKspInventory Own = *F.Container(PodId, FString());
	const int32 Lamp = FDriver::SlotOf(Own, TEXT("groundLight1"));
	const int32 Free = FDriver::Empty(Own);
	// click, move, click within the pod, with the limits shown while over the slot
	F.Click(FDriver::Slot(Own, Lamp));
	TestTrue(TEXT("flight: carried"), F.Tools().Held().bHeld);
	F.Point(FDriver::Slot(Own, Free));
	F.Picture(TEXT("12_flight_carrying"));
	F.Click(FDriver::Slot(Own, Free));
	TestEqual(TEXT("flight: moved"), FDriver::SlotOf(*F.Container(PodId, FString()), TEXT("groundLight1")), Free);
	// carried, then clicked beside everything: back where it was
	F.Click(FDriver::Slot(Own, Free));
	F.ClickAt(FVector2D(900.0, 200.0));
	TestFalse(TEXT("returned"), F.Tools().Held().bHeld);
	TestEqual(TEXT("to its slot"), FDriver::SlotOf(*F.Container(PodId, FString()), TEXT("groundLight1")), Free);
	F.Picture(TEXT("13_flight_pod_window"));
	F.Shell->GetPartWindow()->Close();
	F.Step(5);

	// ---- outside ---------------------------------------------------------------------------------------------------------------
	TArray<FKspEvaCrew> Crew;
	FKspEva::ReadCrew(F.Sim(), PodId, Crew);
	const TSharedPtr<SKspFlightPanels> Panels = F.Shell->GetPanelsHost()->GetWidget();
	if (!TestTrue(TEXT("a crew"), Crew.Num() > 0 && Panels.IsValid()) ||
		!TestTrue(TEXT("the EVA button"), Panels->Press(FName(*FString::Printf(TEXT("eva_%u_0"), PodId)))))
	{
		return false;
	}
	int32 KerbalId = 0;
	const auto Eva = [&]() { FKspEvaState Out; FKspEva::ReadState(F.Sim(), KerbalId, Out); return Out; };
	const auto Fsm = [&](const TCHAR* Want, const FKey& Key, int32 Limit)
	{
		if (Key.IsValid())
		{
			F.Shell->GetInputDevice()->KeyDown(Key);
		}
		for (int32 I = 0; I < Limit && Eva().FsmState != Want; ++I)
		{
			F.Step();
		}
		if (Key.IsValid())
		{
			F.Shell->GetInputDevice()->KeyUp(Key);
		}
		return TestEqual(FString::Printf(TEXT("the kerbal: %s"), Want), Eva().FsmState, FString(Want));
	};
	if (!Pump(TEXT("the kerbal outside"), [&] { const FKspVesselState* V = F.Sim().ActiveVessel(); KerbalId = V ? V->Id : 0; return V && V->VesselType == KspVesselType::Eva; }) ||
		!Fsm(TEXT("Ladder (Idle)"), EKeys::Invalid, 300))
	{
		return false;
	}
	F.Step(10);

	// at the hatch the pod is in reach: the construction panel, and the lamp dragged into the kerbal's pockets
	F.Click("tool_construction");
	F.Step(10);
	if (!TestTrue(TEXT("core's construction panel is open"), F.Tools().Construction().bOpen) || !TestTrue(TEXT("with a mass limit"), F.Tools().Construction().MassLimit > 0.0))
	{
		return false;
	}
	All = F.Core();
	const FKspInventory* Mine = All.FindByPredicate([](const FKspInventory& I) { return I.Kerbal.IsEmpty() && (I.Flags & KspInventory::ActiveVessel) != 0; });
	const FKspInventory* Theirs = All.FindByPredicate([PodId](const FKspInventory& I) { return I.PartId == PodId && I.Kerbal.IsEmpty(); });
	if (!TestNotNull(TEXT("the kerbal's inventory"), Mine) || !TestNotNull(TEXT("the pod in reach"), Theirs) ||
		!TestTrue(TEXT("in reach"), (Theirs->Flags & KspInventory::InReach) != 0))
	{
		return false;
	}
	const FKspInventory Kerbal = *Mine;
	TestFalse(TEXT("the kerbal outside has a name"), Kerbal.Title.IsEmpty());
	F.Picture(TEXT("14_construction_panel"));
	// a kerbal has two pockets, both taken at the start: the parachute goes into the pod
	int32 Pocket2 = FDriver::Empty(Kerbal);
	if (Pocket2 == INDEX_NONE)
	{
		const int32 Spare = FDriver::Empty(*Theirs);
		if (!TestTrue(TEXT("room in the pod"), Spare != INDEX_NONE))
		{
			return false;
		}
		F.Drag(FDriver::Slot(Kerbal, 0), FDriver::Slot(*Theirs, Spare));
		F.Step(5);
		Pocket2 = 0;
	}
	if (!TestTrue(TEXT("a free pocket"), Pocket2 != INDEX_NONE))
	{
		return false;
	}
	F.Drag(FDriver::Slot(*Theirs, Free), FDriver::Slot(Kerbal, Pocket2));
	F.Step(5);
	// and the jetpack: with it aboard the lamp could be put down but not picked up again, too heavy to carry both
	F.Drag(FDriver::Slot(Kerbal, 1), FDriver::Slot(*Theirs, Free));
	F.Step(5);
	const FKspInventory* Now = F.Container(Kerbal.PartId, FString());
	if (!TestTrue(TEXT("the kerbal holds the lamp"), Now && FDriver::SlotOf(*Now, TEXT("groundLight1")) != INDEX_NONE))
	{
		return false;
	}
	F.Click("construction_close");
	F.Step(5);
	TestFalse(TEXT("closed"), F.Tools().Construction().bOpen);

	// down the ladder, let go, walk off and put the lamp down
	if (!Fsm(TEXT("Ladder (End Reached)"), EKeys::S, 4000))
	{
		return false;
	}
	F.Shell->GetInputDevice()->KeyDown(EKeys::SpaceBar);
	F.Step(2);
	F.Shell->GetInputDevice()->KeyUp(EKeys::SpaceBar);
	if (!Fsm(TEXT("Idle (Grounded)"), EKeys::Invalid, 900))
	{
		return false;
	}
	F.Shell->GetPartWindow()->Open(Kerbal.PartId, FVector2D(0.03, 0.08));
	F.Step(10);
	const int32 Carried = FDriver::SlotOf(*F.Container(Kerbal.PartId, FString()), TEXT("groundLight1"));
	const FName PlaceButton = SKspInventoryGrid::SlotName(TEXT("place"), { Kerbal.PartId, FString(), Carried });
	bool bCanPlace = false;
	// the launch pad is no terrain: the kerbal walks on until the ground takes the lamp
	for (int32 Way = 0; Way < 20 && !bCanPlace; ++Way)
	{
		// away from the camera's view is towards the ship: back off first, then sideways round what stands there
		const FKey Walk = Way % 5 == 4 ? EKeys::D : EKeys::S;
		F.Shell->GetInputDevice()->KeyDown(Walk);
		F.Step(250);
		F.Shell->GetInputDevice()->KeyUp(Walk);
		// a fall off the pad leaves him lying: no failure, he gets up
		for (int32 I = 0; I < 900 && Eva().FsmState != TEXT("Idle (Grounded)"); ++I)
		{
			F.Step();
		}
		F.Step(30);
		if (!F.Click(PlaceButton))
		{
			return false;
		}
		for (int32 I = 0; I < 100 && !F.Tools().Placement().bReady; ++I)
		{
			F.Step();
		}
		F.Step(10);
		bCanPlace = F.Tools().Placement().bOk;
		AddInfo(FString::Printf(TEXT("walk %d: ghost %d, placeable %d, altitude %.1f, %s"), Way, F.Tools().Placement().bReady, bCanPlace,
			F.Sim().ActiveVessel() ? F.Sim().ActiveVessel()->Altitude : 0.0, *Eva().FsmState));
		if (Way == 0)
		{
			F.Picture(TEXT("15_placing_first"));
		}
		if (!bCanPlace)
		{
			F.Click("place_cancel");
			F.Step(100);
		}
	}
	if (!TestTrue(TEXT("a place for the lamp"), bCanPlace))
	{
		return false;
	}
	TestTrue(TEXT("the ghost is there"), F.Tools().Placement().bReady);
	TestEqual(TEXT("the panel says so"), F.Text(TEXT("placement_state")), FString(TEXT("The part can be placed here")));
	F.Picture(TEXT("16_placing_valid"));
	// the lamp lies under the panels as the player's camera sees it: a close look from beside it
	const auto CloseUp = [&](const TCHAR* Name, const FVector& At)
	{
		const AKspCamera* Player = F.Shell->GetCamera();
		const FVector Up = Player->GetActorUpVector();
		const FVector Back = FVector::VectorPlaneProject(Player->GetActorForwardVector(), Up).GetSafeNormal();
		const FVector Eye = At - Back * 200.0 + Up * 150.0 + Player->GetActorRightVector() * 170.0;
		const FRotator Look = FRotationMatrix::MakeFromXZ(At - Eye, Up).Rotator();
		F.Picture(Name, &Eye, &Look);
	};
	const FVector LampAt = F.Shell->GetAnchor().ToWorld(F.Tools().Placement().Position);
	CloseUp(TEXT("16b_ghost_close"), LampAt);
	// the craft about, without the asteroids and comets the game brings up on its own
	const auto Craft = [&F]()
	{
		int32 N = 0;
		for (const FKspVesselState& V : F.Sim().Vessels())
		{
			N += V.VesselType != KspVesselType::SpaceObject ? 1 : 0;
		}
		return N;
	};
	const int32 Vessels = Craft();
	// core's own key: the jump key puts it down
	F.Shell->GetInputDevice()->KeyDown(EKeys::SpaceBar);
	F.Step(2);
	F.Shell->GetInputDevice()->KeyUp(EKeys::SpaceBar);
	F.Step(200);
	// a part just put down weighs tons until it has settled (ModuleCargoPart.cs:202): no kerbal can lift it before then
	F.Step(800);
	TestFalse(TEXT("the placement is over"), F.Tools().Placement().bReady);
	TestEqual(TEXT("the lamp is its own vessel"), Craft(), Vessels + 1);
	TestEqual(TEXT("and gone from the pockets"), FDriver::SlotOf(*F.Container(Kerbal.PartId, FString()), TEXT("groundLight1")), int32(INDEX_NONE));
	F.Shell->GetPartWindow()->Close();
	F.Step(10);
	F.Picture(TEXT("17_placed"));
	CloseUp(TEXT("17b_placed_close"), LampAt);

	// picked up again with its window's Retrieve button
	bool bRetrieved = false;
	for (const FKspPartState& Part : TArray<FKspPartState>(F.Sim().Parts()))
	{
		TArray<FKspPartWindowItem> Items;
		F.Shell->MutableSim()->ReadPartWindow(Part.Id, Items);
		const FKspPartWindowItem* Retrieve = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("RetrievePart"); });
		if (Retrieve)
		{
			const int32 Module = Retrieve->ModuleIndex;
			F.Shell->GetPartWindow()->Open(Part.Id, FVector2D(0.6, 0.2));
			F.Step(10);
			const TSharedPtr<SKspPartWindow> Window = F.Shell->GetPartWindow()->GetWindow(Part.Id);
			const TSharedPtr<SWidget> Button = Window ? Window->Control(FName(*FString::Printf(TEXT("event_%d_RetrievePart"), Module))) : nullptr;
			if (Button)
			{
				F.Stage.Draw();
				F.Stage.Move(FStage::Centre(*Button));
				F.Picture(TEXT("18_retrieve"));
				F.Stage.Draw();
				F.Stage.Move(FStage::Centre(*Button));
				F.Step(3);
				F.Stage.Down();
				F.Stage.Up();
				// the lamp goes at once, its vessel when the retraction is over
				F.Step(600);
				bRetrieved = true;
			}
			break;
		}
	}
	TestTrue(TEXT("a Retrieve button"), bRetrieved);
	TestEqual(TEXT("the vessel is gone"), Craft(), Vessels);
	const TArray<FKspInventory> Ending = F.Core();
	const FKspInventory* Back = Ending.FindByPredicate([&](const FKspInventory& I) { return I.PartId == Kerbal.PartId; });
	TestTrue(TEXT("and the lamp back in the pockets"), Back && FDriver::SlotOf(*Back, TEXT("groundLight1")) != INDEX_NONE);
	F.Shell->StopSim();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
