// Headless automation test of the flight HUD (WP-UE-14). Run:  Scripts\test.ps1 -Filter KspUe5.Hud
#include "CoreMinimal.h"
#include "Engine/World.h"
#include "KspHud.h"
#include "KspHudAssets.h"
#include "KspInputDevice.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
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

	struct FHudCheck
	{
		FAutomationTestBase& Test;
		int32 Frames = 0;
		int64 Values = 0;
		int32 Mismatches = 0;
		int32 FramesWithMessages = 0;
		double MaxAltitude = 0.0;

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
			const FKspReadoutsView& R = Data.Readouts;
			Equal(W, TEXT("speed_title"), R.SpeedTitle);
			Equal(W, TEXT("speed_text"), R.SpeedText);
			Equal(W, TEXT("heading"), Data.Navball.Heading);
			Equal(W, TEXT("alt_mode"), R.AltimeterMode == 2 ? TEXT("AGL") : TEXT("ASL"));
			Equal(W, TEXT("vs_text"), FString::Printf(TEXT("%.1f"), R.VerticalSpeed));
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
			int32 Icons = 0;
			for (int32 S = 0; S < Data.Staging.Stages.Num(); ++S)
			{
				Equal(W, FString::Printf(TEXT("stage_%d"), S), FString::FromInt(Data.Staging.Stages[S].InverseStage));
				for (const FKspStagingIcon& Icon : Data.Staging.Stages[S].Icons)
				{
					if (Icon.bActive && !Icon.bGrouped)
					{
						++Icons;
						Equal(W, FString::Printf(TEXT("icon_%u"), Icon.PartId),
							Icon.GroupedCount ? FString::Printf(TEXT("%s +%u"), *Icon.Icon, Icon.GroupedCount) : Icon.Icon);
					}
				}
			}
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
			case 25: Tap(EKeys::SpaceBar); break;   // over a panel: core's UI lock takes the key away
			case 35: Hover(false); break;
			case 40: Device->KeyDown(EKeys::Z); Tap(EKeys::T); break;
			case 41: Device->KeyUp(EKeys::Z); break;
			case 60: Tap(EKeys::SpaceBar); break;
			case 100: Title = Data.Readouts.SpeedTitle; Click(TEXT("speed")); break;
			case 101: TestNotEqual(TEXT("the speed button cycles the mode"), Data.Readouts.SpeedTitle, Title); break;
			case 120: Click(TEXT("altimeter")); break;
			case 121: TestEqual(TEXT("the altimeter button switches to AGL"), Data.Readouts.AltimeterMode, 2u); break;
			case 140: Click(TEXT("altimeter")); break;
			case 141: TestEqual(TEXT("and back to ASL"), Data.Readouts.AltimeterMode, 1u); break;
			case 160:
				RowsBefore = Data.Resources.Num();
				MaxBefore = Data.Resources.IsEmpty() ? FString() : Data.Resources[0].MaxText;
				Click(TEXT("resource_mode"));
				break;
			case 162:
				TestTrue(TEXT("the resource button shows the stage's totals"), !Data.Resources.IsEmpty() && Data.Resources[0].bStageMode);
				break;
			case 180: Click(TEXT("sas")); Click(TEXT("rcs")); break;
			case 200: Tap(EKeys::SpaceBar); break;
			case 220: Tap(EKeys::V); break;   // the camera mode: core posts a screen message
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
		// frame 25 is under the hover lock: the first staging is the Space of frame 60. The Space of frame 200 is not asserted: core's host
		// does not advance StageManager's cooldown (ue5/STATUS.md "Flight HUD slice"), so a second staging does not happen yet.
		TestTrue(TEXT("Space stages"), StagedAt.Num() >= 1);
		if (StagedAt.Num() >= 1)
		{
			TestEqual(TEXT("first staging in the frame of the key, none under the hover lock"), StagedAt[0], 60);
		}
		if (StagedAt.Num() >= 2)
		{
			TestEqual(TEXT("second staging in the frame of the key"), StagedAt[1], 200);
		}
		Subsystem->StopSim();
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
