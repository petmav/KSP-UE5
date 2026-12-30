#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspCamera.h"
#include "KspDebug.h"
#include "KspFlightPanels.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspMapExtras.h"
#include "KspMapView.h"
#include "KspPanels.h"
#include "KspPanelsHost.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS

// WP-UE-71: the map view's extras through the shell, every click routed by Slate to the widgets as the operating system's would be, and
// core's answer read back. Site nodes and navigation, a custom waypoint, the click menus with "warp to here", the resource overlay.
namespace KspMapExtrasTest
{
	const FIntPoint ViewSize(1280, 720);

	/** The lines of a quicksave with a circular equatorial orbit for its first vessel, a custom waypoint and a survey of Kerbin. */
	bool EditSave(const FString& File)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *File))
		{
			return false;
		}
		TArray<FString> Out;
		int32 Depth = 0, Vessel = -1, Orbit = -1;
		bool bVesselDone = false, bSurvey = false, bWaypoint = false;
		FString Last;
		auto Waypoint = [&Out]()
		{
			for (const TCHAR* L : { TEXT("WAYPOINT"), TEXT("{"), TEXT("name = Picnic"), TEXT("celestialName = Kerbin"), TEXT("latitude = 1.25"),
				TEXT("longitude = -72.5"), TEXT("navigationId = 0c1b2a39-4857-4675-9483-a2b1c0d9e8f7"), TEXT("icon = custom"), TEXT("}") })
			{
				Out.Add(L);
			}
		};
		bool bOpenSurvey = false, bOpenWaypoints = false;
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			FString Key, Value;
			if (Word == TEXT("FLIGHTSTATE") && !bWaypoint)
			{
				for (const TCHAR* L : { TEXT("SCENARIO"), TEXT("{"), TEXT("name = ScenarioCustomWaypoints"), TEXT("scene = 7, 8, 5") })
				{
					Out.Add(L);
				}
				Waypoint();
				Out.Add(TEXT("}"));
				bWaypoint = true;
			}
			if (Word == TEXT("{"))
			{
				++Depth;
				if (Last == TEXT("VESSEL") && !bVesselDone)
				{
					Vessel = Depth;
				}
				else if (Last == TEXT("ORBIT") && Vessel >= 0 && Depth == Vessel + 1)
				{
					Orbit = Depth;
				}
				bOpenSurvey = Last == TEXT("RESOURCE_SETTINGS");
			}
			else if (Word == TEXT("}"))
			{
				Orbit = Depth == Orbit ? -1 : Orbit;
				if (Depth == Vessel)
				{
					Vessel = -1;
					bVesselDone = true;
				}
				--Depth;
			}
			else if (Word.Split(TEXT("="), &Key, &Value) && Vessel >= 0 && (Depth == Vessel || Depth == Orbit))
			{
				Key.TrimEndInline();
				if (Depth == Orbit)
				{
					Line = Key == TEXT("SMA") ? TEXT("SMA = 800000") : Key == TEXT("REF") ? TEXT("REF = 1")
						: Key == TEXT("ECC") || Key == TEXT("INC") || Key == TEXT("LPE") || Key == TEXT("LAN") || Key == TEXT("MNA") ? Key + TEXT(" = 0") : Line;
				}
				else
				{
					Line = Key == TEXT("sit") ? TEXT("sit = ORBITING") : Key == TEXT("landed") ? TEXT("landed = False")
						: Key == TEXT("landedAt") || Key == TEXT("displaylandedAt") ? Key + TEXT(" = ") : Line;
				}
			}
			Out.Add(Line);
			if (bOpenSurvey && !bSurvey)
			{
				for (const TCHAR* L : { TEXT("PLANET_SCAN_DATA"), TEXT("{"), TEXT("PlanetId = 1"), TEXT("}") })
				{
					Out.Add(L);
				}
				bSurvey = true;
				bOpenSurvey = false;
			}
			Last = Word;
		}
		return bSurvey && bWaypoint && bVesselDone && FFileHelper::SaveStringArrayToFile(Out, *File);
	}

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FVector2D Mouse = FVector2D(640.0, 360.0);
		double Clock = 0.0;
		FString QuickSave, Save;
		TSharedPtr<SWindow> Window;
		TSharedPtr<SOverlay> Screen;
		TUniquePtr<FKspShot> Shot;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight()
		{
			if (Window)
			{
				FSlateApplication::Get().DestroyWindowImmediately(Window.ToSharedRef());
			}
			Shell->StopSim();
		}

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		SKspMapView& Map() const { return *Shell->GetMapView(); }

		bool Start(const TCHAR* InSave)
		{
			Save = InSave;
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(InSave);
			const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (FPaths::DirectoryExists(Extraction))
			{
				Config.ExtractionRoot = Extraction;
			}
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			QuickSave = FPaths::Combine(Config.SavesDir, Save, TEXT("quicksave.sfs"));
			IFileManager::Get().Delete(*QuickSave, false, true, true);
			const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal 1.craft"));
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
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, Mouse, true, false, float(Clock));
				return true;
			};
			Step(150);
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim());
		}

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
			Draw();
		}

		void Tap(const FKey& Key)
		{
			Shell->GetInputDevice()->KeyDown(Key);
			Step(2);
			Shell->GetInputDevice()->KeyUp(Key);
			Step(2);
		}

		/** The map, the HUD and the panels as the viewport stacks them, in a window of Slate's own, so that Slate routes the clicks. */
		bool OpenWindow()
		{
			if (Window)
			{
				FSlateApplication::Get().DestroyWindowImmediately(Window.ToSharedRef());
				Window.Reset();
			}
			if (!T.TestTrue(TEXT("Slate and the map"), FSlateApplication::IsInitialized() && Shell->GetMapView().IsValid()))
			{
				return false;
			}
			Screen = SNew(SOverlay);
			Screen->AddSlot()[Shell->GetMapView().ToSharedRef()];
			Screen->AddSlot()[Shell->GetHud().ToSharedRef()];
			Screen->AddSlot()[Shell->GetPanelsHost()->GetWidget().ToSharedRef()];
			Window = SNew(SWindow).ClientSize(FVector2D(ViewSize)).ScreenPosition(FVector2D::ZeroVector)
				.AutoCenter(EAutoCenter::None).CreateTitleBar(false).UseOSWindowBorder(false).SizingRule(ESizingRule::FixedSize)
				[Screen.ToSharedRef()];
			FSlateApplication::Get().AddWindow(Window.ToSharedRef(), true);
			Draw();
			return true;
		}

		void Draw()
		{
			if (!Window)
			{
				return;
			}
			for (int32 I = 0; I < 2; ++I)
			{
				FSlateApplication::Get().Tick();
				FlushRenderingCommands();
			}
		}

		/** A press and release of a button at a point of the window (absolute). */
		void ClickAt(const FVector2D& Absolute, const FKey& Button = EKeys::LeftMouseButton)
		{
			FSlateApplication& Slate = FSlateApplication::Get();
			Mouse = Absolute - FVector2D(Map().GetCachedGeometry().GetAbsolutePosition());
			Slate.SetCursorPos(Absolute);
			Slate.ProcessMouseMoveEvent(FPointerEvent(0, Absolute, Absolute, TSet<FKey>(), FKey(), 0.0f, FModifierKeysState()));
			const TSet<FKey> Down = { Button };
			Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, Absolute, Absolute, Down, Button, 0.0f, FModifierKeysState()));
			Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, Absolute, Absolute, TSet<FKey>(), Button, 0.0f, FModifierKeysState()));
			Step(3);
		}

		/** Where a node of the map is drawn (window coordinates); false: not on the screen. */
		bool NodeScreen(FName Tag, FVector2D& Out) const
		{
			const FKspMapNode* Node = Map().FindNode(Tag);
			const FGeometry& Geometry = Map().GetCachedGeometry();
			FVector2D Local;
			if (!Node || !Map().Project(Node->Position, FVector2D(Geometry.GetLocalSize()), Local))
			{
				return false;
			}
			Out = FVector2D(Geometry.LocalToAbsolute(FVector2f(Local)));
			return Local.X > 0.0 && Local.Y > 0.0 && Local.X < ViewSize.X && Local.Y < ViewSize.Y;
		}

		bool ClickNode(FName Tag, const FKey& Button = EKeys::LeftMouseButton)
		{
			FVector2D At;
			if (!T.TestTrue(FString::Printf(TEXT("%s is on the screen"), *Tag.ToString()), NodeScreen(Tag, At)))
			{
				return false;
			}
			ClickAt(At, Button);
			return true;
		}

		/** A click on the open menu's line that sends Command; false: no such line. */
		bool ChooseEntry(int32 Command)
		{
			const int32 Row = Map().MenuEntries().IndexOfByPredicate([Command](const FKspMapMenuEntry& E) { return E.Command == Command; });
			if (Row == INDEX_NONE)
			{
				return false;
			}
			const FVector2D Local = Map().AddMenuPosition() + FVector2D(20.0, SKspMapView::MenuRow * (Row + 0.5));
			ClickAt(FVector2D(Map().GetCachedGeometry().LocalToAbsolute(FVector2f(Local))));
			return true;
		}

		/** A click in the middle of a button of the flight panels. */
		bool ClickPanel(const FString& Name)
		{
			const TSharedPtr<SWidget> Button = Shell->GetPanelsHost()->GetWidget()->Control(FName(*Name));
			if (!T.TestTrue(FString::Printf(TEXT("the button %s"), *Name), Button.IsValid()))
			{
				return false;
			}
			ClickAt(FVector2D(Button->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f))));
			return true;
		}

		FKspMapExtrasData Extras() const
		{
			FKspMapExtrasData Data;
			FKspMapExtras::View(Sim(), Data);
			return Data;
		}

		/** The screen as the player sees it: the map camera's picture of the scaled bodies behind the widgets. */
		void Picture(const TCHAR* Name)
		{
			const AKspCamera* Player = Shell->GetCamera();
			if (!FApp::CanEverRender() || !Player)
			{
				return;
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			Shot->Take(World.World, Player->GetActorLocation(), Player->GetActorRotation(), double(AKspCamera::MapVerticalFov));
			const TArray<FColor> Seen = Shot->TakeFinal();
			UTexture2D* Behind = UTexture2D::CreateTransient(FKspShot::Width, FKspShot::Height, PF_B8G8R8A8);
			FMemory::Memcpy(Behind->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Seen.GetData(), Seen.Num() * sizeof(FColor));
			Behind->GetPlatformData()->Mips[0].BulkData.Unlock();
			Behind->UpdateResource();
			const TStrongObjectPtr<UTexture2D> Keep(Behind);
			FSlateBrush Brush;
			Brush.SetResourceObject(Behind);
			Brush.ImageSize = FVector2D(ViewSize);
			const TSharedRef<SOverlay> All = SNew(SOverlay);
			All->AddSlot()[SNew(SImage).Image(&Brush)];
			All->AddSlot()[Shell->GetMapView().ToSharedRef()];
			All->AddSlot()[Shell->GetHud().ToSharedRef()];
			All->AddSlot()[Shell->GetHud()->GetMessageLayer()];
			All->AddSlot()[Shell->GetPanelsHost()->GetWidget().ToSharedRef()];
			// the window's widgets are drawn into the picture's overlay for the moment
			if (Window)
			{
				Window->SetContent(SNullWidget::NullWidget);
			}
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
			const FString File = FPaths::ProjectSavedDir() / TEXT("MapExtras") / FString(Name) + TEXT(".png");
			T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
			if (Window)
			{
				Window->SetContent(Screen.ToSharedRef());
				Draw();
			}
		}
	};

	/** The icons on screen and the shown captions: none of the captions over an icon or over another caption. */
	void CheckCaptions(FAutomationTestBase& T, const SKspMapView& Map)
	{
		const FVector2D Size(ViewSize);
		int32 Over = 0;
		for (const TPair<FName, FBox2D>& A : Map.CaptionRects())
		{
			for (const TPair<FName, FBox2D>& B : Map.CaptionRects())
			{
				Over += A.Key != B.Key && A.Value.Intersect(B.Value) ? 1 : 0;
			}
			for (const FKspMapNode& Node : Map.Nodes())
			{
				FVector2D At;
				if (Map.Project(Node.Position, Size, At))
				{
					Over += A.Value.Intersect(FBox2D(At - FVector2D(0.5 * Node.PixelSize - 1.0), At + FVector2D(0.5 * Node.PixelSize - 1.0))) ? 1 : 0;
				}
			}
		}
		T.TestTrue(TEXT("captions are shown"), !Map.CaptionRects().IsEmpty());
		T.TestEqual(TEXT("no caption over an icon or another caption"), Over, 0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMapSitesTest, "KspUe5.MapExtras.Sites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspMapSitesTest::RunTest(const FString& Parameters)
{
	using namespace KspMapExtrasTest;
	FKspGame::Shutdown();
	FFlight F(*this);
	if (!F.Start(TEXT("mapsites")))
	{
		return false;
	}
	F.Tap(EKeys::M);
	F.Step(30);
	if (!F.OpenWindow())
	{
		return false;
	}
	const FKspMapExtrasData Extras = F.Extras();
	TestEqual(TEXT("the space center and the island runway in a new game"), Extras.Sites.Num(), 2);
	const FKspMapSite* Ksc = Extras.Sites.FindByPredicate([](const FKspMapSite& S) { return S.Icon == TEXT("ksc"); });
	if (!TestNotNull(TEXT("the space center's node"), Ksc))
	{
		return false;
	}
	const FName KscTag(*FString::Printf(TEXT("node_site_%d"), Ksc->Id));
	const FKspMapNode* Node = F.Map().FindNode(KscTag);
	TestTrue(TEXT("its icon is the game's"), Node && Node->Sprite == TEXT("OrbitIcons_KSC"));
	TestEqual(TEXT("core counts the sites for the filter button"), F.Shell->GetHud()->Control(TEXT("filter_2000")).IsValid(), true);

	// right click: the caption stays
	TestTrue(TEXT("no caption before"), Node && !Node->bCaptionShown);
	F.ClickNode(KscTag, EKeys::RightMouseButton);
	TestTrue(TEXT("a right click pins it"), F.Map().IsPinned(KscTag));
	TestTrue(TEXT("its caption names it"), F.Map().FindNode(KscTag)->bCaptionShown && F.Map().FindNode(KscTag)->Caption == Ksc->Caption);
	CheckCaptions(*this, F.Map());

	// left click: the menu, core's entry, core's answer
	FKspNavWaypoint Nav;
	FKspMapExtras::Nav(F.Sim(), Nav);
	TestFalse(TEXT("no navigation yet"), Nav.bActive);
	F.ClickNode(KscTag);
	TestEqual(TEXT("the menu is titled with the node's name"), F.Map().MenuTitle(), Ksc->Caption);
	F.Picture(TEXT("sites_menu"));
	TestTrue(TEXT("its menu offers the navigation"), F.ChooseEntry(KspMapCmd::WaypointNavigate));
	FKspMapExtras::Nav(F.Sim(), Nav);
	TestTrue(TEXT("core navigates to the space center"), Nav.bActive && Nav.Icon == TEXT("ksc"));
	F.Step(10);
	FKspMapExtras::Nav(F.Sim(), Nav);
	FVector2f At;
	const bool bDrawn = F.Shell->GetHud()->NavWaypointOffset(At);
	AddInfo(FString::Printf(TEXT("navigating %s, %.0f m, marker %s visible %d"), *Nav.Name, Nav.Distance, *Nav.Position.ToString(), Nav.bVisible ? 1 : 0));
	TestEqual(TEXT("the navball draws the marker while core says so"), bDrawn, Nav.bVisible);
	TestTrue(TEXT("where core has it"), !bDrawn || (FMath::Abs(At.X - Nav.Position.X / 112.0f) < 1.0e-5f && FMath::Abs(At.Y + Nav.Position.Y / 112.0f) < 1.0e-5f));
	F.Picture(TEXT("sites_navigating"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMapMenusTest, "KspUe5.MapExtras.MenusAndOverlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspMapMenusTest::RunTest(const FString& Parameters)
{
	using namespace KspMapExtrasTest;
	FKspGame::Shutdown();
	FFlight F(*this);
	if (!F.Start(TEXT("mapmenus")))
	{
		return false;
	}
	F.Tap(EKeys::F5);
	F.Step(5);
	if (!TestTrue(TEXT("the quicksave: orbit, waypoint, survey"), EditSave(F.QuickSave)) ||
		!TestTrue(TEXT("resume"), FKspSceneFlow::ResumeQuickSave(*F.Shell->MutableSim(), F.Save)))
	{
		return false;
	}
	F.Step(150);
	F.Tap(EKeys::M);
	F.Step(30);
	if (!F.OpenWindow())
	{
		return false;
	}

	// ---- the custom waypoint ----
	FKspMapExtrasData Extras = F.Extras();
	const FKspMapSite* Picnic = Extras.Sites.FindByPredicate([](const FKspMapSite& S) { return S.Kind == KspMapSite::Waypoint; });
	if (!TestNotNull(TEXT("the waypoint's node"), Picnic))
	{
		return false;
	}
	const FName PicnicTag(*FString::Printf(TEXT("node_waypoint_%d"), Picnic->Id));
	TestTrue(TEXT("with the contracts' custom icon"), F.Map().FindNode(PicnicTag) && F.Map().FindNode(PicnicTag)->Sprite == TEXT("waypoints/custom"));
	FVector2D PicnicAt;
	AddInfo(FString::Printf(TEXT("waypoint occluded %d, on screen %d"), Picnic->bOccluded ? 1 : 0, F.NodeScreen(PicnicTag, PicnicAt) ? 1 : 0));
	F.Picture(TEXT("waypoint"));
	if (F.NodeScreen(PicnicTag, PicnicAt))
	{
		F.ClickNode(PicnicTag);
		TestTrue(TEXT("its menu names it"), F.Map().MenuTitle().Contains(TEXT("Picnic")));
		F.Picture(TEXT("waypoint_menu"));
		TestTrue(TEXT("a custom waypoint can be deleted"), F.ChooseEntry(KspMapCmd::WaypointDelete));
		Extras = F.Extras();
		TestFalse(TEXT("core has removed it"), Extras.Sites.ContainsByPredicate([](const FKspMapSite& S) { return S.Kind == KspMapSite::Waypoint; }));
	}

	// ---- a click on the own orbit: warp to here, add a maneuver ----
	const auto Orbit = [&F](double Turn, FVector2D& Out)
	{
		const FKspMapLine* Line = F.Map().Lines().FindByPredicate([](const FKspMapLine& L) { return L.Tag == FName(TEXT("patch_0")); });
		if (!Line || Line->Points.Num() < 8)
		{
			return false;
		}
		const int32 From = int32(Turn * (Line->Points.Num() - 1));
		const FGeometry& Geometry = F.Map().GetCachedGeometry();
		FVector2D Local;
		if (!F.Map().Project(Line->Points[From], FVector2D(Geometry.GetLocalSize()), Local))
		{
			return false;
		}
		double Ut = 0.0;
		Out = FVector2D(Geometry.LocalToAbsolute(FVector2f(Local)));
		// clear of the panels, the HUD and the icons
		for (const FKspMapNode& Node : F.Map().Nodes())
		{
			FVector2D At;
			if (F.Map().Project(Node.Position, FVector2D(Geometry.GetLocalSize()), At) && FVector2D::Distance(At, Local) < 40.0)
			{
				return false;
			}
		}
		return Local.X > 250.0 && Local.X < 900.0 && Local.Y > 140.0 && Local.Y < 450.0 && F.Map().PickOrbit(Local, FVector2D(Geometry.GetLocalSize()), Ut);
	};
	auto FindOrbit = [&Orbit](FVector2D& Out)
	{
		for (int32 I = 1; I < 40; ++I)
		{
			if (Orbit(I / 40.0, Out))
			{
				return true;
			}
		}
		return false;
	};
	FVector2D OnOrbit;
	if (!TestTrue(TEXT("a free point of the orbit is on the screen"), FindOrbit(OnOrbit)))
	{
		F.Picture(TEXT("no_orbit_point"));
		return false;
	}
	F.ClickAt(OnOrbit);
	const double Now = F.Sim().FrameState().Ut;
	const double To = F.Map().AddMenuUt();
	TestTrue(TEXT("the menu is titled with the time to the point"), F.Map().MenuTitle().StartsWith(TEXT("T ")));
	F.Picture(TEXT("orbit_menu"));
	TestTrue(TEXT("add maneuver"), F.ChooseEntry(KspCommand::ManeuverAdd));
	FKspMapData Data;
	F.Sim().ReadMap(Data);
	TestTrue(TEXT("core has the maneuver at the clicked point"), Data.Maneuvers.Num() == 1 && FMath::Abs(Data.Maneuvers[0].Ut - To) < 1.0e-6);
	F.Shell->MutableSim()->SubmitCommand(KspCommand::ManeuverRemove, 0);
	F.Step(10);
	if (TestTrue(TEXT("the orbit again"), FindOrbit(OnOrbit)))
	{
		F.ClickAt(OnOrbit);
		const double Until = F.Map().AddMenuUt();
		FString Offered = F.Map().MenuTitle();
		for (const FKspMapMenuEntry& E : F.Map().MenuEntries())
		{
			Offered += FString::Printf(TEXT(" | %s %d %d"), *E.Label, E.Command, E.bEnabled ? 1 : 0);
		}
		AddInfo(FString::Printf(TEXT("second click at %s: %s"), *OnOrbit.ToString(), *Offered));
		F.Picture(TEXT("orbit_menu_second"));
		TestTrue(TEXT("warp to here"), F.ChooseEntry(KspMapCmd::WarpTo));
		for (int32 I = 0; I < 200 && F.Sim().FrameState().Ut < Until - 5.0; ++I)
		{
			F.Step(20);
		}
		AddInfo(FString::Printf(TEXT("warp to here: %.0f s ahead of %.0f, now %.0f s past the click"), Until - Now, Now, F.Sim().FrameState().Ut - Now));
		TestTrue(TEXT("core warped to that time"), FMath::Abs(F.Sim().FrameState().Ut - Until) < 60.0);
	}

	// ---- the planetary resources app and its overlay ----
	// the planet's panels are there while the map looks at the planet: Tab steps the focus from the vessel on to the Sun, then Kerbin
	const auto Focus = [&F]()
	{
		FKspMapData Look;
		F.Sim().ReadMap(Look);
		return Look.TargetIndex;
	};
	for (int32 I = 0; I < 40 && Focus() != 1; ++I)
	{
		F.Tap(EKeys::Tab);
	}
	TestEqual(TEXT("the map looks at Kerbin"), Focus(), 1);
	F.Step(60);
	// the distance stays the one of the last target: the wheel brings the planet to about a third of the picture's height
	F.Mouse = FVector2D(400.0, 360.0);
	for (int32 I = 0; I < 200; ++I)
	{
		FKspMapData Look;
		F.Sim().ReadMap(Look);
		const double Units = Look.CameraDistance;
		if (Units > 250.0 && Units < 450.0)
		{
			break;
		}
		F.Shell->GetInputDevice()->MouseWheel(Units > 350.0 ? 1.0f : -1.0f);
		F.Step(2);
	}
	F.Step(60);
	{
		FKspMapData Look;
		F.Sim().ReadMap(Look);
		AddInfo(FString::Printf(TEXT("map camera %.0f scaled units from Kerbin's centre (radius 100)"), Look.CameraDistance));
	}
	F.ClickPanel(FString::Printf(TEXT("kb_%d"), KspKbApp::PlanetResources));
	TArray<FKspKbRowData> Rows;
	FKspPanels::Panel(F.Sim(), KspKbApp::PlanetResources, Rows);
	FString Listed;
	for (const FKspKbRowData& R : Rows)
	{
		Listed += FString::Printf(TEXT("[%d %s %s] "), R.Kind, *R.Label, *R.Value);
	}
	AddInfo(FString::Printf(TEXT("planet resources: %s"), *Listed));
	F.Picture(TEXT("resources_app"));
	const int32 Ore = Rows.IndexOfByPredicate([](const FKspKbRowData& R) { return R.Kind == KspKbRow::Resource && R.Label.Contains(TEXT("Ore")); });
	if (!TestTrue(TEXT("Ore is listed"), Ore != INDEX_NONE))
	{
		return false;
	}
	FKspMapOverlay Overlay;
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestFalse(TEXT("no overlay yet"), Overlay.bActive);
	F.ClickPanel(FString::Printf(TEXT("kb_resource_%d"), Ore));
	F.Step(10);
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestTrue(TEXT("core shows Ore over Kerbin"), Overlay.bActive && Overlay.BodyId == 1 && Overlay.Width == 512 && Overlay.Height == 256 &&
		Overlay.Pixels.Num() == 512 * 256 * 4);
	const UStaticMeshComponent* Sphere = F.Shell->GetSky() ? F.Shell->GetSky()->GetOverlay() : nullptr;
	TestTrue(TEXT("the shell draws it on the body"), Sphere && !Sphere->bHiddenInGame);
	F.Picture(TEXT("overlay_ore"));
	const uint32 First = Overlay.Revision;
	const int32 Style = Overlay.Style;
	F.ClickPanel(TEXT("kb_overlay_style"));
	F.ClickPanel(TEXT("kb_overlay_color"));
	F.ClickPanel(TEXT("kb_overlay_color"));
	F.ClickPanel(TEXT("kb_overlay_more"));
	F.Step(10);
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestTrue(TEXT("style, colour and cut-off are core's"), Overlay.Style == Style % 3 + 1 && Overlay.ColorMode == 2 && Overlay.Cutoff == 10 && Overlay.Revision != First);
	F.Picture(TEXT("overlay_ore_heat"));
	F.ClickPanel(FString::Printf(TEXT("kb_resource_%d"), Ore));
	F.Step(10);
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestFalse(TEXT("a second click takes it off"), Overlay.bActive);
	TestNull(TEXT("and the sphere is gone"), F.Shell->GetSky()->GetOverlay());

	// WP-FIX-30: the cheat screen's "biomes visible in map": the game's biome map takes the overlay's place
	TestEqual(TEXT("cheat on"), FKspDebug::Execute(*F.Shell->MutableSim(), TEXT("/cheat biomesvisible on")).Status, int32(KspConsoleStatus::Ok));
	F.Step(30);
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestTrue(TEXT("Kerbin's biome map"), Overlay.bActive && Overlay.BodyId == 1 && Overlay.Width == 4096 && Overlay.Height == 2048);
	F.Picture(TEXT("overlay_biomes"));
	TestEqual(TEXT("cheat off"), FKspDebug::Execute(*F.Shell->MutableSim(), TEXT("/cheat biomesvisible off")).Status, int32(KspConsoleStatus::Ok));
	F.Step(10);
	FKspMapExtras::Overlay(F.Sim(), Overlay);
	TestFalse(TEXT("and off again"), Overlay.bActive);
	return true;
}

#endif
