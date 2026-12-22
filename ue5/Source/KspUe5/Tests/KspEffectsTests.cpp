// Automation tests of plumes and sounds (WP-UE-16b). Run:
//   Scripts\test.ps1 -Filter KspUe5.Effects
// They fly harness/inputs/Ships/VAB/Ariane 5.craft on the repository's GameData mirror. The mirror's effect models and sounds are empty
// files, so Flight gives the view SYNTHETIC stand-ins (made up here, not game data) to run the simulation and the components;
// MissingAssets flies without them.
#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "HAL/FileManager.h"
#include "KspEffectsView.h"
#include "KspFx.h"
#include "KspInputDevice.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr double EffectTolerance = 1e-6;

	/** One flight and, after every frame, the comparison of the view's state with core's effects. */
	struct FEffectFlight
	{
		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Subsystem = nullptr;
		int32 Frame = 0;
		TMultiMap<int32, TPair<FKey, bool>> Keys;
		bool bStandIns = false;

		int64 Emitters = 0, Emitting = 0, Voices = 0, Playing = 0, Components = 0, OneShotEvents = 0, Errors = 0;
		int32 MostParticles = 0, PartsGone = 0, EndedAfterEmitting = 0;
		TSet<uint64> WasEmitting;
		/** Emitter key -> seconds since it last emitted. */
		TMap<uint64, double> Quiet;
		TSet<uint32> PartsLast;

		explicit FEffectFlight(FAutomationTestBase& InT) : T(InT) {}

		~FEffectFlight()
		{
			if (Subsystem)
			{
				Subsystem->StopSim();
			}
			T.TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
		}

		bool Start(const TCHAR* Name)
		{
			const FKspGameConfig Config = KspTestPaths::MirrorGameConfig(Name);
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			Subsystem = World.World->GetSubsystem<UKspSimSubsystem>();
			const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Ariane 5.craft"));
			if (bStandIns)
			{
				Subsystem->OnEffectsCreated = [](UKspEffectsView& View)
				{
					const TSharedRef<FKspEffectModel> Model = MakeShared<FKspEffectModel>();   // synthetic
					Model->Shape = int32(EKspParticleShape::Point);
					Model->MinSize = Model->MaxSize = 0.5f;
					Model->MinEnergy = 0.2f;
					Model->MaxEnergy = 0.4f;
					Model->MinEmission = 100;
					Model->MaxEmission = 120;
					Model->LocalVelocity = FVector(0.0, 0.0, 10.0);
					View.StandInModel = Model;
					const TSharedRef<FKspClip> Clip = MakeShared<FKspClip>();   // synthetic: 0.25 s of silence
					Clip->SampleRate = 22050;
					Clip->Channels = 1;
					Clip->Pcm.SetNumZeroed(11024);
					View.StandInClip = Clip;
				};
			}
			FString Error;
			if (!Subsystem->StartSandboxFlight(Config, Name, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
				return false;
			}
			Subsystem->FixedFrameDt = 0.02;
			Subsystem->PresentOverride = true;
			Subsystem->InputSource = [this](FKspInputFrame& Input)
			{
				if (Subsystem->GetSim()->CurrentScene() != KspScene::Flight)
				{
					return false;
				}
				FKspInputDevice* Device = Subsystem->GetInputDevice();
				TArray<TPair<FKey, bool>> Now;
				Keys.MultiFind(Frame, Now, true);
				for (const TPair<FKey, bool>& Key : Now)
				{
					Key.Value ? Device->KeyDown(Key.Key) : Device->KeyUp(Key.Key);
				}
				Device->TakeFrame(Input, FIntPoint(1280, 720), FVector2D(0.0, 720.0), true, false, float(Frame) * 0.02f);
				return true;
			};
			World.Tick(0.02f);
			return T.TestNotNull(TEXT("the sim runs"), Subsystem->GetSim()) && T.TestEqual(TEXT("flight scene"), Subsystem->GetSim()->CurrentScene(), KspScene::Flight);
		}

		void Tap(const FKey& Key, int32 At)
		{
			Keys.Add(At, TPair<FKey, bool>(Key, true));
			Keys.Add(At + 1, TPair<FKey, bool>(Key, false));
		}

		void Fail(const FString& What)
		{
			if (++Errors <= 10)
			{
				T.AddError(FString::Printf(TEXT("frame %d: %s"), Frame, *What));
			}
		}

		void Compare()
		{
			const UKspEffectsView* View = Subsystem->GetEffects();
			if (!View)
			{
				Fail(TEXT("no effects view"));
				return;
			}
			FKspFxFrame Fx;
			Subsystem->GetSim()->ReadFx(Fx);
			TSet<uint32> Parts;
			for (const FKspPartState& Part : Subsystem->GetSim()->Parts())
			{
				Parts.Add(Part.Id);
			}
			for (const uint32 Id : PartsLast)
			{
				PartsGone += Parts.Contains(Id) ? 0 : 1;
			}
			PartsLast = MoveTemp(Parts);

			TSet<uint64> Seen;
			for (const FKspFxEmitter& E : Fx.Emitters)
			{
				const uint64 Key = UKspEffectsView::KeyOf(E.PartId, E.Id);
				Seen.Add(Key);
				const FKspPlume* Plume = View->Plumes().Find(Key);
				++Emitters;
				if (!Plume)
				{
					Fail(FString::Printf(TEXT("no plume for emitter %u of part %u"), E.Id, E.PartId));
					continue;
				}
				const bool bEmit = (E.Flags & KspFxEmitterFlag::Emit) != 0 && (E.Flags & KspFxEmitterFlag::NodeHidden) == 0;
				const bool bSame = Plume->State.Flags == E.Flags && Plume->State.Node == E.Node &&
					((E.Flags & KspFxEmitterFlag::Resolved) == 0 ||
						(Plume->State.MinEmission == E.MinEmission && Plume->State.MaxEmission == E.MaxEmission &&
							FMath::Abs(Plume->State.MinEnergy - E.MinEnergy) <= EffectTolerance && FMath::Abs(Plume->State.MaxEnergy - E.MaxEnergy) <= EffectTolerance &&
							Plume->State.LocalVelocity.Equals(E.LocalVelocity, EffectTolerance)));
				if (!bSame || (Plume->bEmitting && !bEmit))
				{
					Fail(FString::Printf(TEXT("plume %u of part %u differs from core"), E.Id, E.PartId));
				}
				MostParticles = FMath::Max(MostParticles, Plume->Particles.Num());
				if (Plume->bEmitting)
				{
					++Emitting;
					WasEmitting.Add(Key);
				}
			}

			// a plume that no longer emits is gone once its longest lived particle is, whether its part is still there or not
			for (const TPair<uint64, FKspPlume>& Pair : View->Plumes())
			{
				const FKspPlume& Plume = Pair.Value;
				double& Seconds = Quiet.FindOrAdd(Pair.Key);
				Seconds = Plume.bEmitting ? 0.0 : Seconds + 0.02;
				if (!Plume.bEmitting && Seconds > double(Plume.State.MaxEnergy) + 0.05 && !Plume.Particles.IsEmpty())
				{
					Fail(FString::Printf(TEXT("%d particles %.2f s after the emitter of part %u stopped"), Plume.Particles.Num(), Seconds, Plume.State.PartId));
				}
				if (!Plume.bEmitting && Plume.Particles.IsEmpty() && WasEmitting.Contains(Pair.Key))
				{
					WasEmitting.Remove(Pair.Key);
					++EndedAfterEmitting;
				}
			}
			for (auto It = WasEmitting.CreateIterator(); It; ++It)
			{
				if (!View->Plumes().Contains(*It))
				{
					++EndedAfterEmitting;
					It.RemoveCurrent();
				}
			}

			const FKspCameraState& Camera = Subsystem->GetSim()->Camera();
			for (const FKspFxAudio& A : Fx.Audio)
			{
				++Voices;
				const FKspVoice* Voice = View->Voices().Find(UKspEffectsView::KeyOf(A.PartId, A.SourceId));
				if (!Voice)
				{
					Fail(FString::Printf(TEXT("no voice for source %u of part %u"), A.SourceId, A.PartId));
					continue;
				}
				const bool bPlaying = (A.Flags & KspFxAudioFlag::Playing) != 0;
				Playing += bPlaying ? 1 : 0;
				// Unity's logarithmic rolloff against the camera's distance: full volume at most, minDistance / maxDistance at least
				const float Floor = FMath::Lerp(1.0f, A.MaxDistance > A.MinDistance ? A.MinDistance / A.MaxDistance : 1.0f, A.SpatialBlend);
				if (Voice->bPlaying != bPlaying || FMath::Abs(Voice->AppliedPitch - A.Pitch) > EffectTolerance ||
					FMath::Abs(Voice->AppliedVolume - A.Volume * Voice->Rolloff) > EffectTolerance ||
					Voice->Rolloff > 1.0f + EffectTolerance || (Camera.bValid && Voice->Rolloff < Floor - EffectTolerance))
				{
					Fail(FString::Printf(TEXT("voice %u of part %u differs from core"), A.SourceId, A.PartId));
				}
				if (const UAudioComponent* Component = Voice->Component.Get())
				{
					++Components;
					if (FMath::Abs(Component->VolumeMultiplier - Voice->AppliedVolume) > EffectTolerance ||
						FMath::Abs(Component->PitchMultiplier - A.Pitch) > EffectTolerance)
					{
						Fail(FString::Printf(TEXT("audio component %u of part %u differs from core"), A.SourceId, A.PartId));
					}
				}
			}
			for (const FKspFxEvent& Event : Fx.Events)
			{
				OneShotEvents += Event.Kind == KspFxEventKind::AudioPlay ? 1 : 0;
			}
		}

		bool RunTo(int32 End)
		{
			while (Frame < End)
			{
				World.Tick(0.02f);
				if (!Subsystem->GetSim())
				{
					T.AddError(FString::Printf(TEXT("the sim stopped at flight frame %d"), Frame));
					return false;
				}
				Compare();
				++Frame;
			}
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsFlightTest, "KspUe5.Effects.Flight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsFlightTest::RunTest(const FString& Parameters)
{
	FEffectFlight Flight(*this);
	Flight.bStandIns = true;
	if (!Flight.Start(TEXT("effects_flight")))
	{
		return false;
	}
	Flight.Tap(EKeys::Z, 100);
	Flight.Tap(EKeys::T, 100);
	Flight.Tap(EKeys::SpaceBar, 100);
	Flight.Tap(EKeys::SpaceBar, 500);
	Flight.Tap(EKeys::SpaceBar, 1500);
	Flight.Tap(EKeys::X, 2500);
	Flight.Tap(EKeys::SpaceBar, 2600);
	Flight.Tap(EKeys::SpaceBar, 2700);
	if (!Flight.RunTo(7500))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("%lld emitter and %lld voice comparisons (%lld emitting, %lld playing, %lld with a component), most particles %d, %d plumes ended, %d parts left, %lld play events, %lld mismatches"),
		Flight.Emitters, Flight.Voices, Flight.Emitting, Flight.Playing, Flight.Components, Flight.MostParticles, Flight.EndedAfterEmitting, Flight.PartsGone,
		Flight.OneShotEvents, Flight.Errors));
	TestEqual(TEXT("mismatches between components and core"), Flight.Errors, int64(0));
	TestTrue(TEXT("plumes emitted particles"), Flight.Emitting > 0 && Flight.MostParticles > 0);
	TestTrue(TEXT("sounds played through components"), Flight.Playing > 0 && Flight.Components > 0);
	TestTrue(TEXT("plumes ended"), Flight.EndedAfterEmitting > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsMissingAssetsTest, "KspUe5.Effects.MissingAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsMissingAssetsTest::RunTest(const FString& Parameters)
{
	// the warnings are the behaviour under test
	AddExpectedMessage(TEXT("effects: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	FEffectFlight Flight(*this);
	if (!Flight.Start(TEXT("effects_missing")))
	{
		return false;
	}
	Flight.Tap(EKeys::Z, 100);
	Flight.Tap(EKeys::SpaceBar, 100);
	if (!Flight.RunTo(300))
	{
		return false;
	}
	TestEqual(TEXT("mismatches"), Flight.Errors, int64(0));
	TestEqual(TEXT("no particles without a model"), Flight.MostParticles, 0);
	TestEqual(TEXT("no component without a clip"), Flight.Components, int64(0));
	TestTrue(TEXT("the missing files were counted"), Flight.Subsystem->GetEffects() && Flight.Subsystem->GetEffects()->GetMissingCount() > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsWaveTest, "KspUe5.Effects.WaveReader",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsWaveTest::RunTest(const FString& Parameters)
{
	// synthetic: a two sample 16 bit mono WAVE file
	const uint8 Bytes[] = { 'R', 'I', 'F', 'F', 40, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 0x22, 0x56, 0, 0,
		0x44, 0xAC, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 4, 0, 0, 0, 0x34, 0x12, 0xCC, 0xED };
	const FString File = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), TEXT("synthetic.wav"));
	TestTrue(TEXT("written"), FFileHelper::SaveArrayToFile(TArrayView<const uint8>(Bytes, sizeof Bytes), *File));
	FKspClip Clip;
	FString Error;
	TestTrue(TEXT("read"), KspClips::Load(File, Clip, Error));
	TestEqual(TEXT("rate"), Clip.SampleRate, 22050);
	TestEqual(TEXT("channels"), Clip.Channels, 1);
	TestEqual(TEXT("bytes"), Clip.Pcm.Num(), 4);
	TestTrue(TEXT("samples"), Clip.Pcm.Num() == 4 && FMemory::Memcmp(Clip.Pcm.GetData(), Bytes + 44, 4) == 0);
	IFileManager::Get().Delete(*File);
	TestFalse(TEXT("a missing file is refused"), KspClips::Load(File, Clip, Error));
	return true;
}

#endif
