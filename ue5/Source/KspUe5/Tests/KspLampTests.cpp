// WP-UE-48: lamps, module colours, the colour picker and fairing panels, on the game's own models. Local only: they read a game copy
// (-KspGameRoot). Run: Scripts\test.ps1 -Filter KspUe5.Lamps -Render (the pictures go to Saved/Shots/wpue48).
#include "CoreMinimal.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "KspCamera.h"
#include "KspGameLight.h"
#include "KspInputDevice.h"
#include "KspPartExtras.h"
#include "KspPartModel.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspTestSlider.h"
#include "KspSceneFlow.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTestPaths.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Layout/ArrangedChildren.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspLamp
{
	const FIntPoint ViewSize(1280, 720);
	/** KSPCORE_CMD_TIME_WARP_INDEX. */
	constexpr int32 TimeWarpCommand = 5;

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		TUniquePtr<FKspShot> Shot;
		double Clock = 0.0;
		FString GameRoot;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight() { Shell->StopSim(); }

		const FKspSim& Sim() const { return *Shell->GetSim(); }
		const UKspPartExtras& Extras() const { return *Shell->GetPartExtras(); }

		/** A craft of the game copy (Ships/VAB) or a full path. */
		bool Start(const TCHAR* Save, const FString& Craft, const TCHAR* Site = TEXT("LaunchPad"))
		{
			FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
			Config.SavesDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), Save, TEXT("saves")));
			Config.GuidSeed = 4242;
			GameRoot = Config.GameRoot;
			const FString File = FPaths::IsRelative(Craft) ? FPaths::Combine(GameRoot, TEXT("Ships"), TEXT("VAB"), Craft) : Craft;
			FString Error;
			if (!FPaths::FileExists(File) || !Shell->StartSandboxFlight(Config, Save, File, Site, Error))
			{
				T.AddError(FString::Printf(TEXT("cannot fly %s: %s (a game copy is needed: -KspGameRoot)"), *File, *Error));
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				Shell->GetInputDevice()->TakeFrame(Input, ViewSize, FVector2D::ZeroVector, true, false, float(Clock));
				return true;
			};
			Step(200);
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim()) && T.TestNotNull(TEXT("the part extras"), Shell->GetPartExtras());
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

		/** Warps on the pad until the sun is down, then lets the flight settle at real time. */
		bool ToNight()
		{
			Shell->MutableSim()->SubmitCommand(TimeWarpCommand, 5, 0);
			for (int32 I = 0; I < 1500 && Shell->GetSky() && Shell->GetSky()->SunFactor() > 0.01f; ++I)
			{
				Step();
			}
			const float At = Shell->GetSky() ? Shell->GetSky()->SunFactor() : 1.0f;
			// a little further into the night
			Step(60);
			Shell->MutableSim()->SubmitCommand(TimeWarpCommand, 0, 0);
			Step(200);
			T.AddInfo(FString::Printf(TEXT("sun factor at the picture %g (%g when the warp ended), UT %g"), Shell->GetSky()->SunFactor(), At, Sim().FrameState().Ut));
			return T.TestTrue(TEXT("it is night"), Shell->GetSky()->SunFactor() < 0.05f);
		}

		/** The middle of the parts. */
		FVector Middle() const
		{
			FBox Box(ForceInit);
			for (const FKspPartState& Part : Sim().Parts())
			{
				Box += Shell->GetAnchor().ToWorld(Part.Position);
			}
			return Box.GetCenter();
		}

		/** A picture from the flight camera's side, `Distance` metres from `At`. */
		double Picture(const TCHAR* Name, const FVector& At, double Distance)
		{
			if (!FApp::CanEverRender() || !Shell->GetCamera())
			{
				return -1.0;
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			const FVector Away = (Shell->GetCamera()->GetActorLocation() - At).GetSafeNormal();
			const FVector From = At + Away * Distance * 100.0;
			const TArray<FLinearColor> Pixels = Shot->Take(World.World, From, (At - From).Rotation(), 40.0);
			Shot->SavePng(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue48"), FString(Name) + TEXT(".png")));
			const double Mean = MeanLuminance(Pixels);
			T.AddInfo(FString::Printf(TEXT("picture %s: mean luminance %.5f"), Name, Mean));
			return Mean;
		}
	};

	/** Every lamp core lists has a light with its numbers. Returns how many are lit. */
	int32 CompareLamps(FFlight& F)
	{
		int32 Lit = 0, Wrong = 0, Listed = 0;
		const float Sun = F.Shell->GetSky() ? F.Shell->GetSky()->SunFactor() : 1.0f;
		for (const FKspLamp& Lamp : F.Sim().Lamps())
		{
			if (Lamp.Type == 1)
			{
				continue;
			}
			++Listed;
			const UPointLightComponent* Light = F.Extras().FindLamp(Lamp.PartId, Lamp.Node);
			if (!Light)
			{
				F.T.AddError(FString::Printf(TEXT("no light for lamp node %d of part %u"), Lamp.Node, Lamp.PartId));
				continue;
			}
			const bool bOn = Lamp.bEnabled && Lamp.Intensity > 0.0f;
			Lit += bOn ? 1 : 0;
			const float Expected = KspGameLight::Intensity(Lamp.Intensity, Sun, F.Shell->GetSceneLight() && F.Shell->GetSceneLight()->Last().IsSet() ? UE_PI : 10.0f);
			FTransform At;
			bool bShown = false;
			F.Shell->FindPartNode(Lamp.PartId, Lamp.Node, At, bShown);
			bool bSame = Light->IsVisible() == (bOn && bShown) && FMath::IsNearlyEqual(Light->Intensity, Expected, 1.0e-3f * FMath::Max(1.0f, Expected)) &&
				FMath::IsNearlyEqual(Light->AttenuationRadius, Lamp.Range * 100.0f, 0.01f) && Light->LightColor == Lamp.Color.ToFColor(false) &&
				Light->GetComponentLocation().Equals(At.GetLocation(), 0.1) && Light->GetForwardVector().Equals(At.GetRotation().GetForwardVector(), 1.0e-3);
			if (const USpotLightComponent* Spot = Cast<USpotLightComponent>(Light))
			{
				bSame = bSame && Lamp.Type == 0 && FMath::IsNearlyEqual(Spot->OuterConeAngle, FMath::Clamp(Lamp.SpotAngle * 0.5f, 1.0f, 80.0f), 1.0e-3f);
			}
			else
			{
				bSame = bSame && Lamp.Type == 2;
			}
			if (!bSame && Wrong++ == 0)
			{
				F.T.AddInfo(FString::Printf(TEXT("first difference: intensity %g/%g range %g/%g visible %d/%d"), Light->Intensity, Expected,
					Light->AttenuationRadius, Lamp.Range * 100.0f, int32(Light->IsVisible()), int32(bOn && bShown)));
			}
		}
		F.T.TestEqual(TEXT("lights that differ from core's lamps"), Wrong, 0);
		F.T.TestEqual(TEXT("one light per lamp"), F.Extras().NumLamps(), Listed);
		return Lit;
	}

	/** Every colour core lists is on an own material of its node. Returns how many entries were compared. */
	int32 CompareColours(FFlight& F)
	{
		// a property block wins over the material's value
		TMap<FString, FKspMaterialColor> Wanted;
		for (const FKspMaterialColor& Entry : F.Sim().MaterialColors())
		{
			const FString Key = FString::Printf(TEXT("%u/%d/%s"), Entry.PartId, Entry.Node, *Entry.Property.ToString());
			if (!Wanted.Contains(Key) || Entry.bBlock)
			{
				Wanted.Add(Key, Entry);
			}
		}
		int32 Compared = 0, Wrong = 0, Without = 0;
		for (const TPair<FString, FKspMaterialColor>& Pair : Wanted)
		{
			const FKspMaterialColor& Entry = Pair.Value;
			const UMaterialInstanceDynamic* Material = F.Extras().FindColoured(Entry.PartId, Entry.Node);
			if (!Material)
			{
				++Without;   // nothing draws on the node
				continue;
			}
			const FName Parameter = Entry.Property == FName(TEXT("_EmissiveColor")) ? FName(TEXT("EmissiveColor"))
				: Entry.Property == FName(TEXT("_BurnColor")) ? FName(TEXT("BurnColor")) : FName(TEXT("Color"));
			FLinearColor Have;
			Material->GetVectorParameterValue(FHashedMaterialParameterInfo(Parameter), Have);
			++Compared;
			Wrong += Have.Equals(Entry.Color, 1.0e-5f) ? 0 : 1;
			const FKspPartInstance* Instance = F.Shell->GetPartInstance(Entry.PartId);
			const UStaticMeshComponent* Component = Instance ? Cast<UStaticMeshComponent>(Instance->Nodes[Entry.Node].Get()) : nullptr;
			F.T.TestTrue(TEXT("the mesh wears the own material"), Component && Component->GetMaterial(0) == Material);
		}
		F.T.AddInfo(FString::Printf(TEXT("colours: %d listed, %d compared, %d on nodes that draw nothing"), Wanted.Num(), Compared, Without));
		F.T.TestEqual(TEXT("material values that differ from core's"), Wrong, 0);
		return Compared;
	}

	/**
	 * A craft of one part: the PART block of a stock craft that names it, without its links. `Ablator`: the amount its ablator has.
	 */
	bool OnePartCraft(const FString& Source, const FString& Part, double Ablator, const FString& Out)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Source))
		{
			return false;
		}
		TArray<FString> Result;
		int32 I = 0;
		// the header up to the first PART
		for (; I < Lines.Num() && Lines[I].TrimStartAndEnd() != TEXT("PART"); ++I)
		{
			Result.Add(Lines[I]);
		}
		for (; I < Lines.Num(); ++I)
		{
			if (Lines[I].TrimStartAndEnd() != TEXT("PART") || !Lines.IsValidIndex(I + 2) || !Lines[I + 2].TrimStartAndEnd().StartsWith(TEXT("part = ") + Part + TEXT("_")))
			{
				continue;
			}
			int32 Depth = 0;
			bool bAblator = false;
			for (int32 K = I; K < Lines.Num(); ++K)
			{
				FString Line = Lines[K];
				const FString Word = Line.TrimStartAndEnd();
				Depth += Word == TEXT("{") ? 1 : Word == TEXT("}") ? -1 : 0;
				if (Word.StartsWith(TEXT("link = ")) || Word.StartsWith(TEXT("attN = ")) || Word.StartsWith(TEXT("srfN = ")) || Word.StartsWith(TEXT("sym = ")))
				{
					continue;
				}
				if (Word.StartsWith(TEXT("name = ")))
				{
					bAblator = Word == TEXT("name = Ablator");
				}
				else if (Word.StartsWith(TEXT("nominalAmountRecip = ")))
				{
					// persistent (ModuleAblator.cs:59): the full load was 200. Without it, what is loaded counts as full
					Line = TEXT("\t\tnominalAmountRecip = 0.005");
				}
				else if (bAblator && Word.StartsWith(TEXT("amount = ")))
				{
					Line = FString::Printf(TEXT("\t\tamount = %g"), Ablator);
				}
				Result.Add(Line);
				if (Word == TEXT("}") && Depth == 0)
				{
					return FFileHelper::SaveStringArrayToFile(Result, *Out);
				}
			}
		}
		return false;
	}
}

// Dynawing (spotlights, landing gear, docking ports) on the pad at night: U switches them, core's numbers against lights and materials.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsFlightTest, "KspUe5.Lamps.Flight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsFlightTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("lamps"), TEXT("Dynawing.craft")) || !F.ToNight())
		{
			return false;
		}
		const int32 LitBefore = CompareLamps(F);
		AddInfo(FString::Printf(TEXT("lamps: %d, lit before U %d"), F.Sim().Lamps().Num(), LitBefore));
		TestTrue(TEXT("the craft has lamps"), F.Sim().Lamps().Num() >= 6);
		const double Dark = F.Picture(TEXT("dynawing_night_off"), F.Middle(), 45.0);

		F.Tap(EKeys::U);
		F.Step(150);
		const int32 Lit = CompareLamps(F);
		TestTrue(TEXT("U lights the lamps"), Lit > LitBefore && Lit >= 6);
		TestTrue(TEXT("shadows stay within the budget"), F.Extras().NumLampsShadowed() <= 4 && F.Extras().NumLampsShadowed() > 0);
		TestTrue(TEXT("colours are set on materials"), CompareColours(F) > 0);
		F.Picture(TEXT("dynawing_night_on"), F.Middle(), 45.0);
		F.Picture(TEXT("dynawing_night_on_near"), F.Middle(), 18.0);
		if (Dark >= 0.0)
		{
			// the docking ports: a glow on their own material, no light
			TArray<uint32> Ports;
			for (const FKspMaterialColor& C : F.Sim().MaterialColors())
			{
				if (C.Property == FName(TEXT("_EmissiveColor")) && !F.Sim().Lamps().ContainsByPredicate([&C](const FKspLamp& L) { return L.PartId == C.PartId; }))
				{
					AddInfo(FString::Printf(TEXT("glow part %u node %d colour %g %g %g"), C.PartId, C.Node, C.Color.R, C.Color.G, C.Color.B));
					if (C.Color.R + C.Color.G + C.Color.B > 0.1f)
					{
						Ports.AddUnique(C.PartId);
					}
				}
			}
			for (int32 I = 0; I < FMath::Min(Ports.Num(), 3); ++I)
			{
				const FKspPartState* Port = F.Sim().Parts().FindByPredicate([&](const FKspPartState& P) { return P.Id == Ports[I]; });
				F.Picture(*FString::Printf(TEXT("dynawing_glow_%d"), I), F.Shell->GetAnchor().ToWorld(Port->Position), 5.0);
			}
			TestTrue(TEXT("a part glows without being a lamp"), Ports.Num() > 0);
		}

		F.Tap(EKeys::U);
		F.Step(400);
		// the lamps fade: core keeps a tiny rest for a while
		CompareLamps(F);
		float Brightest = 0.0f;
		for (const FKspLamp& L : F.Sim().Lamps())
		{
			Brightest = FMath::Max(Brightest, L.Intensity);
		}
		TestTrue(TEXT("U again: every lamp is dark"), Brightest < 0.01f);
		CompareColours(F);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// Lamps that shine on the ground: Crater Crawler (spotlights, with the colour picker) and Aeris 3A (landing gear lamps) on the runway.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsNightTest, "KspUe5.Lamps.Night",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsNightTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	const TCHAR* Crafts[2] = { TEXT("Crater Crawler"), TEXT("Aeris 3A") };
	const TCHAR* Names[2] = { TEXT("crawler"), TEXT("aeris") };
	for (int32 Case = 0; Case < 2; ++Case)
	{
		FKspGame::Shutdown();
		{
			FFlight F(*this);
			const FString Craft = FPaths::Combine(UKspSimSubsystem::DefaultGameConfig().GameRoot, TEXT("Ships"), TEXT("SPH"), FString(Crafts[Case]) + TEXT(".craft"));
			if (!F.Start(Names[Case], Craft, TEXT("Runway")))
			{
				return false;
			}
			// an aircraft rolls on the runway, and rails warp is refused to a moving vessel: KSPCORE_CMD_ACTION_GROUP, KSPActionGroup.Brakes
			F.Step(2);
			F.Shell->MutableSim()->SubmitCommand(6, 32, 0);
			F.Step(400);
			if (!F.ToNight())
			{
				return false;
			}
			const double Dark = F.Picture(*FString::Printf(TEXT("%s_off"), Names[Case]), F.Middle(), 25.0);
			F.Tap(EKeys::U);
			F.Step(150);
			const int32 Lit = CompareLamps(F);
			CompareColours(F);
			AddInfo(FString::Printf(TEXT("%s: %d lamps lit"), Names[Case], Lit));
			TestTrue(TEXT("lamps are lit"), Lit > 0);
			const double Light = F.Picture(*FString::Printf(TEXT("%s_on"), Names[Case]), F.Middle(), 25.0);
			IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.LampShadows"))->Set(0);
			F.Step(2);
			F.Picture(*FString::Printf(TEXT("%s_on_noshadow"), Names[Case]), F.Middle(), 25.0);
			IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.LampShadows"))->Set(4);
			if (Dark >= 0.0)
			{
				TestTrue(TEXT("the picture with the lamps on is brighter"), Light > Dark * 1.05);
			}

		}
		FKspGame::Shutdown();
	}
	return true;
}

// The colour picker: the old spotlights of the stock crafts have none (their configs leave disableColorPicker at true), so the test
// craft is Crater Crawler with its four spotLight1 renamed to the game's current Illuminator Mk1 (spotLight1.v2, which has it).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsPickerTest, "KspUe5.Lamps.Picker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsPickerTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("pickercraft")));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Craft = FPaths::Combine(Dir, TEXT("illuminator.craft"));
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		const FString Source = FPaths::Combine(UKspSimSubsystem::DefaultGameConfig().GameRoot, TEXT("Ships"), TEXT("SPH"), TEXT("Crater Crawler.craft"));
		FString Text;
		if (!TestTrue(TEXT("the craft with the new spotlights"), FFileHelper::LoadFileToString(Text, *Source)))
		{
			return false;
		}
		Text.ReplaceInline(TEXT("spotLight1_"), TEXT("spotLight1.v2_"));
		if (!FFileHelper::SaveStringToFile(Text, *Craft) || !F.Start(TEXT("picker"), Craft, TEXT("Runway")) || !F.ToNight())
		{
			return false;
		}
		F.Tap(EKeys::U);
		F.Step(150);
		TestTrue(TEXT("the lamp is lit"), CompareLamps(F) > 0);
		F.Picture(TEXT("illuminator_white"), F.Middle(), 25.0);
			{
				// the part window of a spotlight: its swatch opens the sliders, a click on each sends the colour
				uint32 Part = 0;
				int32 Module = -1;
				TArray<FKspPartWindowItem> Items;
				for (const FKspLamp& Lamp : F.Sim().Lamps())
				{
					F.Sim().ReadPartWindow(Lamp.PartId, Items);
					if (const FKspPartWindowItem* Picker = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("colorChanger"); }))
					{
						Part = Lamp.PartId;
						Module = Picker->ModuleIndex;
						break;
					}
				}
				if (TestTrue(TEXT("a lamp whose window has the colour picker"), Part != 0))
				{
					FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
					Host.Open(Part, FVector2D(0.3, 0.3));
					F.Step();
					const FString Id = FString::Printf(TEXT("%d_colorChanger"), Module);
					const TSharedPtr<SWidget> Swatch = Host.GetWindow()->Control(FName(*(TEXT("colour_") + Id)));
					if (TestTrue(TEXT("the swatch"), Swatch.IsValid()))
					{
						StaticCastSharedPtr<SButton>(Swatch)->SimulateClick();
						F.Step(2);
						const double Asked[3] = { 1.0, 0.0, 0.25 };
						const TCHAR* Channel[3] = { TEXT("r"), TEXT("g"), TEXT("b") };
						for (int32 C = 0; C < 3; ++C)
						{
							TestTrue(TEXT("a colour slider"), KspTestSlider::ClickSlider(*Host.GetWindow(), Host.GetWindow()->Control(FName(*FString::Printf(TEXT("colour_%s_%s"), Channel[C], *Id))), Asked[C], ViewSize));
							F.Step(2);
						}
						const FKspLamp* Lamp = F.Sim().Lamps().FindByPredicate([Part](const FKspLamp& L) { return L.PartId == Part; });
						AddInfo(FString::Printf(TEXT("core's lamp colour after the picker: %g %g %g"), Lamp->Color.R, Lamp->Color.G, Lamp->Color.B));
						TestTrue(TEXT("core has the picked colour"), FMath::IsNearlyEqual(Lamp->Color.R, 1.0f, 0.02f) && Lamp->Color.G < 0.02f && FMath::IsNearlyEqual(Lamp->Color.B, 0.25f, 0.02f));
						F.Step(5);
						CompareLamps(F);
						F.Picture(TEXT("illuminator_coloured"), F.Middle(), 25.0);
					}
				}
			}
		}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// A heat shield alone on the pad, with its ablator full and used up: ModuleColorChanger "shieldChar" writes _BurnColor.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsCharTest, "KspUe5.Lamps.Char",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsCharTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("charcraft")));
	IFileManager::Get().MakeDirectory(*Dir, true);
	double Mean[2] = { -1.0, -1.0 };
	FLinearColor Burn[2];
	for (int32 Case = 0; Case < 2; ++Case)
	{
		FKspGame::Shutdown();
		{
			FFlight F(*this);
			const FString Source = FPaths::Combine(UKspSimSubsystem::DefaultGameConfig().GameRoot, TEXT("Ships"), TEXT("VAB"), TEXT("Science Jr.craft"));
			const FString Craft = FPaths::Combine(Dir, Case == 0 ? TEXT("fresh.craft") : TEXT("charred.craft"));
			if (!TestTrue(TEXT("a craft of the heat shield alone"), OnePartCraft(Source, TEXT("HeatShield1"), Case == 0 ? 200.0 : 2.0, Craft)) ||
				!F.Start(Case == 0 ? TEXT("charfresh") : TEXT("charred"), Craft))
			{
				return false;
			}
			CompareColours(F);
			const FKspMaterialColor* Entry = F.Sim().MaterialColors().FindByPredicate([](const FKspMaterialColor& C) { return C.Property == FName(TEXT("_BurnColor")); });
			if (!TestNotNull(TEXT("core lists _BurnColor"), Entry))
			{
				return false;
			}
			Burn[Case] = Entry->Color;
			Mean[Case] = F.Picture(Case == 0 ? TEXT("heatshield_fresh") : TEXT("heatshield_charred"), F.Middle(), 6.0);
		}
		FKspGame::Shutdown();
	}
	AddInfo(FString::Printf(TEXT("_BurnColor fresh %g %g %g, used up %g %g %g"), Burn[0].R, Burn[0].G, Burn[0].B, Burn[1].R, Burn[1].G, Burn[1].B));
	TestTrue(TEXT("a used up shield is darker"), Burn[1].R < Burn[0].R);
	if (Mean[0] >= 0.0)
	{
		TestTrue(TEXT("and so is its picture"), Mean[1] < Mean[0]);
	}
	return true;
}

// ComSat Lx: the fairing's panels closed, then deployed from the part window.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsFairingTest, "KspUe5.Lamps.Fairing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsFairingTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("fairing"), TEXT("ComSat Lx.craft")))
		{
			return false;
		}
		TArray<FKspFairingPanel> Panels;
		F.Sim().ReadFairingPanels(TSet<uint32>(), Panels);
		const int32 Count = Panels.Num();
		if (!TestTrue(TEXT("the closed fairing has panels"), Count > 0))
		{
			return false;
		}
		TestEqual(TEXT("each panel is drawn on its part"), F.Extras().FairingMeshes(false).Num(), Count);
		TestEqual(TEXT("none flies"), F.Extras().FairingMeshes(true).Num(), 0);
		const FKspFairingPanel First = Panels[0];
		AddInfo(FString::Printf(TEXT("fairing: %d panels, %d vertices in the first, texture %s"), Count, First.Vertices.Num(), *First.Texture));
		for (const UProceduralMeshComponent* Mesh : F.Extras().FairingMeshes(false))
		{
			TestTrue(TEXT("a panel has its material"), Mesh->GetMaterial(0) != nullptr);
		}
		const FVector At = F.Shell->GetAnchor().ToWorld(F.Sim().Parts().FindByPredicate([&](const FKspPartState& P) { return P.Id == First.PartId; })->Position);
		F.Picture(TEXT("fairing_closed"), At, 14.0);
		{
			FVector Middle = FVector::ZeroVector;
			const TArray<const UProceduralMeshComponent*> Closed = F.Extras().FairingMeshes(false);
			for (const UProceduralMeshComponent* Mesh : Closed)
			{
				KspFairingLook::CheckFacing(*this, *Mesh);
				Middle += Mesh->Bounds.Origin / Closed.Num();
			}
			F.Picture(TEXT("fairing_closed_middle"), Middle, 9.0);
			if (F.Shot)
			{
				KspFairingLook::CheckSolid(*this, *F.Shot, Closed);
			}
		}
		// the model's sample shell (Icon_Only, PartLoader.cs:935) is no part of the part
		{
			const FKspPartInstance* Instance = F.Shell->GetPartInstance(First.PartId);
			if (!TestNotNull(TEXT("the fairing part is presented"), Instance))
			{
				return false;
			}
			int32 Samples = 0;
			for (int32 N = 0; N < Instance->Template->Nodes.Num(); ++N)
			{
				if (Instance->Template->Nodes[N].Name == TEXT("ExampleFairing"))
				{
					++Samples;
					TestTrue(TEXT("the sample is marked as the icon's"), Instance->Template->Nodes[N].bIconOnly);
					TestNull(TEXT("and the part has no mesh for it"), Cast<UStaticMeshComponent>(Instance->Nodes[N].Get()));
				}
			}
			TestTrue(TEXT("the fairing's model has the sample"), Samples > 0);
		}

		TArray<FKspPartWindowItem> Items;
		F.Sim().ReadPartWindow(First.PartId, Items);
		const FKspPartWindowItem* Deploy = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("DeployFairing"); });
		if (!TestNotNull(TEXT("the part window has Deploy"), Deploy))
		{
			return false;
		}
		FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
		Host.Open(First.PartId, FVector2D(0.3, 0.3));
		F.Step();
		const TSharedPtr<SWidget> Button = Host.GetWindow()->Control(FName(*FString::Printf(TEXT("event_%d_DeployFairing"), Deploy->ModuleIndex)));
		if (!TestTrue(TEXT("the button"), Button.IsValid()))
		{
			return false;
		}
		StaticCastSharedPtr<SButton>(Button)->SimulateClick();
		F.Step(2);
		TestEqual(TEXT("no panel is left on the part"), F.Extras().FairingMeshes(false).Num(), 0);
		// what the fairing part still draws is its base: nothing of it stands up around the payload
		{
			const FKspPartInstance* Instance = F.Shell->GetPartInstance(First.PartId);
			const FTransform Frame = Instance->Root->GetComponentTransform();
			TArray<UPrimitiveComponent*> Primitives;
			Instance->Root->GetOwner()->GetComponents(Primitives);
			double Highest = -1.0e9;
			int32 Seen = 0;
			for (const UPrimitiveComponent* Primitive : Primitives)
			{
				const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Primitive);
				if (!Mesh || !Mesh->IsVisible() || !Mesh->GetStaticMesh())
				{
					continue;
				}
				++Seen;
				const FBox Box = Mesh->GetStaticMesh()->GetBoundingBox();
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					const FVector Local(Corner & 1 ? Box.Max.X : Box.Min.X, Corner & 2 ? Box.Max.Y : Box.Min.Y, Corner & 4 ? Box.Max.Z : Box.Min.Z);
					Highest = FMath::Max(Highest, Frame.InverseTransformPosition(Mesh->GetComponentTransform().TransformPosition(Local)).Z);
				}
			}
			AddInfo(FString::Printf(TEXT("after Deploy the fairing part draws %d meshes, the highest %g cm above its origin"), Seen, Highest));
			TestTrue(TEXT("the base is drawn"), Seen > 0);
			TestTrue(TEXT("and nothing above it"), Highest < 100.0);
		}
		const TArray<const UProceduralMeshComponent*> Flying = F.Extras().FairingMeshes(true);
		TestEqual(TEXT("they all fly"), Flying.Num(), Count);
		if (Flying.IsEmpty())
		{
			return false;
		}
		// the smallest panels leave at more than a kilometre a second (ejectionForce over their mass) and are gone beyond 1000 m
		F.Picture(TEXT("fairing_leaving"), At, 22.0);
		const FVector Before = Flying[0]->GetComponentLocation();
		F.Step(6);
		F.Sim().ReadFairingPanels(TSet<uint32>(), Panels);
		const TArray<const UProceduralMeshComponent*> Later = F.Extras().FairingMeshes(true);
		TestTrue(TEXT("a flying panel moves"), !Later.IsEmpty() && (Later[0]->GetComponentLocation() - Before).Size() > 1.0);
		int32 Placed = 0;
		for (const UProceduralMeshComponent* Mesh : Later)
		{
			Placed += Panels.ContainsByPredicate([&](const FKspFairingPanel& P) { return Mesh->GetComponentLocation().Equals(F.Shell->GetAnchor().ToWorld(P.Position), 1.0); }) ? 1 : 0;
		}
		TestEqual(TEXT("each mesh is where core has its panel"), Placed, Later.Num());
		F.Picture(TEXT("fairing_flying"), At, 22.0);
		// where the panels that are still there are, from the vessel's parts, while the frames pass
		const uint32 RootPart = First.PartId;
		for (int32 K = 0; K < 8; ++K)
		{
			F.Step(10);
			F.Sim().ReadFairingPanels(TSet<uint32>(), Panels);
			const FKspPartState* Root = F.Sim().Parts().FindByPredicate([RootPart](const FKspPartState& P) { return P.Id == RootPart; });
			FString Line;
			for (const FKspFairingPanel& P : Panels)
			{
				Line += FString::Printf(TEXT("[%u %s] "), P.Id, *(P.Position - Root->Position).ToCompactString());
			}
			AddInfo(FString::Printf(TEXT("panels left after %d frames (from the fairing part, cm): %s"), 10 * (K + 1), *Line));
		}
		F.Picture(TEXT("fairing_falling"), At, 22.0);
	}
	// a second craft with a bigger fairing: the same from outside
	FKspGame::Shutdown();
	{
		FFlight F(*this);
		if (!F.Start(TEXT("fairing2"), TEXT("GDLV3.craft")))
		{
			return false;
		}
		FVector Middle = FVector::ZeroVector;
		const TArray<const UProceduralMeshComponent*> Closed = F.Extras().FairingMeshes(false);
		if (!TestTrue(TEXT("GDLV3 has a closed fairing"), Closed.Num() > 0))
		{
			return false;
		}
		for (const UProceduralMeshComponent* Mesh : Closed)
		{
			KspFairingLook::CheckFacing(*this, *Mesh);
			Middle += Mesh->Bounds.Origin / Closed.Num();
		}
		F.Picture(TEXT("fairing_big_closed"), Middle, 18.0);
		if (F.Shot)
		{
			// the morning sun leaves one side of the shell in shade: looked at from the lightest of eight sides about the craft's axis
			const FVector Axis = Closed[0]->GetOwner()->GetRootComponent()->GetUpVector();
			const FVector Level = FVector::VectorPlaneProject(F.Shell->GetCamera()->GetActorLocation() - Middle, Axis).GetSafeNormal();
			FVector Lit = Level;
			double Light = -1.0;
			for (int32 K = 0; K < 8; ++K)
			{
				const FVector Side = Level.RotateAngleAxis(45.0 * K, Axis);
				F.Shot->Take(F.World.World, Middle + Side * 1800.0, (-Side).Rotation(), 40.0);
				const FVector Colour = KspFairingLook::MiddleColour(F.Shot->TakeFinal());
				if (Colour.X + Colour.Y + Colour.Z > Light)
				{
					Light = Colour.X + Colour.Y + Colour.Z;
					Lit = Side;
				}
			}
			F.Shot->Take(F.World.World, Middle + Lit * 1800.0, (-Lit).Rotation(), 40.0);
			F.Shot->SavePng(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue48"), TEXT("fairing_big_lit.png")));
			KspFairingLook::CheckSolid(*this, *F.Shot, Closed);
		}
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

// WP-UE-72: a fairing whose craft names another variant has that variant's panels (ModuleProceduralFairing.cs:591).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLampsFairingVariantTest, "KspUe5.Lamps.FairingVariants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspLampsFairingVariantTest::RunTest(const FString& Parameters)
{
	using namespace KspLamp;
	const FString Source = FPaths::Combine(UKspSimSubsystem::DefaultGameConfig().GameRoot, TEXT("Ships"), TEXT("VAB"), TEXT("ComSat Lx.craft"));
	FString Text;
	if (!TestTrue(TEXT("the stock craft"), FFileHelper::LoadFileToString(Text, *Source)))
	{
		return false;
	}
	const int32 Fairing = Text.Find(TEXT("part = fairingSize1_"));
	const int32 Module = Fairing == INDEX_NONE ? INDEX_NONE : Text.Find(TEXT("name = ModulePartVariants"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Fairing);
	if (!TestTrue(TEXT("the fairing has variants"), Module != INDEX_NONE))
	{
		return false;
	}
	struct FCase
	{
		const TCHAR* Variant;
		const TCHAR* Texture;
		bool bMapped;
	};
	const FCase Cases[3] = { { TEXT("Silver"), TEXT("fairings_silverDiffuse"), true }, { TEXT("Orange"), TEXT("fairings_diff_orange"), false },
		{ TEXT("Gold"), TEXT("fairings_diff"), false } };
	for (const FCase& Case : Cases)
	{
		FString Changed = Text;
		// the line goes into the module's block, before its EVENTS
		const int32 Events = Changed.Find(TEXT("EVENTS"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Module);
		Changed.InsertAt(Events, FString::Printf(TEXT("selectedVariant = %s\r\n\t\t"), Case.Variant));
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("lamps_fairing_craft")));
		const FString Craft = FPaths::Combine(Dir, FString(Case.Variant) + TEXT(".craft"));
		if (!TestTrue(TEXT("the craft is written"), FFileHelper::SaveStringToFile(Changed, *Craft)))
		{
			return false;
		}
		FKspGame::Shutdown();
		FFlight F(*this);
		if (!F.Start(*(FString(TEXT("fairing")) + Case.Variant), Craft))
		{
			return false;
		}
		TArray<FKspFairingPanel> Panels;
		F.Sim().ReadFairingPanels(TSet<uint32>(), Panels);
		const FKspFairingPanel* Side = Panels.FindByPredicate([](const FKspFairingPanel& P) { return !P.bCap; });
		if (!TestNotNull(FString::Printf(TEXT("%s: a side panel"), Case.Variant), Side))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("%s: texture %s, shader '%s', spec map '%s', %s"), Case.Variant, *Side->Texture, *Side->Shader, *Side->SpecularMap, *Side->Parameters));
		TestTrue(FString::Printf(TEXT("%s: its texture"), Case.Variant), Side->Texture.EndsWith(Case.Texture));
		TestEqual(FString::Printf(TEXT("%s: its shader"), Case.Variant), Side->Shader.Contains(TEXT("(Mapped)")), Case.bMapped);
		TestEqual(FString::Printf(TEXT("%s: its specular map"), Case.Variant), !Side->SpecularMap.IsEmpty(), Case.bMapped);
		const FVector At = F.Shell->GetAnchor().ToWorld(F.Sim().Parts().FindByPredicate([&](const FKspPartState& P) { return P.Id == Side->PartId; })->Position);
		F.Picture(*(FString(TEXT("fairing_variant_")) + Case.Variant), At, 14.0);
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

#endif
