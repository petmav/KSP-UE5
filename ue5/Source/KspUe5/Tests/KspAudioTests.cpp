// Automation tests of the music, ambience and interface sounds (WP-UE-58): the decisions as plain objects, then the subsystem in a headless
// world with core's synthetic audio map and a stand-in clip (the mirror has no sounds). Nothing here is heard. Run:
//   Scripts\test.ps1 -Filter KspUe5.Audio
#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "HAL/FileManager.h"
#include "KspAudioPlan.h"
#include "KspAudioSubsystem.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAudioPlanTest, "KspUe5.Audio.Plan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspAudioPlanTest::RunTest(const FString&)
{
	FKspAudioMixer Mixer;
	FKspAudioFrame Frame;
	Frame.ListenerVolume = 0.5f;
	FKspAudioSourceState& Low = Frame.Sources[KspAudioSource::FlightLow];
	Low.Clip = TEXT("low");
	Low.bPlaying = true;
	Low.bLoop = true;
	Low.Volume = 0.8f;
	Low.Position = 2.0;
	Low.Plays = 1;
	Frame.Shots.Add({ TEXT("cue"), TEXT("click"), 0.25f, 1.0f });
	FKspAudioPlan Plan = Mixer.Step(Frame);
	TestEqual(TEXT("master"), Plan.Gain, 0.5f);
	TestTrue(TEXT("one start at its place and volume"), Plan.Ops.Num() == 1 && Plan.Ops[0].Kind == EKspAudioOp::Start &&
		Plan.Ops[0].Source == KspAudioSource::FlightLow && Plan.Ops[0].Position == 2.0 && Plan.Ops[0].Volume == 0.8f && Plan.Ops[0].bLoop);
	TestTrue(TEXT("the one-shot passes"), Plan.Shots.Num() == 1 && Plan.Shots[0].Volume == 0.25f);
	Frame.Shots.Reset();
	Low.Position = 2.02;
	TestTrue(TEXT("nothing changed: nothing to do"), Mixer.Step(Frame).Ops.IsEmpty());
	Low.Volume = 0.7f;
	Low.bPaused = true;
	Plan = Mixer.Step(Frame);
	TestTrue(TEXT("volume and pause are set, not restarted"), Plan.Ops.Num() == 1 && Plan.Ops[0].Kind == EKspAudioOp::Set && Plan.Ops[0].bPaused);
	Low.Plays = 2;
	TestTrue(TEXT("played again: restart"), Mixer.Step(Frame).Ops[0].Kind == EKspAudioOp::Start);
	Low.Clip = TEXT("other");
	TestTrue(TEXT("another clip: restart"), Mixer.Step(Frame).Ops[0].Kind == EKspAudioOp::Start);
	Frame.bMuted = true;
	TestEqual(TEXT("muted"), Mixer.Step(Frame).Gain, 0.0f);
	Low.bPlaying = false;
	Plan = Mixer.Step(Frame);
	TestTrue(TEXT("stop"), Plan.Ops.Num() == 1 && Plan.Ops[0].Kind == EKspAudioOp::Stop);
	TestTrue(TEXT("once"), Mixer.Step(Frame).Ops.IsEmpty());
	Low.bPlaying = true;
	Mixer.Step(Frame);
	Mixer.Forget();
	TestTrue(TEXT("forgotten: starts again"), Mixer.Step(Frame).Ops[0].Kind == EKspAudioOp::Start);

	const auto Has = [](const FString& Path) { return Path.EndsWith(TEXT("/a.ogg")) || Path == TEXT("x.ogg"); };
	TestTrue(TEXT("wav before ogg, ogg when alone"), KspAudioFiles::Resolve(TEXT("S"), TEXT("a"), FString(), Has).EndsWith(TEXT("a.ogg")));
	TestEqual(TEXT("core's file wins"), KspAudioFiles::Resolve(TEXT("S"), TEXT("a"), TEXT("x.ogg"), Has), FString(TEXT("x.ogg")));
	TestTrue(TEXT("missing"), KspAudioFiles::Resolve(TEXT("S"), TEXT("b"), FString(), Has).IsEmpty());

	// 100 frames of 2 channels at 10 Hz
	TestEqual(TEXT("start at 1.5 s"), KspAudioFiles::StartByte(400, 10, 2, 1.5, false), 60);
	TestEqual(TEXT("past the end"), KspAudioFiles::StartByte(400, 10, 2, 99.0, false), 400);
	TestEqual(TEXT("a loop wraps"), KspAudioFiles::StartByte(400, 10, 2, 11.5, true), 60);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAudioFlightTest, "KspUe5.Audio.Flight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FKspAudioFlightTest::RunTest(const FString&)
{
	FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("audio"));
	IFileManager::Get().DeleteDirectory(*Config.SavesDir, false, true);
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	FKspTestWorld World;
	UKspSimSubsystem* Sim = World.World->GetSubsystem<UKspSimSubsystem>();
	UKspAudioSubsystem* Audio = World.World->GetSubsystem<UKspAudioSubsystem>();
	if (!TestNotNull(TEXT("sim subsystem"), Sim) || !TestNotNull(TEXT("audio subsystem"), Audio))
	{
		return false;
	}
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	auto Start = [&]
	{
		FString Error;
		if (!Sim->StartSandboxFlight(Config, TEXT("audio"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(Error);
			return false;
		}
		Sim->FixedFrameDt = 0.02;
		for (int32 I = 0; I < 200; ++I)
		{
			World.Tick(0.02f);
		}
		return true;
	};

	// no map: one warning however long it runs, and silence
	AddExpectedError(TEXT("audio: no "), EAutomationExpectedErrorFlags::Contains, 1);
	const FString Map = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("core"), TEXT("tests"), TEXT("data"), TEXT("wp49b"), TEXT("audio_map.json"));
	Audio->MapFile = Map + TEXT(".missing");
	if (!Start())
	{
		return false;
	}
	TestEqual(TEXT("one warning"), Audio->GetWarningCount(), 1);
	TestEqual(TEXT("nothing started"), Audio->GetStartCount(), int64(0));

	// with the synthetic map and a stand-in for its clips: the flight ambience on the pad (AmbienceControl.cs:147-192)
	Audio->MapFile = Map;
	FKspClip Clip;   // synthetic: 0.25 s of silence
	Clip.SampleRate = 22050;
	Clip.Channels = 1;
	Clip.Pcm.SetNumZeroed(11024);
	Audio->StandInClip = Clip;
	if (!Start())
	{
		return false;
	}
	for (int32 Source : { KspAudioSource::FlightLow, KspAudioSource::FlightHigh, KspAudioSource::Airspeed, KspAudioSource::GForce })
	{
		TestTrue(TEXT("an ambience source plays"), Audio->GetFrame().Sources[Source].bPlaying && Audio->GetSourceComponent(Source) != nullptr);
	}
	TestNull(TEXT("no music on the pad"), Audio->GetSourceComponent(KspAudioSource::Music1));
	TestTrue(TEXT("the master volume is on"), Audio->GetGain() > 0.0f);
	const int64 Starts = Audio->GetStartCount();
	TestTrue(TEXT("an interface sound"), Audio->Cue(TEXT("KspUi.click")));
	World.Tick(0.02f);
	TestEqual(TEXT("heard once"), Audio->GetStartCount(), Starts + 1);
	World.Tick(0.02f);
	TestEqual(TEXT("and not again"), Audio->GetStartCount(), Starts + 1);
	Sim->StopSim();
	World.Tick(0.02f);
	TestNull(TEXT("silent without a sim"), Audio->GetSourceComponent(KspAudioSource::FlightLow));
	TestEqual(TEXT("the device's volume is back"), Audio->GetGain(), 1.0f);
	return true;
}

#endif
