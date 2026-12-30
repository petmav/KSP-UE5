// WP-UE-14b, headless: the burn gauge and target markers, the orbit lines' visibility, vessel switching and the part window, each compared
// with core's own values of the same frame. Run:  Scripts\test.ps1 -Filter KspUe5.FlightScreen
// With -Render the tests also draw the screen's widgets (not the 3D scene) to ue5/Saved/FlightScreen/*.png, for a look at the layout.
#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Layout/ArrangedChildren.h"
#include "ImageUtils.h"
#include "KspBurnBar.h"
#include "KspCamera.h"
#include "KspEva.h"
#include "KspEvaHost.h"
#include "KspHud.h"
#include "KspHudGauges.h"
#include "KspInputDevice.h"
#include "KspMapValues.h"
#include "KspMapView.h"
#include "KspNavball.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspSceneFlow.h"
#include "KspScreenLayers.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "KspHudAssets.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspFlightScreen
{
	const FIntPoint ViewSize(1280, 720);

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

	/** The texts of the HUD and of its message layer. */
	void HudTexts(SKspHud& Hud, TMap<FName, FString>& Out)
	{
		Texts(Hud, Out);
		Texts(Hud.GetMessageLayer().Get(), Out);
	}

	/** Where a widget below Widget is laid out, without drawing. */
	bool Place(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const SWidget* Target, FSlateRect& Out)
	{
		if (&Widget.Get() == Target)
		{
			Out = Geometry.GetLayoutBoundingRect();
			return true;
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 I = 0; I < Children.Num(); ++I)
		{
			if (Place(Children[I].Widget, Children[I].Geometry, Target, Out))
			{
				return true;
			}
		}
		return false;
	}

	/** The test's own reading of a TextMeshPro string: what is outside the angle brackets. */
	FString Outside(const FString& Rich)
	{
		FString Out;
		int32 Depth = 0;
		for (const TCHAR C : Rich)
		{
			Depth += C == TEXT('<') ? 1 : 0;
			if (Depth == 0)
			{
				Out.AppendChar(C);
			}
			Depth -= C == TEXT('>') ? 1 : 0;
		}
		return Out;
	}

	/** The vessels that are no asteroid or comet: those appear in every game (ScenarioDiscoverableObjects.cs:183), beside what a test flies. */
	TArray<FKspVesselState> CraftOf(const FKspSim& Sim)
	{
		return TArray<FKspVesselState>(Sim.Vessels()).FilterByPredicate([](const FKspVesselState& V) { return V.VesselType != KspVesselType::SpaceObject; });
	}

	/** A core position (metres, core axes) in the map's units. */
	FVector Scaled(const FVector& Core) { return FVector(Core.Z, Core.X, Core.Y) * (100.0 / 6000.0); }

	/** Moves the first vessel of a save into a circular equatorial orbit (core/tests/capi/capi_vessel_switch.c does the same). */
	bool PutInOrbit(const FString& File, int32 Body, double Sma)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *File))
		{
			return false;
		}
		int32 Depth = 0, Vessel = -1, Orbit = -1, Changed = 0;
		bool bDone = false;
		FString Last;
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			FString Name, Value;
			if (Word == TEXT("{"))
			{
				++Depth;
				if (Last == TEXT("VESSEL") && Vessel < 0 && !bDone)
				{
					Vessel = Depth;
				}
				else if (Last == TEXT("ORBIT") && Vessel >= 0 && Depth == Vessel + 1)
				{
					Orbit = Depth;
				}
			}
			else if (Word == TEXT("}"))
			{
				Orbit = Depth == Orbit ? -1 : Orbit;
				if (Depth == Vessel)
				{
					Vessel = -1;
					bDone = true;
				}
				--Depth;
			}
			else if (Word.Split(TEXT("="), &Name, &Value) && (Depth == Orbit || Depth == Vessel) && Vessel >= 0)
			{
				Name.TrimEndInline();
				FString New = TEXT("?");
				if (Depth == Orbit)
				{
					New = Name == TEXT("SMA") ? FString::SanitizeFloat(Sma) : Name == TEXT("REF") ? FString::FromInt(Body)
						: Name == TEXT("ECC") || Name == TEXT("INC") || Name == TEXT("LPE") || Name == TEXT("LAN") || Name == TEXT("MNA") ? TEXT("0") : New;
				}
				else
				{
					New = Name == TEXT("sit") ? TEXT("ORBITING") : Name == TEXT("landed") ? TEXT("False")
						: Name == TEXT("landedAt") || Name == TEXT("displaylandedAt") ? TEXT("") : New;
				}
				if (New != TEXT("?"))
				{
					Line = Name + TEXT(" = ") + New;
					++Changed;
				}
			}
			Last = Word;
		}
		return Changed >= 9 && FFileHelper::SaveStringArrayToFile(Lines, *File);
	}

	/** Kerbal 1 (a stock craft without launch clamps) in a 200 km orbit of Kerbin, shown headless. */
	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		FVector2D Mouse = FVector2D(0.0, 0.0);
		double Clock = 0.0;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight() { Shell->StopSim(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }

		static FString CraftFile(const TCHAR* Name)
		{
			return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), Name);
		}

		bool Start(const TCHAR* Save, bool bOrbit, const FString& InCraft = FString())
		{
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(Save);
			const FString Craft = InCraft.IsEmpty() ? CraftFile(TEXT("Kerbal 1.craft")) : InCraft;
			const FString Quick = FPaths::Combine(Config.SavesDir, Save, TEXT("quicksave.sfs"));
			// the extraction's map values reach core through its configuration; the parts still come from the mirror
			const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (FPaths::DirectoryExists(Extraction))
			{
				Config.ExtractionRoot = Extraction;
			}
			IFileManager::Get().Delete(*Quick, false, true, true);
			FString Error;
			if (!Shell->StartSandboxFlight(Config, Save, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(Error);
				return false;
			}
			Drive();
			Step(150);
			if (!bOrbit)
			{
				return Shell->GetSim() != nullptr;
			}
			Tap(EKeys::F5);
			Step(5);
			if (!T.TestTrue(TEXT("the quicksave moves into orbit"), PutInOrbit(Quick, 1, 800000.0)) ||
				!T.TestTrue(TEXT("resume"), FKspSceneFlow::ResumeQuickSave(*Shell->MutableSim(), Save)))
			{
				return false;
			}
			Step(150);
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim()) && T.TestNotNull(TEXT("an active vessel"), Sim().ActiveVessel()) &&
				T.TestEqual(TEXT("orbiting"), Sim().ActiveVessel()->Situation, 32);
		}

		/** Fixed time steps and this test's mouse and keys as the frame's input. */
		void Drive()
		{
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				const bool bHover = (Shell->GetHud() && Shell->GetHud()->IsPointerOverUi());
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, Mouse, true, bHover, float(Clock));
				return true;
			};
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
			Step();
			Shell->GetInputDevice()->KeyUp(Key);
			Step();
		}

		void Click(const TCHAR* Name)
		{
			const TSharedPtr<SWidget> Button = Shell->GetHud()->Control(Name);
			if (T.TestTrue(FString::Printf(TEXT("the button %s is there"), Name), Button.IsValid()))
			{
				StaticCastSharedPtr<SButton>(Button)->SimulateClick();
			}
			Step(2);
		}

		FKspMapData Map() const
		{
			FKspMapData Data;
			Sim().ReadMap(Data);
			return Data;
		}

		FKspHudData Hud() const
		{
			FKspHudData Data;
			Sim().ReadHud(Data);
			return Data;
		}

		/** A left click on a map node, then on the line of its menu that sends Command. */
		bool ChooseInMap(FName NodeTag, int32 Command)
		{
			SKspMapView& View = *Shell->GetMapView();
			const FVector2D Size(ViewSize);
			const FKspMapNode* Node = View.FindNode(NodeTag);
			FVector2D At;
			if (!Node || !View.Project(Node->Position, Size, At))
			{
				return false;
			}
			View.Press(At, Size, false);
			const int32 Row = View.MenuEntries().IndexOfByPredicate([Command](const FKspMapMenuEntry& E) { return E.Command == Command; });
			const bool bFound = Row != INDEX_NONE;
			if (bFound)
			{
				View.Press(View.AddMenuPosition() + FVector2D(20.0, SKspMapView::MenuRow * (Row + 0.5)), Size, false);
			}
			Step(3);
			return bFound;
		}
	};

	/** The widgets of the flight screen over black, as the viewport stacks them, to Saved/FlightScreen/<Name>.png (local only: game textures). */
	void Picture(FFlight& F, const TCHAR* Name)
	{
		if (!FApp::CanEverRender())
		{
			return;
		}
		const TSharedRef<SOverlay> Screen = SNew(SOverlay);
		Screen->AddSlot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 1.0f))];
		if (F.Sim().Camera().bMapValid && F.Shell->GetMapView())
		{
			Screen->AddSlot()[F.Shell->GetMapView().ToSharedRef()];
		}
		Screen->AddSlot()[F.Shell->GetHud().ToSharedRef()];
		for (const uint32 Part : F.Shell->GetPartWindow()->GetOpenParts())
		{
			if (const TSharedPtr<SKspPartWindow> Window = F.Shell->GetPartWindow()->GetWindow(Part))
			{
				Screen->AddSlot()[Window.ToSharedRef()];
			}
		}
		Screen->AddSlot()[F.Shell->GetHud()->GetMessageLayer()];
		if (F.Shell->GetEvaHost()->GetWidget())
		{
			Screen->AddSlot()[F.Shell->GetEvaHost()->GetWidget().ToSharedRef()];
		}
		// Slate encodes to display values itself, so the target stores them as they are (CreateTargetFor's sRGB target encodes them again)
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
		const FString File = FPaths::ProjectSavedDir() / TEXT("FlightScreen") / FString(Name) + TEXT(".png");
		F.T.TestTrue(FString::Printf(TEXT("picture %s"), *File), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), ViewSize.X, ViewSize.Y)));
	}

	/** The navball stands in the middle of the screen whatever is shown beside it: its speed display is centred on it. */
	void CheckNavballPlace(FAutomationTestBase& T, FFlight& F, const TCHAR* When)
	{
		const TSharedRef<SWidget> Hud = F.Shell->GetHud().ToSharedRef();
		Hud->SlatePrepass(1.0f);
		FSlateRect Rect;
		const bool bFound = Place(Hud, FGeometry::MakeRoot(FVector2f(ViewSize), FSlateLayoutTransform()), F.Shell->GetHud()->Control("speed").Get(), Rect);
		const double Off = 0.5 * (Rect.Left + Rect.Right) - 0.5 * ViewSize.X;
		T.TestTrue(FString::Printf(TEXT("%s: the navball is in the middle (%.1f px off)"), When, Off), bFound && FMath::Abs(Off) < 5.0);
	}

	/** The burn panel's widgets against core's burn view of the same frame. */
	void CheckBurn(FAutomationTestBase& T, FFlight& F)
	{
		const FKspBurnView Burn = F.Hud().Burn;
		SKspHud& Hud = *F.Shell->GetHud();
		TMap<FName, FString> W;
		Texts(Hud, W);
		T.TestEqual(TEXT("the burn panel shows with a node"), Hud.Control("BurnPanel")->GetVisibility() == EVisibility::Visible, Burn.bShown);
		if (!Burn.bShown)
		{
			return;
		}
		T.TestEqual(TEXT("burn time"), W.FindRef("burn_time"), Outside(Burn.BurnTimeText));
		T.TestEqual(TEXT("node time"), W.FindRef("burn_node_time"), Outside(Burn.NodeTimeText));
		T.TestEqual(TEXT("start burn"), W.FindRef("burn_start"), Outside(Burn.StartBurnText));
		T.TestEqual(TEXT("percentage"), W.FindRef("burn_percent"), Outside(Burn.PercentText));
		T.TestEqual(TEXT("the gauge's fill"), double(Hud.GetBurnBar().Fill()), FMath::Clamp(double(Burn.GaugeValue) / double(Burn.GaugeMax), 0.0, 1.0), 1.0e-6);
		T.TestEqual(TEXT("the gauge's red part"), double(Hud.GetBurnBar().RedFill()),
			Burn.bRedGauge ? FMath::Clamp(double(Burn.RedGaugeValue) / double(Burn.RedGaugeMax), 0.0, 1.0) : 0.0, 1.0e-6);
		int32 Inside = 0;
		for (const FKspBurnStageMarker& M : Burn.Markers)
		{
			Inside += M.MaxValue > 0.0f && M.Value >= 0.0 && M.Value <= double(M.MaxValue) ? 1 : 0;
		}
		T.TestEqual(TEXT("stage ticks on the gauge"), Hud.GetBurnBar().Marks().Num(), Inside);
		auto Button = [&](const TCHAR* Name, bool bShown, bool bEnabled)
		{
			const TSharedPtr<SWidget> Widget = Hud.Control(Name);
			T.TestEqual(FString::Printf(TEXT("%s shown"), Name), Widget->GetVisibility() == EVisibility::Visible, bShown);
			T.TestEqual(FString::Printf(TEXT("%s enabled"), Name), !bShown || Widget->IsEnabled(), !bShown || bEnabled);
		};
		Button(TEXT("burn_warp"), true, Burn.bWarpToEnabled);
		Button(TEXT("burn_accept"), Burn.bAcceptShown, true);
		Button(TEXT("burn_dismiss"), Burn.bDismissShown, Burn.bDismissEnabled);
		Button(TEXT("burn_minus"), true, Burn.bPercentButtonsEnabled);
	}

	/** Every loaded part has one actor, at its place of this frame; every actor belongs to such a part. */
	int32 CheckActors(FAutomationTestBase& T, FFlight& F, const TCHAR* When)
	{
		int32 Wrong = 0;
		TSet<const AActor*> Owners;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			const FKspPartInstance* Instance = F.Shell->GetPartInstance(Part.Id);
			const USceneComponent* Root = Instance ? Instance->Root.Get() : nullptr;
			if (!Root || !Root->GetComponentLocation().Equals(F.Shell->GetAnchor().ToWorld(Part.Position), 1.0e-3))
			{
				++Wrong;
				continue;
			}
			Owners.Add(Root->GetOwner());
		}
		int32 Actors = 0;
		for (TActorIterator<AActor> It(F.World.World); It; ++It)
		{
			Actors += It->GetRootComponent() && It->GetRootComponent()->GetFName() == FName("Part") ? 1 : 0;
		}
		T.TestEqual(FString::Printf(TEXT("%s: parts without an actor at their place"), When), Wrong, 0);
		T.TestEqual(FString::Printf(TEXT("%s: one actor per part"), When), Owners.Num(), F.Sim().Parts().Num());
		T.TestEqual(FString::Printf(TEXT("%s: part actors in the world"), When), Actors, F.Sim().Parts().Num());
		return Actors;
	}

	/** Camera, staging stack and HUD belong to the active vessel. */
	void CheckFollows(FAutomationTestBase& T, FFlight& F, int32 VesselId, const TCHAR* When)
	{
		const FKspVesselState* Active = F.Sim().ActiveVessel();
		if (!T.TestNotNull(TEXT("an active vessel"), Active) || !T.TestEqual(FString::Printf(TEXT("%s: the active vessel"), When), Active->Id, VesselId))
		{
			return;
		}
		const AKspCamera* Camera = F.Shell->GetCamera();
		const FVector To = (F.Shell->GetAnchor().ToWorld(Active->Com) - Camera->GetActorLocation()).GetSafeNormal();
		const double Aim = FVector::DotProduct(Camera->GetActorForwardVector(), To);
		T.TestTrue(FString::Printf(TEXT("%s: the camera looks at it (cos %.4f)"), When, Aim), Aim > 0.99);
		const FKspHudData Data = F.Hud();
		TMap<FName, FString> W;
		HudTexts(*F.Shell->GetHud(), W);
		int32 Icons = 0, Foreign = 0, Missing = 0;
		for (const FKspStagingStage& Stage : Data.Staging.Stages)
		{
			for (const FKspStagingIcon& Icon : Stage.Icons)
			{
				if (!Icon.bActive || Icon.bGrouped)
				{
					continue;
				}
				++Icons;
				const FKspPartState* Part = F.Sim().Parts().FindByPredicate([&Icon](const FKspPartState& P) { return P.Id == Icon.PartId; });
				Foreign += !Part || Part->VesselId != VesselId ? 1 : 0;
				Missing += W.Contains(FName(*FString::Printf(TEXT("icon_%u"), Icon.PartId))) ? 0 : 1;
			}
		}
		int32 Shown = 0;
		for (const TPair<FName, FString>& Pair : W)
		{
			Shown += Pair.Key.ToString().StartsWith(TEXT("icon_")) ? 1 : 0;
		}
		T.TestTrue(FString::Printf(TEXT("%s: it has staging icons"), When), Icons > 0);
		T.TestEqual(FString::Printf(TEXT("%s: icons of another vessel"), When), Foreign, 0);
		T.TestEqual(FString::Printf(TEXT("%s: icons not on the HUD"), When), Missing, 0);
		T.TestEqual(FString::Printf(TEXT("%s: icons on the HUD"), When), Shown, Icons);
		T.TestEqual(FString::Printf(TEXT("%s: the current stage"), When), W.FindRef("stage_current"), FString::Printf(TEXT("STAGE %d"), Data.Staging.CurrentStage));
	}

	/** The decoupler with a "Decouple" button farthest from the root part: the split leaves the pod its engine. */
	uint32 FindDecoupler(const FKspSim& Sim)
	{
		uint32 Best = 0;
		double Farthest = -1.0;
		const FKspVesselState* Active = Sim.ActiveVessel();
		TArray<FKspPartWindowItem> Items;
		for (const FKspPartState& Part : Sim.Parts())
		{
			Sim.ReadPartWindow(Part.Id, Items);
			const double Distance = FVector::Dist(Part.Position, Active->RootPosition);
			if (Distance > Farthest && FKspGame::ModelName(Part.ModelId) == TEXT("Decoupler.1") &&
				Items.ContainsByPredicate([](const FKspPartWindowItem& I) { return I.Kind == KspPartItem::Event && I.Name == TEXT("Decouple"); }))
			{
				Best = Part.Id;
				Farthest = Distance;
			}
		}
		return Best;
	}
}

// A target chosen in the map, its markers in the map and on the navball, a maneuver and the burn panel with every button, the filter bar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspBurnTargetTest, "KspUe5.FlightScreen.BurnAndTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspBurnTargetTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("burntarget"), true))
		{
			return false;
		}
		CheckBurn(*this, F);   // no node: hidden
		CheckNavballPlace(*this, F, TEXT("no node"));
		F.Tap(EKeys::M);
		F.Step(30);
		if (!TestTrue(TEXT("M shows the map"), F.Sim().Camera().bMapValid && F.Shell->GetMapView().IsValid()))
		{
			return false;
		}
		SKspMapView& Map = *F.Shell->GetMapView();

		// ---- the Mun (body 2) as target, by its menu ----
		TestEqual(TEXT("no target yet"), F.Map().Target.BodyId, -1);
		TestTrue(TEXT("the Mun's menu offers it as target"), F.ChooseInMap(TEXT("node_body_2"), KspCommand::SetTargetBody));
		FKspMapData Data = F.Map();
		TestEqual(TEXT("core's target is the Mun"), Data.Target.BodyId, 2);
		TestTrue(TEXT("core has markers for it"), !Data.Target.Markers.IsEmpty());
		int32 Drawn = 0;
		for (const FKspMapNode& Node : Map.Nodes())
		{
			Drawn += Node.Tag.ToString().StartsWith(TEXT("target_")) ? 1 : 0;
		}
		TestEqual(TEXT("target markers in the map"), Drawn, Data.Target.Markers.Num());
		for (const FKspTargetMarkerView& Marker : Data.Target.Markers)
		{
			const FKspMapNode* Node = Map.FindNode(FName(*FString::Printf(TEXT("target_%d"), Marker.Kind)));
			TestTrue(FString::Printf(TEXT("marker %d is where core has it, with its text"), Marker.Kind),
				Node && FVector::Dist(Node->Position, Scaled(Marker.Position)) <= 1.0e-6 * Scaled(Marker.Position).Size() && Node->Caption.StartsWith(Marker.Text[0]));
			AddInfo(FString::Printf(TEXT("target marker %d: %s"), Marker.Kind, Node ? *Node->Caption.Replace(TEXT("\n"), TEXT(" | ")) : TEXT("-")));
		}

		Picture(F, TEXT("map_target"));

		// ---- the target on the navball ----
		const FKspNavballView Ball = F.Hud().Navball;
		int32 TargetMarkers = 0;
		for (int32 I = 0; I < KspMarker::Count; ++I)
		{
			FVector2f At;
			const bool bShown = F.Shell->GetHud()->NavMarkerOffset(I, At);
			TestEqual(FString::Printf(TEXT("navball marker %d shown"), I), bShown, Ball.Markers[I].bActive);
			if (bShown)
			{
				const FVector3f& P = Ball.Markers[I].LocalPosition;
				const float Length = FMath::Sqrt(P.X * P.X + P.Y * P.Y + P.Z * P.Z);
				TestTrue(FString::Printf(TEXT("navball marker %d position"), I), FMath::Abs(At.X - P.X / Length) < 1.0e-5f && FMath::Abs(At.Y + P.Y / Length) < 1.0e-5f);
				TargetMarkers += I >= KspMarker::Target ? 1 : 0;
			}
		}
		TestTrue(TEXT("the navball shows the target or its opposite"), TargetMarkers > 0);

		// ---- a maneuver: 200 m/s prograde in ten minutes ----
		F.Shell->MutableSim()->SubmitCommand(KspCommand::ManeuverAdd, 0, 0, F.Sim().FrameState().Ut + 600.0);
		F.Step(2);
		F.Shell->MutableSim()->SubmitCommand(KspCommand::ManeuverSetDv, 0, 2, 200.0);
		F.Step(5);
		FKspBurnView Burn = F.Hud().Burn;
		if (!TestTrue(TEXT("core shows the burn"), Burn.bShown))
		{
			return false;
		}
		CheckNavballPlace(*this, F, TEXT("with a node"));
		TestTrue(TEXT("the gauge starts full"), F.Shell->GetHud()->GetBurnBar().Fill() > 0.99f);
		AddInfo(FString::Printf(TEXT("burn: gauge %.1f / %.1f, %d stage markers, %d%%, '%s' '%s'"), Burn.GaugeValue, Burn.GaugeMax, Burn.Markers.Num(),
			Burn.BurnBeforePercent, *Outside(Burn.NodeTimeText), *Outside(Burn.BurnTimeText)));
		for (int32 I = 0; I < 60; ++I)
		{
			F.Step();
			CheckBurn(*this, F);
		}
		// the extended read-outs, then the percentage
		F.Click(TEXT("burn_extended_on"));
		TestTrue(TEXT("the extended read-outs show"), F.Hud().Burn.bStartBurnShown && F.Hud().Burn.bBurnBeforeShown);
		CheckBurn(*this, F);
		const int32 Percent = F.Hud().Burn.BurnBeforePercent;
		F.Click(TEXT("burn_minus"));
		TestTrue(TEXT("minus lowers the percentage"), F.Hud().Burn.BurnBeforePercent < Percent);
		CheckBurn(*this, F);
		F.Click(TEXT("burn_plus"));
		TestEqual(TEXT("plus raises it again"), F.Hud().Burn.BurnBeforePercent, Percent);
		F.Click(TEXT("burn_extended_off"));
		TestFalse(TEXT("the extended read-outs hide"), F.Hud().Burn.bStartBurnShown);
		CheckBurn(*this, F);
		Picture(F, TEXT("map_burn"));
		// a node the vessel cannot fly: the red part
		F.Shell->MutableSim()->SubmitCommand(KspCommand::ManeuverSetDv, 0, 2, 30000.0);
		F.Step(5);
		TestTrue(TEXT("core reports too little delta-v"), F.Hud().Burn.bRedGauge);
		TestTrue(TEXT("the gauge has a red part"), F.Shell->GetHud()->GetBurnBar().RedFill() > 0.0f);
		Picture(F, TEXT("map_burn_red"));
		CheckBurn(*this, F);
		F.Shell->MutableSim()->SubmitCommand(KspCommand::ManeuverSetDv, 0, 2, 200.0);
		F.Step(5);
		// warp to the node
		const float Rate = F.Sim().FrameState().WarpRate;
		F.Click(TEXT("burn_warp"));
		F.Step(50);
		TestTrue(TEXT("the warp button starts the warp"), F.Sim().FrameState().WarpRate > Rate);
		CheckBurn(*this, F);
		// KSP warps to WARP_TO_MANNODE_MARGIN (60 s) before the start of the burn (NavBallBurnVector.cs:620) and slows down by itself
		auto NodeIn = [&F]() { const FKspMapData Data = F.Map(); return Data.Maneuvers.IsEmpty() ? -1.0 : double(Data.Maneuvers[0].TimeTo); };
		for (int32 I = 0; I < 8000 && F.Sim().FrameState().WarpRate > 1.0f && (I % 50 != 0 || NodeIn() > 20.0); ++I)
		{
			F.Step();
		}
		AddInfo(FString::Printf(TEXT("warp to the node: rate %.0f with the node in %.1f s"), F.Sim().FrameState().WarpRate, NodeIn()));
		TestEqual(TEXT("the warp slows down to real time by itself"), F.Sim().FrameState().WarpRate, 1.0f);
		TestTrue(TEXT("the warp ends a minute before the burn, whose first half is before the node"), NodeIn() > 55.0 && NodeIn() < 120.0);
		F.Step(60);
		if (TestTrue(TEXT("the burn can be dismissed"), F.Hud().Burn.bShown && F.Hud().Burn.bDismissShown && F.Hud().Burn.bDismissEnabled))
		{
			F.Click(TEXT("burn_dismiss"));
			TestTrue(TEXT("dismiss removes the node"), F.Map().Maneuvers.IsEmpty());
		}
		CheckBurn(*this, F);

		// ---- unset the target ----
		TestTrue(TEXT("the Mun's menu offers to unset it"), F.ChooseInMap(TEXT("node_body_2"), KspCommand::ClearTarget));
		TestEqual(TEXT("no target any more"), F.Map().Target.BodyId, -1);
		TestFalse(TEXT("no target marker is left in the map"),
			Map.Nodes().ContainsByPredicate([](const FKspMapNode& N) { return N.Tag.ToString().StartsWith(TEXT("target_")); }));

		// ---- the filter bar: left click toggles, right click shows one type alone ----
		SKspHud& Hud = *F.Shell->GetHud();
		TestTrue(TEXT("the filter bar shows in the map"), Hud.Control("FilterPanel")->GetVisibility() == EVisibility::Visible);
		auto FilterClick = [&](int32 Bit, const FKey& Button)
		{
			const FPointerEvent Event(0, FVector2D::ZeroVector, FVector2D::ZeroVector, TSet<FKey>{ Button }, Button, 0.0f, FModifierKeysState());
			Hud.Control(FName(*FString::Printf(TEXT("filter_%x"), Bit)))->OnMouseButtonDown(FGeometry(), Event);
			F.Step(2);
		};
		auto FilterMatches = [&](const TCHAR* When)
		{
			const int32 Filter = F.Hud().MapFilter;
			for (int32 Bit = 1; Bit <= KspMapFilter::DeployedScience; Bit <<= 1)
			{
				if (Hud.Control(FName(*FString::Printf(TEXT("filter_%x"), Bit))))
				{
					TestEqual(FString::Printf(TEXT("%s: filter button %x"), When, Bit), Hud.IsFilterLit(Bit), (Filter & Bit) != 0);
				}
			}
			return Filter;
		};
		const int32 Before = FilterMatches(TEXT("at first"));
		FilterClick(KspMapFilter::Debris, EKeys::LeftMouseButton);
		TestEqual(TEXT("left click toggles debris"), FilterMatches(TEXT("debris toggled")) ^ Before, KspMapFilter::Debris);
		FilterClick(KspMapFilter::Probes, EKeys::RightMouseButton);
		const int32 Solo = FilterMatches(TEXT("probes alone"));
		Picture(F, TEXT("map_filter_probes"));
		TestTrue(TEXT("right click shows probes alone"), (Solo & KspMapFilter::Probes) != 0 && (Solo & (KspMapFilter::Ships | KspMapFilter::Debris)) == 0);
		F.Tap(EKeys::M);
		F.Step(5);
		TestTrue(TEXT("the filter bar goes with the map"), Hud.Control("FilterPanel")->GetVisibility() == EVisibility::Collapsed);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// Every orbit line of the map is there exactly when core says so, with core's opacity, while the camera distance sweeps over the ratios.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspOrbitLinesTest, "KspUe5.FlightScreen.OrbitLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspOrbitLinesTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("orbitlines"), true))
		{
			return false;
		}
		TMap<FString, FVector2f> Ratios;
		const bool bRatios = LoadKspBodyOrbitRatios(FKspGame::GetConfig().ExtractionRoot, Ratios);
		F.Tap(EKeys::M);
		F.Step(5);
		if (!TestTrue(TEXT("M shows the map"), F.Sim().Camera().bMapValid && F.Shell->GetMapView().IsValid()))
		{
			return false;
		}
		const SKspMapView& Map = *F.Shell->GetMapView();
		int32 Compared = 0, Hidden = 0, Partial = 0, Wrong = 0, Known = 0, Bodies = 0;
		for (int32 Frame = 0; Frame < 500 && F.Shell->GetSim(); ++Frame)
		{
			F.Shell->GetInputDevice()->MouseWheel(Frame < 250 ? -1.0f : 1.0f);   // out, then in
			F.Step();
			Known = Bodies = 0;
			for (const FKspOrbitLine& O : F.Map().Orbits)
			{
				const FName Tag(*(O.BodyId < 0 ? FString::Printf(TEXT("orbit_vessel_%d"), O.VesselId) : FString::Printf(TEXT("orbit_body_%d"), O.BodyId)));
				const FKspMapLine* Line = Map.Lines().FindByPredicate([Tag](const FKspMapLine& L) { return L.Tag == Tag; });
				const bool bExpected = O.bLineActive && O.LineOpacity > 0.0f;
				++Compared;
				Hidden += bExpected ? 0 : 1;
				Partial += bExpected && O.LineOpacity < 1.0f ? 1 : 0;
				Bodies += O.BodyId >= 0 ? 1 : 0;
				Known += O.BodyId >= 0 && O.bOpacityKnown ? 1 : 0;
				if ((Line != nullptr) != bExpected || (Line && Line->Color.A != O.LineOpacity))
				{
					if (++Wrong <= 10)
					{
						AddError(FString::Printf(TEXT("frame %d, line %s: drawn %d with %.3f, core has active %d, opacity %.3f"), Frame, *Tag.ToString(),
							int32(Line != nullptr), Line ? Line->Color.A : 0.0f, int32(O.bLineActive), O.LineOpacity));
					}
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%d orbit lines compared, %d hidden, %d partly faded, %d wrong; ratios of %d of %d bodies known (%d in the extraction)"),
			Compared, Hidden, Partial, Wrong, Known, Bodies, Ratios.Num()));
		TestTrue(TEXT("lines were compared"), Compared > 0 && Bodies > 0);
		TestTrue(TEXT("core hides some lines"), Hidden > 0);
		if (bRatios)
		{
			TestEqual(TEXT("core has every body's camera ratios"), Known, Bodies);
			TestTrue(TEXT("lines fade with the distance"), Partial > 0);
		}
		else
		{
			AddInfo(TEXT("no ui/map_values.json: the body lines do not fade"));
		}
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

namespace KspFlightScreen
{
	/** A craft file with every second part of a name without its liquid fuel, written beside the saves. */
	FString Drained(const FString& Craft, const TCHAR* PartName, const FString& To)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Craft))
		{
			return FString();
		}
		int32 Found = 0, Changed = 0;
		bool bEmpty = false, bFuel = false;
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			if (Word.StartsWith(TEXT("part = ")))
			{
				const bool bMatch = Word.StartsWith(FString(TEXT("part = ")) + PartName + TEXT("_"));
				bEmpty = bMatch && Found % 2 == 1;
				Found += bMatch ? 1 : 0;
			}
			else if (Word.StartsWith(TEXT("name = ")))
			{
				bFuel = Word == TEXT("name = LiquidFuel");
			}
			else if (bEmpty && bFuel && Word.StartsWith(TEXT("amount = ")))
			{
				Line = TEXT("amount = 0");
				++Changed;
			}
		}
		return Changed > 0 && FFileHelper::SaveStringArrayToFile(Lines, *To) ? To : FString();
	}

	const FKspPartResourceRow* FindRow(const TArray<FKspPartResourceRow>& Rows, const TCHAR* Name)
	{
		return Rows.FindByPredicate([Name](const FKspPartResourceRow& R) { return R.Name == Name; });
	}

	/** A pixel where the pointer hits a part, on a grid over the view; false: it is not in sight. */
	bool PixelOf(const FFlight& F, uint32 Part, FVector2D& Out)
	{
		for (double Y = 8.0; Y < ViewSize.Y; Y += 12.0)
		{
			for (double X = 8.0; X < ViewSize.X; X += 12.0)
			{
				if (FKspPartWindowHost::PickPart(F.Sim(), FVector2D(X, Y), FVector2D(ViewSize)) == Part)
				{
					Out = FVector2D(X, Y);
					return true;
				}
			}
		}
		return false;
	}
}

// Several part windows and what they are for: the In, Out and Stop buttons move a resource between the parts whose windows are open.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartTransferTest, "KspUe5.FlightScreen.PartTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartTransferTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		const FString Craft = Drained(FFlight::CraftFile(TEXT("Slim Shuttle.craft")), TEXT("fuelTank.long"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("FlightScreen/drained.craft")));
		if (!TestFalse(TEXT("the craft with empty tanks"), Craft.IsEmpty()) || !F.Start(TEXT("parttransfer"), false, Craft))
		{
			return false;
		}
		FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
		TArray<FKspPartResourceRow> Rows;
		auto Fuel = [&](uint32 Part)
		{
			F.Sim().ReadPartResources(Part, Rows);
			const FKspPartResourceRow* Row = FindRow(Rows, TEXT("LiquidFuel"));
			return Row ? Row->Amount : -1.0;
		};
		auto Has = [&](uint32 Part, const TCHAR* Button)
		{
			const TSharedPtr<SKspPartWindow> Window = Host.GetWindow(Part);
			return Window && Window->Control(Button).IsValid();
		};
		auto Press = [&](uint32 Part, const TCHAR* Button)
		{
			if (TestTrue(FString::Printf(TEXT("the button %s"), Button), Has(Part, Button)))
			{
				StaticCastSharedPtr<SButton>(Host.GetWindow(Part)->Control(Button))->SimulateClick();
			}
			F.Step(2);
		};
		auto RightClick = [&](const FVector2D& Pixel, bool bModifier)
		{
			F.Mouse = Pixel;
			if (bModifier)
			{
				F.Shell->GetInputDevice()->KeyDown(EKeys::LeftAlt);
				F.Step();
			}
			F.Shell->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
			F.Step(2);
			F.Shell->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
			F.Step(2);
			F.Shell->GetInputDevice()->KeyUp(EKeys::LeftAlt);
			F.Step();
		};

		uint32 Full = 0, Empty = 0, Third = 0;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			F.Sim().ReadPartResources(Part.Id, Rows);
			if (const FKspPartResourceRow* Row = FindRow(Rows, TEXT("LiquidFuel")))
			{
				(Row->Amount == 0.0 ? Empty : Full ? Third : Full) = Part.Id;
			}
		}
		if (!TestTrue(TEXT("a full and an empty tank"), Full != 0 && Empty != 0 && Third != 0))
		{
			return false;
		}

		// ---- the windows, by the mouse ----
		FVector2D AtFull, AtOther;
		uint32 Other = 0;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			if (Other == 0 && Part.Id != Full && PixelOf(F, Part.Id, AtOther))
			{
				Other = Part.Id;
			}
		}
		if (TestTrue(TEXT("two parts in sight"), PixelOf(F, Full, AtFull) && Other != 0))
		{
			RightClick(AtFull, false);
			TestEqual(TEXT("one window"), Host.GetOpenParts(), TArray<uint32>({ Full }));
			TestFalse(TEXT("nothing to move with one window"), Has(Full, TEXT("in_LiquidFuel")));
			RightClick(AtOther, true);
			TestEqual(TEXT("Alt keeps the first one"), Host.GetOpenParts(), TArray<uint32>({ Full, Other }));
			RightClick(AtOther, false);
			TestEqual(TEXT("without Alt it is alone"), Host.GetOpenParts(), TArray<uint32>({ Other }));
			RightClick(FVector2D(2.0, 2.0), true);
			TestEqual(TEXT("Alt and the sky: it stays"), Host.GetOpenParts(), TArray<uint32>({ Other }));
			RightClick(FVector2D(2.0, 2.0), false);
			TestEqual(TEXT("the sky closes it"), Host.GetOpenParts().Num(), 0);
		}

		// ---- the buttons ----
		Host.Open(Full, FVector2D(0.45, 0.2));
		Host.Open(Empty, FVector2D(0.45, 0.2), true);
		F.Step(3);
		TestTrue(TEXT("both rows have both buttons"), Has(Full, TEXT("in_LiquidFuel")) && Has(Full, TEXT("out_LiquidFuel")) && Has(Empty, TEXT("in_LiquidFuel")) &&
			Has(Empty, TEXT("out_LiquidFuel")) && Has(Empty, TEXT("in_Oxidizer")));
		TestFalse(TEXT("nothing to stop yet"), Has(Full, TEXT("stop_LiquidFuel")) || Has(Empty, TEXT("stop_LiquidFuel")));
		Picture(F, TEXT("transfer_buttons"));
		const double Before = Fuel(Full), Max = FindRow(Rows, TEXT("LiquidFuel"))->MaxAmount;
		Press(Empty, TEXT("in_LiquidFuel"));
		TestTrue(TEXT("both rows show the stop button"), Has(Full, TEXT("stop_LiquidFuel")) && Has(Empty, TEXT("stop_LiquidFuel")));
		TestFalse(TEXT("in place of the others"), Has(Full, TEXT("in_LiquidFuel")) || Has(Empty, TEXT("out_LiquidFuel")));
		TestTrue(TEXT("the oxidizer keeps its own"), Has(Full, TEXT("in_Oxidizer")));
		const double Start = Fuel(Empty);
		F.Step(100);
		const double Moved = Fuel(Empty) - Start;
		// a twentieth of the tank per second (UIPartActionResourceTransfer.cs:127), two seconds
		TestEqual(TEXT("two seconds of flow"), Moved, Max / 10.0, Max / 200.0);
		TestEqual(TEXT("nothing is lost"), Fuel(Full) + Fuel(Empty), Before, 1.0e-6);
		TMap<FName, FString> W;
		Texts(*Host.GetWindow(Empty), W);
		TestTrue(TEXT("the window shows it"), W.FindRef("pr_amount_LiquidFuel").StartsWith(FString::Printf(TEXT("%.1f"), Fuel(Empty)).LeftChop(2)));
		Picture(F, TEXT("transfer_running"));
		Press(Full, TEXT("stop_LiquidFuel"));
		const double Stopped = Fuel(Empty);
		F.Step(20);
		TestEqual(TEXT("stopped"), Fuel(Empty), Stopped);
		TestTrue(TEXT("the buttons are back"), Has(Full, TEXT("in_LiquidFuel")) && Has(Empty, TEXT("out_LiquidFuel")));

		// ---- the other way round, and the map ----
		Press(Empty, TEXT("out_LiquidFuel"));
		F.Step(10);
		TestTrue(TEXT("back again"), Fuel(Empty) < Stopped);
		F.Tap(EKeys::M);
		F.Step(5);
		const double InMap = Fuel(Empty);
		TestTrue(TEXT("the map is shown"), F.Sim().Camera().bMapValid);
		F.Step(30);
		TestEqual(TEXT("the map stops it"), Fuel(Empty), InMap);
		F.Tap(EKeys::M);
		F.Step(5);
		TestEqual(TEXT("both windows are back"), Host.GetOpenParts(), TArray<uint32>({ Full, Empty }));
		// the side that took is stopped, the other still offers to give, as in KSP (UIPartActionResourceTransfer.cs:104-141)
		TestTrue(TEXT("with their buttons"), Has(Full, TEXT("in_LiquidFuel")) && Has(Empty, TEXT("stop_LiquidFuel")));
		Press(Empty, TEXT("stop_LiquidFuel"));
		TestTrue(TEXT("and stopped by hand"), Has(Empty, TEXT("in_LiquidFuel")));

		// ---- a third window, the pin, the close button ----
		Host.Open(Third, FVector2D(0.6, 0.4), true);
		F.Step(3);
		TestTrue(TEXT("three windows"), Host.GetOpenParts().Num() == 3 && Has(Third, TEXT("in_LiquidFuel")));
		if (FApp::CanEverRender())
		{
			Picture(F, TEXT("transfer_three"));
			SKspPartWindow& Window = *Host.GetWindow(Third);
			const FGeometry Screen = FGeometry::MakeRoot(FVector2D(ViewSize), FSlateLayoutTransform());
			FSlateRect From, To;
			const SWidget* Title = Window.Control("close").Get();
			const bool bFrom = Place(Host.GetWindow(Third).ToSharedRef(), Screen, Title, From);
			Window.DragBy(FVector2D(-100.0, 50.0));
			Picture(F, TEXT("transfer_dragged"));
			const bool bTo = Place(Host.GetWindow(Third).ToSharedRef(), Screen, Title, To);
			TestTrue(TEXT("a drag moves the window"), bFrom && bTo && FMath::IsNearlyEqual(To.Left - From.Left, -100.0f, 1.0f) && FMath::IsNearlyEqual(To.Top - From.Top, 50.0f, 1.0f));
		}
		Press(Third, TEXT("pin"));
		TestTrue(TEXT("pinned"), Host.GetWindow(Third)->IsPinned());
		RightClick(FVector2D(2.0, 2.0), false);
		TestEqual(TEXT("only the pinned one stays"), Host.GetOpenParts(), TArray<uint32>({ Third }));
		TestFalse(TEXT("alone it has no buttons"), Has(Third, TEXT("in_LiquidFuel")));
		Press(Third, TEXT("close"));
		TestEqual(TEXT("closed"), Host.GetOpenParts().Num(), 0);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// The Transfer button of the hatch dialog: the parts to choose from, the click on one of them, Escape.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCrewTransferTest, "KspUe5.FlightScreen.CrewTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCrewTransferTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("crewtransfer"), false, FFlight::CraftFile(TEXT("Slim Shuttle.craft"))))
		{
			return false;
		}
		FKspEvaHost& Host = *F.Shell->GetEvaHost();
		TArray<FKspEvaCrew> Crew;
		uint32 Cockpit = 0, Tank = 0;
		TArray<FKspPartResourceRow> Rows;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			FKspEva::ReadCrew(F.Sim(), Part.Id, Crew);
			Cockpit = Cockpit == 0 && !Crew.IsEmpty() ? Part.Id : Cockpit;
			F.Sim().ReadPartResources(Part.Id, Rows);
			Tank = FindRow(Rows, TEXT("LiquidFuel")) ? Part.Id : Tank;
		}
		if (!TestTrue(TEXT("somebody is aboard"), Cockpit != 0 && Tank != 0))
		{
			return false;
		}
		FKspEva::ReadCrew(F.Sim(), Cockpit, Crew);
		const FString Kerbal = Crew[0].Name;
		auto Begin = [&]()
		{
			Host.OpenMenu(Cockpit, 0, FVector2D(0.5, 0.5), F.Sim());
			F.Step();
			if (!TestTrue(TEXT("the hatch's dialog has a Transfer button"), Host.GetWidget() && Host.GetWidget()->Press("menu_move_0")))
			{
				return false;
			}
			F.Step(3);
			TestEqual(TEXT("the dialog is closed"), Host.GetMenuPart(), 0u);
			return TestTrue(TEXT("the transfer runs"), Host.IsTransferring());
		};
		auto OnScreen = [&](const FString& Part)
		{
			TMap<FName, FString> Shown;
			HudTexts(*F.Shell->GetHud(), Shown);
			for (const TPair<FName, FString>& Line : Shown)
			{
				if (Line.Key.ToString().StartsWith(TEXT("msg_")) && Line.Value.Contains(Part))
				{
					return true;
				}
			}
			return false;
		};
		if (!Begin())
		{
			return false;
		}
		TestTrue(TEXT("the instruction names the kerbal"), Outside(Host.GetTransfer().Instruction).Contains(Kerbal) && OnScreen(Outside(Host.GetTransfer().Instruction)));
		const TArray<uint32> Free = Host.GetTransfer().FreeParts;
		TestTrue(TEXT("both cabins can take the kerbal"), Free.Num() == 2 && !Free.Contains(Cockpit));
		FLinearColor Colour = FLinearColor::Black, Own = FLinearColor::Black, Untouched(0.25f, 0.5f, 0.75f);
		TestTrue(TEXT("a cabin is highlighted"), !Free.IsEmpty() && Host.PartHighlight(Free[0], Colour));
		TestTrue(TEXT("and the kerbal's own part, in another colour"), Host.PartHighlight(Cockpit, Own) && Own != Colour);
		TestTrue(TEXT("a tank is not, and keeps its colour"), !Host.PartHighlight(Tank, Untouched) && Untouched == FLinearColor(0.25f, 0.5f, 0.75f));
		int32 Drawn = 0;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			if (const FKspPartInstance* Instance = F.Shell->GetPartInstance(Part.Id))
			{
				Drawn += Instance->RimColor == Colour ? 1 : 0;
			}
		}
		AddInfo(FString::Printf(TEXT("%d parts drawn in the colour of a free seat"), Drawn));
		Picture(F, TEXT("crew_transfer"));

		// ---- the click ----
		auto Click = [&](const FKey& Button)
		{
			F.Shell->GetInputDevice()->KeyDown(Button);
			F.Step(2);
			F.Shell->GetInputDevice()->KeyUp(Button);
			F.Step(4);
		};
		F.Mouse = FVector2D(2.0, 2.0);
		Click(EKeys::LeftMouseButton);
		TestTrue(TEXT("a click beside the craft changes nothing"), Host.IsTransferring());
		uint32 Cabin = 0;
		for (const uint32 Part : Free)
		{
			Cabin = Cabin == 0 && PixelOf(F, Part, F.Mouse) ? Part : Cabin;
		}
		if (!TestTrue(TEXT("a cabin in sight"), Cabin != 0))
		{
			return false;
		}
		F.Step(2);
		FLinearColor Hover = Colour;
		TestTrue(TEXT("the part under the pointer has a colour of its own"), Host.PartHighlight(Cabin, Hover) && Hover != Colour);
		Click(EKeys::LeftMouseButton);
		TestFalse(TEXT("the transfer is over"), Host.IsTransferring());
		FKspEva::ReadCrew(F.Sim(), Cabin, Crew);
		TestTrue(TEXT("the kerbal sits in the cabin"), Crew.Num() == 1 && Crew[0].Name == Kerbal);
		TestFalse(TEXT("no highlight stays"), Host.PartHighlight(Cabin, Hover));
		FKspEva::ReadCrew(F.Sim(), Cockpit, Crew);
		TestEqual(TEXT("and left the cockpit"), Crew.Num(), 0);

		// ---- back, given up with Escape ----
		Host.StartTransfer(Cabin, Kerbal);
		F.Step(3);
		TestTrue(TEXT("another one runs"), Host.IsTransferring() && Host.GetTransfer().FreeParts.Contains(Cockpit));
		F.Tap(EKeys::Escape);
		F.Step(3);
		TestFalse(TEXT("Escape ends it"), Host.IsTransferring());
		TestFalse(TEXT("and does not pause the game"), F.Sim().FrameState().bPaused);
		FKspEva::ReadCrew(F.Sim(), Cabin, Crew);
		TestEqual(TEXT("nobody moved"), Crew.Num(), 1);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// The part window opened by a right click, its list against core's, a split by its button, then what follows the active vessel.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartWindowSwitchTest, "KspUe5.FlightScreen.PartWindowAndSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartWindowSwitchTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("partwindow"), true))
		{
			return false;
		}
		FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
		const int32 Pod = F.Sim().ActiveVessel()->Id;
		const int32 Whole = CheckActors(*this, F, TEXT("undivided"));
		CheckFollows(*this, F, Pod, TEXT("undivided"));

		// ---- a right click on a part: the part whose centre is nearest to the view's axis, at its pixel ----
		auto RightClick = [&](const FVector2D& Pixel, int32 HeldFrames)
		{
			F.Mouse = Pixel;
			F.Shell->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
			F.Step(HeldFrames);
			F.Shell->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
			F.Step();
		};
		const FVector2D Size(ViewSize);
		const FKspCameraState& View = F.Sim().Camera();
		const double Focal = 0.5 * Size.Y / FMath::Tan(0.5 * FMath::DegreesToRadians(double(View.VerticalFov)));
		uint32 Clicked = 0;
		FVector2D ClickAt = FVector2D::ZeroVector;
		int32 OnScreen = 0, Picked = 0;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			const FVector Local = View.Rotation.UnrotateVector(Part.Position - View.Position);
			const FVector2D At = 0.5 * Size + FVector2D(Local.Y, -Local.Z) * (Focal / Local.X);
			if (Local.X <= 0.0 || At.X < 0.0 || At.Y < 0.0 || At.X > Size.X || At.Y > Size.Y)
			{
				continue;
			}
			++OnScreen;
			const uint32 Hit = FKspPartWindowHost::PickPart(F.Sim(), At, Size);
			Picked += Hit != 0 ? 1 : 0;
			if (Hit == Part.Id && Clicked == 0)
			{
				Clicked = Hit;
				ClickAt = At;
			}
		}
		AddInfo(FString::Printf(TEXT("picking: %d part centres on the screen, %d hit a part"), OnScreen, Picked));
		TestTrue(TEXT("the craft can be picked"), Clicked != 0 && Picked > OnScreen / 2);
		TestEqual(TEXT("the sky is no part"), FKspPartWindowHost::PickPart(F.Sim(), FVector2D(2.0, 2.0), Size), 0u);
		RightClick(ClickAt, 20);
		TestEqual(TEXT("a long press turns the camera and opens nothing"), Host.GetPartId(), 0u);
		F.Step(5);
		// the drag did not move the pointer, so the part is still there
		RightClick(ClickAt, 2);
		TestEqual(TEXT("a right click opens the part's window"), Host.GetPartId(), Clicked);
		Picture(F, TEXT("part_window"));

		// ---- the window's list against core's, for every part of the craft ----
		int32 Items = 0, Buttons = 0, Wrong = 0, Rows = 0, Toggles = 0;
		FString Titles;
		// two decimals below 100, none above (UIPartActionResource.cs:75-90)
		auto Amount = [](double A) { return FString::SanitizeFloat(A < 100.0 ? FMath::RoundHalfToEven(A * 100.0) / 100.0 : FMath::RoundHalfToEven(A), A < 100.0 ? 2 : 0); };
		TArray<uint32> Ids;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			Ids.Add(Part.Id);
		}
		for (const uint32 Id : Ids)
		{
			Host.Open(Id, FVector2D(0.5, 0.5));
			F.Step();
			TArray<FKspPartWindowItem> Core;
			F.Sim().ReadPartWindow(Id, Core);
			SKspPartWindow& Window = *Host.GetWindow();
			TMap<FName, FString> W;
			Texts(Window, W);
			int32 Expected = 0;
			for (const FKspPartWindowItem& Item : Core)
			{
				const FString Key = FString::Printf(TEXT("%d_%s"), Item.ModuleIndex, *Item.Name);
				const FKspPartWindowItem* First = Core.FindByPredicate([&Item](const FKspPartWindowItem& I) { return I.GroupName == Item.GroupName; });
				const bool bShown = Item.GroupName.IsEmpty() || !First->bGroupCollapsed;
				Expected += bShown ? 1 : 0;
				if (!bShown)
				{
					continue;
				}
				const bool bOk = Item.Kind == KspPartItem::Event ? Window.Control(FName(*(TEXT("event_") + Key))).IsValid()
					: W.FindRef(FName(*(TEXT("pw_value_") + Key))) == Outside(Item.ValueText) && W.FindRef(FName(*(TEXT("pw_name_") + Key))) == Outside(Item.GuiName);
				Buttons += Item.Kind == KspPartItem::Event ? 1 : 0;
				if (!bOk && ++Wrong <= 10)
				{
					AddError(FString::Printf(TEXT("part %u: item %s ('%s' = '%s') is not in its window"), Id, *Key, *Item.GuiName, *Item.ValueText));
				}
			}
			TArray<FKspPartResourceRow> CoreRows;
			F.Sim().ReadPartResources(Id, CoreRows);
			for (const FKspPartResourceRow& Row : CoreRows)
			{
				++Rows;
				Toggles += Row.bFlowButton ? 1 : 0;
				if (!Titles.Contains(Row.Title))
				{
					Titles += TEXT(" ") + Row.Title;
				}
				const bool bOk = W.FindRef(FName(*(TEXT("pr_amount_") + Row.Name))) == Amount(Row.Amount) + TEXT(" / ") + Amount(Row.MaxAmount)
					&& W.FindRef(FName(*(TEXT("pr_name_") + Row.Name))) == Outside(Row.Title)
					&& Window.Control(FName(*(TEXT("flow_") + Row.Name))).IsValid() == Row.bFlowButton;
				if (!bOk && ++Wrong <= 10)
				{
					AddError(FString::Printf(TEXT("part %u: resource %s (%f of %f) is not in its window"), Id, *Row.Name, Row.Amount, Row.MaxAmount));
				}
			}
			Items += Expected;
			if (Window.ShownItems() != Expected && ++Wrong <= 10)
			{
				AddError(FString::Printf(TEXT("part %u: %d items shown, core has %d"), Id, Window.ShownItems(), Expected));
			}
		}
		AddInfo(FString::Printf(TEXT("part windows: %d parts, %d items (%d buttons), %d resource rows (%d flow toggles:%s), %d wrong"),
			Ids.Num(), Items, Buttons, Rows, Toggles, *Titles, Wrong));
		TestTrue(TEXT("items and buttons were compared"), Items > 0 && Buttons > 0);
		TestTrue(TEXT("resource rows and flow toggles were compared"), Rows > 0 && Toggles > 0);

		// ---- a resource's flow toggle: closed, then open again, on this part alone ----
		uint32 Tank = 0;
		FString Resource;
		for (const uint32 Id : Ids)
		{
			TArray<FKspPartResourceRow> R;
			F.Sim().ReadPartResources(Id, R);
			const FKspPartResourceRow* Row = R.FindByPredicate([](const FKspPartResourceRow& X) { return X.bFlowButton && X.bFlow; });
			if (Row && Tank == 0)
			{
				Tank = Id;
				Resource = Row->Name;
			}
		}
		TestTrue(TEXT("a resource with an open flow toggle"), Tank != 0);
		auto ClosedRows = [&]()
		{
			int32 Closed = 0;
			for (const uint32 Id : Ids)
			{
				TArray<FKspPartResourceRow> R;
				F.Sim().ReadPartResources(Id, R);
				for (const FKspPartResourceRow& Row : R)
				{
					Closed += Row.bFlow ? 0 : (Id == Tank && Row.Name == Resource ? 1 : 100);
				}
			}
			return Closed;
		};
		const int32 ClosedBefore = ClosedRows();
		Host.Open(Tank, FVector2D(0.5, 0.5));
		F.Step();
		for (const int32 Closed : { 1, 0 })
		{
			const TSharedPtr<SWidget> Toggle = Host.GetWindow()->Control(FName(*(TEXT("flow_") + Resource)));
			if (!TestTrue(TEXT("the row's toggle"), Toggle.IsValid()))
			{
				break;
			}
			StaticCastSharedPtr<SButton>(Toggle)->SimulateClick();
			F.Step(2);
			TMap<FName, FString> W;
			Texts(*Host.GetWindow(), W);
			TestEqual(FString::Printf(TEXT("%s of part %u after a click: closed rows"), *Resource, Tank), ClosedRows() - ClosedBefore, Closed);
			TestEqual(TEXT("the toggle's text"), W.FindRef(FName(*(TEXT("pr_flow_") + Resource))), FString(Closed ? TEXT("closed") : TEXT("open")));
			if (Closed)
			{
				Picture(F, TEXT("part_window_resources"));
			}
		}

		// ---- close: the button, a click beside the craft ----
		StaticCastSharedPtr<SButton>(Host.GetWindow()->Control("close"))->SimulateClick();
		F.Step();
		TestEqual(TEXT("the close button closes the window"), Host.GetPartId(), 0u);
		Host.Open(Clicked, FVector2D(0.5, 0.5));
		F.Step();
		RightClick(FVector2D(2.0, 2.0), 2);
		TestEqual(TEXT("a click beside the craft closes it"), Host.GetPartId(), 0u);

		// ---- the split by the window's button ----
		const uint32 Decoupler = FindDecoupler(F.Sim());
		if (!TestTrue(TEXT("a decoupler with its button"), Decoupler != 0))
		{
			return false;
		}
		Host.Open(Decoupler, FVector2D(0.5, 0.5));
		F.Step();
		TArray<FKspPartWindowItem> List;
		F.Sim().ReadPartWindow(Decoupler, List);
		const FKspPartWindowItem* Decouple = List.FindByPredicate([](const FKspPartWindowItem& I) { return I.Kind == KspPartItem::Event && I.Name == TEXT("Decouple"); });
		StaticCastSharedPtr<SButton>(Host.GetWindow()->Control(FName(*FString::Printf(TEXT("event_%d_Decouple"), Decouple->ModuleIndex))))->SimulateClick();
		bool bStructure = false;
		for (int32 I = 0; I < 5; ++I)
		{
			F.Step();
			for (const FKspEvent& Event : F.Sim().Events())
			{
				bStructure |= Event.Kind == KspEvent::StructureChanged;
			}
			CheckActors(*this, F, TEXT("while splitting"));
		}
		TestTrue(TEXT("core reported the structure change"), bStructure);
		if (!TestEqual(TEXT("two vessels"), CraftOf(F.Sim()).Num(), 2))
		{
			return false;
		}
		TestEqual(TEXT("no part got lost"), CheckActors(*this, F, TEXT("split")), Whole);
		CheckFollows(*this, F, Pod, TEXT("split"));
		F.Sim().ReadPartWindow(Decoupler, List);
		TestTrue(TEXT("the open window lost the used button"), Host.GetPartId() == Decoupler &&
			!Host.GetWindow()->Control(FName(*FString::Printf(TEXT("event_%d_Decouple"), 0))) &&
			!List.ContainsByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("Decouple") && I.Kind == KspPartItem::Event; }));
		Host.Close();
		const TArray<FKspVesselState> Both = CraftOf(F.Sim());
		const int32 Stage = Both[0].Id == Pod ? Both[1].Id : Both[0].Id;
		F.Step(100);

		// ---- switching: the map's menu, then the ] key ----
		F.Tap(EKeys::M);
		F.Step(5);
		TestTrue(TEXT("the map is shown"), F.Sim().Camera().bMapValid && F.Shell->GetMapView().IsValid());
		// the dropped stage is debris, which the map hides at first
		const FName StageNode(*FString::Printf(TEXT("node_vessel_%d"), Stage));
		TestTrue(TEXT("the filter hides the debris"), F.Shell->GetMapView()->FindNode(StageNode) == nullptr);
		F.Shell->MutableSim()->SubmitCommand(KspCommand::MapFilterToggle, KspMapFilter::Debris);
		F.Step(3);
		TestTrue(TEXT("and shows it when debris is on"), F.Shell->GetMapView()->FindNode(StageNode) != nullptr);
		TestTrue(TEXT("the stage's menu offers the switch"), F.ChooseInMap(StageNode, KspCommand::SetActiveVessel));
		F.Step(10);
		TestFalse(TEXT("the switch leaves the map (FocusObject.cs:41-60)"), F.Sim().Camera().bMapValid);
		TestEqual(TEXT("switched: no actor was lost"), CheckActors(*this, F, TEXT("switched")), Whole);
		CheckFollows(*this, F, Stage, TEXT("switched"));
		F.Tap(EKeys::RightBracket);
		F.Step(10);
		CheckActors(*this, F, TEXT("back"));
		CheckFollows(*this, F, Pod, TEXT("back"));

		// ---- a target vessel on the navball ----
		F.Shell->MutableSim()->SubmitCommand(KspCommand::SetTargetVessel, Stage);
		F.Step(3);
		TestEqual(TEXT("core's target is the dropped stage"), F.Map().Target.VesselId, Stage);
		FVector2f At;
		Picture(F, TEXT("navball_target"));
		TestTrue(TEXT("the navball shows it"), F.Shell->GetHud()->NavMarkerOffset(KspMarker::Target, At) || F.Shell->GetHud()->NavMarkerOffset(KspMarker::AntiTarget, At));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// The pointer's ray against each kind of collider proxy: hand-made shapes with distances known from their dimensions.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPickRayTest, "KspUe5.FlightScreen.PickRay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPickRayTest::RunTest(const FString& Parameters)
{
	auto Distance = [](const FKspColliderProxy& Proxy, const FVector& From, const FVector& Along) { return FKspPartWindowHost::RayDistance(Proxy, From, Along.GetSafeNormal()); };
	FKspColliderProxy Box;
	Box.Kind = FKspColliderProxy::EKind::Box;
	Box.HalfExtents = FVector(10.0, 20.0, 30.0);
	TestEqual(TEXT("box from the front"), Distance(Box, FVector(-100.0, 5.0, 5.0), FVector(1.0, 0.0, 0.0)), 90.0, 1.0e-9);
	TestTrue(TEXT("box missed"), Distance(Box, FVector(-100.0, 21.0, 0.0), FVector(1.0, 0.0, 0.0)) < 0.0);
	TestTrue(TEXT("box behind"), Distance(Box, FVector(100.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0)) < 0.0);
	FKspColliderProxy Sphere;
	Sphere.Kind = FKspColliderProxy::EKind::Sphere;
	Sphere.Radius = 5.0;
	TestEqual(TEXT("sphere off its axis"), Distance(Sphere, FVector(-20.0, 3.0, 0.0), FVector(1.0, 0.0, 0.0)), 16.0, 1.0e-9);
	TestTrue(TEXT("sphere missed"), Distance(Sphere, FVector(-20.0, 5.1, 0.0), FVector(1.0, 0.0, 0.0)) < 0.0);
	FKspColliderProxy Capsule;
	Capsule.Kind = FKspColliderProxy::EKind::Capsule;
	Capsule.Radius = 5.0;
	Capsule.HalfHeight = 10.0;
	TestEqual(TEXT("capsule's side"), Distance(Capsule, FVector(-20.0, 0.0, 9.0), FVector(1.0, 0.0, 0.0)), 15.0, 1.0e-9);
	TestEqual(TEXT("capsule's end along its axis"), Distance(Capsule, FVector(0.0, 0.0, 50.0), FVector(0.0, 0.0, -1.0)), 35.0, 1.0e-9);
	TestTrue(TEXT("capsule missed past its end"), Distance(Capsule, FVector(-20.0, 0.0, 15.5), FVector(1.0, 0.0, 0.0)) < 0.0);
	// a hull of a box's corners, with points inside it, answers as the box does, from many sides
	FKspColliderProxy Hull;
	Hull.Kind = FKspColliderProxy::EKind::ConvexHull;
	for (int32 I = 0; I < 8; ++I)
	{
		Hull.HullPoints.Emplace((I & 1) ? 10.0 : -10.0, (I & 2) ? 20.0 : -20.0, (I & 4) ? 30.0 : -30.0);
		Hull.HullPoints.Add(Hull.HullPoints.Last() * 0.5);
	}
	FRandomStream Random(20261223);
	int32 Hits = 0, Misses = 0, Different = 0;
	for (int32 I = 0; I < 4000; ++I)
	{
		const FVector From = Random.VRand() * 200.0;
		const FVector Along = (FVector(Random.FRandRange(-30.0f, 30.0f), Random.FRandRange(-35.0f, 35.0f), Random.FRandRange(-45.0f, 45.0f)) - From).GetSafeNormal();
		const double A = FKspPartWindowHost::RayDistance(Box, From, Along), B = FKspPartWindowHost::RayDistance(Hull, From, Along);
		(A >= 0.0 ? Hits : Misses) += 1;
		Different += (A >= 0.0) != (B >= 0.0) || (A >= 0.0 && FMath::Abs(A - B) > 1.0e-3) ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("hull against box: %d hits, %d misses, %d different"), Hits, Misses, Different));
	TestTrue(TEXT("both hits and misses were tried"), Hits > 500 && Misses > 500);
	TestEqual(TEXT("the hull answers as the box"), Different, 0);
	return true;
}

// WP-UE-14d: the data of WP-UE-04d and the missions on the flight screen.

namespace KspFlightScreen
{
	/** The geometry of a widget below Widget laid out in the viewport, without drawing. */
	bool GeometryOf(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const SWidget* Target, FGeometry& Out)
	{
		if (&Widget.Get() == Target)
		{
			Out = Geometry;
			return true;
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 I = 0; I < Children.Num(); ++I)
		{
			if (GeometryOf(Children[I].Widget, Children[I].Geometry, Target, Out))
			{
				return true;
			}
		}
		return false;
	}

	/** A left click on a slider of the window at a fraction of its width (SSlider takes the value from the pointer's place). */
	bool ClickSlider(SKspPartWindow& Window, const TSharedPtr<SWidget>& Slider, double Fraction)
	{
		if (!Slider)
		{
			return false;
		}
		Window.SlatePrepass(1.0f);
		FGeometry Geometry;
		if (!GeometryOf(Window.AsShared(), FGeometry::MakeRoot(FVector2D(ViewSize), FSlateLayoutTransform()), Slider.Get(), Geometry))
		{
			return false;
		}
		const FVector2D Local = Geometry.GetLocalSize();
		const FVector2D At = Geometry.LocalToAbsolute(FVector2D(FMath::Clamp(Fraction * Local.X, 0.5, Local.X - 0.5), 0.5 * Local.Y));
		const FPointerEvent Down(0, At, At, TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Slider->OnMouseButtonDown(Geometry, Down);
		Slider->OnMouseButtonUp(Geometry, Down);
		return true;
	}

	const FKspPartWindowItem* FindControl(const TArray<FKspPartWindowItem>& Items, const TCHAR* Name, int32 Kind)
	{
		return Items.FindByPredicate([Name, Kind](const FKspPartWindowItem& I) { return I.ControlKind == Kind && (!Name || I.Name == Name); });
	}
}

// The window of a real engine: title, the thrust limiter moved by the mouse, the RCS switch, a shortened resource name.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartControlsTest, "KspUe5.FlightScreen.PartControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartControlsTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("partcontrols"), false))
		{
			return false;
		}
		FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
		uint32 Engine = 0, Switched = 0;
		FString SwitchKey;
		int32 Module = -1;
		TArray<FKspPartWindowItem> Items;
		for (const FKspPartState& Part : F.Sim().Parts())
		{
			F.Sim().ReadPartWindow(Part.Id, Items);
			if (const FKspPartWindowItem* Limiter = FindControl(Items, TEXT("thrustPercentage"), KspPartControl::FloatRange))
			{
				Engine = Engine ? Engine : Part.Id;
				Module = Part.Id == Engine ? Limiter->ModuleIndex : Module;
			}
			if (const FKspPartWindowItem* Toggle = FindControl(Items, TEXT("rcsEnabled"), KspPartControl::Toggle))
			{
				if (!Switched)
				{
					Switched = Part.Id;
					SwitchKey = FString::Printf(TEXT("%d_%s"), Toggle->ModuleIndex, *Toggle->Name);
				}
			}
		}
		if (!TestTrue(TEXT("an engine with a thrust limiter"), Engine != 0))
		{
			return false;
		}
		Host.Open(Engine, FVector2D(0.3, 0.3));
		F.Step();
		SKspPartWindow& Window = *Host.GetWindow();
		const FString Key = FString::Printf(TEXT("%d_thrustPercentage"), Module);
		TMap<FName, FString> W;
		Texts(Window, W);
		const FString Title = F.Shell->GetSim()->PartTitle(Engine);
		const FKspPartState* Part = F.Sim().Parts().FindByPredicate([Engine](const FKspPartState& P) { return P.Id == Engine; });
		TestTrue(TEXT("the part has a title of its own"), !Title.IsEmpty() && Title != FKspGame::ModelName(Part->ModelId));
		TestEqual(TEXT("the window is headed with it"), W.FindRef("pw_title"), Title);

		auto Limit = [&]()
		{
			F.Sim().ReadPartWindow(Engine, Items);
			const FKspPartWindowItem* Item = FindControl(Items, TEXT("thrustPercentage"), KspPartControl::FloatRange);
			return Item ? Item->ControlValue : -1.0;
		};
		const double Before = Limit();
		// the middle of the track is half of the range, the ends are its ends, whatever the handle's width
		struct FPlace
		{
			double Fraction, Value;
		};
		for (const FPlace Place : { FPlace{ 0.5, 50.0 }, FPlace{ 1.0, 100.0 }, FPlace{ 0.0, 0.0 } })
		{
			TestTrue(TEXT("the slider is there"), ClickSlider(Window, Window.Control(FName(*(TEXT("slider_") + Key))), Place.Fraction));
			F.Step(3);
			TestEqual(FString::Printf(TEXT("core's limiter after a click at %.1f"), Place.Fraction), Limit(), Place.Value, 0.001);
			W.Reset();
			Texts(Window, W);
			F.Sim().ReadPartWindow(Engine, Items);
			const FKspPartWindowItem* Item = FindControl(Items, TEXT("thrustPercentage"), KspPartControl::FloatRange);
			const FString Shown = W.FindRef(FName(*(TEXT("pw_value_") + Key)));
			TestEqual(TEXT("the window shows core's text"), Shown, Item ? Outside(Item->ValueText) : FString());
			TestTrue(FString::Printf(TEXT("the text '%s' names %g"), *Shown, Place.Value), Shown.Contains(FString::Printf(TEXT("%g"), Place.Value)));
			const TSharedPtr<SWidget> Slider = Window.Control(FName(*(TEXT("slider_") + Key)));
			TestEqual(TEXT("the knob follows core"), double(StaticCastSharedPtr<SSlider>(Slider)->GetValue()), Place.Value / 100.0, 1.0e-3);
			if (Place.Fraction == 0.5)
			{
				Picture(F, TEXT("part_window_limiter"));
			}
		}
		AddInfo(FString::Printf(TEXT("thrust limiter: %g before, then 50, 100, 0 by clicks"), Before));
		TestTrue(TEXT("the craft's own setting was another value"), FMath::Abs(Before - 50.0) > 0.5);

		// ---- a switch: two clicks, there and back ----
		if (TestTrue(TEXT("a part with a switch"), Switched != 0))
		{
			Host.Open(Switched, FVector2D(0.3, 0.3));
			F.Step();
			auto State = [&](FString& Text)
			{
				F.Sim().ReadPartWindow(Switched, Items);
				const FKspPartWindowItem* Item = Items.FindByPredicate([&](const FKspPartWindowItem& I)
					{ return FString::Printf(TEXT("%d_%s"), I.ModuleIndex, *I.Name) == SwitchKey; });
				Text = Item ? Outside(Item->ValueText) : FString();
				return Item ? Item->ControlValue : -1.0;
			};
			FString First, Text;
			const double Was = State(First);
			// ModuleRCS.cs:50 names the two texts; UIPartActionToggle.cs:44-62 shows the one of the state
			auto StateText = [](double On) { return FKspSceneFlow::Localize(On != 0.0 ? TEXT("#autoLOC_6001072") : TEXT("#autoLOC_6001071")); };
			TestEqual(TEXT("the shown text before the first click"), [&]()
			{
				TMap<FName, FString> Now;
				Texts(*Host.GetWindow(), Now);
				return Now.FindRef(FName(*(TEXT("pw_value_") + SwitchKey)));
			}(), StateText(Was));
			for (int32 Click = 1; Click <= 2; ++Click)
			{
				const TSharedPtr<SWidget> Toggle = Host.GetWindow()->Control(FName(*(TEXT("toggle_") + SwitchKey)));
				if (!TestTrue(TEXT("the switch's button"), Toggle.IsValid()))
				{
					break;
				}
				StaticCastSharedPtr<SButton>(Toggle)->SimulateClick();
				F.Step(3);
				const double Now = State(Text);
				TestEqual(FString::Printf(TEXT("switch %s after %d clicks"), *SwitchKey, Click), Now, Click == 1 ? 1.0 - Was : Was);
				W.Reset();
				Texts(*Host.GetWindow(), W);
				const FString Shown = W.FindRef(FName(*(TEXT("pw_value_") + SwitchKey)));
				TestEqual(TEXT("the switch shows core's text"), Shown, Text);
				TestEqual(FString::Printf(TEXT("the shown text of state %g"), Now), Shown, StateText(Now));
				TestEqual(TEXT("the text is the other one after one click"), Text == First, Click == 2);
				if (Click == 1)
				{
					Picture(F, TEXT("part_window_switch"));
				}
			}
			AddInfo(FString::Printf(TEXT("switch: %s of part %u ('%s')"), *SwitchKey, Switched, *First));
		}

		// ---- a long resource name (stock has none on this craft: a row of this test) ----
		TSharedRef<SKspPartWindow> Own = SNew(SKspPartWindow, &F.Shell->GetHud()->GetAssets());
		FKspPartResourceRow Long;
		Long.Name = TEXT("LongName");
		Long.Title = TEXT("A title of more than fourteen");
		Long.Label = TEXT("LN");
		Long.Amount = 1.0;
		Long.MaxAmount = 2.0;
		FKspPartResourceRow Short = Long;
		Short.Name = TEXT("Short");
		Short.Title = TEXT("Short");
		Short.Label.Empty();
		Own->Update(TEXT("t"), {}, { Long, Short });
		W.Reset();
		Texts(*Own, W);
		TestEqual(TEXT("the abbreviation where core gives one"), W.FindRef("pr_name_LongName"), FString(TEXT("LN")));
		TestEqual(TEXT("the title otherwise"), W.FindRef("pr_name_Short"), FString(TEXT("Short")));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// Cycle buttons (UIPartActionCycle.cs): a pod's reaction wheel and a parachute's deploy mode show the state's name; a press is the next
// one and after the last comes the first.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspPartCyclesTest, "KspUe5.FlightScreen.PartCycles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspPartCyclesTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("partcycles"), false))
		{
			return false;
		}
		// ModuleParachute's row is an advanced tweakable (ModuleParachute.cs:126)
		TestTrue(TEXT("advanced tweakables on"), FKspGame::SetSetting(TEXT("ADVANCED_TWEAKABLES"), TEXT("True")));
		FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
		struct FCycle
		{
			const TCHAR* Field;
			const TCHAR* Picture;
			const TCHAR* States[3];
		};
		// the state names of the attributes (ModuleReactionWheel.cs:38, ModuleParachute.cs:125)
		const FCycle Cycles[] = {
			{ TEXT("actuatorModeCycle"), TEXT("part_window_pod"), { TEXT("#autoLOC_6001075"), TEXT("#autoLOC_6001307"), TEXT("#autoLOC_6001308") } },
			{ TEXT("automateSafeDeploy"), TEXT("part_window_parachute"), { TEXT("#autoLOC_6001344"), TEXT("#autoLOC_6001345"), TEXT("#autoLOC_6001346") } },
		};
		TArray<FKspPartWindowItem> Items;
		for (const FCycle& Cycle : Cycles)
		{
			uint32 PartId = 0;
			FString Key;
			for (const FKspPartState& Part : F.Sim().Parts())
			{
				F.Sim().ReadPartWindow(Part.Id, Items);
				if (const FKspPartWindowItem* Item = FindControl(Items, Cycle.Field, KspPartControl::Cycle))
				{
					PartId = Part.Id;
					Key = FString::Printf(TEXT("%d_%s"), Item->ModuleIndex, Cycle.Field);
					break;
				}
			}
			if (!TestTrue(FString::Printf(TEXT("a part with %s"), Cycle.Field), PartId != 0))
			{
				continue;
			}
			TestFalse(TEXT("the inventory's grid is no row"), Items.ContainsByPredicate([](const FKspPartWindowItem& I) { return I.Control == TEXT("UI_Grid"); }));
			Host.Open(PartId, FVector2D(0.3, 0.3));
			F.Step();
			auto Shown = [&]()
			{
				TMap<FName, FString> Now;
				Texts(*Host.GetWindow(), Now);
				return Now.FindRef(FName(*(TEXT("pw_value_") + Key)));
			};
			TestEqual(FString::Printf(TEXT("%s before the first press"), Cycle.Field), Shown(), FKspSceneFlow::Localize(Cycle.States[0]));
			for (int32 Press = 1; Press <= 3; ++Press)
			{
				const TSharedPtr<SWidget> Button = Host.GetWindow()->Control(FName(*(TEXT("cycle_") + Key)));
				if (!TestTrue(TEXT("the cycle's button"), Button.IsValid()))
				{
					break;
				}
				StaticCastSharedPtr<SButton>(Button)->SimulateClick();
				F.Step(3);
				TestEqual(FString::Printf(TEXT("%s after %d presses"), Cycle.Field, Press), Shown(), FKspSceneFlow::Localize(Cycle.States[Press % 3]));
				if (Press == 1)
				{
					Picture(F, Cycle.Picture);
				}
			}
			AddInfo(FString::Printf(TEXT("cycle: %s of part %u: '%s'"), Cycle.Field, PartId, *Shown()));
		}
		TestTrue(TEXT("advanced tweakables off again"), FKspGame::SetSetting(TEXT("ADVANCED_TWEAKABLES"), TEXT("False")));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// Screen messages: TimeWarp's line is replaced, not stacked; the newest post is last.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspWarpMessageTest, "KspUe5.FlightScreen.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspWarpMessageTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("warpmessage"), true))
		{
			return false;
		}
		F.Step(50);
		auto Lines = [&]()
		{
			TArray<FString> Out;
			TMap<FName, FString> W;
			HudTexts(*F.Shell->GetHud(), W);
			for (int32 I = 0; W.Contains(FName(*FString::Printf(TEXT("msg_%d"), I))); ++I)
			{
				Out.Add(W.FindRef(FName(*FString::Printf(TEXT("msg_%d"), I))));
			}
			return Out;
		};
		int32 Slot = 0;
		auto Warp = [&]()
		{
			F.Shell->GetInputDevice()->KeyDown(EKeys::Period);
			F.Step();
			F.Shell->GetInputDevice()->KeyUp(EKeys::Period);
			for (int32 I = 0; I < 5; ++I)
			{
				F.Step();
				for (const FKspEvent& Event : F.Sim().Events())
				{
					Slot = Event.Kind == KspEvent::ScreenMessage && Event.B != 0 ? Event.B : Slot;
				}
			}
		};
		const int32 None = Lines().Num();
		Warp();
		const TArray<FString> First = Lines();
		Warp();
		const TArray<FString> Second = Lines();
		AddInfo(FString::Printf(TEXT("warp messages: %s, then %s"), *FString::Join(First, TEXT(" | ")), *FString::Join(Second, TEXT(" | "))));
		TestEqual(TEXT("TimeWarp's message has a slot"), Slot, 1);
		if (TestEqual(TEXT("one line for the first rate"), First.Num(), None + 1) && TestEqual(TEXT("still one line for the next"), Second.Num(), First.Num()))
		{
			TestNotEqual(TEXT("with the new rate"), Second.Last(), First.Last());
		}
		Picture(F, TEXT("warp_message"));

		// ---- order: the area's lines by the time of their last post (a HUD of this test's own data) ----
		TSharedRef<SKspHud> Own = SNew(SKspHud, F.Shell->GetHudAssetsShared());
		FKspHudData Data = F.Hud();
		Data.Messages.Reset();
		auto Post = [&Data](const TCHAR* Text, float Start)
		{
			FKspScreenMessage& M = Data.Messages.AddDefaulted_GetRef();
			M.Style = 3;
			M.StartTime = Start;
			M.Text = Text;
		};
		Post(TEXT("posted again"), 9.0f);
		Post(TEXT("older"), 5.0f);
		Own->Update(Data);
		TMap<FName, FString> W;
		Texts(*Own, W);
		TestFalse(TEXT("the lines are not part of the HUD: they lie over the part windows"), W.Contains("msg_0") || KspScreenLayer::Messages <= KspScreenLayer::PartWindows);
		HudTexts(*Own, W);
		TestEqual(TEXT("the older line first"), W.FindRef("msg_0"), FString(TEXT("older")));
		TestEqual(TEXT("the line posted last at the end"), W.FindRef("msg_1"), FString(TEXT("posted again")));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

namespace KspFlightScreen
{
	/** Where the pictures below one of the HUD's controls are drawn on the screen, in the order of the widgets. */
	TArray<FBox2f> PictureAreas(FFlight& F, FName Control)
	{
		const TSharedRef<SWidget> Hud = F.Shell->GetHud().ToSharedRef();
		Hud->SlatePrepass(1.0f);
		TArray<const SKspSprite*> Sprites;
		TFunction<void(SWidget&)> Collect = [&](SWidget& Widget)
		{
			if (Widget.GetType() == FName("SKspSprite"))
			{
				Sprites.Add(&static_cast<const SKspSprite&>(Widget));
			}
			FChildren* Children = Widget.GetChildren();
			for (int32 I = 0; I < Children->Num(); ++I)
			{
				Collect(Children->GetChildAt(I).Get());
			}
		};
		Collect(*F.Shell->GetHud()->Control(Control));
		TArray<FBox2f> Out;
		for (const SKspSprite* Sprite : Sprites)
		{
			FSlateRect At;
			if (Sprite->GetSprite() && Place(Hud, FGeometry::MakeRoot(FVector2f(ViewSize), FSlateLayoutTransform()), Sprite, At))
			{
				const FVector2f Corner(At.Left, At.Top);
				const FBox2f Area = Sprite->PictureArea(FVector2f(At.Right - At.Left, At.Bottom - At.Top));
				Out.Add(FBox2f(Corner + Area.Min, Corner + Area.Max));
			}
		}
		return Out;
	}
}

// The mode buttons at the lower left: what each press does in core, what is lit, the docking lamps, the hidden stage list.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspFlightModesTest, "KspUe5.FlightScreen.Modes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspFlightModesTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("modes"), true))
		{
			return false;
		}
		auto Shown = [&](const TCHAR* Name) { return F.Shell->GetHud()->Control(Name)->GetVisibility() == EVisibility::Visible; };
		// core's mode, the four lights (staging, docking, map, maneuver), the two panels
		auto Check = [&](const TCHAR* When, int32 Mode, bool bStages, bool bMap)
		{
			const FKspHudData Data = F.Hud();
			const SKspHud& Hud = *F.Shell->GetHud();
			TestTrue(FString::Printf(TEXT("%s: core has the mode"), When), Data.FlightUi.bValid);
			TestEqual(FString::Printf(TEXT("%s: core's mode"), When), Data.FlightUi.Mode, Mode);
			TestEqual(FString::Printf(TEXT("%s: core shows the map"), When), Data.bMapView, bMap);
			TestEqual(FString::Printf(TEXT("%s: staging lit"), When), Hud.IsModeLit(0), bStages);
			TestEqual(FString::Printf(TEXT("%s: docking lit"), When), Hud.IsModeLit(1), Mode == KspFlightUi::Docking);
			TestEqual(FString::Printf(TEXT("%s: map lit"), When), Hud.IsModeLit(2), bMap);
			TestEqual(FString::Printf(TEXT("%s: maneuver lit"), When), Hud.IsModeLit(3), Mode == KspFlightUi::ManeuverInfo || Mode == KspFlightUi::ManeuverEdit);
			TestEqual(FString::Printf(TEXT("%s: the stage list"), When), Shown(TEXT("StagingPanel")), bStages);
			TestEqual(FString::Printf(TEXT("%s: the docking lamps"), When), Shown(TEXT("DockingPanel")), Mode == KspFlightUi::Docking);
		};
		Check(TEXT("start"), KspFlightUi::Staging, true, false);
		TestTrue(TEXT("the buttons are there"), Shown(TEXT("ModePanel")));
		CheckNavballPlace(*this, F, TEXT("start"));
		Picture(F, TEXT("modes_staging"));
		const TArray<FBox2f> Dark = PictureAreas(F, "mode_docking");   // plate and symbol; none without the game's pictures

		F.Click(TEXT("mode_docking"));
		Check(TEXT("docking"), KspFlightUi::Docking, true, false);
		CheckNavballPlace(*this, F, TEXT("docking"));
		TestFalse(TEXT("the keys move the ship at first"), F.Hud().FlightUi.bRotation);
		F.Click(TEXT("dock_rotate"));
		TestTrue(TEXT("a click on ROT: they turn it"), F.Hud().FlightUi.bRotation);
		Picture(F, TEXT("modes_docking"));
		// the pictures are trimmed differently: a lit symbol has its glow around it, stays where the dark one was and is not shrunk to its size
		const TArray<FBox2f> Lit = PictureAreas(F, "mode_docking"), Top = PictureAreas(F, "mode_staging"), Lamps = PictureAreas(F, "dock_rotate");
		if (Dark.Num() == 2 && TestEqual(TEXT("plate and symbol"), Lit.Num(), 2))
		{
			TestTrue(TEXT("the lit symbol stands where the dark one stood"), (Lit[1].GetCenter() - Dark[1].GetCenter()).GetAbsMax() < 1.5f);
			TestTrue(TEXT("with a glow around it"), Lit[1].GetSize().X > Dark[1].GetSize().X + 10.0f);
			TestTrue(TEXT("the symbol lies on its plate"), Dark[0].IsInside(Dark[1]));
			TestTrue(TEXT("a round symbol is round: nothing is pressed flat"), FMath::Abs(Dark[1].GetSize().X - Dark[1].GetSize().Y) < 1.5f);
			FSlateRect Caption;
			const TSharedRef<SWidget> Hud = F.Shell->GetHud().ToSharedRef();
			const TSharedPtr<SWidget> Rot = F.Shell->GetHud()->Control("dock_rotate");
			if (TestTrue(TEXT("the lamp is laid out"), Place(Hud, FGeometry::MakeRoot(FVector2f(ViewSize), FSlateLayoutTransform()), Rot.Get(), Caption)) &&
				Top.Num() == 2 && Lamps.Num() == 1)
			{
				TestTrue(TEXT("the first button leaves LIN and ROT free"), Top[0].Min.Y >= Caption.Bottom && Lamps[0].Max.Y < Caption.Bottom);
			}
		}
		F.Click(TEXT("dock_translate"));
		TestFalse(TEXT("a click on LIN: they move it"), F.Hud().FlightUi.bRotation);
		F.Step(20);
		F.Tap(EKeys::SpaceBar);
		TestTrue(TEXT("Space switches"), F.Hud().FlightUi.bRotation);

		F.Click(TEXT("mode_staging"));   // hides the stages, the mode stays (OnStagingPress, FlightUIModeController.cs:307)
		Check(TEXT("stages hidden"), KspFlightUi::Docking, false, false);
		F.Click(TEXT("mode_staging"));
		Check(TEXT("stages shown"), KspFlightUi::Docking, true, false);

		F.Click(TEXT("mode_maneuver"));
		Check(TEXT("maneuver"), KspFlightUi::ManeuverInfo, true, false);
		F.Click(TEXT("mode_maneuver"));
		Check(TEXT("maneuver off"), KspFlightUi::Staging, true, false);

		F.Click(TEXT("mode_map"));
		F.Step(60);
		Check(TEXT("map"), KspFlightUi::Staging, true, true);
		Picture(F, TEXT("modes_map"));
		F.Click(TEXT("mode_map"));
		F.Step(60);
		Check(TEXT("back from the map"), KspFlightUi::Staging, true, false);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// Map icons by vessel type, the numbers on the filter buttons and the orbit of a dropped stage.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMapTypesTest, "KspUe5.FlightScreen.MapVesselTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspMapTypesTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("maptypes"), true))
		{
			return false;
		}
		const int32 Pod = F.Sim().ActiveVessel()->Id;
		const uint32 Decoupler = FindDecoupler(F.Sim());
		TArray<FKspPartWindowItem> List;
		F.Sim().ReadPartWindow(Decoupler, List);
		const FKspPartWindowItem* Decouple = List.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("Decouple"); });
		if (!TestNotNull(TEXT("the decoupler's button"), Decouple))
		{
			return false;
		}
		F.Shell->MutableSim()->PressPartEvent(Decoupler, Decouple->ModuleIndex, TEXT("Decouple"));
		F.Step(100);
		if (!TestEqual(TEXT("two vessels"), CraftOf(F.Sim()).Num(), 2))
		{
			return false;
		}
		const FKspVesselState* Stage = F.Sim().Vessels().FindByPredicate([Pod](const FKspVesselState& V) { return V.Id != Pod && V.VesselType != KspVesselType::SpaceObject; });
		const int32 Dropped = Stage->Id;
		TestEqual(TEXT("the pod is a ship"), F.Sim().ActiveVessel()->VesselType, KspVesselType::Ship);
		TestEqual(TEXT("the dropped stage is debris"), Stage->VesselType, KspVesselType::Debris);
		F.Tap(EKeys::M);
		F.Step(5);
		if (!TestTrue(TEXT("the map is shown"), F.Sim().Camera().bMapValid && F.Shell->GetMapView().IsValid()))
		{
			return false;
		}

		auto CountText = [&F](int32 Bit)
		{
			TMap<FName, FString> W;
			HudTexts(*F.Shell->GetHud(), W);
			return W.FindRef(FName(*FString::Printf(TEXT("filter_count_%x"), Bit)));
		};
		// an object nobody tracks yet counts as unknown: only its presence is known (MapViewFiltering.cs:213)
		const int32 Objects = F.Sim().Vessels().Num() - CraftOf(F.Sim()).Num();
		AddInfo(FString::Printf(TEXT("%d asteroids and comets"), Objects));
		for (int32 Bit = 1; Bit <= KspMapFilter::DeployedScience; Bit <<= 1)
		{
			const int32 Expected = Bit == KspMapFilter::Debris || Bit == KspMapFilter::Ships ? 1 : Bit == KspMapFilter::Unknown ? Objects : 0;
			if (Bit != 0x2000)   // the launch site button, which the bar does not have
			{
				TestEqual(FString::Printf(TEXT("the number on filter %x"), Bit), CountText(Bit), FString::FromInt(Expected));
			}
		}

		SKspMapView& View = *F.Shell->GetMapView();
		const FName PodNode(*FString::Printf(TEXT("node_vessel_%d"), Pod)), StageNode(*FString::Printf(TEXT("node_vessel_%d"), Dropped));
		const FKspMapNode* Own = View.FindNode(PodNode);
		TestEqual(TEXT("the ship's icon"), Own ? Own->Sprite : FString(), FString(TEXT("OrbitIcons_Ship")));
		F.Shell->MutableSim()->SubmitCommand(KspCommand::MapFilterToggle, KspMapFilter::Debris);
		F.Step(5);
		const FKspMapNode* Other = View.FindNode(StageNode);
		TestEqual(TEXT("the debris' icon"), Other ? Other->Sprite : FString(), FString(TEXT("OrbitIcons_Debris")));

		const FKspMapData Map = F.Map();
		const FKspOrbitLine* Line = Map.Orbits.FindByPredicate([Dropped](const FKspOrbitLine& O) { return O.VesselId == Dropped; });
		if (TestNotNull(TEXT("core has the dropped stage's orbit"), Line))
		{
			TestEqual(TEXT("of a debris vessel"), Line->VesselType, KspVesselType::Debris);
			TestTrue(TEXT("core has its points and KSP hides a debris line (OrbitRenderer.GetActive)"), !Line->bLineActive && Line->Points.Num() > 0 &&
				Line->LineOpacity > 0.0f);
			const FName LineTag(*FString::Printf(TEXT("orbit_vessel_%d"), Dropped));
			auto Drawn = [&View, LineTag]()
			{
				return View.Lines().ContainsByPredicate([LineTag](const FKspMapLine& L) { return L.Tag == LineTag; });
			};
			const FVector2D Size(ViewSize);
			FVector2D At;
			const FKspMapNode* Node = View.FindNode(StageNode);
			if (TestTrue(TEXT("the debris icon is on the screen"), Node && View.Project(Node->Position, Size, At)))
			{
				TestFalse(TEXT("no line while the pointer is elsewhere"), Drawn());
				View.Move(At, Size);
				F.Step(2);
				TestTrue(TEXT("the line under the pointer (mouseOver)"), Drawn());
				Picture(F, TEXT("map_debris_orbit"));
				View.Move(FVector2D(2.0, 2.0), Size);
				F.Step(2);
				TestFalse(TEXT("and gone with the pointer"), Drawn());
			}
		}

		// every icon the table can name is in the extracted atlas
		FKspHudAssets& Assets = const_cast<FKspHudAssets&>(F.Shell->GetHud()->GetAssets());
		if (Assets.Missing().IsEmpty())
		{
			for (int32 Type = 0; Type <= KspVesselType::DeployedGroundPart; ++Type)
			{
				TestNotNull(FString::Printf(TEXT("the sprite of type %d"), Type), Assets.Sprite(KspMapVesselSprite(Type)));
			}
		}
		Picture(F, TEXT("map_vessel_types"));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// A mission on the flight screen: briefing, objectives, the end dialog. The mission is SYNTHETIC: this test's own text in the .mission
// format of Mission.Load (as core/tests/capi/capi_mission.c), with the craft of analysis/physics/craft/PhysProf-S.craft.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMissionScreenTest, "KspUe5.FlightScreen.Mission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspMissionScreenTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("missionscreen"));
		// the kerbal names come with the extraction's career values
		const FString Extraction = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
		const bool bNames = FPaths::FileExists(FPaths::Combine(Extraction, TEXT("career"), TEXT("career_prefab.cfg")));
		if (bNames)
		{
			Config.ExtractionRoot = Extraction;
		}
		const FString Root = FPaths::GetPath(Config.SavesDir);
		IFileManager::Get().DeleteDirectory(*Root, false, true);
		const FString Folder = FPaths::Combine(Root, TEXT("Missions"), TEXT("Rung"));
		const FString Mission =
			TEXT("MISSION\n{\nid = b0000000-0000-0000-0000-000000000014\ntitle = One rung\nbriefing = Climb once.\n")
			TEXT("expansionVersion = 1.12.0\nisScoreEnabled = True\nmaxScore = 40\n")
			TEXT("SITUATION\n{\nstartType = VesselList\nstartVessel = 4242\nstartUT = 7200\nshowBriefing = True\n}\nNODES\n{\n")
			TEXT("NODE\n{\ntitle = Start\nid = a0000000-0000-0000-0000-000000000001\nisStartNode = True\nTONODEIDS\n{\nnodeID = a0000000-0000-0000-0000-000000000003\n}\nDOCKEDNODEIDS\n{\nnodeID = a0000000-0000-0000-0000-000000000002\nnodeID = a0000000-0000-0000-0000-000000000004\n}\n}\n")
			TEXT("NODE\n{\ntitle = Stranger\nid = a0000000-0000-0000-0000-000000000004\ndockParentNodeID = a0000000-0000-0000-0000-000000000001\nACTIONS\n{\nACTIONMODULE\n{\n")
			TEXT("name = ActionCreateKerbal\npersistentId = 5005\nlocationChoice = orbit\nORBITDATA\n{\nSMA = 850000\nECC = 0\nMNA = 4\nEPH = 7200\nREF = 1\n}\n}\n}\n}\n")
			TEXT("NODE\n{\ntitle = Spawn\nid = a0000000-0000-0000-0000-000000000002\ndockParentNodeID = a0000000-0000-0000-0000-000000000001\nACTIONS\n{\nACTIONMODULE\n{\nname = ActionCreateVessel\nVESSELSITUATION\n{\n")
			TEXT("persistentId = 4242\nship = Rung rocket\nfocusonSpawn = True\nplayerCreated = False\ncraftFile = Rung.craft\n")
			TEXT("LOCATION\n{\nsit = PRELAUNCH\nlaunchSite = LaunchPad\nfacility = VAB\n}\n}\n}\n}\n}\n")
			TEXT("NODE\n{\ntitle = Low rung\nid = a0000000-0000-0000-0000-000000000003\nisObjective = True\nisEndNode = True\nmissionEndOptions = Success\nmessage = The rung is climbed.\n")
			TEXT("FROMNODES\n{\nNODE\n{\nnodeID = a0000000-0000-0000-0000-000000000001\n}\n}\nTESTGROUPS\n{\nTESTGROUP\n{\ntitle = Test Group\nTESTMODULE\n{\nname = TestVesselAltitude\n")
			TEXT("vesselID = 4242\naltitude = 250\ncomparisonOperator = GreaterThan\n}\n}\n}\nACTIONS\n{\nACTIONMODULE\n{\nname = ActionMissionScore\n")
			TEXT("SCOREMODULES\n{\nSCOREMODULE\n{\nname = ScoreModule_Completion\nbonusScore = 40\n}\n}\n}\n}\n}\n}\n}\n");
		const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-S.craft"));
		if (!TestTrue(TEXT("the mission is written"), FFileHelper::SaveStringToFile(Mission, *FPaths::Combine(Folder, TEXT("persistent.mission")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
			IFileManager::Get().Copy(*FPaths::Combine(Folder, TEXT("Ships"), TEXT("VAB"), TEXT("Rung.craft")), *Craft) == COPY_OK))
		{
			return false;
		}
		FString Error;
		if (!F.Shell->StartSim(Config, Error))
		{
			AddError(Error);
			return false;
		}
		F.Drive();
		F.Shell->MutableSim()->SetMissionExpansionInstalled(true);
		if (!TestTrue(TEXT("the mission starts"), F.Shell->MutableSim()->StartMission(TEXT("Rung"), 1 /* KSPCORE_MISSION_USER */, 0)))
		{
			AddError(FKspSim::LastError());
			return false;
		}
		F.Step(30);
		if (!TestNotNull(TEXT("the sim runs"), F.Shell->GetSim()) || !TestTrue(TEXT("a HUD"), F.Shell->GetHud().IsValid()))
		{
			return false;
		}
		auto Screen = [&F]()
		{
			TMap<FName, FString> W;
			HudTexts(*F.Shell->GetHud(), W);
			return W;
		};
		auto Shown = [&F](const TCHAR* Name)
		{
			const TSharedPtr<SWidget> Widget = F.Shell->GetHud()->Control(Name);
			return Widget && Widget->GetVisibility().IsVisible();
		};
		if (bNames)
		{
			// the kerbal of the mission without a name has drawn one: it floats as a vessel of its own, under its name
			FString Save, Kerbal;
			TestTrue(TEXT("the mission saved itself"), FFileHelper::LoadFileToString(Save, *FPaths::Combine(Config.SavesDir, TEXT("missions"), TEXT("Rung"), TEXT("persistent.sfs"))));
			const int32 Eva = Save.Find(TEXT("type = EVA"), ESearchCase::CaseSensitive);
			const int32 NameAt = Eva == INDEX_NONE ? INDEX_NONE : Save.Find(TEXT("name = "), ESearchCase::CaseSensitive, ESearchDir::FromEnd, Eva);
			if (TestTrue(TEXT("the kerbal is in the save"), NameAt != INDEX_NONE))
			{
				Kerbal = Save.Mid(NameAt + 7, Save.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, NameAt) - NameAt - 7).TrimStartAndEnd();
				AddInfo(FString::Printf(TEXT("the mission's stranger: %s"), *Kerbal));
				TestTrue(TEXT("with a name from the tables"), Kerbal.EndsWith(TEXT(" Kerman")));
			}
		}
		TMap<FName, FString> W = Screen();
		TestTrue(TEXT("the mission panel and the briefing"), Shown(TEXT("MissionPanel")) && Shown(TEXT("MissionDialog")) && !Shown(TEXT("MissionEndDialog")));
		TestEqual(TEXT("the title"), W.FindRef("mission_title"), FString(TEXT("One rung")));
		TestTrue(TEXT("the briefing's text"), W.FindRef("mission_message").Contains(TEXT("Climb once.")));
		TestTrue(TEXT("the objective, not reached"), W.FindRef("mission_objective_0").StartsWith(TEXT("[ ] Low rung")));
		TestEqual(TEXT("no score yet"), W.FindRef("mission_score"), FString(TEXT("Score 0 / 40")));
		Picture(F, TEXT("mission_briefing"));
		F.Click(TEXT("mission_dialog_button"));
		F.Step(5);
		TestFalse(TEXT("the button closes the briefing"), Shown(TEXT("MissionDialog")));

		F.Tap(EKeys::Z);
		F.Tap(EKeys::SpaceBar);
		for (int32 I = 0; I < 3000 && !Shown(TEXT("MissionEndDialog")); ++I)
		{
			F.Step();
		}
		W = Screen();
		TestTrue(TEXT("the end dialog"), Shown(TEXT("MissionEndDialog")));
		TestTrue(TEXT("with the end node's message"), W.FindRef("mission_end_message").Contains(TEXT("The rung is climbed.")));
		TestTrue(TEXT("the objective is reached"), W.FindRef("mission_objective_0").StartsWith(TEXT("[x] Low rung")));
		TestEqual(TEXT("its score"), W.FindRef("mission_score"), FString(TEXT("Score 40 / 40")));
		AddInfo(FString::Printf(TEXT("mission end: '%s' / '%s'"), *W.FindRef("mission_end_message"), *W.FindRef("mission_end_score")));
		Picture(F, TEXT("mission_end"));
		F.Click(TEXT("mission_end_close"));
		TestFalse(TEXT("closed and it stays closed"), Shown(TEXT("MissionEndDialog")));
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// WP-UE-72: the control gauges at the lower left and the atmosphere gauge under the altimeter, moved by real keys.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspFlightGaugesTest, "KspUe5.FlightScreen.Gauges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspFlightGaugesTest::RunTest(const FString& Parameters)
{
	using namespace KspFlightScreen;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("gauges"), false))
		{
			return false;
		}
		const TSharedPtr<SKspControlGauges> Gauges = F.Shell->GetHud()->GetControlGauges();
		const TSharedPtr<SKspAtmosphereGauge> Air = F.Shell->GetHud()->GetAtmosphereGauge();
		if (!TestTrue(TEXT("the gauges are there"), Gauges.IsValid() && Air.IsValid()))
		{
			return false;
		}
		TestFalse(TEXT("the staging quadrant at first"), Gauges->IsDocking());
		TestTrue(TEXT("on the pad the air is at its densest"), Air->Shown() > 0.97f);
		auto At = [&Gauges](SKspControlGauges::EPointer Which) { return Gauges->Pointer(Which).Current; };
		TestEqual(TEXT("pitch rests"), At(SKspControlGauges::Pitch), 0.0f);
		// pitch, yaw and roll together
		for (const FKey Key : { EKeys::W, EKeys::D, EKeys::Q })
		{
			F.Shell->GetInputDevice()->KeyDown(Key);
		}
		F.Step(60);
		FKspFlightView Flight = F.Hud().Flight;
		TestTrue(TEXT("core has all three"), FMath::Abs(Flight.ControlPitch) > 0.9f && FMath::Abs(Flight.ControlYaw) > 0.9f && FMath::Abs(Flight.ControlRoll) > 0.9f);
		TestTrue(TEXT("pitch: read the other way round"), FMath::Abs(At(SKspControlGauges::Pitch) + Flight.ControlPitch) < 0.05f);
		TestTrue(TEXT("yaw"), FMath::Abs(At(SKspControlGauges::Yaw) - Flight.ControlYaw) < 0.05f);
		TestTrue(TEXT("roll"), FMath::Abs(At(SKspControlGauges::Roll) - Flight.ControlRoll) < 0.05f);
		Picture(F, TEXT("gauges_stage"));
		for (const FKey Key : { EKeys::W, EKeys::D, EKeys::Q })
		{
			F.Shell->GetInputDevice()->KeyUp(Key);
		}
		F.Step(60);
		TestTrue(TEXT("let go: the pointers go back"), FMath::Abs(At(SKspControlGauges::Pitch)) < 0.02f);
		// the docking mode has the translation quadrant
		F.Click(TEXT("mode_docking"));
		TestTrue(TEXT("the docking quadrants"), Gauges->IsDocking());
		for (const FKey Key : { EKeys::W, EKeys::A, EKeys::LeftShift })
		{
			F.Shell->GetInputDevice()->KeyDown(Key);
		}
		F.Step(60);
		Flight = F.Hud().Flight;
		AddInfo(FString::Printf(TEXT("translation: x %.3f y %.3f z %.3f"), Flight.ControlX, Flight.ControlY, Flight.ControlZ));
		TestTrue(TEXT("core translates on all three axes"),
			FMath::Abs(Flight.ControlX) > 0.9f && FMath::Abs(Flight.ControlY) > 0.9f && FMath::Abs(Flight.ControlZ) > 0.9f);
		TestTrue(TEXT("forward and back, read the other way round"), FMath::Abs(At(SKspControlGauges::LinearZ) + Flight.ControlZ) < 0.05f);
		TestTrue(TEXT("the cross, across"), FMath::Abs(Gauges->Cross().X + Flight.ControlX) < 0.05f);
		TestTrue(TEXT("the cross, up and down"), FMath::Abs(Gauges->Cross().Y + Flight.ControlY) < 0.05f);
		Picture(F, TEXT("gauges_docking"));
		for (const FKey Key : { EKeys::W, EKeys::A, EKeys::LeftShift })
		{
			F.Shell->GetInputDevice()->KeyUp(Key);
		}
		F.Tap(EKeys::CapsLock);
		F.Step(5);
		TestTrue(TEXT("precision mode turns the pointers cyan"), Gauges->IsPrecision());
		Picture(F, TEXT("gauges_precision"));
		F.Tap(EKeys::CapsLock);
		F.Step(5);
		TestFalse(TEXT("and back"), Gauges->IsPrecision());
	}
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("gaugesorbit"), true))
		{
			return false;
		}
		F.Step(100);
		TestTrue(TEXT("in orbit there is no air"), F.Shell->GetHud()->GetAtmosphereGauge()->Shown() < 0.02f);
		Picture(F, TEXT("gauges_orbit"));
	}
	FKspGame::Shutdown();
	return true;
}

#endif
