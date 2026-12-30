// Headless automation test of the flight HUD (WP-UE-14). Run:  Scripts\test.ps1 -Filter KspUe5.Hud
#include "CoreMinimal.h"
#include "Engine/World.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspMapView.h"
#include "KspNavball.h"
#include "KspNeedle.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "TextureResource.h"
#include "RenderingThread.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "KspView.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Every text block of the widget tree that has a tag: what a player reads on the HUD. */
	void Collect(SWidget& Widget, TMap<FName, FString>& Out)
	{
		if (Widget.GetType() == FName("STextBlock") && !Widget.GetTag().IsNone())
		{
			Out.Add(Widget.GetTag(), static_cast<STextBlock&>(Widget).GetText().ToString());
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			Collect(Children->GetChildAt(I).Get(), Out);
		}
	}

	/** The test's own reading of a TextMeshPro string: what is between the tags. */
	FString Untagged(const FString& Rich)
	{
		TArray<FString> Parts;
		Rich.ParseIntoArray(Parts, TEXT("<"), false);
		FString Out = Parts.IsEmpty() ? FString() : Parts[0];
		for (int32 I = 1; I < Parts.Num(); ++I)
		{
			FString Tag, Rest;
			Out += Parts[I].Split(TEXT(">"), &Tag, &Rest) ? Rest : TEXT("<") + Parts[I];
		}
		return Out;
	}

	int32 Number(const FName& Tag, const TCHAR* Prefix)
	{
		FString Name = Tag.ToString();
		return Name.RemoveFromStart(Prefix) ? FCString::Atoi(*Name) : INDEX_NONE;
	}

	void CollectPictures(SWidget& Widget, TMap<FName, TSharedPtr<SKspSprite>>& Out)
	{
		if (Widget.GetType() == FName("SKspSprite") && !Widget.GetTag().IsNone())
		{
			Out.Add(Widget.GetTag(), StaticCastSharedRef<SKspSprite>(Widget.AsShared()));
		}
		FChildren* Children = Widget.GetChildren();
		for (int32 I = 0; I < Children->Num(); ++I)
		{
			CollectPictures(Children->GetChildAt(I).Get(), Out);
		}
	}

	struct FHudCheck
	{
		FAutomationTestBase& Test;
		int32 Frames = 0;
		int64 Values = 0;
		int32 Mismatches = 0;
		int32 FramesWithMessages = 0;
		double MaxAltitude = 0.0;
		int32 StageValues = 0;

		/** The staging icon's atlas cell, computed here: DefaultIcons order (DefaultIcons.cs), 8 x 8 cells, first row at the top. */
		void AtlasCell(const TMap<FName, TSharedPtr<SKspSprite>>& Pictures, const FKspStagingIcon& Icon)
		{
			static const TCHAR* const Order = TEXT("MYSTERY_PART LIQUID_ENGINE SOLID_BOOSTER COMMAND_POD DECOUPLER_VERT DECOUPLER_HOR FUEL_TANK PARACHUTES WINGLETS SAS STRUT STRUT_CONNECTOR ADV_SAS RCS_TANK RCS_MODULE FUEL_LINE LANDING_LEG REACTION_WHEEL WHEEL LANDING_GEAR PROBE SCIENCE_GENERIC");
			TArray<FString> Names;
			FString(Order).ParseIntoArray(Names, TEXT(" "));
			const int32 Index = Names.IndexOfByKey(Icon.Icon);
			++Values;
			const TSharedPtr<SKspSprite>* Picture = Pictures.Find(FName(*FString::Printf(TEXT("iconimg_%u"), Icon.PartId)));
			const bool bOk = Index != INDEX_NONE && Picture && (*Picture)->GetSprite() &&
				(*Picture)->GetSprite()->Uv.Min.Equals(FVector2f(float(Index % 8) / 8.0f, 1.0f - float(Index / 8 + 1) / 8.0f), 1.0e-6f);
			if (!bOk && ++Mismatches <= 20)
			{
				Test.AddError(FString::Printf(TEXT("frame %d: staging icon %s of part %u is not the atlas cell of its name"), Frames, *Icon.Icon, Icon.PartId));
			}
		}

		/** A mode button per shown mode, enabled as core says usable. */
		void SasModes(SKspHud& Hud, const FKspFlightView& Flight)
		{
			for (int32 Mode = 0; Mode < 10; ++Mode)
			{
				const TSharedPtr<SWidget> Control = Hud.Control(FName(*FString::Printf(TEXT("sas_mode_%d"), Mode)));
				const bool bShown = Flight.bSasUiVisible && (Flight.SasShown & (1u << Mode));
				++Values;
				if ((Control.IsValid() != bShown || (bShown && Control->IsEnabled() != ((Flight.SasUsable & (1u << Mode)) != 0))) && ++Mismatches <= 20)
				{
					Test.AddError(FString::Printf(TEXT("frame %d: SAS mode button %d differs from core (shown %d)"), Frames, Mode, int32(bShown)));
				}
			}
		}

		void Equal(const TMap<FName, FString>& Widgets, const FString& Tag, const FString& Expected)
		{
			++Values;
			const FString* Found = Widgets.Find(FName(*Tag));
			if (Found && *Found == Expected)
			{
				return;
			}
			if (++Mismatches <= 20)
			{
				Test.AddError(FString::Printf(TEXT("frame %d: widget %s reads '%s', core has '%s'"), Frames, *Tag, Found ? **Found : TEXT("<no widget>"), *Expected));
			}
		}

		void Count(const TMap<FName, FString>& Widgets, const TCHAR* Prefix, int32 Expected)
		{
			int32 Found = 0;
			for (const TPair<FName, FString>& Pair : Widgets)
			{
				Found += Pair.Key.ToString().StartsWith(Prefix) ? 1 : 0;
			}
			++Values;
			if (Found != Expected && ++Mismatches <= 20)
			{
				Test.AddError(FString::Printf(TEXT("frame %d: %d widgets %s*, core has %d"), Frames, Found, Prefix, Expected));
			}
		}

		void Frame(SKspHud& Hud, const FKspHudData& Data)
		{
			++Frames;
			TMap<FName, FString> W;
			Collect(Hud, W);
			Collect(Hud.GetMessageLayer().Get(), W);
			const FKspReadoutsView& R = Data.Readouts;
			Equal(W, TEXT("speed_title"), R.SpeedTitle);
			Equal(W, TEXT("speed_text"), R.SpeedText);
			Equal(W, TEXT("heading"), Data.Navball.Heading);
			Equal(W, TEXT("alt_mode"), R.AltimeterMode == 2 ? TEXT("AGL") : TEXT("ASL"));
			Equal(W, TEXT("vs_text"), FString::Printf(TEXT("%.1f"), R.VerticalSpeed));
			// the pointers aim at core's values, within the prefab's limits
			const auto Aims = [this](const TSharedPtr<SKspNeedle>& Needle, double Value)
			{
				if (!Needle)
				{
					return;
				}
				FKspRotationalGauge Expected = Needle->GetGauge();
				Expected.SetValue(float(Value));
				++Values;
				if (Needle->GetGauge().TargetValue != Expected.TargetValue)
				{
					++Mismatches;
					Test.AddError(FString::Printf(TEXT("frame %d: a pointer aims at %f, core says %f"), Frames, Needle->GetGauge().TargetValue, Expected.TargetValue));
				}
			};
			Aims(Hud.GetVerticalSpeedNeedle(), R.VerticalSpeed);
			if (Data.Flight.bValid)
			{
				Aims(Hud.GetThrottleNeedle(), Data.Flight.Throttle);
				Aims(Hud.GetGeeNeedle(), Data.Flight.GForce);
			}
			// the altimeter digit by digit: one text per drum, drum 0 = units
			Count(W, TEXT("alt_digit_"), R.DrumDigits.Num());
			for (int32 I = 0; I < R.DrumDigits.Num(); ++I)
			{
				Equal(W, FString::Printf(TEXT("alt_digit_%d"), I), FString::Printf(TEXT("%g"), R.DrumDigits[I]));
			}
			Equal(W, TEXT("alt_sign"), R.bNegative ? TEXT("-") : TEXT(""));
			Count(W, TEXT("res_amount_"), Data.Resources.Num());
			for (const FKspResourceRow& Row : Data.Resources)
			{
				const FString Id = FString::FromInt(Row.ResourceId);
				Equal(W, TEXT("res_name_") + Id, Row.Name);
				Equal(W, TEXT("res_amount_") + Id, Untagged(Row.AmountText));
				Equal(W, TEXT("res_max_") + Id, Untagged(Row.MaxText));
				Equal(W, TEXT("res_rate_") + Id, Untagged(Row.RateText));
			}
			Equal(W, TEXT("stage_current"), FString::Printf(TEXT("STAGE %d"), Data.Staging.CurrentStage));
			if (Data.Flight.bValid)
			{
				Equal(W, TEXT("throttle_text"), FString::Printf(TEXT("%.0f %%"), 100.0f * Data.Flight.Throttle));
				Equal(W, TEXT("gee_text"), FString::Printf(TEXT("%.2f G"), Data.Flight.GForce));
				SasModes(Hud, Data.Flight);
			}
			if (Data.Staging.bDeltaVReady)
			{
				Equal(W, TEXT("dv_total"), FString::Printf(TEXT("dV %.0f m/s"), Data.Staging.TotalDvActual));
			}
			const bool bAtlas = Hud.GetAssets().HasFont();   // the extraction is present
			TMap<FName, TSharedPtr<SKspSprite>> Pictures;
			CollectPictures(Hud, Pictures);
			int32 Icons = 0, Values3 = 0;
			for (int32 S = 0; S < Data.Staging.Stages.Num(); ++S)
			{
				const FKspStagingStage& Stage = Data.Staging.Stages[S];
				Equal(W, FString::Printf(TEXT("stage_%d"), S), FString::FromInt(Stage.InverseStage));
				if (Stage.bHasDeltaV && (Stage.DvActual > 0.0f || Stage.BurnTime > 0.0))
				{
					++Values3;
					Equal(W, FString::Printf(TEXT("stage_dv_%d"), S), FString::Printf(TEXT("%.0f m/s"), Stage.DvActual));
					Equal(W, FString::Printf(TEXT("stage_twr_%d"), S), FString::Printf(TEXT("TWR %.2f"), Stage.TwrActual));
					Equal(W, FString::Printf(TEXT("stage_burn_%d"), S), FString::Printf(TEXT("%.1f s"), Stage.BurnTime));
				}
				for (const FKspStagingIcon& Icon : Stage.Icons)
				{
					if (Icon.bActive && !Icon.bGrouped)
					{
						++Icons;
						const FString Count3 = Icon.GroupedCount ? FString::Printf(TEXT("+%u"), Icon.GroupedCount) : FString();
						Equal(W, FString::Printf(TEXT("icon_%u"), Icon.PartId),
							bAtlas ? Count3 : (Icon.GroupedCount ? Icon.Icon + TEXT(" ") + Count3 : Icon.Icon));
						if (bAtlas)
						{
							AtlasCell(Pictures, Icon);
						}
					}
				}
			}
			StageValues += Values3;
			Count(W, TEXT("stage_dv_"), Values3);
			Count(W, TEXT("icon_"), Icons);
			Count(W, TEXT("msg_"), Data.Messages.Num());
			for (int32 I = 0; I < Data.Messages.Num(); ++I)
			{
				Equal(W, FString::Printf(TEXT("msg_%d"), I), Untagged(Data.Messages[I].Text));
			}
			FramesWithMessages += Data.Messages.IsEmpty() ? 0 : 1;
			MaxAltitude = FMath::Max(MaxAltitude, R.Altitude);
		}
	};
}

// PhysProf-M2 on the pad through the world tick, the sim subsystem, the input device and the HUD: after every one of 300 frames each
// number and string on the HUD equals core's view-model of that frame; Space stages and the stack changes in the frame core's does; the
// pointer over a panel locks Space out; the buttons send core's commands.
namespace
{
	/** The pointers brought to where they aim, then the HUD over a dark ground to Saved/Shots/wpue67/hud_needles.png. */
	void NeedlePicture(const TSharedRef<SKspHud>& Hud)
	{
		for (const TSharedPtr<SKspNeedle>& Needle : { Hud->GetThrottleNeedle(), Hud->GetGeeNeedle(), Hud->GetVerticalSpeedNeedle() })
		{
			if (Needle)
			{
				Needle->Tick(FGeometry(), 0.0, 10.0f);
			}
		}
		const FIntPoint Size(1600, 900);
		const TSharedRef<SOverlay> Screen = SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor(0.02f, 0.03f, 0.05f, 1.0f))]
			+ SOverlay::Slot()[Hud];
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		for (int32 I = 0; I < 3; ++I)
		{
			// no time passes: the pointers stay where they were put
			Renderer.DrawWidget(Target.Get(), Screen, FVector2D(Size), 0.0f);
			FlushRenderingCommands();
		}
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("Shots") / TEXT("wpue67") / TEXT("hud_needles.png")),
			FImageView(Pixels.GetData(), Size.X, Size.Y));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspHudNeedleTest, "KspUe5.Hud.Needles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspHudNeedleTest::RunTest(const FString&)
{
	// synthetic limits: a linear and a logarithmic gauge after RotationalGauge.cs
	FKspRotationalGauge Linear;
	Linear.MinValue = -5.0f;
	Linear.MaxValue = 15.0f;
	Linear.MinRot = -40.0f;
	Linear.MaxRot = 40.0f;
	Linear.Responsiveness = 2.0f;
	Linear.Awake();
	Linear.LateUpdate(1.0f);
	TestEqual(TEXT("zero lies a quarter of the way"), Linear.CurrentAngle, -20.0f);
	Linear.SetValue(100.0f);
	TestEqual(TEXT("clamped"), Linear.TargetValue, 15.0f);
	Linear.LateUpdate(0.25f);
	TestEqual(TEXT("half the way in a quarter second"), Linear.CurrentValue, 7.5f);
	Linear.LateUpdate(10.0f);
	TestEqual(TEXT("and no further than the end"), Linear.CurrentAngle, 40.0f);

	FKspRotationalGauge Log;
	Log.MinValue = -100.0f;
	Log.MaxValue = 100.0f;
	Log.MinRot = 90.0f;
	Log.MaxRot = -90.0f;
	Log.Logarithmic = 10.0f;
	Log.Responsiveness = 200.0f;
	Log.Awake();
	TestEqual(TEXT("the limits become logarithms"), Log.MaxValue, 2.0f, 1e-6f);
	TestEqual(TEXT("with their signs"), Log.MinValue, -2.0f, 1e-6f);
	Log.SetValue(-10.0f);
	Log.LateUpdate(0.0f);
	TestEqual(TEXT("-10 is a quarter of the way"), Log.CurrentAngle, 45.0f, 1e-4f);
	Log.SetValue(0.5f);
	TestEqual(TEXT("below 1 reads 0"), Log.TargetValue, 0.0f);

	const TSharedRef<SKspNeedle> Needle = SNew(SKspNeedle, Log).RestAngle(180.0f);
	Needle->SetValue(100.0f);
	Needle->Tick(FGeometry(), 0.0, 0.1f);
	// rest to the left, turned 90 degrees clockwise: straight up (screen y grows downwards)
	TestTrue(TEXT("the pointer points up"), Needle->Direction().Equals(FVector2f(0.0f, -1.0f), 1e-4f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspHudFlightTest, "KspUe5.Hud.FlightReadouts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspHudFlightTest::RunTest(const FString& Parameters)
{
	FKspGame::Shutdown();
	FString Error;
	{
		FKspTestWorld TestWorld;
		UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
		if (!TestNotNull(TEXT("subsystem"), Subsystem))
		{
			return false;
		}
		const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
		if (!Subsystem->StartSandboxFlight(KspTestPaths::MirrorGameConfig(TEXT("hud")), TEXT("hud"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(Error);
			return false;
		}
		Subsystem->FixedFrameDt = 0.02;
		Subsystem->PresentOverride = true;   // builds the HUD in a headless run
		for (int32 I = 0; I < 3; ++I)
		{
			TestWorld.Tick(0.02f);
		}
		const FKspSim* Sim = Subsystem->GetSim();
		const TSharedPtr<SKspHud> Hud = Subsystem->GetHud();
		if (!TestNotNull(TEXT("the sim runs"), Sim) || !TestTrue(TEXT("the HUD exists"), Hud.IsValid()))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("HUD art: %d entries missing, first: %s"), Hud->GetAssets().Missing().Num(),
			Hud->GetAssets().Missing().IsEmpty() ? TEXT("-") : *Hud->GetAssets().Missing()[0]));

		// with the extraction present every font, sprite, mesh and material the HUD asks for loads
		if (FPaths::DirectoryExists(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"))))
		{
			for (const FString& Missing : Hud->GetAssets().Missing())
			{
				AddError(FString::Printf(TEXT("HUD art missing: %s"), *Missing));
			}
			TestTrue(TEXT("KSP's font"), Hud->GetAssets().HasFont());
			TestNotNull(TEXT("the navball sphere"), Hud->GetAssets().Navball());
			for (int32 I = 0; I < KspMarker::Count; ++I)
			{
				TestNotNull(*FString::Printf(TEXT("marker %d"), I), Hud->GetAssets().Marker(I));
			}
		}

		if (FPaths::FileExists(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("ui"), TEXT("map_values.json"))))
		{
			TestTrue(TEXT("the three pointers"), Hud->GetThrottleNeedle().IsValid() && Hud->GetGeeNeedle().IsValid() && Hud->GetVerticalSpeedNeedle().IsValid());
		}

		FKspInputDevice* Device = Subsystem->GetInputDevice();
		auto Tap = [Device](const FKey& Key)
		{
			Device->KeyDown(Key);
			Device->KeyUp(Key);
		};
		auto Click = [&Hud](const TCHAR* Name)
		{
			StaticCastSharedPtr<SButton>(Hud->Control(Name))->SimulateClick();
		};
		auto Hover = [&Hud](bool bOver)
		{
			const TSharedPtr<SWidget> Panel = Hud->Control("ResourcePanel");
			if (bOver)
			{
				Panel->OnMouseEnter(FGeometry(), FPointerEvent());
			}
			else
			{
				Panel->OnMouseLeave(FPointerEvent());
			}
		};

		FHudCheck Check{ *this };
		FKspHudData Data;
		Sim->ReadHud(Data);
		const int32 FirstStage = Data.Staging.CurrentStage;
		int32 LastStage = FirstStage;
		TArray<int32> StagedAt;
		FString Title, Mode;
		int32 RowsBefore = 0;
		FString MaxBefore;
		for (int32 Frame = 0; Frame < 300 && Subsystem->GetSim(); ++Frame)
		{
			switch (Frame)
			{
			case 20: Hover(true); break;
			case 25: Tap(EKeys::SpaceBar); break;   // over a panel: KSP does not lock the flight controls there
			case 35: Hover(false); break;
			case 40: Device->KeyDown(EKeys::Z); Tap(EKeys::T); break;
			case 41: Device->KeyUp(EKeys::Z); break;
			case 100: Title = Data.Readouts.SpeedTitle; Click(TEXT("speed")); break;
			case 101: TestNotEqual(TEXT("the speed button cycles the mode"), Data.Readouts.SpeedTitle, Title); break;
			case 120: Click(TEXT("altimeter")); break;
			case 121: TestEqual(TEXT("the altimeter button switches to AGL"), Data.Readouts.AltimeterMode, 2u); break;
			case 140: Click(TEXT("altimeter")); break;
			case 141: TestEqual(TEXT("and back to ASL"), Data.Readouts.AltimeterMode, 1u); break;
			case 160:
				RowsBefore = Data.Resources.Num();
				TestTrue(TEXT("the vessel's totals first"), RowsBefore > 0 && !Data.Resources[0].bStageMode);
				MaxBefore = Data.Resources.IsEmpty() ? FString() : Data.Resources[0].MaxText;
				Click(TEXT("resource_mode"));
				break;
			case 162:
				TestTrue(TEXT("the resource button shows the stage's totals"), !Data.Resources.IsEmpty() && Data.Resources[0].bStageMode);
				break;
			case 180: Click(TEXT("sas")); Click(TEXT("rcs")); break;
			case 220: Tap(EKeys::V); break;   // the camera mode: core posts a screen message
			// The second staging drops all 16 boosters with their engines burning. The decouplers push them out below their centres of mass
			// (ModuleAnchoredDecoupler.cs:64), so they tip inwards and destroy the core stage 43 frames later: the buttons come before.
			case 270: Tap(EKeys::SpaceBar); break;
			case 290: Tap(EKeys::SpaceBar); break;
			default: break;
			}
			TestWorld.Tick(0.02f);
			Sim = Subsystem->GetSim();
			if (!Sim)
			{
				break;
			}
			Sim->ReadHud(Data);
			Check.Frame(*Hud, Data);
			if (Frame == 250 && FApp::CanEverRender())
			{
				NeedlePicture(Hud.ToSharedRef());
			}
			if (Data.Staging.CurrentStage != LastStage)
			{
				LastStage = Data.Staging.CurrentStage;
				StagedAt.Add(Frame);
			}
		}
		AddInfo(FString::Printf(TEXT("%d frames, %lld widget values compared, %d mismatches; stage %d -> %d at frames %s; %d frames with screen messages; highest altitude %.1f m; %d -> %d resource rows"),
			Check.Frames, Check.Values, Check.Mismatches, FirstStage, LastStage,
			*FString::JoinBy(StagedAt, TEXT(","), [](int32 F) { return FString::FromInt(F); }), Check.FramesWithMessages, Check.MaxAltitude, RowsBefore,
			Data.Resources.Num()));
		TestEqual(TEXT("frames checked"), Check.Frames, 300);
		TestEqual(TEXT("widget values that differ from core"), Check.Mismatches, 0);
		TestTrue(TEXT("screen messages were shown and compared"), Check.FramesWithMessages > 0);
		// Space stages in the frame of the key, also with the pointer over a panel (frame 25): neither StageManager.cs nor FlightInputHandler.cs
		// asks for the pointer. The craft has two stagings, so the Space of frame 290 finds no stage left.
		TestEqual(TEXT("the frames in which Space staged"), FString::JoinBy(StagedAt, TEXT(","), [](int32 F) { return FString::FromInt(F); }),
			FString(TEXT("25,270")));
		TestEqual(TEXT("all stages were used"), LastStage, 0);
		// a destroyed vessel has empty panels, which compare equal without testing anything
		TestTrue(TEXT("the vessel lived through the flight"), Sim && Sim->ActiveVessel() && Sim->ActiveVessel()->PartCount > 0);
		Subsystem->StopSim();
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}
namespace
{
	/** The test's own conversion of a core sample to the map's scaled Unreal units: axes (z, x, y), metres / 6000, 100 units each. */
	FVector Scaled(const FVector& Core) { return FVector(Core.Z, Core.X, Core.Y) * (100.0 / 6000.0); }

	struct FMapCheck
	{
		FAutomationTestBase& Test;
		int32 Frames = 0;
		int64 Vertices = 0, Labels = 0;
		int32 Mismatches = 0;
		double MaxRelative = 0.0;

		void Fail(const FString& What)
		{
			if (++Mismatches <= 20)
			{
				Test.AddError(FString::Printf(TEXT("map frame %d: %s"), Frames, *What));
			}
		}

		void Points(const SKspMapView& Map, const FString& Tag, const TArray<FVector>& Core, int32 Count)
		{
			const FKspMapLine* Line = Map.Lines().FindByPredicate([&Tag](const FKspMapLine& L) { return L.Tag.ToString() == Tag; });
			if (!Line || Line->Points.Num() != Count)
			{
				Fail(FString::Printf(TEXT("line %s: %d points, core has %d"), *Tag, Line ? Line->Points.Num() : -1, Count));
				return;
			}
			// what is drawn passes through those points
			for (int32 I = 0; !Line->Curve.IsEmpty() && I < Count; ++I)
			{
				const int32 At = I * FKspMapLine::SplineSteps;
				if (!Line->Curve.IsValidIndex(At) ? At != Line->Curve.Num() : !Line->Curve[At].Equals(Line->Points[I], 1.0e-3))
				{
					Fail(FString::Printf(TEXT("line %s: the curve misses point %d"), *Tag, I));
					break;
				}
			}
			for (int32 I = 0; I < Count; ++I)
			{
				const FVector Expected = Scaled(Core[I]);
				const double Relative = FVector::Dist(Line->Points[I], Expected) / FMath::Max(Expected.Size(), 1.0);
				MaxRelative = FMath::Max(MaxRelative, Relative);
				++Vertices;
				if (!(Relative <= 1.0e-6))
				{
					Fail(FString::Printf(TEXT("line %s point %d off by %g"), *Tag, I, Relative));
				}
			}
		}

		void Node(const SKspMapView& Map, const FString& Tag, const FVector& Core, const FString& Caption)
		{
			const FKspMapNode* Found = Map.FindNode(FName(*Tag));
			++Labels;
			if (!Found || Found->Caption != Caption || FVector::Dist(Found->Position, Scaled(Core)) > 1.0e-6 * FMath::Max(Scaled(Core).Size(), 1.0))
			{
				Fail(FString::Printf(TEXT("node %s: '%s', core has '%s'"), *Tag, Found ? *Found->Caption : TEXT("<missing>"), *Caption));
			}
		}

		void Frame(const SKspMapView& Map, const FKspSim& Sim)
		{
			++Frames;
			FKspMapData Data;
			Sim.ReadMap(Data);
			const int32 Active = Sim.FrameState().ActiveVesselId;
			for (const FKspOrbitLine& O : Data.Orbits)
			{
				const bool bActive = O.BodyId < 0 && O.VesselId == Active;
				const FString LineName = FString::Printf(TEXT("orbit_vessel_%d"), O.VesselId);
				// the other lines fade with the distance (SplineOpacityUpdate): checked while they are drawn
				if (O.BodyId >= 0 || (bActive && !Data.Patches.IsEmpty()) ||
					(!bActive && !Map.Lines().ContainsByPredicate([&LineName](const FKspMapLine& L) { return L.Tag.ToString() == LineName; })))
				{
					continue;
				}
				Points(Map, FString::Printf(TEXT("orbit_vessel_%d"), O.VesselId), O.Points, FMath::Min(O.DrawEnd + 1, O.Points.Num()));
				if (O.bApVisible)
				{
					Node(Map, FString::Printf(TEXT("node_ap_%d"), O.VesselId), O.Ap, O.ApCaption);
				}
				if (O.bPeVisible)
				{
					Node(Map, FString::Printf(TEXT("node_pe_%d"), O.VesselId), O.Pe, O.PeCaption);
				}
			}
			for (const FKspOrbitLine& O : Data.Orbits)
			{
				const FString Tag = FString::Printf(TEXT("orbit_body_%d"), O.BodyId);
				if (O.BodyId >= 0 && Map.Lines().ContainsByPredicate([&Tag](const FKspMapLine& L) { return L.Tag.ToString() == Tag; }))
				{
					Points(Map, Tag, O.Points, FMath::Min(O.DrawEnd + 1, O.Points.Num()));
				}
			}
			for (const FKspPatch& P : Data.Patches)
			{
				if (!P.bVisible)
				{
					continue;
				}
				const FString Suffix = FString::Printf(TEXT("%s_%d"), P.bFlightPlan ? TEXT("plan") : TEXT("patch"), P.Index);
				Points(Map, Suffix, P.Points, P.Points.Num());
				if (P.NodesVisible & KspPatchNode::Ap)
				{
					Node(Map, TEXT("node_ap_") + Suffix, P.Ap, P.ApCaption);
				}
				if (P.NodesVisible & KspPatchNode::Pe)
				{
					Node(Map, TEXT("node_pe_") + Suffix, P.Pe, P.PeCaption);
				}
			}
		}
	};
}

// The Kerbal X flown from the pad by keys (full throttle, SAS, yaw to a pitch programme, the stage key three times), its HUD compared
// with core every frame; then the map: lines and Ap / Pe against core every frame, Tab, a maneuver node added on the orbit, its handles
// dragged and the node removed, each through core's commands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspMapFlightTest, "KspUe5.Map.Flight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspMapFlightTest::RunTest(const FString& Parameters)
{
	FKspGame::Shutdown();
	FString Error;
	{
		FKspTestWorld TestWorld;
		UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
		const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"),
			TEXT("Kerbal X.craft"));
		if (!TestNotNull(TEXT("subsystem"), Subsystem) ||
			!Subsystem->StartSandboxFlight(KspTestPaths::MirrorGameConfig(TEXT("map")), TEXT("map"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(Error);
			return false;
		}
		Subsystem->FixedFrameDt = 0.04;
		Subsystem->PresentOverride = true;
		for (int32 I = 0; I < 3; ++I)
		{
			TestWorld.Tick(0.04f);
		}
		FKspInputDevice* Device = Subsystem->GetInputDevice();
		auto Tap = [Device](const FKey& Key)
		{
			Device->KeyDown(Key);
			Device->KeyUp(Key);
		};
		FHudCheck Hud{ *this };
		FKspHudData Data;
		FKspMapData MapData;
		const FKspSim* Sim = Subsystem->GetSim();
		int32 Frame = 0;
		TArray<int32> Stages;
		bool bSteer = false, bBurn = true;
		auto Step = [&]()
		{
			TestWorld.Tick(0.04f);
			++Frame;
			Sim = Subsystem->GetSim();
		};

		// ---- ascent: about 100 s of powered flight ----
		// throttle, SAS and launch once the flight scene has settled (a throttle key while the vessel is packed does nothing)
		while (Sim && Frame < 100)
		{
			Step();
		}
		Device->KeyDown(EKeys::Z);
		Tap(EKeys::T);
		Tap(EKeys::SpaceBar);
		Step();
		Device->KeyUp(EKeys::Z);
		for (; Sim && Frame < 2600;)
		{
			Step();
			if (!Sim || !Sim->ActiveVessel())
			{
				break;
			}
			Sim->ReadHud(Data);
			if (Frame % 5 == 0)
			{
				Hud.Frame(*Subsystem->GetHud(), Data);
			}
			const FKspVesselState& Vessel = *Sim->ActiveVessel();
			if (Stages.IsEmpty() || Stages.Last() != Data.Staging.CurrentStage)
			{
				Stages.Add(Data.Staging.CurrentStage);
			}
			// the second staging on a fixed frame: the flight is the same every run
			const int32 Current = Data.Staging.CurrentStage;
			if (Frame == 1500 || Frame == 2300)
			{
				AddInfo(FString::Printf(TEXT("frame %d: staging from %d: dv %.0f burn %.1f s, total %.0f, altitude %.0f m"), Frame, Current,
					Data.Staging.Stages.IsValidIndex(Current) ? Data.Staging.Stages[Current].DvActual : -1.0f,
					Data.Staging.Stages.IsValidIndex(Current) ? Data.Staging.Stages[Current].BurnTime : -1.0, Data.Staging.TotalDvActual, Vessel.Altitude));
				Tap(EKeys::SpaceBar);
			}
			// a pitch programme: the nose's angle from the vertical follows the altitude, by yaw keys towards the east
			const FKspBodyState* Kerbin = Sim->Bodies().FindByPredicate([Sim](const FKspBodyState& B) { return B.Id == Sim->FrameState().DominantBodyId; });
			const FVector Up = (Vessel.Com - (Kerbin ? Kerbin->Position : FVector::ZeroVector)).GetSafeNormal();
			const FVector Nose = Vessel.RootRotation.RotateVector(FVector::UpVector);
			const double Tilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Up, Nose), -1.0, 1.0)));
			const double Wanted = 75.0 * FMath::Sqrt(FMath::Clamp((Vessel.Altitude - 800.0) / 40000.0, 0.0, 1.0));
			const bool bWant = Tilt < Wanted - 1.0;
			if (bWant != bSteer)
			{
				bSteer = bWant;
				if (bWant)
				{
					Device->KeyDown(EKeys::D);
				}
				else
				{
					Device->KeyUp(EKeys::D);
				}
			}
			if (Frame % 500 == 0 || (Frame < 1200 && Frame % 100 == 0))
			{
				AddInfo(FString::Printf(TEXT("frame %d: altitude %.0f m, speed %.0f m/s, tilt %.1f deg, stage %d, %d parts"), Frame, Vessel.Altitude,
					Vessel.SurfaceSpeed, Tilt, Current, Vessel.PartCount));
			}
		}
		Device->KeyUp(EKeys::D);
		if (!TestNotNull(TEXT("the sim runs"), Sim))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("HUD: %d frames, %lld widget values compared, %d mismatches, %d per-stage rows, stages %s"), Hud.Frames,
			Hud.Values, Hud.Mismatches, Hud.StageValues, *FString::JoinBy(Stages, TEXT(","), [](int32 S) { return FString::FromInt(S); })));
		TestEqual(TEXT("widget values that differ from core"), Hud.Mismatches, 0);
		TestTrue(TEXT("several stagings"), Stages.Num() >= 3);
		TestTrue(TEXT("per-stage delta-v was shown"), Hud.StageValues > 0);

		// cut the engines and coast
		Tap(EKeys::X);
		Step();

		// ---- the map ----
		Tap(EKeys::M);
		for (int32 I = 0; I < 30; ++I)
		{
			Step();
		}
		const TSharedPtr<SKspMapView> Map = Subsystem->GetMapView();
		if (!TestNotNull(TEXT("the sim runs"), Sim) || !TestTrue(TEXT("M shows the map"), Sim->Camera().bMapValid) ||
			!TestTrue(TEXT("the map view exists"), Map.IsValid()))
		{
			return false;
		}
		const FVector2D View(1280.0, 720.0);
		FMapCheck Check{ *this };
		for (int32 I = 0; I < 60 && Sim; ++I)
		{
			Step();
			Check.Frame(*Map, *Sim);
		}
		Sim->ReadMap(MapData);
		AddInfo(FString::Printf(TEXT("map: %d frames, %lld line vertices (largest relative error %g), %lld Ap / Pe labels, %d mismatches; %d orbits, %d patches, %d targets"),
			Check.Frames, Check.Vertices, Check.MaxRelative, Check.Labels, Check.Mismatches, MapData.Orbits.Num(), MapData.Patches.Num(), MapData.TargetNames.Num()));
		TestTrue(TEXT("line vertices and labels were compared"), Check.Vertices > 0 && Check.Labels > 0);
		TestTrue(TEXT("there are patches"), !MapData.Patches.IsEmpty());
		// the target list is the bodies in id order, then the vessels: what the focus colour and the body captions rely on
		TestEqual(TEXT("targets = bodies + vessels"), MapData.TargetNames.Num(), Sim->Bodies().Num() + Sim->Vessels().Num());

		TestEqual(TEXT("map values that differ from core"), Check.Mismatches, 0);

		// ---- a maneuver node on the orbit ----
		const auto Patch0 = [&MapData]() { return MapData.Patches.FindByPredicate([](const FKspPatch& P) { return !P.bFlightPlan && P.bVisible; }); };
		const FKspPatch* Orbit = Patch0();
		if (!TestNotNull(TEXT("the current patch"), Orbit))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("patch 0: end transition %d, %.0f s, %s / %s"), Orbit->EndTransition, Orbit->EndUt - Orbit->StartUt,
			*Orbit->ApCaption.Replace(TEXT("\n"), TEXT(" ")), *Orbit->PeCaption.Replace(TEXT("\n"), TEXT(" "))));
		// click the orbit at the apoapsis
		FVector2D At;
		double Ut = 0.0;
		if (!TestTrue(TEXT("the apoapsis projects"), Map->Project(Scaled(Orbit->Ap), View, At)))
		{
			return false;
		}
		Map->Move(FVector2D(-100.0, -100.0), View);
		TestTrue(TEXT("a click near the orbit derives a time"), Map->PickOrbit(At + FVector2D(0.0, 3.0), View, Ut));
		// a point of the orbit that is not under a node icon: walk from the apoapsis
		int32 Sample = INDEX_NONE;
		for (int32 I = 0; I < Orbit->Points.Num() && Sample == INDEX_NONE; ++I)
		{
			FVector2D P;
			if (Orbit->Points[I].Size() > 601000.0 && Map->Project(Scaled(Orbit->Points[I]), View, P) && P.X > 50 && P.X < 1200 && P.Y > 50 && P.Y < 650 &&
				!Map->Nodes().ContainsByPredicate([&](const FKspMapNode& N) { FVector2D S; return Map->Project(N.Position, View, S) && FVector2D::Distance(S, P) < 30.0; }) &&
				Map->PickOrbit(P, View, Ut))
			{
				Sample = I;
				At = P;
			}
		}
		if (!TestTrue(TEXT("a pickable point above the ground"), Sample != INDEX_NONE))
		{
			return false;
		}
		const FVector Picked = Scaled(Orbit->Points[Sample]);
		TestTrue(TEXT("the click opens the menu"), Map->Press(At, View, false) && Map->IsAddMenuOpen());
		Map->Press(Map->AddMenuPosition() + FVector2D(20.0, 10.0), View, false);
		for (int32 I = 0; I < 5; ++I)
		{
			Step();
		}
		Sim->ReadMap(MapData);
		if (!TestEqual(TEXT("core has one maneuver node"), MapData.Maneuvers.Num(), 1))
		{
			return false;
		}
		const FKspMapNode* Node = Map->FindNode(TEXT("node_maneuver_0"));
		if (!TestNotNull(TEXT("the maneuver icon"), Node))
		{
			return false;
		}
		// core computes the node's position from the UT the shell derived: it has to be where the click was
		const double Miss = FVector::Dist(Node->Position, Picked) / FVector::Dist(Picked, Scaled(FVector::ZeroVector));
		AddInfo(FString::Printf(TEXT("maneuver: UT %+.1f s from the patch start, %g of the radius from the clicked point"), MapData.Maneuvers[0].Ut - Patch0()->StartUt, Miss));
		TestTrue(TEXT("the node is at the clicked point (0.5 %)"), Miss < 0.005);

		// select it, pull prograde and normal
		FVector2D NodeAt;
		Map->Project(Node->Position, View, NodeAt);
		TestTrue(TEXT("a click selects the node"), Map->Press(NodeAt, View, false) && Map->SelectedManeuver() == 0);
		auto Pull = [&](const TCHAR* Name, int32 HeldFrames)
		{
			const FKspMapHandle* Handle = Map->Handles().FindByPredicate([Name](const FKspMapHandle& H) { return H.Name == Name; });
			if (!Handle)
			{
				AddError(FString::Printf(TEXT("no handle %s"), Name));
				return;
			}
			const FVector2D From = Handle->Position, Axis = Handle->Axis;
			Map->Press(From, View, false);
			Map->Move(From + Axis * 120.0, View);
			for (int32 I = 0; I < HeldFrames; ++I)
			{
				Step();
			}
			Map->Release();
			for (int32 I = 0; I < 5; ++I)
			{
				Step();
			}
			Sim->ReadMap(MapData);
		};
		Pull(TEXT("prograde"), 10);
		// full pull: |1|^2 * 5 m/s per frame
		AddInfo(FString::Printf(TEXT("maneuver after the prograde pull: radial %.1f, normal %.1f, prograde %.1f m/s, burn %.1f m/s"), MapData.Maneuvers[0].DeltaV[0],
			MapData.Maneuvers[0].DeltaV[1], MapData.Maneuvers[0].DeltaV[2], MapData.Maneuvers[0].BurnDv));
		TestTrue(TEXT("prograde dV grew, the others did not"), MapData.Maneuvers[0].DeltaV[2] >= 45.0 && MapData.Maneuvers[0].DeltaV[0] == 0.0 &&
			MapData.Maneuvers[0].DeltaV[1] == 0.0);
		Sim->ReadHud(Data);
		TestTrue(TEXT("the navball shows the burn"), Data.Navball.bManeuver);
		FHudCheck AfterNode{ *this };
		AfterNode.Frame(*Subsystem->GetHud(), Data);
		TestEqual(TEXT("HUD with the node"), AfterNode.Mismatches, 0);
		Pull(TEXT("normal"), 10);
		TestTrue(TEXT("normal dV grew"), MapData.Maneuvers[0].DeltaV[1] >= 45.0);
		// the normal handle is drawn towards the side the orbit turns to: the flight plan leaves the old plane that way
		{
			const FKspPatch* Old = Patch0();
			const FKspPatch* New = MapData.Patches.FindByPredicate([](const FKspPatch& P) { return P.bFlightPlan && P.StartTransition == KspTransition::Maneuver; });
			if (TestTrue(TEXT("patches before and after the node"), Old && New && New->Points.Num() > 4))
			{
				const FVector Normal = FVector::CrossProduct(Old->Points[0] - Old->RefBody, Old->Points[1] - Old->RefBody).GetSafeNormal();
				const FVector Radius = New->Start - New->RefBody;
				const FVector NewNormal = FVector::CrossProduct(Radius, New->Points[1] - New->Points[0]).GetSafeNormal();
				AddInfo(FString::Printf(TEXT("normal pull: plane turned %.1f degrees"), FMath::RadiansToDegrees(FMath::Acos(FMath::Min(1.0, FMath::Abs(FVector::DotProduct(Normal, NewNormal)))))));
				// a burn along the gizmo's normal (r x v of the old orbit) turns the new velocity towards it
				const FVector NewVelocity = (New->Points[1] - New->Points[0]).GetSafeNormal();
				TestTrue(TEXT("the plane changed"), FMath::Abs(FVector::DotProduct(Normal, NewNormal)) < 0.99999);
				TestTrue(TEXT("towards the gizmo's normal"), FVector::DotProduct(NewVelocity, Normal) > 0.0);
			}
		}
		for (int32 I = 0; I < 3 && Sim; ++I)
		{
			Step();
			Check.Frame(*Map, *Sim);
		}
		TestEqual(TEXT("map values that differ from core, with the flight plan"), Check.Mismatches, 0);
		Pull(TEXT("delete"), 0);
		TestEqual(TEXT("the delete button removes the node"), MapData.Maneuvers.Num(), 0);

		// Tab cycles the focus through every target and comes back (last: the camera keeps the distance it zoomed out to)
		const int32 Start = MapData.TargetIndex, Count = MapData.TargetNames.Num();
		int32 Cycled = 0;
		FString Focused;
		for (int32 I = 1; I <= Count && Sim; ++I)
		{
			Tap(EKeys::Tab);
			Step();
			Step();
			Sim->ReadMap(MapData);
			Check.Frame(*Map, *Sim);
			Cycled += MapData.TargetIndex == (Start + I) % Count ? 1 : 0;
			Focused += FString::Printf(TEXT(" %d"), MapData.TargetIndex);
		}
		AddInfo(FString::Printf(TEXT("Tab: from %d:%s"), Start, *Focused));
		TestEqual(TEXT("Tab steps through every target"), Cycled, Count);
		TestEqual(TEXT("map values that differ from core, while cycling"), Check.Mismatches, 0);

		// the map stays quick while the craft keeps climbing (game thread: core, placement, the map's lines and nodes; no Slate paint here)
		{
			double Worst = 0.0, Total = 0.0;
			for (int32 I = 0; I < 200 && Sim; ++I)
			{
				const double Before = FPlatformTime::Seconds();
				Step();
				const double Seconds = FPlatformTime::Seconds() - Before;
				Total += Seconds;
				Worst = FMath::Max(Worst, Seconds);
			}
			AddInfo(FString::Printf(TEXT("map in ascent: %.2f ms per frame over 200 frames, worst %.1f ms"), 5.0 * Total, 1000.0 * Worst));
			TestTrue(TEXT("frames with the map open stay under 50 ms on average"), Total < 200 * 0.05);
		}

		// M leaves the map
		Tap(EKeys::M);
		Step();
		Step();
		TestFalse(TEXT("M leaves the map"), Sim->Camera().bMapValid);
		AddInfo(FString::Printf(TEXT("frame cost: map %.4f ms over %lld frames, HUD %.4f ms per frame"),
			Subsystem->GetMapFrames() ? 1000.0 * Subsystem->GetMapSeconds() / double(Subsystem->GetMapFrames()) : 0.0, Subsystem->GetMapFrames(),
			1000.0 * Subsystem->GetHudSeconds() / double(Frame)));
		Subsystem->StopSim();
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
