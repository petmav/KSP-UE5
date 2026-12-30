// WP-UE-41, headless: the editor on screen, on the repository's GameData mirror. A rocket is built with the mouse and keyboard as a player
// does it (clicks on the widgets' buttons, clicks and keys through the input device, the pointer set from the camera's own projection), then
// compared with core's view, undone, redone, saved, loaded, launched and reverted. Run:  Scripts\test.ps1 -Filter KspUe5.Editor
// With -Render the tests also write pictures to ue5/Saved/Editor/*.png.
#include "Engine/Texture2D.h"
#include "KspEditorHall.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspCamera.h"
#include "KspCareerShell.h"
#include "KspEditorScreen.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspPartExtras.h"
#include "KspTestSlider.h"
#include "ProceduralMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Misc/FileHelper.h"
#include "KspPartModel.h"
#include "KspSim.h"
#include "Components/StaticMeshComponent.h"
#include "Widgets/Input/SButton.h"
#include "KspInputDevice.h"
#include "KspSceneDirector.h"
#include "KspSimSubsystem.h"
#include "KspCamera.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspCareerPanels.h"
#include "KspTrainingList.h"
#include "KspTutorialHost.h"
#include "KspTutorialWindow.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspEditorTest
{
	const FIntPoint ViewSize(1280, 720);

	/** ue5/GameAssets (-KspHallAssets=): where the editor screen looks for the extracted halls. */
	FString HallAssets()
	{
		FString Art = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		FParse::Value(FCommandLine::Get(), TEXT("KspHallAssets="), Art);
		return Art;
	}

	struct FFlow
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Sim = nullptr;
		UKspSceneDirector* Director = nullptr;
		TUniquePtr<FKspShot> Shot;
		bool bUp = false;
		bool bRealGame = false;
		/** More widgets over the editor's in a picture (a lesson's window). */
		TArray<TSharedRef<SWidget>> Over;

		explicit FFlow(FAutomationTestBase& InT)
			: T(InT)
		{
			Sim = World.World->GetSubsystem<UKspSimSubsystem>();
			Director = World.World->GetSubsystem<UKspSceneDirector>();
		}

		bool Start()
		{
			FKspShellSession Session;
			// the real game's parts (their meshes and icons) where there is a game copy (-KspGameRoot), else the repository's mirror
			Session.Config = KspTestPaths::MirrorGameConfig(TEXT("editor"));
			const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
			bRealGame = FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad")));
			if (bRealGame)
			{
				Session.Config.GameRoot = Real.GameRoot;
				Session.Config.ReducedModelDir.Reset();
			}
			T.AddInfo(bRealGame ? TEXT("parts of the game copy") : TEXT("parts of the repository's mirror: no meshes"));
			Session.Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
			Session.SaveName = TEXT("editor");
			const FString Assets = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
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
			Sim->PointerOverride = FVector2D(640.0, 360.0);
			FString Error;
			if (!Director->Start(Session, Error))
			{
				T.AddError(FString::Printf(TEXT("scene director start failed: %s"), *Error));
				return false;
			}
			return true;
		}

		void Tick(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames; ++I)
			{
				World.Tick(0.02f);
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

		bool EnterEditor(int32 Facility)
		{
			return Director->StartEditor(Facility) &&
				Pump(TEXT("the editor"), [this] { return Director->GetState() == EKspShellState::Editor && Director->GetEditor() && Director->GetEditor()->View().bValid; });
		}

		/** The editor's exit leads to the space center (EditorLogic.exitEditor), its bar to the main menu. */
		bool LeaveToMainMenu()
		{
			Press(TEXT("exit"));
			if (Director->GetEditor() && Editor().Dialog().bOpen)
			{
				Press(TEXT("dialog_discard"));
			}
			return Pump(TEXT("the space center"), [this] { return Director->GetState() == EKspShellState::SpaceCenter && Director->GetCareer()->GetBarPanel(); }) &&
				T.TestTrue(TEXT("the editor screen is gone"), Director->GetEditor() == nullptr) &&
				T.TestTrue(TEXT("its main menu button"), Director->GetCareer()->Press(TEXT("menu"))) &&
				Pump(TEXT("the main menu"), [this] { return Director->GetState() == EKspShellState::MainMenu; });
		}

		FKspEditorScreen& Editor() const { return *Director->GetEditor(); }
		const FKspEditorView& View() const { return Editor().View(); }

		bool Press(const FString& Name)
		{
			const bool bOk = Editor().Widget()->Press(FName(*Name));
			T.TestTrue(FString::Printf(TEXT("button %s is there and enabled"), *Name), bOk);
			Tick(3);
			return bOk;
		}

		/** The pointer on a point of the world: the camera's own projection, viewport pixels from the top left. */
		void Aim(const FVector& Point)
		{
			const FKspSceneCamera& Camera = Editor().Camera();
			const FVector Local = Camera.Rotation.UnrotateVector(Point - Camera.Position);
			const double Tangent = FMath::Tan(FMath::DegreesToRadians(double(Camera.VerticalFov)) * 0.5);
			const double Aspect = double(ViewSize.X) / ViewSize.Y;
			Sim->PointerOverride = FVector2D((Local.Y / (Local.X * Tangent * Aspect) + 1.0) * 0.5 * ViewSize.X, (1.0 - Local.Z / (Local.X * Tangent)) * 0.5 * ViewSize.Y);
			Tick(3);
		}

		/** The button is down in two frames: KSP forgets the last drag only in the second one (Mouse.cs:50-60). */
		void Click()
		{
			Sim->GetInputDevice()->KeyDown(EKeys::LeftMouseButton);
			Tick(2);
			Sim->GetInputDevice()->KeyUp(EKeys::LeftMouseButton);
			Tick(4);
		}

		void Tap(const FKey& Key)
		{
			Sim->GetInputDevice()->KeyDown(Key);
			Tick();
			Sim->GetInputDevice()->KeyUp(Key);
			Tick(2);
		}

		const FKspPartState* State(uint32 Id) const
		{
			return Sim->GetSim()->Parts().FindByPredicate([Id](const FKspPartState& P) { return P.Id == Id; });
		}
		const FKspEditorPart* Part(uint32 Id) const
		{
			return View().Parts.FindByPredicate([Id](const FKspEditorPart& P) { return P.Id == Id; });
		}
		TArray<FString> ShipNames() const
		{
			TArray<FString> Names;
			for (const FKspEditorPart& P : View().Parts)
			{
				if (P.Flags & KspEditorPartFlag::InShip)
				{
					Names.Add(P.Name);
				}
			}
			Names.Sort();
			return Names;
		}
		int32 Count(const TCHAR* Name) const
		{
			int32 N = 0;
			for (const FString& S : ShipNames())
			{
				N += S == Name ? 1 : 0;
			}
			return N;
		}

		/** The part's icon in the list, found by going through the categories as a player would, then pressed. */
		bool PickIcon(const FString& Part)
		{
			const FName Tile(*(TEXT("icon_") + Part));
			if (!Editor().Widget()->Control(Tile))
			{
				const TArray<FKspEditorCategory> Categories = Editor().UiData().Categories;
				for (const FKspEditorCategory& C : Categories)
				{
					if (C.PartCount == 0)
					{
						continue;
					}
					Editor().Widget()->Press(FName(*FString::Printf(TEXT("cat_%d_%d"), C.Group, C.Index)));
					Tick(3);
					if (Editor().Widget()->Control(Tile))
					{
						break;
					}
				}
			}
			return Press(Tile.ToString());
		}

		/** A camera in the horizontal direction of `Yaw` degrees from the target, level with it. */
		void LookFrom(const FVector& Target, double Yaw, double DistanceM)
		{
			HoldAt(Target, Yaw, 0.0, DistanceM);
		}

		/** The view held at `DistanceM` from the target, on the horizontal side `Yaw` and `Pitch` degrees up, looking at it. */
		void HoldAt(const FVector& Target, double Yaw, double Pitch, double DistanceM)
		{
			const FVector Out = FRotator(Pitch, Yaw, 0.0).Vector();
			Editor().HoldView(Target + Out * DistanceM * 100.0, (-Out).Rotation().Quaternion());
			Tick(2);
		}

		/**
		 * Holds `Name` from the list and puts it under the node `ParentNode` of part `Parent`, with its own node `OwnNode` (both by the
		 * markers core shows). Returns the id of the part placed.
		 */
		uint32 AttachToNode(const FString& Name, uint32 Parent, const TCHAR* ParentNode, const TCHAR* OwnNode)
		{
			if (!PickIcon(Name) || !View().bHeld)
			{
				T.AddError(FString::Printf(TEXT("%s: not held after the icon's click"), *Name));
				return 0;
			}
			const uint32 Id = View().SelectedId;
			const auto Node = [this](uint32 PartId, const TCHAR* NodeId) -> const FKspEditorNode*
			{
				return View().Nodes.FindByPredicate([&](const FKspEditorNode& N) { return N.PartId == PartId && N.NodeId == NodeId; });
			};
			const FKspEditorNode* On = Node(Parent, ParentNode);
			const FKspEditorNode* Own = Node(Id, OwnNode);
			const FKspPartState* Held = State(Id);
			if (!On || !Own || !Held)
			{
				FString Seen;
				for (const FKspEditorNode& N : View().Nodes)
				{
					Seen += FString::Printf(TEXT(" %u:%s"), N.PartId, *N.NodeId);
				}
				T.AddError(FString::Printf(TEXT("%s: no node markers (%s of %u, own %s); shown:%s"), *Name, ParentNode, Parent, OwnNode, *Seen));
				return 0;
			}
			const FVector Target = On->Position - (Own->Position - Held->Position);
			LookFrom(Target, 180.0, 12.0);
			Aim(Target);
			T.TestTrue(FString::Printf(TEXT("%s: attachment possible"), *Name), View().bAttachPossible);
			T.TestEqual(FString::Printf(TEXT("%s: onto its parent"), *Name), View().AttachParentId, Parent);
			Click();
			T.TestFalse(FString::Printf(TEXT("%s: placed"), *Name), View().bHeld);
			return Id;
		}

		/**
		 * The 3D view from the editor's camera with the widgets over it, as a PNG in ue5/Saved/Editor. `Size` is the screen the widgets are laid
		 * out for; the scene behind them is rendered at 1280x720 and stretched.
		 */
		/** A picture of the flight: `Distance` metres from `At`, looking at it. */
		void FlightPicture(const TCHAR* Name, const FVector& At, double Distance, const FVector& Side = FVector::ZeroVector)
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			Tick(5);
			FlushRenderingCommands();
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			const FVector Away = !Side.IsZero() ? Side.GetSafeNormal() : Sim->GetCamera() ? (Sim->GetCamera()->GetActorLocation() - At).GetSafeNormal() : FVector::ForwardVector;
			const FVector From = At + Away * Distance * 100.0;
			Shot->Take(World.World, From, (At - From).Rotation(), 40.0);
			Shot->SavePng(FPaths::ProjectSavedDir() / TEXT("Editor") / FString::Printf(TEXT("%s.png"), Name));
		}

		void Picture(const TCHAR* Name, const FIntPoint Size = FIntPoint(1280, 720))
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			Tick(30);   // part icons are rendered a few per frame
			FlushRenderingCommands();
			const FKspSceneCamera& Camera = Editor().Camera();
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			Shot->Take(World.World, Camera.Position, Camera.Rotation.Rotator(), Camera.VerticalFov);
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("Editor");
			Shot->SavePng(Dir / TEXT("_scene.png"));
			// the view as a plain texture: a render target drawn by Slate here is gamma encoded a second time (washed out, noisy darks)
			const TArray<FColor> View = Shot->TakeFinal();
			TStrongObjectPtr<UTexture2D> Still(UTexture2D::CreateTransient(FKspShot::Width, FKspShot::Height, PF_B8G8R8A8));
			Still->SRGB = true;
			FTexture2DMipMap& Mip = Still->GetPlatformData()->Mips[0];
			FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), View.GetData(), View.Num() * sizeof(FColor));
			Mip.BulkData.Unlock();
			Still->UpdateResource();
			FlushRenderingCommands();
			static FSlateBrush Backdrop;
			Backdrop.SetResourceObject(Still.Get());
			Backdrop.ImageSize = FVector2D(Size);
			const TSharedRef<SOverlay> Screen = SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SImage).Image(&Backdrop)]
				+ SOverlay::Slot()[Editor().Widget().ToSharedRef()];
			for (const TSharedRef<SWidget>& Layer : Over)
			{
				Screen->AddSlot()[Layer];
			}
			// Slate encodes to display values itself (gamma space), so the target stores them as they are: with an sRGB target (CreateTargetFor)
			// they are encoded a second time
			FWidgetRenderer Renderer(true);
			TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
			Target->UpdateResourceImmediate(true);
			const auto Draw = [&](const TSharedRef<SWidget>& What)
			{
				for (int32 I = 0; I < 3; ++I)
				{
					Renderer.DrawWidget(Target.Get(), What, FVector2D(Size), 0.02f);
					FlushRenderingCommands();
				}
			};
			TArray<FColor> Pixels;
			// without the interface the composite is the camera's view
			if (Size == FIntPoint(FKspShot::Width, FKspShot::Height))
			{
				Draw(SNew(SImage).Image(&Backdrop));
				Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
				double Sum = 0.0;
				for (int32 I = 0; I < Pixels.Num() && I < View.Num(); ++I)
				{
					Sum += FMath::Abs(int32(Pixels[I].R) - int32(View[I].R)) + FMath::Abs(int32(Pixels[I].G) - int32(View[I].G)) +
						FMath::Abs(int32(Pixels[I].B) - int32(View[I].B));
				}
				const double Mean = Sum / FMath::Max(3 * View.Num(), 1);
				T.TestTrue(FString::Printf(TEXT("%s: the composite without the interface is the view (mean difference %.3f of 255)"), Name, Mean),
					Pixels.Num() == View.Num() && Mean < 1.5);
			}
			// painting asks for the part icons on screen; they are rendered in the frames after
			Draw(Screen);
			const double From = FPlatformTime::Seconds();
			int32 Frames = 0;
			// by time, not frames: the icons wait for shaders, whose jobs take as long as they take
			int32 CompileFrames = 0, MostJobs = 0;
			while (Editor().Icons().Pending() > 0 && FPlatformTime::Seconds() - From < 30.0)
			{
				if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
				{
					++CompileFrames;
					MostJobs = FMath::Max(MostJobs, GShaderCompilingManager->GetNumRemainingJobs());
					// what the engine's loop does every frame; the test's world tick does not, so finished jobs would never be taken up
					GShaderCompilingManager->ProcessAsyncResults(false, false);
					FPlatformProcess::Sleep(0.01f);
				}
				Tick();
				++Frames;
			}
			T.AddInfo(FString::Printf(TEXT("%s: part icons ready after %d frames, %.2f s (%d frames waiting for shaders, up to %d jobs); %d rendered, %d waiting"),
				Name, Frames, FPlatformTime::Seconds() - From, CompileFrames, MostJobs, Editor().Icons().RenderedCount(), Editor().Icons().Pending()));
			Draw(Screen);
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			const FString File = Dir / FString(Name) + TEXT(".png");
			T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y)));
			Backdrop.SetResourceObject(nullptr);
			// the screen was just painted: every label fits its button
			const TArray<FString> Cut = Editor().Widget()->CutOffLabels();
			T.TestTrue(FString::Printf(TEXT("%s: labels cut off: %s"), Name, *FString::Join(Cut, TEXT(", "))), Cut.IsEmpty());
		}

		/** The rendered part icons: nothing around the part, a part in the picture, neither black nor washed out. */
		void CheckIcons()
		{
			if (!FApp::CanEverRender() || !bRealGame)
			{
				return;
			}
			const TArray<FKspEditorIconStats> Icons = Editor().Icons().Stats();
			T.TestTrue(FString::Printf(TEXT("part icons rendered: %d"), Icons.Num()), Icons.Num() > 5);
			T.TestEqual(TEXT("no icon still waiting"), Editor().Icons().Pending(), 0);
			for (int32 I = 0; I < Icons.Num(); ++I)
			{
				const FKspEditorIconStats& S = Icons[I];
				T.TestTrue(FString::Printf(TEXT("icon %d: border alpha %d, coverage %.3f, mean brightness %.3f"), I, S.BorderAlpha, S.Coverage, S.MeanBrightness),
					S.BorderAlpha == 0 && S.Coverage > 0.005f && S.Coverage < 0.9f && S.MeanBrightness > 0.08f && S.MeanBrightness < 0.92f);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorBuildTest, "KspUe5.Editor.BuildAndLaunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspEditorBuildTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start() || !TestTrue(TEXT("main menu offers the editor"), F.Director->Press(UKspSceneDirector::OpenVab)) ||
		!F.Pump(TEXT("the editor"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().bValid; }))
	{
		return false;
	}
	F.Tick(10);
	TestEqual(TEXT("an empty VAB"), F.View().PartCount, 0);
	TestEqual(TEXT("facility"), F.View().Facility, 1);
	TestTrue(TEXT("the part list has categories"), F.Editor().UiData().Categories.Num() > 3);
	F.Picture(TEXT("01_empty"));
	F.CheckIcons();

	// ---- the rocket: pod, chute, decoupler, tank, engine by their nodes; four fins on the tank's side ----
	if (!F.PickIcon(TEXT("mk1pod.v2")))
	{
		return false;
	}
	F.Tick(5);
	TestEqual(TEXT("the pod is the first part"), F.View().PartCount, 1);
	TestFalse(TEXT("and not held"), F.View().bHeld);
	const uint32 Pod = F.View().RootId;
	if (F.View().bAngleSnap)
	{
		F.Press(TEXT("snap"));
	}
	TestFalse(TEXT("angle snap off by its button"), F.View().bAngleSnap);
	F.AttachToNode(TEXT("parachuteSingle"), Pod, TEXT("top"), TEXT("bottom"));
	const uint32 Decoupler = F.AttachToNode(TEXT("Decoupler.1"), Pod, TEXT("bottom"), TEXT("top"));
	const uint32 Tank = F.AttachToNode(TEXT("fuelTankSmall"), Decoupler, TEXT("bottom"), TEXT("top"));
	if (Tank == 0)
	{
		return false;
	}
	const uint32 Engine = F.AttachToNode(TEXT("liquidEngine3.v2"), Tank, TEXT("bottom"), TEXT("top"));

	for (int32 I = 0; I < 10 && F.View().SymmetryCount != 4; ++I)
	{
		F.Press(TEXT("symmetry"));
	}
	TestEqual(TEXT("four-fold symmetry by the button"), F.View().SymmetryCount, 4);
	F.PickIcon(TEXT("basicFin"));
	const FVector TankAt = F.State(Tank)->Position;
	bool bFins = false;
	for (const double Yaw : { 180.0, 90.0 })
	{
		F.LookFrom(TankAt - FVector(0.0, 0.0, 30.0), Yaw, 8.0);
		F.Aim(TankAt + FRotator(0.0, Yaw, 0.0).Vector() * 62.0 - FVector(0.0, 0.0, 30.0));
		if (F.View().bAttachPossible && F.View().AttachParentId == Tank && F.View().AttachMode == 1)
		{
			F.Picture(TEXT("02_fin_in_hand"));
			F.Click();
			bFins = true;
			break;
		}
	}
	TestTrue(TEXT("a fin attaches to the tank's surface"), bFins);
	TestEqual(TEXT("four fins"), F.Count(TEXT("basicFin")), 4);

	const TArray<FString> Rocket = F.ShipNames();
	const TArray<FString> Expected = { TEXT("Decoupler.1"), TEXT("basicFin"), TEXT("basicFin"), TEXT("basicFin"), TEXT("basicFin"), TEXT("fuelTankSmall"),
		TEXT("liquidEngine3.v2"), TEXT("mk1pod.v2"), TEXT("parachuteSingle") };
	TArray<FString> Wanted = Expected;
	Wanted.Sort();
	TestTrue(FString::Printf(TEXT("the craft in core: %s"), *FString::Join(Rocket, TEXT(" "))), Rocket == Wanted);
	TestEqual(TEXT("parts on screen"), F.Editor().Widget()->TextOf("ed_parts"), FString(TEXT("9 parts")));
	TestTrue(TEXT("the engine hangs below the tank"), Engine != 0 && F.State(Engine)->Position.Z < F.State(Tank)->Position.Z);
	TestTrue(TEXT("stages listed"), F.Editor().UiData().Staging.Stages.Num() >= 2);
	F.LookFrom(TankAt + FVector(0.0, 0.0, 60.0), 150.0, 9.0);
	F.Picture(TEXT("03_rocket"));
	F.Picture(TEXT("03_rocket_1440p"), FIntPoint(2560, 1440));

	// ---- undo, redo ----
	F.Press(TEXT("undo"));
	TestEqual(TEXT("undo takes the fins"), F.Count(TEXT("basicFin")), 0);
	F.Press(TEXT("redo"));
	TestTrue(TEXT("redo brings them back"), F.ShipNames() == Rocket);

	// ---- symmetry off, the tabs, save ----
	F.Press(TEXT("tab_1"));
	TestTrue(TEXT("a seat in the crew tab"), F.Editor().UiData().Seats.Num() == 1);
	F.Picture(TEXT("04_crew"));
	F.Press(TEXT("tab_2"));
	F.Picture(TEXT("05_report"));
	F.Press(TEXT("tab_0"));
	F.Editor().Act("ShipName", 0, 0, TEXT("Test Hopper"));
	F.Tick(3);
	TestEqual(TEXT("name"), F.View().ShipName, FString(TEXT("Test Hopper")));
	F.Press(TEXT("save"));
	TestFalse(TEXT("saved"), F.View().bUnsaved);

	// ---- new, then load it back through the craft list ----
	F.Press(TEXT("new"));
	TestEqual(TEXT("a new ship"), F.View().PartCount, 0);
	F.Press(TEXT("open"));
	const int32 Mine = F.Editor().Dialog().Crafts.IndexOfByPredicate([](const FKspEditorCraft& C) { return C.Name == TEXT("Test Hopper") && !C.bStock; });
	if (!TestTrue(TEXT("the craft is listed"), Mine != INDEX_NONE))
	{
		return false;
	}
	F.Picture(TEXT("06_craft_list"));
	F.Press(FString::Printf(TEXT("craft_load_%d"), Mine));
	F.Tick(5);
	TestTrue(TEXT("loaded: the same parts"), F.ShipNames() == Rocket);
	TestFalse(TEXT("dialog closed"), F.Editor().Dialog().bOpen);
	F.Picture(TEXT("07_loaded"));
	// the highlight of the part under the pointer is the part materials' rim, without an overlay
	if (F.bRealGame)
	{
		F.LookFrom(TankAt, 150.0, 9.0);
		F.Aim(TankAt);
		F.Tick(3);
		TestTrue(TEXT("the part under the pointer is highlighted"), F.Editor().Scene().HighlightedComponents() > 0);
		TestEqual(TEXT("without an overlay"), F.Editor().Scene().OverlaidComponents(), 0);
		F.Picture(TEXT("07_highlight"));
	}

	// ---- launch, stage, revert ----
	F.Press(TEXT("launch"));
	for (int32 I = 0; I < 6 && F.Director->GetState() == EKspShellState::Editor && F.Editor().Dialog().bOpen; ++I)
	{
		AddInfo(FString::Printf(TEXT("pre-flight: %s"), *F.Editor().Dialog().Title));
		F.Press(TEXT("dialog_proceed"));
	}
	if (!F.Pump(TEXT("the flight"), [&F] { return F.Director->GetState() == EKspShellState::Flight; }))
	{
		return false;
	}
	TestTrue(TEXT("the editor screen is gone"), F.Director->GetEditor() == nullptr);
	TestTrue(TEXT("the sim's view is the flight's"), F.Sim->SceneView == nullptr);
	F.Sim->PointerOverride.Reset();
	F.Tick(100);
	TestTrue(TEXT("the vessel is on the pad"), F.Sim->GetSim()->Parts().Num() >= 9);
	F.Tap(EKeys::SpaceBar);
	F.Tick(150);
	F.Tap(EKeys::Escape);
	if (!F.Pump(TEXT("the pause menu"), [&F] { return F.Director->GetPauseDialog() == EKspPauseDialog::Menu; }))
	{
		return false;
	}
	F.Director->Press(UKspSceneDirector::Revert);
	F.Tick(2);
	if (!TestTrue(TEXT("revert to the VAB is offered"), F.Director->Press(UKspSceneDirector::RevertToEditor)) ||
		!F.Pump(TEXT("back in the VAB"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().bValid; }))
	{
		return false;
	}
	F.Tick(10);
	TestTrue(TEXT("the craft is back"), F.ShipNames() == Rocket);

	// ---- leave ----
	F.Sim->PointerOverride = FVector2D(640.0, 360.0);
	F.LeaveToMainMenu();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorStockTest, "KspUe5.Editor.StockCraft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspEditorStockTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start())
	{
		return false;
	}
	// an old craft file: its old part names count as their replacements
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	if (!TestTrue(TEXT("open the editor on a craft"), F.Director->StartEditor(1, Craft)) ||
		!F.Pump(TEXT("the editor"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().PartCount > 0; }))
	{
		return false;
	}
	F.Tick(20);
	TestTrue(TEXT("a whole rocket"), F.View().PartCount > 3);
	TestTrue(TEXT("part actors and staging"), F.Sim->GetSim()->Parts().Num() == F.View().Parts.Num() && F.Editor().UiData().Staging.Stages.Num() >= 2);
	TestEqual(TEXT("parts on screen"), F.Editor().Widget()->TextOf("ed_parts").Left(2), FString::FromInt(F.View().PartCount).Left(2));
	F.Picture(TEXT("08_stock_craft"));
	// picking a part up again and putting it back with undo
	const int32 Parts = F.View().PartCount;
	F.Press(TEXT("mode_2"));
	TestEqual(TEXT("rotate tool"), F.View().Mode, 2);
	F.Press(TEXT("mode_0"));
	TestEqual(TEXT("place tool"), F.View().Mode, 0);
	TestEqual(TEXT("nothing lost"), F.View().PartCount, Parts);

	// the list's search and the tooltip's data, then the other building
	F.Editor().Act("Search", 0, 0, TEXT("tank"));
	F.Tick(5);
	TestTrue(TEXT("the search finds tanks"), F.Editor().Widget()->ShownParts().Num() > 0);
	F.Picture(TEXT("09_search"));
	F.Editor().Act("Search", 0, 0, FString());
	const FString Plane = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("SPH"), TEXT("Aeris 3A.craft"));
	if (!F.bRealGame)
	{
		return true;
	}
	if (!F.LeaveToMainMenu() ||
		!TestTrue(TEXT("open the SPH on a craft"), F.Director->StartEditor(2, Plane)) ||
		!F.Pump(TEXT("the SPH"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().PartCount > 0; }))
	{
		return false;
	}
	F.Tick(20);
	TestEqual(TEXT("facility"), F.View().Facility, 2);
	F.Picture(TEXT("10_sph"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorFeaturesTest, "KspUe5.Editor.Features",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// The part window's amounts and variants, the action groups, the subassemblies and the craft list's numbers
bool FKspEditorFeaturesTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start() || !TestTrue(TEXT("main menu offers the editor"), F.Director->Press(UKspSceneDirector::OpenVab)) ||
		!F.Pump(TEXT("the editor"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().bValid; }) ||
		!F.PickIcon(TEXT("mk1pod.v2")))
	{
		return false;
	}
	F.Tick(5);
	const uint32 Pod = F.View().RootId;
	if (F.View().bAngleSnap)
	{
		F.Press(TEXT("snap"));
	}
	const uint32 Decoupler = F.AttachToNode(TEXT("Decoupler.1"), Pod, TEXT("bottom"), TEXT("top"));
	const uint32 Tank = F.AttachToNode(TEXT("fuelTankSmall"), Decoupler, TEXT("bottom"), TEXT("top"));
	if (Tank == 0)
	{
		return false;
	}
	const auto LookAtTank = [&F, Tank]
	{
		const FVector At = F.State(Tank)->Position;
		F.LookFrom(At, 180.0, 9.0);
		F.Aim(At);
	};

	// ---- the tank's window: amounts and variants ----
	LookAtTank();
	TestEqual(TEXT("the pointer is on the tank"), F.View().HoveredId, Tank);
	F.Sim->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
	F.Tick(2);
	F.Sim->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
	F.Tick(4);
	if (!TestEqual(TEXT("its window opens"), F.Editor().PartWindowId(), Tank))
	{
		return false;
	}
	const TSharedPtr<SKspPartWindow> Window = F.Editor().PartWindow();
	const double Full = F.View().Mass;
	TestTrue(TEXT("an amount slider"), Window->SetAmount(TEXT("LiquidFuel"), 0.5));
	F.Tick(4);
	TArray<FKspPartResourceRow> Rows;
	F.Sim->MutableSim()->ReadPartResources(Tank, Rows);
	const FKspPartResourceRow* Fuel = Rows.FindByPredicate([](const FKspPartResourceRow& R) { return R.Name == TEXT("LiquidFuel"); });
	TestTrue(TEXT("half the liquid fuel"), Fuel && FMath::IsNearlyEqual(Fuel->Amount, Fuel->MaxAmount * 0.5, 1.0e-6));
	TestTrue(TEXT("and a lighter ship"), F.View().Mass < Full);
	TArray<FKspEditorVariant> Variants;
	FKspEditor::Variants(*F.Sim->MutableSim(), Tank, Variants);
	const int32 Other = Variants.IndexOfByPredicate([](const FKspEditorVariant& V) { return !V.bSelected; });
	if (TestTrue(FString::Printf(TEXT("the tank has variants: %d"), Variants.Num()), Other != INDEX_NONE))
	{
		const TSharedPtr<SWidget> Choice = Window->Control(FName(*FString::Printf(TEXT("variant_%d"), Variants[Other].Index)));
		if (TestTrue(TEXT("its button"), Choice.IsValid()))
		{
			StaticCastSharedPtr<SButton>(Choice)->SimulateClick();
			F.Tick(5);
			const int32 Chosen = Variants[Other].Index;
			FKspEditor::Variants(*F.Sim->MutableSim(), Tank, Variants);
			TestTrue(TEXT("the other variant is selected"), Variants.ContainsByPredicate([Chosen](const FKspEditorVariant& V) { return V.Index == Chosen && V.bSelected; }));
		}
	}
	F.Picture(TEXT("11_window"));

	// ---- action groups ----
	F.Press(TEXT("actions"));
	TestEqual(TEXT("core's action screen"), F.View().Screen, KspEditorScreen::Actions);
	TestTrue(TEXT("the groups"), F.Editor().UiData().Actions.Groups.Num() > 10);
	LookAtTank();
	// the decoupler: it has an action
	F.Aim(F.State(Decoupler)->Position);
	TestEqual(TEXT("the pointer is on the decoupler"), F.View().HoveredId, Decoupler);
	F.Click();
	TestTrue(TEXT("a click selects it"), F.Editor().UiData().Actions.Selected.Contains(Decoupler));
	const FKspEditorActionGroup* Custom = F.Editor().UiData().Actions.Groups.FindByPredicate([](const FKspEditorActionGroup& G) { return G.Type == 0 && G.Name == TEXT("Custom01"); });
	const FKspEditorActionItem* Offered = F.Editor().UiData().Actions.OfParts.FindByPredicate([](const FKspEditorActionItem& I) { return I.Kind == 1; });
	if (!TestTrue(TEXT("a custom group and an action of the part"), Custom && Offered))
	{
		return false;
	}
	const FString Action = Offered->Name;
	const int32 Module = Offered->ModuleIndex;
	F.Press(FString::Printf(TEXT("ag_%d_%d"), Custom->Type, Custom->Group));
	F.Press(FString::Printf(TEXT("aga_%u_%d_%s"), Decoupler, Module, *Action));
	const auto InGroup = [&F, &Action, Decoupler]
	{
		return F.Editor().UiData().Actions.InGroup.ContainsByPredicate([&](const FKspEditorActionItem& I) { return I.Kind == 1 && I.PartId == Decoupler && I.Name == Action; });
	};
	TestTrue(TEXT("the action is in the group"), InGroup());
	F.Picture(TEXT("12_action_groups"));
	F.Press(FString::Printf(TEXT("agr_%u_%d_%s"), Decoupler, Module, *Action));
	TestFalse(TEXT("and out again"), InGroup());
	F.Press(TEXT("actions"));
	TestEqual(TEXT("back on the parts screen"), F.View().Screen, KspEditorScreen::Parts);

	// ---- a held part goes when the part list is clicked ----
	TestTrue(TEXT("a fin is picked from the list"), F.PickIcon(TEXT("basicFin")) && F.View().bHeld);
	F.Press(TEXT("list_drop"));
	TestFalse(TEXT("the list takes it"), F.View().bHeld);

	// ---- subassemblies: pick the tank up, save it, take it from the list, delete the entry ----
	const int32 Parts = F.View().PartCount;
	LookAtTank();
	F.Click();
	if (!TestTrue(TEXT("the tank is picked up"), F.View().bHeld))
	{
		return false;
	}
	F.Press(TEXT("tab_3"));
	F.Editor().Act("SubSave", 0, 0, TEXT("Test Branch"));
	F.Tick(3);
	const auto Entry = [&F] { return F.Editor().UiData().Subassemblies.IndexOfByPredicate([](const FKspEditorCraft& C) { return C.Name == TEXT("Test Branch"); }); };
	if (!TestTrue(TEXT("it is listed"), Entry() != INDEX_NONE))
	{
		return false;
	}
	F.Editor().Act("ListClick", 0, 0, FString());
	F.Tick(3);
	TestFalse(TEXT("the held one is deleted on the list"), F.View().bHeld);
	F.Press(FString::Printf(TEXT("sub_load_%d"), Entry()));
	TestTrue(TEXT("taken from the list"), F.View().bHeld);
	F.Picture(TEXT("13_subassemblies"));
	F.Editor().Act("ListClick", 0, 0, FString());
	F.Tick(3);
	F.Press(FString::Printf(TEXT("sub_delete_%d"), Entry()));
	F.Press(TEXT("dialog_sub_delete"));
	TestEqual(TEXT("and gone"), Entry(), int32(INDEX_NONE));
	TestTrue(TEXT("the branch left the ship"), F.View().PartCount < Parts);

	// ---- the craft list's numbers and what a row says ----
	F.Press(TEXT("tab_0"));
	F.Press(TEXT("open"));
	const TArray<FKspEditorCraft>& Crafts = F.Editor().Dialog().Crafts;
	int32 Whole = 0;
	for (const FKspEditorCraft& C : Crafts)
	{
		if (!F.bRealGame || !C.bStock)
		{
			continue;
		}
		if (C.bCanLaunch)
		{
			++Whole;
			TestTrue(FString::Printf(TEXT("%s: cost %.0f, mass %.2f t, can be loaded"), *C.Name, C.TotalCost, C.TotalMass), C.TotalCost > 0.0 && C.TotalMass > 0.0 && C.bCanLoad);
		}
		else   // parts of a mod: core counts neither their cost nor their mass; the row has to say what is missing
		{
			TestTrue(FString::Printf(TEXT("%s: says why it cannot be launched"), *C.Name), !C.Warning.IsEmpty() && !C.Details.IsEmpty());
		}
	}
	TestTrue(FString::Printf(TEXT("%d stock craft of this building can be launched"), Whole), !F.bRealGame || Whole >= 20);
	if (!Crafts.IsEmpty())
	{
		F.Press(TEXT("craft_row_0"));
		F.Picture(TEXT("14_craft_list"));
	}
	F.Press(TEXT("dialog_cancel"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorHallBuildTest, "KspUe5.Editor.HallBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspEditorHallBuildTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	const FString Assets = HallAssets();
	if (!FKspEditorHall::Available(Assets))
	{
		AddWarning(FString::Printf(TEXT("no editor_halls in %s (ue5/Tools/extract_editor_halls.py, or -KspHallAssets=): nothing checked"), *Assets));
		return true;
	}
	FKspTestWorld World;
	FKspEditorHall Hall;
	// every level of both buildings, then back to the first: building replaces the hall before it
	for (const int32 Facility : { 1, 2 })
	{
		for (int32 Level = 0; Level < 3; ++Level)
		{
			const FString What = FString::Printf(TEXT("%s level %d"), Facility == 2 ? TEXT("SPH") : TEXT("VAB"), Level);
			if (!TestTrue(What + TEXT(": built"), Hall.Build(World.World, Assets, Facility, Level)))
			{
				return false;
			}
			const FKspEditorHall::FStats& S = Hall.GetStats();
			AddInfo(Hall.DescribeStats());
			TestEqual(What + TEXT(": level"), S.Level, Level);
			TestTrue(What + TEXT(": drawn"), Hall.GetActor() && S.Renderers > 10 && S.Components > 10 && S.Sections >= S.Components);
			TestTrue(What + TEXT(": lit"), S.SceneLights > 0 && S.ShipLights > 0 && S.LightmappedRenderers > 0);
			TestEqual(What + TEXT(": missing meshes"), S.MissingMeshes, 0);
			TestEqual(What + TEXT(": missing materials"), S.MissingMaterials, 0);
			TestEqual(What + TEXT(": missing textures"), S.MissingTextures, 0);
			TestEqual(What + TEXT(": unknown shaders"), S.UnknownShaders.Num(), 0);
			TestEqual(What + TEXT(": the sky's faces"), S.SkyFaces, 6);
			TestTrue(What + TEXT(": the shadow receiver just above the floor"), S.ShadowHeight > 0.0 && S.ShadowHeight < 100.0);
		}
	}
	TestTrue(TEXT("the VAB again"), Hall.Build(World.World, Assets, 1, -1) && Hall.GetStats().Level == 2);
	const TWeakObjectPtr<const AActor> Actor = Hall.GetActor();
	Hall.Destroy();
	TestFalse(TEXT("destroyed"), Hall.IsBuilt());
	TestTrue(TEXT("its actor is gone"), !Actor.IsValid() || Actor->IsActorBeingDestroyed());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorHallScreenTest, "KspUe5.Editor.HallScreen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspEditorHallScreenTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start())
	{
		return false;
	}
	const bool bExtracted = FKspEditorHall::Available(HallAssets());
	if (!bExtracted)
	{
		AddWarning(TEXT("no editor_halls: the grey hall"));
	}
	for (const int32 Facility : { 1, 2 })
	{
		const bool bSph = Facility == 2;
		const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), bSph ? TEXT("SPH") : TEXT("VAB"),
			bSph ? TEXT("Aeris 3A.craft") : F.bRealGame ? TEXT("Kerbal X.craft") : TEXT("Jumping Flea.craft"));
		// the mirror has no parts for the plane: an empty hangar
		if (!TestTrue(TEXT("open the editor"), F.Director->StartEditor(Facility, bSph && !F.bRealGame ? FString() : Craft)) ||
			!F.Pump(TEXT("the editor"), [&F, Facility] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() &&
				F.Director->GetEditor()->View().bValid && F.Director->GetEditor()->View().Facility == Facility; }))
		{
			return false;
		}
		F.Tick(20);
		TestEqual(TEXT("the game's hall where it is extracted"), F.Editor().Interior().IsBuilt(), bExtracted);
		TestEqual(TEXT("the grey hall only without it"), F.Editor().Scene().GetHall() == nullptr, bExtracted);
		if (bExtracted)
		{
			TestEqual(TEXT("sandbox: the highest level"), F.Editor().Interior().GetStats().Level, 2);
		}
		F.Picture(bSph ? TEXT("20_hall_sph") : TEXT("20_hall_vab"));
		const FVector Target(0.0, 0.0, 1000.0);
		for (const double Yaw : { 0.0, 180.0 })
		{
			F.HoldAt(Target, Yaw, 11.0, 30.0);
			F.Tick(10);
			F.Picture(*FString::Printf(TEXT("21_hall_%s_%.0f"), bSph ? TEXT("sph") : TEXT("vab"), Yaw));
		}
		F.Editor().ReleaseView();
		if (Facility == 1 && !F.LeaveToMainMenu())
		{
			return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorCameraInputTest, "KspUe5.Editor.Camera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

/** WP-UE-61: core's VABCamera, SPHCamera and SpaceCenterCamera2 move the views from the keys and the mouse. */
bool FKspEditorCameraInputTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start())
	{
		return false;
	}
	const auto Drag = [&F](const FKey& Button, const FVector2D& PerFrame, int32 Frames)
	{
		F.Sim->GetInputDevice()->KeyDown(Button);
		for (int32 I = 0; I < Frames; ++I)
		{
			F.Sim->GetInputDevice()->MouseMoved(PerFrame);
			F.Tick();
		}
		F.Sim->GetInputDevice()->KeyUp(Button);
		F.Tick(60);
	};
	const auto Wheel = [&F](float Notches)
	{
		F.Sim->GetInputDevice()->MouseWheel(Notches);
		F.Tick(60);
	};
	const auto Hold = [&F](const FKey& Key, int32 Frames)
	{
		F.Sim->GetInputDevice()->KeyDown(Key);
		F.Tick(Frames);
		F.Sim->GetInputDevice()->KeyUp(Key);
		F.Tick(60);
	};
	for (const int32 Facility : { 1, 2 })
	{
		const bool bSph = Facility == 2;
		const FString What = bSph ? TEXT("SPH") : TEXT("VAB");
		// with a craft: an empty editor holds the camera controls until a root part is placed (EditorLogic.cs:1255)
		const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"),
			F.bRealGame ? TEXT("Kerbal X.craft") : TEXT("Jumping Flea.craft"));
		if (!TestTrue(What + TEXT(": open"), F.Director->StartEditor(Facility, Craft)) ||
			!F.Pump(TEXT("the editor"), [&F, Facility] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() &&
				F.Director->GetEditor()->View().bValid && F.Director->GetEditor()->View().Facility == Facility && F.Director->GetEditor()->Camera().bValid; }))
		{
			return false;
		}
		F.Tick(60);
		const auto Now = [&F] { return F.Editor().Camera(); };
		FKspSceneCamera Before = Now();
		TestEqual(What + TEXT(": core's camera"), Before.Kind, Facility);
		Drag(EKeys::RightMouseButton, FVector2D(10.0, 0.0), 20);
		TestTrue(What + TEXT(": the right button orbits"), !FMath::IsNearlyEqual(Now().HeadingDegrees, Before.HeadingDegrees, 5.0f));
		Before = Now();
		Wheel(3.0f);
		if (bSph)
		{
			// (the hangar's camera starts at its longest distance)
			TestTrue(What + TEXT(": the wheel zooms in"), Now().Distance < Before.Distance - 0.5f);
		}
		else
		{
			TestTrue(What + TEXT(": the wheel moves up"), Now().Position.Z > Before.Position.Z + 20.0);
		}
		Before = Now();
		Hold(EKeys::Up, 20);
		TestTrue(What + TEXT(": the up key tilts"), Now().PitchDegrees > Before.PitchDegrees + 5.0f);
		Before = Now();
		Hold(EKeys::Add, 30);
		Hold(EKeys::Subtract, 10);
		TestTrue(What + TEXT(": the zoom keys"), !FMath::IsNearlyEqual(Now().Distance, Before.Distance, 0.5f));
		F.Picture(bSph ? TEXT("22_camera_sph") : TEXT("22_camera_vab"));

		// picking under core's camera: the pointer on the root part's middle hovers it
		const FKspEditorPart* Root = F.View().Parts.FindByPredicate([](const FKspEditorPart& P) { return (P.Flags & KspEditorPartFlag::InShip) != 0; });
		const FKspPartState* State = Root ? F.State(Root->Id) : nullptr;
		if (TestNotNull(What + TEXT(": a part"), State))
		{
			F.Aim(State->Position);
			TestTrue(What + TEXT(": the pointer on a part hovers one"), F.View().HoveredId != 0);
			const uint32 Picked = F.View().HoveredId;
			F.Click();
			TestTrue(What + TEXT(": the click picks it up"), F.View().bHeld && Picked != 0);
			const FVector HeldAt = F.State(F.View().SelectedId) ? F.State(F.View().SelectedId)->Position : FVector::ZeroVector;
			F.Sim->PointerOverride = F.Sim->PointerOverride.GetValue() + FVector2D(120.0, 0.0);
			F.Tick(5);
			TestTrue(What + TEXT(": the held part follows the pointer"),
				F.State(F.View().SelectedId) && !F.State(F.View().SelectedId)->Position.Equals(HeldAt, 10.0));
			F.Tap(EKeys::Delete);
		}
		F.Sim->PointerOverride = FVector2D(640.0, 360.0);
		F.Tick(5);
		if (Facility == 1 && !F.LeaveToMainMenu())
		{
			return false;
		}
	}

	// the space center: SpaceCenterCamera2
	F.Press(TEXT("exit"));
	if (F.Director->GetEditor() && F.Editor().Dialog().bOpen)
	{
		F.Press(TEXT("dialog_discard"));
	}
	if (!F.Pump(TEXT("the space center"), [&F] { return F.Director->GetState() == EKspShellState::SpaceCenter; }))
	{
		return false;
	}
	F.Tick(60);
	const auto Center = [&F] { return F.Sim->GetSim()->SceneCamera(); };
	FKspSceneCamera Before = Center();
	if (!TestTrue(TEXT("space center: core's camera"), Before.bValid && Before.Kind == 3))
	{
		return false;
	}
	Drag(EKeys::RightMouseButton, FVector2D(10.0, 0.0), 20);
	TestTrue(TEXT("space center: the right button turns"), !FMath::IsNearlyEqual(Center().HeadingDegrees, Before.HeadingDegrees, 5.0f));
	Before = Center();
	Wheel(1.0f);
	TestTrue(TEXT("space center: the wheel zooms in"), Center().Distance < Before.Distance - 1.0f);
	Before = Center();
	Hold(EKeys::W, 30);
	TestTrue(TEXT("space center: W moves the view"), FVector::Dist(Center().Position, Before.Position) > 500.0);
	if (const AKspCamera* Shown = F.Sim->GetCamera())
	{
		TestTrue(TEXT("space center: the view is core's"), Shown->GetActorQuat().Equals(Center().Rotation, 1e-3));
		if (FApp::CanEverRender())
		{
			if (!F.Shot)
			{
				F.Shot = MakeUnique<FKspShot>(F.World.World);
			}
			F.Shot->Take(F.World.World, Shown->GetActorLocation(), Shown->GetActorRotation(), Center().VerticalFov);
			F.Shot->SavePng(FPaths::ProjectSavedDir() / TEXT("Editor") / TEXT("23_camera_space_center.png"));
		}
	}
	else
	{
		AddWarning(TEXT("no extracted assets: the space center draws nothing"));
	}
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

// WP-UE-62: the variant chosen with the part window's buttons changes the drawn part, in the editor and after the launch
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorVariantsTest, "KspUe5.Editor.Variants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspEditorVariantsTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start() || !TestTrue(TEXT("main menu offers the editor"), F.Director->Press(UKspSceneDirector::OpenVab)) ||
		!F.Pump(TEXT("the editor"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().bValid; }))
	{
		return false;
	}
	if (!F.bRealGame)
	{
		AddInfo(TEXT("no game copy: the mirror has no meshes, nothing to see"));
		return true;
	}
	if (!F.PickIcon(TEXT("mk1pod.v2")))
	{
		return false;
	}
	F.Tick(5);
	const uint32 Pod = F.View().RootId;
	if (F.View().bAngleSnap)
	{
		F.Press(TEXT("snap"));
	}
	// an engine with shroud variants, a tank with textured ones
	const uint32 Decoupler = F.AttachToNode(TEXT("Decoupler.1"), Pod, TEXT("bottom"), TEXT("top"));
	const uint32 Tank = Decoupler ? F.AttachToNode(TEXT("fuelTankSmall"), Decoupler, TEXT("bottom"), TEXT("top")) : 0;
	const uint32 Engine = Tank ? F.AttachToNode(TEXT("liquidEngineMini.v2"), Tank, TEXT("bottom"), TEXT("top")) : 0;
	if (Engine == 0)
	{
		return false;
	}
	// what the part's meshes wear and which nodes are drawn, as one string
	const auto Drawn = [&F](uint32 Part)
	{
		FString Out;
		const FKspPartInstance* Instance = F.Sim->GetPartInstance(Part);
		if (!Instance)
		{
			return Out;
		}
		for (int32 N = 0; N < Instance->Nodes.Num(); ++N)
		{
			if (const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Instance->Nodes[N].Get()))
			{
				Out += FString::Printf(TEXT("|%d:%d"), N, int32(Mesh->GetVisibleFlag()));
				for (int32 M = 0; M < Mesh->GetNumMaterials(); ++M)
				{
					// the variant's or the template's: a module's colour (the glow) is a copy on top of it
					Out += TEXT(",") + GetNameSafe(Instance->Base(N, M));
				}
			}
		}
		return Out;
	};
	const auto Choose = [this, &F, &Drawn](uint32 Part, const TCHAR* Label)
	{
		const FVector At = F.State(Part)->Position;
		F.LookFrom(At, 180.0, 9.0);
		F.Aim(At);
		F.Sim->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
		F.Tick(2);
		F.Sim->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
		F.Tick(4);
		if (!TestEqual(TEXT("the part's window opens"), F.Editor().PartWindowId(), Part))
		{
			return;
		}
		TArray<FKspEditorVariant> Variants;
		FKspEditor::Variants(*F.Sim->MutableSim(), Part, Variants);
		TestTrue(FString::Printf(TEXT("%s has variants: %d"), Label, Variants.Num()), Variants.Num() > 1);
		TArray<FString> Looks;
		for (const FKspEditorVariant& Variant : Variants)
		{
			const TSharedPtr<SKspPartWindow> Window = F.Editor().PartWindow();
			const TSharedPtr<SWidget> Button = Window ? Window->Control(FName(*FString::Printf(TEXT("variant_%d"), Variant.Index))) : nullptr;
			if (!TestTrue(TEXT("the variant's button"), Button.IsValid()))
			{
				return;
			}
			StaticCastSharedPtr<SButton>(Button)->SimulateClick();
			F.Tick(5);
			const FKspPartInstance* Instance = F.Sim->GetPartInstance(Part);
			TestEqual(TEXT("the drawn part has the variant"), Instance ? Instance->Variant : -2, Variant.Index);
			F.Aim(F.State(Part)->Position + FVector(0.0, 0.0, 500.0));   // no highlight in the picture
			Looks.AddUnique(Drawn(Part));
			F.Picture(*FString::Printf(TEXT("variant_%s_%d_%s"), Label, Variant.Index, *Variant.Name));
		}
		TestEqual(FString::Printf(TEXT("%s: every variant looks different"), Label), Looks.Num(), Variants.Num());
	};
	Choose(Tank, TEXT("tank"));
	Choose(Engine, TEXT("engine"));
	const FString TankLook = Drawn(Tank), EngineLook = Drawn(Engine);

	// ---- the launch ----
	F.Press(TEXT("launch"));
	if (!F.Pump(TEXT("the flight"), [&F] { return F.Director->GetState() == EKspShellState::Flight; }, 3000))
	{
		return false;
	}
	F.Tick(150);
	int32 Varied = 0;
	for (const FKspPartVariant& Shown : F.Sim->GetSim()->PartVariants())
	{
		const FKspPartInstance* Instance = F.Sim->GetPartInstance(Shown.PartId);
		TestEqual(TEXT("in flight the drawn part has the variant"), Instance ? Instance->Variant : -2, Shown.Variant);
		++Varied;
	}
	AddInfo(FString::Printf(TEXT("parts with variants in flight: %d"), Varied));
	TestTrue(TEXT("parts with variants in flight"), Varied >= 2);
	TArray<FString> Flying;
	for (const FKspPartState& Part : F.Sim->GetSim()->Parts())
	{
		Flying.Add(Drawn(Part.Id));
	}
	TestTrue(TEXT("the tank flies as it was built"), Flying.Contains(TankLook));
	if (!TestTrue(TEXT("the engine flies as it was built"), Flying.Contains(EngineLook)))
	{
		AddInfo(TEXT("built ") + EngineLook);
		for (const FString& Look : Flying)
		{
			AddInfo(TEXT("flies ") + Look);
		}
	}
	for (const FKspPartState& Part : F.Sim->GetSim()->Parts())
	{
		if (Drawn(Part.Id) == TankLook)
		{
			F.FlightPicture(TEXT("variant_flight"), F.Sim->GetPartInstance(Part.Id)->Root->GetComponentLocation(), 14.0);
			break;
		}
	}
	// ---- the engine's glow (OPEN-WORK row 26): its animation's colour curves, as core samples them ----
	uint32 Burning = 0;
	for (const FKspPartState& Part : F.Sim->GetSim()->Parts())
	{
		if (FKspGame::ModelName(Part.ModelId) == TEXT("liquidEngineMini.v2"))
		{
			Burning = Part.Id;
		}
	}
	const auto Glow = [&F, Burning]
	{
		float Most = 0.0f;
		for (const FKspMaterialColor& Color : F.Sim->GetSim()->MaterialColors())
		{
			if (Color.PartId == Burning && Color.Property == TEXT("_EmissiveColor"))
			{
				Most = FMath::Max(Most, Color.Color.R);
			}
		}
		return Most;
	};
	const float Cold = Glow();
	TArray<FKspPartWindowItem> Items;
	F.Sim->GetSim()->ReadPartWindow(Burning, Items);
	const FKspPartWindowItem* Activate = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("Activate"); });
	if (!TestNotNull(TEXT("the engine can be activated"), Activate))
	{
		return false;
	}
	FKspPartWindowHost& Host = *F.Sim->GetPartWindow();
	Host.Open(Burning, FVector2D(0.3, 0.3));
	F.Tick(2);
	const TSharedPtr<SWidget> Start = Host.GetWindow()->Control(FName(*FString::Printf(TEXT("event_%d_Activate"), Activate->ModuleIndex)));
	if (!TestTrue(TEXT("the activate button"), Start.IsValid()))
	{
		return false;
	}
	StaticCastSharedPtr<SButton>(Start)->SimulateClick();
	F.Tick(3);
	Host.Close();
	F.Sim->GetInputDevice()->KeyDown(EKeys::Z);
	F.Tick(1);
	F.Sim->GetInputDevice()->KeyUp(EKeys::Z);
	F.Tick(1500);   // SparkEmissive answers slowly (responseSpeed 0.001)
	AddInfo(FString::Printf(TEXT("glow of the engine: %g cold, %g at full throttle, %d coloured meshes"), Cold, Glow(), F.Sim->GetPartExtras()->NumColoured()));
	{
		F.Sim->GetSim()->ReadPartWindow(Burning, Items);
		FString State;
		for (const FKspPartWindowItem& Item : Items)
		{
			State += Item.Name + TEXT("=") + Item.ValueText + TEXT("; ");
		}
		for (const FKspMaterialColor& Color : F.Sim->GetSim()->MaterialColors())
		{
			State += FString::Printf(TEXT("[%u:%d %s %g %g %g]"), Color.PartId, Color.Node, *Color.Property.ToString(), Color.Color.R, Color.Color.G, Color.Color.B);
		}
		AddInfo(FString::Printf(TEXT("glow state %u: %s"), Burning, *State));
	}
	TestTrue(TEXT("the running engine glows"), Glow() > Cold + 0.05f);
	TestTrue(TEXT("the glow reaches a material"), F.Sim->GetPartExtras()->NumColoured() > 0);
	if (F.Sim->GetPartInstance(Burning))
	{
		const UE::Math::TTransform<double> Frame = F.Sim->GetPartInstance(Burning)->Root->GetComponentTransform();
		const FVector Up = Frame.GetUnitAxis(EAxis::Z);
		const FVector Side = FVector::VectorPlaneProject(F.Sim->GetCamera()->GetActorLocation() - Frame.GetLocation(), Up).GetSafeNormal();
		F.FlightPicture(TEXT("glow_spark"), Frame.GetLocation(), 4.0, Side + Up * 0.1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspFlightDebrisTest, "KspUe5.Editor.Debris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspFlightDebrisTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start() || !TestTrue(TEXT("main menu offers the editor"), F.Director->Press(UKspSceneDirector::OpenVab)) ||
		!F.Pump(TEXT("the editor"), [&F] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.Director->GetEditor()->View().bValid; }))
	{
		return false;
	}
	if (!F.bRealGame)
	{
		AddInfo(TEXT("no game copy: the mirror has no meshes, nothing to see"));
		return true;
	}
	if (!F.PickIcon(TEXT("mk1pod.v2")))
	{
		return false;
	}
	F.Tick(5);
	const uint32 Pod = F.View().RootId;
	if (F.View().bAngleSnap)
	{
		F.Press(TEXT("snap"));
	}
	// the one engine of the stock parts whose shrouds are thrown off by hand (isFairing = False)
	const uint32 Stack = F.AttachToNode(TEXT("Decoupler.1"), Pod, TEXT("bottom"), TEXT("top"));
	const uint32 Fuel = Stack ? F.AttachToNode(TEXT("fuelTankSmall"), Stack, TEXT("bottom"), TEXT("top")) : 0;
	const uint32 Engine = Fuel ? F.AttachToNode(TEXT("nuclearEngine"), Fuel, TEXT("bottom"), TEXT("top")) : 0;
	if (Engine != 0 && F.AttachToNode(TEXT("Decoupler.1"), Engine, TEXT("bottom"), TEXT("top")) == 0)
	{
		return false;
	}
	if (Engine == 0)
	{
		return false;
	}
	F.Press(TEXT("launch"));
	if (!F.Pump(TEXT("the flight"), [&F] { return F.Director->GetState() == EKspShellState::Flight; }, 3000))
	{
		return false;
	}
	F.Tick(200);
	TestEqual(TEXT("nothing has come off yet"), F.Sim->GetDebrisActors().Num(), 0);
	uint32 Flying = 0;
	for (const FKspPartState& Part : F.Sim->GetSim()->Parts())
	{
		if (FKspGame::ModelName(Part.ModelId) == TEXT("nuclearEngine"))
		{
			Flying = Part.Id;
		}
	}
	if (!TestTrue(TEXT("the engine flies"), Flying != 0))
	{
		return false;
	}
	// the two buttons of the engine's part window
	TArray<FKspPartWindowItem> Items;
	F.Sim->GetSim()->ReadPartWindow(Flying, Items);
	FKspPartWindowHost& Host = *F.Sim->GetPartWindow();
	Host.Open(Flying, FVector2D(0.3, 0.3));
	F.Tick(2);
	int32 Pressed = 0;
	for (const FKspPartWindowItem& Item : Items)
	{
		if (Item.Name != TEXT("Jettison"))
		{
			continue;
		}
		const TSharedPtr<SWidget> Button = Host.GetWindow()->Control(FName(*FString::Printf(TEXT("event_%d_Jettison"), Item.ModuleIndex)));
		if (TestTrue(TEXT("the jettison button"), Button.IsValid()))
		{
			StaticCastSharedPtr<SButton>(Button)->SimulateClick();
			F.Tick(2);
			++Pressed;
		}
	}
	TestEqual(TEXT("one button a shroud"), Pressed, 2);
	FString After;
	F.Sim->GetSim()->ReadPartWindow(Flying, Items);
	for (const FKspPartWindowItem& Item : Items)
	{
		After += Item.Name + TEXT(" ");
	}
	AddInfo(FString::Printf(TEXT("after the buttons: %d pieces in core, window %s"), F.Sim->GetSim()->Debris().Num(), *After));
	TestEqual(TEXT("two pieces are drawn"), F.Sim->GetDebrisActors().Num(), 2);
	TArray<FVector> From;
	for (const TPair<uint32, TObjectPtr<AActor>>& Pair : F.Sim->GetDebrisActors())
	{
		TestTrue(TEXT("a piece has a mesh"), Pair.Value->FindComponentByClass<UStaticMeshComponent>() != nullptr);
		From.Add(Pair.Value->GetActorLocation() - F.Sim->GetPartInstance(Flying)->Root->GetComponentLocation());
	}
	Host.Close();
	F.Tick(20);
	{
		const FVector EngineAt = F.Sim->GetPartInstance(Flying)->Root->GetComponentLocation();
		for (const TPair<uint32, TObjectPtr<AActor>>& Pair : F.Sim->GetDebrisActors())
		{
			FVector Origin, Extent;
			Pair.Value->GetActorBounds(false, Origin, Extent);
			const FVector Up = F.Sim->GetPartInstance(Flying)->Root->GetUpVector();
			AddInfo(FString::Printf(TEXT("glow piece %u: at %s from the engine, middle %s, half size %s, %g cm up"), Pair.Key, *(Pair.Value->GetActorLocation() - EngineAt).ToString(),
				*(Origin - EngineAt).ToString(), *Extent.ToString(), FVector::DotProduct(Origin - EngineAt, Up)));
		}
	}
	F.FlightPicture(TEXT("debris_shrouds"), F.Sim->GetPartInstance(Flying)->Root->GetComponentLocation(), 14.0);
	{
		// from the side the pieces lie on, nearly level with the pad
		const UE::Math::TTransform<double> Frame = F.Sim->GetPartInstance(Flying)->Root->GetComponentTransform();
		FVector Toward = FVector::ZeroVector;
		for (const TPair<uint32, TObjectPtr<AActor>>& Pair : F.Sim->GetDebrisActors())
		{
			Toward += Pair.Value->GetActorLocation() - Frame.GetLocation();
		}
		const FVector Up = Frame.GetUnitAxis(EAxis::Z);
		Toward = FVector::VectorPlaneProject(Toward, Up).GetSafeNormal();
		F.FlightPicture(TEXT("debris_side"), Frame.GetLocation() - Up, 9.0, Toward + Up * 0.35);
	}
	F.Tick(60);
	int32 Index = 0;
	for (const TPair<uint32, TObjectPtr<AActor>>& Pair : F.Sim->GetDebrisActors())
	{
		TestTrue(TEXT("the piece has moved away from the engine"),
			From.IsValidIndex(Index) && FVector::Dist(From[Index], Pair.Value->GetActorLocation() - F.Sim->GetPartInstance(Flying)->Root->GetComponentLocation()) > 50.0);
		++Index;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEditorExtrasTest, "KspUe5.Editor.Extras",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// WP-UE-62 (OPEN-WORK row 18): a lamp's switch and colour sliders, and a closed fairing, in the editor
bool FKspEditorExtrasTest::RunTest(const FString&)
{
	using namespace KspEditorTest;
	FFlow F(*this);
	if (!F.Start())
	{
		return false;
	}
	if (!F.bRealGame)
	{
		AddInfo(TEXT("no game copy: no stock craft, no meshes"));
		return true;
	}
	const FString GameRoot = UKspSimSubsystem::DefaultGameConfig().GameRoot;
	// Crater Crawler with the game's current Illuminator Mk1 (it has the colour picker) for its old spotlights
	const FString Craft = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("editorextras"), TEXT("illuminator.craft")));
	FString Text;
	if (!TestTrue(TEXT("the craft"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(GameRoot, TEXT("Ships"), TEXT("SPH"), TEXT("Crater Crawler.craft")))))
	{
		return false;
	}
	Text.ReplaceInline(TEXT("spotLight1_"), TEXT("spotLight1.v2_"));
	const auto InEditor = [&F](int32 Facility)
	{
		return F.Pump(TEXT("the editor"), [&F, Facility] { return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() &&
			F.Director->GetEditor()->View().bValid && F.Director->GetEditor()->View().Facility == Facility; });
	};
	if (!FFileHelper::SaveStringToFile(Text, *Craft) || !TestTrue(TEXT("open the hangar"), F.Director->StartEditor(2, Craft)) || !InEditor(2))
	{
		return false;
	}
	F.Tick(20);
	// ---- the lamp: its window's switch, then its colour ----
	uint32 Part = 0;
	TArray<FKspPartWindowItem> Items;
	for (const FKspLamp& Lamp : F.Sim->GetSim()->Lamps())
	{
		F.Sim->GetSim()->ReadPartWindow(Lamp.PartId, Items);
		if (Items.ContainsByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("colorChanger"); }))
		{
			Part = Lamp.PartId;
			break;
		}
	}
	if (!TestTrue(TEXT("a lamp with a colour picker in the editor"), Part != 0))
	{
		return false;
	}
	const auto Lit = [&F, Part]
	{
		const FKspLamp* Lamp = F.Sim->GetSim()->Lamps().FindByPredicate([Part](const FKspLamp& L) { return L.PartId == Part; });
		const UPointLightComponent* Light = Lamp ? F.Sim->GetPartExtras()->FindLamp(Part, Lamp->Node) : nullptr;
		return Light && Light->IsVisible() && Light->Intensity > 0.0f;
	};
	TestFalse(TEXT("the lamp is off at first"), Lit());
	const FVector At = F.State(Part)->Position;
	F.LookFrom(At, 90.0, 4.0);
	F.Aim(At);
	F.Picture(TEXT("extras_lamp_off"));
	F.Sim->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
	F.Tick(2);
	F.Sim->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
	F.Tick(4);
	const uint32 Opened = F.Editor().PartWindowId();
	if (!TestTrue(TEXT("a lamp's window opens"), F.Editor().PartWindow().IsValid() && Opened != 0))
	{
		return false;
	}
	Part = Opened;
	F.Sim->GetSim()->ReadPartWindow(Part, Items);
	const FKspPartWindowItem* Picker = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("colorChanger"); });
	const FKspPartWindowItem* On = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("ToggleLights"); });
	if (!TestTrue(TEXT("its window has the switch and the picker"), Picker && On))
	{
		FString Names;
		for (const FKspPartWindowItem& Item : Items)
		{
			Names += Item.Name + TEXT(" ");
		}
		AddInfo(Names);
		return false;
	}
	const int32 Module = Picker->ModuleIndex;
	const TSharedPtr<SKspPartWindow> Window = F.Editor().PartWindow();
	const TSharedPtr<SWidget> Switch = Window->Control(FName(*FString::Printf(TEXT("event_%d_ToggleLights"), On->ModuleIndex)));
	if (!TestTrue(TEXT("the switch"), Switch.IsValid()))
	{
		return false;
	}
	StaticCastSharedPtr<SButton>(Switch)->SimulateClick();
	F.Tick(60);
	TestTrue(TEXT("the lamp is lit in the editor"), Lit());
	F.Picture(TEXT("extras_lamp_on"));
	const FString Id = FString::Printf(TEXT("%d_colorChanger"), Module);
	const TSharedPtr<SWidget> Swatch = F.Editor().PartWindow()->Control(FName(*(TEXT("colour_") + Id)));
	if (!TestTrue(TEXT("the swatch"), Swatch.IsValid()))
	{
		return false;
	}
	StaticCastSharedPtr<SButton>(Swatch)->SimulateClick();
	F.Tick(2);
	const double Asked[3] = { 1.0, 0.0, 0.25 };
	const TCHAR* Channel[3] = { TEXT("r"), TEXT("g"), TEXT("b") };
	for (int32 C = 0; C < 3; ++C)
	{
		const TSharedPtr<SKspPartWindow> Now = F.Editor().PartWindow();
		TestTrue(TEXT("a colour slider"), KspTestSlider::ClickSlider(*Now, Now->Control(FName(*FString::Printf(TEXT("colour_%s_%s"), Channel[C], *Id))), Asked[C], FIntPoint(1280, 720)));
		F.Tick(2);
	}
	F.Tick(10);
	const FKspLamp* Lamp = F.Sim->GetSim()->Lamps().FindByPredicate([Part](const FKspLamp& L) { return L.PartId == Part; });
	if (TestNotNull(TEXT("the lamp"), Lamp))
	{
		const UPointLightComponent* Light = F.Sim->GetPartExtras()->FindLamp(Part, Lamp->Node);
		TestTrue(TEXT("core has the picked colour"), Lamp->Color.R > 0.97f && Lamp->Color.G < 0.03f);
		TestTrue(TEXT("the drawn light has it"), Light && Light->GetLightColor().R > 0.5f && Light->GetLightColor().G < 0.05f);
	}
	F.Picture(TEXT("extras_lamp_red"));
	if (!F.LeaveToMainMenu())
	{
		return false;
	}
	// ---- a closed fairing is seen while building ----
	if (!TestTrue(TEXT("open the assembly building"), F.Director->StartEditor(1, FPaths::Combine(GameRoot, TEXT("Ships"), TEXT("VAB"), TEXT("ComSat Lx.craft")))) || !InEditor(1))
	{
		return false;
	}
	F.Tick(30);
	const TArray<const UProceduralMeshComponent*> Panels = F.Sim->GetPartExtras()->FairingMeshes(false);
	if (!TestTrue(TEXT("the closed fairing has panels in the editor"), Panels.Num() > 0))
	{
		return false;
	}
	for (const UProceduralMeshComponent* Panel : Panels)
	{
		TestTrue(TEXT("a panel is drawn"), Panel->IsVisible() && Panel->GetOwner() && !Panel->GetOwner()->IsHidden());
	}
	const FVector Middle = Panels[0]->Bounds.Origin;
	F.LookFrom(Middle, 90.0, 14.0);
	F.Aim(Middle + FVector(0.0, 0.0, 800.0));
	F.Picture(TEXT("extras_fairing"));
	{
		FVector Centre = FVector::ZeroVector;
		for (const UProceduralMeshComponent* Panel : Panels)
		{
			KspFairingLook::CheckFacing(*this, *Panel);
			Centre += Panel->Bounds.Origin / Panels.Num();
		}
		if (FApp::CanEverRender())
		{
			if (!F.Shot)
			{
				F.Shot = MakeUnique<FKspShot>(F.World.World);
			}
			const FVector From = Centre + FRotator(0.0, 90.0, 0.0).Vector() * 900.0;   // the side the view above is held at
			F.Shot->Take(F.World.World, From, (Centre - From).Rotation(), 40.0);
			F.Shot->SavePng(FPaths::ProjectSavedDir() / TEXT("Editor") / TEXT("extras_fairing_near.png"));
			KspFairingLook::CheckSolid(*this, *F.Shot, Panels);
		}
	}
	// the part list's icons: the fairing's with its sample shell, an engine's
	for (const TCHAR* Listed : { TEXT("fairingSize1"), TEXT("liquidEngine2.v2") })
	{
		const FName Tile(*(FString(TEXT("icon_")) + Listed));
		const TArray<FKspEditorCategory> Categories = F.Editor().UiData().Categories;
		for (const FKspEditorCategory& C : Categories)
		{
			if (F.Editor().Widget()->Control(Tile))
			{
				break;
			}
			if (C.PartCount > 0)
			{
				F.Editor().Widget()->Press(FName(*FString::Printf(TEXT("cat_%d_%d"), C.Group, C.Index)));
				F.Tick(3);
			}
		}
		if (TestTrue(TEXT("the part is in the list"), F.Editor().Widget()->Control(Tile).IsValid()))
		{
			F.Picture(*FString::Printf(TEXT("extras_icons_%s"), Listed));
		}
	}
	return true;
}

#include "KspLessonTests.inl"

#endif // WITH_DEV_AUTOMATION_TESTS
