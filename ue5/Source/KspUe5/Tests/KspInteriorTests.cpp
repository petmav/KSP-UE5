// The cockpit view and the crew portraits (WP-UE-66): real keys and mouse through the shell's input device, core's answer checked, and with
// -Render pictures Saved/Interior/*.png (local only: game textures). The interiors' models need the game's own parts (-KspGameRoot,
// $env:KSP_GAME_ROOT) and the kerbals ue5/GameAssets/iva; without them what core says is still checked.
//   Scripts\test.ps1 -Filter KspUe5.Interior [-Render]

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspCamera.h"
#include "KspDebug.h"
#include "KspEva.h"
#include "KspFlightPanels.h"
#include "KspHud.h"
#include "KspInputDevice.h"
#include "KspInterior.h"
#include "KspInteriorHost.h"
#include "KspPanels.h"
#include "KspPanelsHost.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspInteriorTest
{
	const FIntPoint ViewSize(1280, 720);

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FVector2D Mouse = FVector2D(1270.0, 360.0);
		double Clock = 0.0;
		/** The game's own parts are read: the interiors have models. */
		bool bRealParts = false;
		bool bKerbals = false;
		TUniquePtr<FKspShot> Shot;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight() { Shell->StopSim(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		FKspInteriorHost& Host() const { return *Shell->GetInteriorHost(); }
		UKspInteriorView* View() const { return Host().GetView(); }

		FKspInteriorState State() const
		{
			FKspInteriorState Out;
			FKspInterior::State(Sim(), Out);
			return Out;
		}

		bool Start(const TCHAR* Save, const TCHAR* Folder, const TCHAR* CraftName, const TCHAR* Site)
		{
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(Save);
			const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (FPaths::DirectoryExists(Extraction))
			{
				Config.ExtractionRoot = Extraction;
			}
			const FKspGameConfig Real = UKspSimSubsystem::DefaultGameConfig();
			bRealParts = FPaths::DirectoryExists(FPaths::Combine(Real.GameRoot, TEXT("GameData"), TEXT("Squad"), TEXT("Spaces")));
			if (bRealParts)
			{
				Config.GameRoot = Real.GameRoot;
				Config.ReducedModelDir.Reset();
			}
			bKerbals = FPaths::FileExists(FPaths::Combine(Extraction, TEXT("iva"), TEXT("iva.json")));
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			IFileManager::Get().Delete(*FPaths::Combine(Config.SavesDir, TEXT(".."), TEXT("settings.cfg")), false, true, true);
			const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), Folder, FString(CraftName) + TEXT(".craft"));
			FString Error;
			if (!Shell->StartSandboxFlight(Config, Save, Craft, Site, Error))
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
			Step(2);
			Host().ViewportOverride = ViewSize;
			Step(150);
			return T.TestTrue(TEXT("the cockpit view is there"), Shell->GetSim() && View());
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

		/** The mouse held and moved: Delta per frame, pixels, y down. */
		void Drag(const FKey& Button, const FVector2D& Delta, int32 Frames)
		{
			Shell->GetInputDevice()->KeyDown(Button);
			Step(1);
			for (int32 I = 0; I < Frames; ++I)
			{
				Shell->GetInputDevice()->MouseMoved(Delta);
				Step(1);
			}
			Shell->GetInputDevice()->KeyUp(Button);
			Step(3);
		}

		/** Turns the head with the right button until a control is in the middle of the picture. */
		bool LookAt(int32 Button, FVector2D& Pixel)
		{
			const FVector2D Centre = FVector2D(ViewSize) * 0.5;
			for (int32 I = 0; I < 60; ++I)
			{
				const bool bAhead = View()->ButtonPixel(Button, ViewSize, Pixel);
				if (bAhead && FMath::Abs(Pixel.X - Centre.X) < 250.0 && FMath::Abs(Pixel.Y - Centre.Y) < 160.0)
				{
					return true;
				}
				Drag(EKeys::RightMouseButton, bAhead ? FVector2D(FMath::Clamp((Pixel.X - Centre.X) / 20.0, -20.0, 20.0), FMath::Clamp((Pixel.Y - Centre.Y) / 20.0, -20.0, 20.0))
					: FVector2D(I < 30 ? 0.0 : -20.0, I < 30 ? -15.0 : 8.0), 3);
			}
			return false;
		}

		void Click()
		{
			Shell->GetInputDevice()->KeyDown(EKeys::LeftMouseButton);
			Step(1);
			Shell->GetInputDevice()->KeyUp(EKeys::LeftMouseButton);
			Step(2);
		}

		/** The flight's picture, the cockpit's over it, then the HUD and the panels: as the viewport stacks them. */
		void Picture(const TCHAR* Name)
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
			Shot->Take(World.World, Player->GetActorLocation(), Player->GetActorRotation(), double(Sim().Camera().VerticalFov));
			const TArray<FColor> Seen = Shot->TakeFinal();
			const TStrongObjectPtr<UTexture2D> Behind(UTexture2D::CreateTransient(FKspShot::Width, FKspShot::Height, PF_B8G8R8A8));
			FMemory::Memcpy(Behind->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Seen.GetData(), Seen.Num() * sizeof(FColor));
			Behind->GetPlatformData()->Mips[0].BulkData.Unlock();
			Behind->UpdateResource();
			FSlateBrush Brush;
			Brush.SetResourceObject(Behind.Get());
			Brush.ImageSize = FVector2D(ViewSize);
			const TSharedRef<SOverlay> Screen = SNew(SOverlay);
			Screen->AddSlot()[SNew(SImage).Image(&Brush)];
			if (const FSlateBrush* Inside = View() ? View()->Overlay() : nullptr)
			{
				Screen->AddSlot()[SNew(SImage).Image(Inside)];
			}
			if (Shell->GetHud())
			{
				Screen->AddSlot()[Shell->GetHud().ToSharedRef()];
				Screen->AddSlot()[Shell->GetHud()->GetMessageLayer()];
			}
			if (Shell->GetPanelsHost()->GetWidget())
			{
				Screen->AddSlot()[Shell->GetPanelsHost()->GetWidget().ToSharedRef()];
			}
			Save(Screen, Name);
		}

		void Save(const TSharedRef<SWidget>& Widget, const TCHAR* Name, const FIntPoint Size = ViewSize)
		{
			FWidgetRenderer Renderer(true);
			const TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
			Target->UpdateResourceImmediate(true);
			for (int32 I = 0; I < 3; ++I)
			{
				Renderer.DrawWidget(Target.Get(), Widget, FVector2D(Size), 0.02f);
				FlushRenderingCommands();
			}
			TArray<FColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			Write(Pixels, Name, Size);
		}

		void Write(TArray<FColor>& Pixels, const TCHAR* Name, const FIntPoint Size)
		{
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			const FString File = FPaths::ProjectSavedDir() / TEXT("Interior") / FString(Name) + TEXT(".png");
			T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y)));
		}

		/** A portrait's own picture; returns how many of its pixels are not black. */
		int32 PortraitPixels(const FString& Kerbal, const TCHAR* Name)
		{
			UTextureRenderTarget2D* Target = View() ? View()->GetPortraitTarget(Kerbal) : nullptr;
			if (!Target || !FApp::CanEverRender())
			{
				return 0;
			}
			FlushRenderingCommands();
			TArray<FColor> Pixels;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
			int32 Lit = 0;
			for (const FColor& Pixel : Pixels)
			{
				Lit += Pixel.R > 12 || Pixel.G > 12 || Pixel.B > 12 ? 1 : 0;
			}
			Write(Pixels, Name, FIntPoint(Target->SizeX, Target->SizeY));
			return Lit;
		}

		void Report(const TCHAR* Where)
		{
			const UKspInteriorView* V = View();
			const FKspInteriorCost& C = V->GetCost();
			T.AddInfo(FString::Printf(TEXT("%s: %d models %d meshes %d kerbals %d buttons; read %.2f apply %.2f kerbals %.2f capture %.2f portrait %.2f ms"), Where,
				V->NumModels(), V->NumMeshes(), V->NumKerbals(), V->GetButtons().Num(), C.ReadMs, C.ApplyMs, C.KerbalMs, C.CaptureMs, C.PortraitMs));
			for (const FString& What : V->GetMissing())
			{
				T.AddInfo(TEXT("missing: ") + What);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspInteriorCrewTest, "KspUe5.Interior.Crew", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FKspInteriorCrewTest::RunTest(const FString&)
{
	using namespace KspInteriorTest;
	FFlight F(*this);
	if (!F.Start(TEXT("interior_crew"), TEXT("VAB"), TEXT("Kerbal X"), TEXT("LaunchPad")))
	{
		return false;
	}
	FKspInteriorState State = F.State();
	TestTrue(TEXT("the interiors were asked for with the flight"), State.bRequested);
	TestEqual(TEXT("outside"), State.CameraMode, 0);
	TestFalse(TEXT("no overlay outside"), F.View()->IsInside());
	const TArray<FKspInteriorSeat> Seats = F.View()->GetSeats();
	int32 Crewed = 0;
	for (const FKspInteriorSeat& Seat : Seats)
	{
		Crewed += Seat.bSpawned ? 1 : 0;
	}
	TestTrue(TEXT("three in the pod"), Crewed >= 3);
	if (F.bRealParts)
	{
		TestTrue(TEXT("the interior's meshes are built"), F.View()->NumMeshes() > 20);
	}
	if (F.bKerbals)
	{
		TestEqual(TEXT("a kerbal in every taken seat"), F.View()->NumKerbals(), Crewed);
	}
	F.Picture(TEXT("10_outside_pad"));

	// the portraits, in turns
	F.Step(30);
	if (FApp::CanEverRender() && F.bKerbals && F.bRealParts)
	{
		int32 Number = 0;
		for (const FKspInteriorSeat& Seat : Seats)
		{
			if (Seat.bSpawned)
			{
				TestTrue(FString::Printf(TEXT("%s has a portrait"), *Seat.Crew), F.View()->Portrait(Seat.Crew) != nullptr);
				const int32 Lit = F.PortraitPixels(Seat.Crew, *FString::Printf(TEXT("20_portrait_%d"), Number++));
				TestTrue(FString::Printf(TEXT("%s is in it (%d lit pixels)"), *Seat.Crew, Lit), Lit > 4000);
			}
		}
		F.Picture(TEXT("11_outside_portraits"));
	}

	// C: inside, at the first kerbal's eyes
	F.Tap(EKeys::C);
	F.Step(30);
	State = F.State();
	TestEqual(TEXT("C goes inside"), State.CameraMode, 3);
	TestTrue(TEXT("there is a camera"), State.bCameraValid && !State.Kerbal.IsEmpty());
	TestTrue(TEXT("the view is inside"), F.View()->IsInside());
	const FString First = State.Kerbal;
	if (F.bKerbals)
	{
		TestFalse(TEXT("his head is not in his way"), F.View()->IsKerbalHeadShown(First));
		FVector Head;
		if (TestTrue(TEXT("his head is somewhere"), F.View()->KerbalHead(First, Head)))
		{
			const double Away = FVector::Dist(Head, State.Camera.GetLocation());
			TestTrue(FString::Printf(TEXT("the eye is at his head (%.1f cm)"), Away), Away < 45.0);
		}
	}
	F.Report(TEXT("Mk1-3 inside"));
	F.Picture(TEXT("12_iva_mk13_pad"));

	// look around with the right button, within KSP's limits
	const FQuat Ahead = State.Camera.GetRotation();
	F.Drag(EKeys::RightMouseButton, FVector2D(40.0, 0.0), 10);
	State = F.State();
	const double Turned = FMath::RadiansToDegrees(Ahead.AngularDistance(State.Camera.GetRotation()));
	TestTrue(FString::Printf(TEXT("the mouse turns the head (%.1f degrees)"), Turned), Turned > 10.0 && Turned <= 85.0);
	F.Picture(TEXT("13_iva_mk13_right"));
	F.Drag(EKeys::RightMouseButton, FVector2D(-40.0, 0.0), 20);
	F.Drag(EKeys::RightMouseButton, FVector2D(40.0, 0.0), 10);
	F.Drag(EKeys::RightMouseButton, FVector2D(0.0, 30.0), 12);
	F.Picture(TEXT("14_iva_mk13_down"));
	F.Drag(EKeys::RightMouseButton, FVector2D(0.0, -30.0), 30);
	F.Picture(TEXT("15_iva_mk13_up"));

	// the wheel zooms
	const float Wide = F.State().Fov;
	for (int32 I = 0; I < 4; ++I)
	{
		F.Shell->GetInputDevice()->MouseWheel(1.0f);
		F.Step(3);
	}
	F.Step(20);
	TestTrue(FString::Printf(TEXT("the wheel zooms (%.1f -> %.1f)"), Wide, F.State().Fov), F.State().Fov < Wide - 2.0f);

	// the flight's keys work from inside: throttle
	F.Tap(EKeys::Z);
	F.Step(5);
	F.Picture(TEXT("16_iva_throttle"));
	FKspHudData Hud;
	const_cast<FKspSim&>(F.Sim()).ReadHud(Hud);
	TestTrue(TEXT("Z opens the throttle from inside"), Hud.Flight.Throttle > 0.99f);
	F.Tap(EKeys::X);

	// V: the next seat
	F.Tap(EKeys::V);
	F.Step(30);
	State = F.State();
	TestTrue(TEXT("V goes to the next seat"), State.CameraMode == 3 && State.Kerbal != First && !State.Kerbal.IsEmpty());
	if (F.bKerbals)
	{
		TestTrue(TEXT("the first has his head again"), F.View()->IsKerbalHeadShown(First));
	}
	F.Picture(TEXT("17_iva_mk13_next_seat"));

	// C again: outside
	F.Tap(EKeys::C);
	F.Step(10);
	TestEqual(TEXT("C goes back out"), F.State().CameraMode, 0);
	TestFalse(TEXT("no overlay outside again"), F.View()->IsInside());

	// the IVA button of a portrait goes to that kerbal
	FKspPortraitView Portraits;
	FKspPanels::Portraits(F.Sim(), Portraits);
	if (TestTrue(TEXT("two portraits"), Portraits.Portraits.Num() > 1))
	{
		const FKspPortrait& Other = Portraits.Portraits[1];
		TArray<FKspEvaCrew> Crew;
		FKspEva::ReadCrew(F.Sim(), Other.PartId, Crew);
		const int32 Index = Crew.IndexOfByPredicate([&Other](const FKspEvaCrew& Member) { return Member.Name == Other.Name; });
		TestTrue(TEXT("its button"), F.Shell->GetPanelsHost()->GetWidget()->Press(FName(*FString::Printf(TEXT("iva_%u_%d"), Other.PartId, Index))));
		F.Step(30);
		State = F.State();
		TestTrue(FString::Printf(TEXT("IVA: inside %s's head"), *Other.Name), State.CameraMode == 3 && State.Kerbal == Other.Name);
	}

	// a double click on a window brings the eye to it
	int32 Window = INDEX_NONE;
	FVector2D Pixel;
	for (const FKspInteriorButton& Button : F.View()->GetButtons())
	{
		if (Window == INDEX_NONE && Button.bDoubleTaps && Button.bHasBox && F.LookAt(Button.Id, Pixel))
		{
			Window = Button.Id;
		}
	}
	if (Window != INDEX_NONE)
	{
		const FVector Eye = F.State().Camera.GetLocation();
		F.Mouse = Pixel;
		F.Step(2);
		if (TestEqual(TEXT("the window is under the pointer"), F.View()->ButtonAt(Pixel, ViewSize), Window))
		{
			F.Click();
			F.Click();
			F.Step(40);
			const double Moved = FVector::Dist(Eye, F.State().Camera.GetLocation());
			TestTrue(FString::Printf(TEXT("the eye went to the window (%.1f cm)"), Moved), Moved > 5.0);
			F.Picture(TEXT("18_iva_mk13_window"));
		}
	}
	else
	{
		AddInfo(TEXT("no window control in reach"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspInteriorPodTest, "KspUe5.Interior.Pod", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FKspInteriorPodTest::RunTest(const FString&)
{
	using namespace KspInteriorTest;
	FFlight F(*this);
	if (!F.Start(TEXT("interior_pod"), TEXT("VAB"), TEXT("Kerbal 1"), TEXT("LaunchPad")))
	{
		return false;
	}
	F.Tap(EKeys::C);
	F.Step(30);
	TestEqual(TEXT("inside the Mk1 pod"), F.State().CameraMode, 3);
	F.Report(TEXT("Mk1 inside"));
	F.Picture(TEXT("30_iva_mk1_pad"));
	// down at the instruments
	F.Drag(EKeys::RightMouseButton, FVector2D(0.0, 20.0), 8);
	F.Picture(TEXT("31_iva_mk1_instruments"));

	// a control under the real mouse: the throttle lever, pushed up
	int32 Lever = INDEX_NONE;
	for (const FKspInteriorButton& Button : F.View()->GetButtons())
	{
		if (Button.bDrags && Button.Target == TEXT("throttleLever"))
		{
			Lever = Button.Id;
		}
	}
	FVector2D Pixel;
	const bool bSeen = Lever != INDEX_NONE && F.LookAt(Lever, Pixel);
	if (F.bRealParts)
	{
		TestTrue(FString::Printf(TEXT("the throttle lever can be looked at (%d at %s)"), Lever, *Pixel.ToString()), bSeen);
	}
	if (bSeen)
	{
		F.Mouse = Pixel;
		F.Step(2);
		TestEqual(TEXT("the lever is under the pointer"), F.View()->ButtonAt(Pixel, ViewSize), Lever);
		F.Drag(EKeys::LeftMouseButton, FVector2D(0.0, -15.0), 10);
		FKspHudData Hud;
		const_cast<FKspSim&>(F.Sim()).ReadHud(Hud);
		TestTrue(FString::Printf(TEXT("dragging the lever opens the throttle (%.2f)"), Hud.Flight.Throttle), Hud.Flight.Throttle > 0.05f);
		F.Picture(TEXT("32_iva_mk1_lever"));
	}
	else
	{
		AddInfo(TEXT("no throttle lever in view (no interior models)"));
	}

	// out of the window: the eye goes to it with a double click (InternalCameraSwitch.cs); then the same from orbit
	const auto ToWindow = [&](const TCHAR* Name)
	{
		// out and in again: the head is straight, the window ahead and above
		F.Tap(EKeys::C);
		F.Tap(EKeys::C);
		F.Step(30);
		int32 Window = INDEX_NONE;
		for (const FKspInteriorButton& Button : F.View()->GetButtons())
		{
			Window = Button.bDoubleTaps && Button.bHasBox ? Button.Id : Window;
		}
		FVector2D At = FVector2D::ZeroVector;
		if (Window == INDEX_NONE || !F.LookAt(Window, At))
		{
			FVector2D Now = FVector2D::ZeroVector;
			const bool bAhead = F.View()->ButtonPixel(Window, ViewSize, Now);
			const FRotator Head = F.State().Camera.Rotator();
			AddError(FString::Printf(TEXT("no window control in reach: %d, camera mode %d, ahead %d at %s, view %s, forward %s"), Window, F.State().CameraMode, bAhead, *Now.ToString(),
				*Head.ToString(), *F.State().Camera.GetRotation().GetForwardVector().ToString()));
			return;
		}
		const FVector Eye = F.State().Camera.GetLocation();
		F.Mouse = At;
		F.Step(2);
		F.Click();
		F.Click();
		F.Step(40);
		TestTrue(TEXT("the eye went to the window"), FVector::Dist(Eye, F.State().Camera.GetLocation()) > 5.0);
		F.Picture(Name);
	};
	ToWindow(TEXT("33_iva_mk1_window_pad"));
	FKspDebug::Execute(*const_cast<FKspSim*>(&F.Sim()), TEXT("/setorbit Kerbin 700000 0 0 0 0 0 force"));
	F.Step(150);
	TestTrue(TEXT("in orbit"), F.Sim().ActiveVessel() && F.Sim().ActiveVessel()->Altitude > 70000.0);
	if (F.State().CameraMode != 3)
	{
		F.Tap(EKeys::C);
		F.Step(30);
	}
	F.Picture(TEXT("34_iva_mk1_orbit"));
	ToWindow(TEXT("35_iva_mk1_window_orbit"));
	F.Report(TEXT("Mk1 in orbit"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspInteriorPlaneTest, "KspUe5.Interior.Plane", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FKspInteriorPlaneTest::RunTest(const FString&)
{
	using namespace KspInteriorTest;
	FFlight F(*this);
	if (!F.Start(TEXT("interior_plane"), TEXT("SPH"), TEXT("Aeris 3A"), TEXT("Runway")))
	{
		return false;
	}
	F.Tap(EKeys::C);
	F.Step(30);
	TestEqual(TEXT("inside the cockpit"), F.State().CameraMode, 3);
	F.Report(TEXT("Mk1 cockpit"));
	F.Picture(TEXT("40_iva_plane"));
	F.Drag(EKeys::RightMouseButton, FVector2D(0.0, 20.0), 8);
	F.Picture(TEXT("41_iva_plane_instruments"));
	F.Drag(EKeys::RightMouseButton, FVector2D(30.0, -20.0), 8);
	F.Picture(TEXT("42_iva_plane_side"));
	return true;
}

#endif
