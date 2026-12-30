// WP-UE-72: the fireworks in flight. A launcher on a probe core at night: its colours and burst chosen in the part window with clicks,
// the shell launched from the window, its trail and burst drawn with the game's prefabs, its sounds, pictures of both.
#include "Components/SceneCaptureComponent.h"
#include "HAL/FileManager.h"
#include "KspDebug.h"
#include "KspEffectsView.h"
#include "KspFireworkView.h"
#include "KspInputDevice.h"
#include "KspPartWindow.h"
#include "KspPartWindowHost.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTestShot.h"
#include "KspTestSlider.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspFireworkTest
{
	const FIntPoint ViewSize(1280, 720);
	constexpr int32 TimeWarpCommand = 5;

	/** The craft of core's capi.free_joints: the launcher lying on its side on a probe core. */
	FString Craft()
	{
		auto Part = [](const TCHAR* Id, double Y, const TCHAR* Rotation, const TCHAR* Links)
		{
			return FString::Printf(TEXT("PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = 0,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = 0,%.9g,0\n\trot = 0,0,0,1\n")
				TEXT("\tattRot = 0,0,0,1\n\tattRot0 = %s\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n")
				TEXT("\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n%s}\n"), Id, Y, Y, Rotation, Links);
		};
		const double Half = 0.1870818;
		return TEXT("ship = Fireworks\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n")
			+ Part(TEXT("probeCoreOcto.v2_100"), 1.0, TEXT("0,0,0,1"), TEXT("\tlink = fireworksLauncherSmall_101\n\tattN = top,fireworksLauncherSmall_101_0|0.1870818|0\n"))
			+ Part(TEXT("fireworksLauncherSmall_101"), 1.0 + Half + 0.175, TEXT("0,0,0,1"), TEXT("\tattN = bottom,probeCoreOcto.v2_100_0|-0.175|0\n"));
	}

	struct FFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Shell = nullptr;
		TUniquePtr<FKspShot> Shot;
		double Clock = 0.0;

		explicit FFlight(FAutomationTestBase& InT) : T(InT) { Shell = World.World->GetSubsystem<UKspSimSubsystem>(); }
		~FFlight()
		{
			Shell->StopSim();
			FKspGame::Shutdown();
		}
		const FKspSim& Sim() const { return *Shell->GetSim(); }

		bool Start()
		{
			FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("fireworks")));
			Config.SavesDir = FPaths::Combine(Dir, TEXT("saves"));
			Config.GuidSeed = 4242;
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
			IFileManager::Get().MakeDirectory(*Dir, true);
			const FString File = FPaths::Combine(Dir, TEXT("fireworks.craft"));
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config))
			{
				FKspGame::Shutdown();
			}
			FString Error;
			if (!FFileHelper::SaveStringToFile(Craft(), *File) || !Shell->StartSandboxFlight(Config, TEXT("fireworks"), File, TEXT("LaunchPad"), Error))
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
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim()) && T.TestNotNull(TEXT("the fireworks view"), Shell->GetFireworks());
		}

		void Step(int32 Frames = 1)
		{
			for (int32 I = 0; I < Frames && Shell->GetSim(); ++I)
			{
				Clock += 0.02;
				World.Tick(0.02f);
			}
		}

		bool ToNight()
		{
			// a night of warp empties the probe's battery, and a vessel without control has no part events
			const FKspConsoleReply Reply = FKspDebug::Execute(*Shell->MutableSim(), TEXT("/cheat infiniteelectricity on"));
			if (!T.TestEqual(Reply.Text, Reply.Status, int32(KspConsoleStatus::Ok)))
			{
				return false;
			}
			Shell->MutableSim()->SubmitCommand(TimeWarpCommand, 5, 0);
			for (int32 I = 0; I < 1500 && Shell->GetSky() && Shell->GetSky()->SunFactor() > 0.01f; ++I)
			{
				Step();
			}
			Step(60);
			Shell->MutableSim()->SubmitCommand(TimeWarpCommand, 0, 0);
			Step(200);
			return T.TestTrue(TEXT("it is night"), Shell->GetSky() && Shell->GetSky()->SunFactor() < 0.05f);
		}

		bool Click(FName Name)
		{
			FKspPartWindowHost& Host = *Shell->GetPartWindow();
			const TSharedPtr<SWidget> Widget = Host.GetWindow() ? Host.GetWindow()->Control(Name) : nullptr;
			if (!T.TestTrue(FString::Printf(TEXT("the window has %s"), *Name.ToString()), Widget.IsValid()))
			{
				return false;
			}
			StaticCastSharedPtr<SButton>(Widget)->SimulateClick();
			Step(3);
			return true;
		}

		/** Seen from 30 m beyond the pad's side, looking at `At` (world), `Up` being the body's. */
		int32 Picture(const TCHAR* Name, const FVector& Pad, const FVector& At, const FVector& Up, double Metres, double Fov)
		{
			if (!FApp::CanEverRender())
			{
				return 0;
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			FVector Side = FVector::CrossProduct(Up, FVector(0.3, 0.9, 0.2)).GetSafeNormal();
			const FVector From = Pad + Side * Metres * 100.0 + Up * 300.0;
			const FRotator Facing = FRotationMatrix::MakeFromXZ(At - From, Up).Rotator();
			Shot->Take(World.World, From, Facing, Fov);
			Shot->SavePng(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue72"), FString(Name) + TEXT(".png")));
			int32 Bright = 0;
			// as a player's camera shows it: the scene's own colours are far below 1 at night
			for (const FColor& P : Shot->TakeFinal())
			{
				Bright += int32(P.R) + P.G + P.B > 300 ? 1 : 0;
			}
			return Bright;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspFireworksLaunchTest, "KspUe5.Fireworks.Launch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspFireworksLaunchTest::RunTest(const FString& Parameters)
{
	using namespace KspFireworkTest;
	FFlight F(*this);
	if (!F.Start() || !F.ToNight())
	{
		return false;
	}
	// the launcher: the part whose window has the launch button
	uint32 Launcher = 0;
	int32 Module = -1;
	TArray<FKspPartWindowItem> Items;
	for (const FKspPartState& Part : F.Sim().Parts())
	{
		F.Sim().ReadPartWindow(Part.Id, Items);
		if (const FKspPartWindowItem* Launch = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.Name == TEXT("LaunchShellEvent"); }))
		{
			Launcher = Part.Id;
			Module = Launch->ModuleIndex;
		}
	}
	if (!TestTrue(TEXT("a launcher"), Launcher != 0))
	{
		return false;
	}
	FKspPartWindowHost& Host = *F.Shell->GetPartWindow();
	Host.Open(Launcher, FVector2D(0.3, 0.2));
	F.Step(3);
	const FString Burst = FString::Printf(TEXT("%d_primaryBurstColorChanger"), Module);
	const FString Trail = FString::Printf(TEXT("%d_primaryTrailColorChanger"), Module);
	auto Value = [&F, &Items, Launcher](const TCHAR* Name)
	{
		F.Sim().ReadPartWindow(Launcher, Items);
		const FKspPartWindowItem* Item = Items.FindByPredicate([Name](const FKspPartWindowItem& I) { return I.Name == Name; });
		return Item;
	};
	// a preset of the burst's primary colour (green), a red trail by the sliders
	if (!F.Click(FName(*(TEXT("colour_") + Burst))) || !F.Click(FName(*(TEXT("preset_0_") + Burst))))
	{
		return false;
	}
	const FKspPartWindowItem* Picked = Value(TEXT("primaryBurstColorChanger"));
	TestTrue(TEXT("the burst colour is a colour control"), Picked && Picked->ControlKind == KspPartControl::Color);
	const int32 Green = Picked ? int32(Picked->ControlValue) : 0;
	AddInfo(FString::Printf(TEXT("core's burst colour after the preset: %06x"), Green));
	TestTrue(TEXT("core has the preset"), ((Green >> 8) & 0xFF) > 200 && ((Green >> 16) & 0xFF) < 100);
	if (!F.Click(FName(*(TEXT("colour_") + Trail))))
	{
		return false;
	}
	const TCHAR* Channel[3] = { TEXT("r"), TEXT("g"), TEXT("b") };
	const double Asked[3] = { 1.0, 0.2, 0.0 };
	for (int32 C = 0; C < 3; ++C)
	{
		TestTrue(TEXT("a colour slider"), KspTestSlider::ClickSlider(*Host.GetWindow(),
			Host.GetWindow()->Control(FName(*FString::Printf(TEXT("colour_%s_%s"), Channel[C], *Trail))), Asked[C], ViewSize));
		F.Step(3);
	}
	Picked = Value(TEXT("primaryTrailColorChanger"));
	const int32 Red = Picked ? int32(Picked->ControlValue) : 0;
	AddInfo(FString::Printf(TEXT("core's trail colour after the sliders: %06x"), Red));
	TestTrue(TEXT("core has the slid colour"), ((Red >> 16) & 0xFF) > 240 && ((Red >> 8) & 0xFF) < 70 && (Red & 0xFF) < 20);
	// the burst type: each click takes the next name
	const FKspPartWindowItem* Kind = nullptr;
	F.Sim().ReadPartWindow(Launcher, Items);
	Kind = Items.FindByPredicate([](const FKspPartWindowItem& I) { return I.ControlKind == KspPartControl::Choose && I.Name.Contains(TEXT("burst")); });
	if (TestNotNull(TEXT("the burst type is a choice"), Kind))
	{
		const FName Choose(*FString::Printf(TEXT("choose_%d_%s"), Kind->ModuleIndex, *Kind->Name));
		const FString KindName = Kind->Name;
		const FString Before = Kind->ValueText;
		F.Click(Choose);
		const FKspPartWindowItem* After = Value(*KindName);
		TestTrue(TEXT("the click chose the next burst"), After && After->ValueText != Before);
		AddInfo(FString::Printf(TEXT("burst type %s -> %s"), *Before, After ? *After->ValueText : TEXT("?")));
	}
	const UKspFireworkView& View = *F.Shell->GetFireworks();
	if (!F.Click(FName(*FString::Printf(TEXT("event_%d_LaunchShellEvent"), Module))))
	{
		return false;
	}
	Host.Close();
	F.Step(30);
	TestTrue(TEXT("the particle data is there (Tools/extract_fireworks.py)"), View.HasParticleData());
	if (!TestEqual(TEXT("one shell"), View.GetShells().Num(), 1))
	{
		return false;
	}
	const FKspFireworkShell& S = *View.GetShells()[0];
	const FVector Up = [&F]()
	{
		for (const FKspBodyState& Body : F.Sim().Bodies())
		{
			if (Body.Flags & KspBodyFlag::Dominant)
			{
				return (F.Shell->GetAnchor().ToWorld(F.Sim().Parts()[0].Position) - F.Shell->GetAnchor().ToWorld(Body.Position)).GetSafeNormal();
			}
		}
		return FVector::UpVector;
	}();
	const FVector Pad = F.Shell->GetAnchor().ToWorld(F.Sim().Parts()[0].Position);
	TestTrue(TEXT("the trail has particles"), View.CountParticles(false) > 20);
	bool bWhistle = false;
	for (const auto& Voice : F.Shell->GetEffects()->Voices())
	{
		bWhistle |= Voice.Value.State.Clip.Contains(TEXT("fireworks_whistle")) && Voice.Value.bPlaying;
	}
	TestTrue(TEXT("the whistle plays"), bWhistle);
	F.Step(60);
	const int32 TrailBright = F.Picture(TEXT("trail"), Pad, F.Shell->GetAnchor().ToWorld(S.Position) - Up * 3000.0, Up, 120.0, 60.0);
	AddInfo(FString::Printf(TEXT("trail: %d particles, %d bright pixels, %.0f m up"), View.CountParticles(false), TrailBright,
		FVector::Dist(F.Shell->GetAnchor().ToWorld(S.Position), Pad) / 100.0));
	// to the burst
	for (int32 I = 0; I < 600 && !S.bBurst; ++I)
	{
		F.Step();
	}
	TestTrue(TEXT("it bursts"), S.bBurst);
	TestEqual(TEXT("one explosion sound"), View.GetExplosions(), 1);
	F.Step(40);
	const int32 First = View.CountParticles(true);
	TestTrue(TEXT("the burst has particles"), First > 30);
	const FVector At = F.Shell->GetAnchor().ToWorld(S.Position);
	const int32 BurstBright = F.Picture(TEXT("burst"), Pad, At, Up, 120.0, 45.0);
	AddInfo(FString::Printf(TEXT("burst at 0.8 s: %d particles, %d bright pixels, height %.0f m"), First, BurstBright, FVector::Dist(At, Pad) / 100.0));
	F.Step(60);
	const int32 Later = F.Picture(TEXT("burst_later"), Pad, At, Up, 120.0, 45.0);
	AddInfo(FString::Printf(TEXT("burst at 2 s: %d particles, %d bright pixels"), View.CountParticles(true), Later));
	TestTrue(TEXT("the burst is seen"), BurstBright > 50 || !FApp::CanEverRender());
	// it dies down and is forgotten
	for (int32 I = 0; I < 1500 && !View.GetShells().IsEmpty(); ++I)
	{
		F.Step();
	}
	TestEqual(TEXT("the shell is forgotten once its particles are gone"), View.GetShells().Num(), 0);
	return true;
}

#endif
