// Automation tests of plumes and sounds (WP-UE-16b). Run:
//   Scripts\test.ps1 -Filter KspUe5.Effects
// They fly harness/inputs/Ships/VAB/Ariane 5.craft on the repository's GameData mirror. The mirror's effect models and sounds are empty
// files, so Flight gives the view SYNTHETIC stand-ins (made up here, not game data) to run the simulation and the components;
// MissingAssets flies without them.
#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "UObject/UObjectIterator.h"
#include "HAL/FileManager.h"
#include "KspEffectsView.h"
#include "KspFx.h"
#include "KspInputDevice.h"
#include "KspSim.h"
#include "KspSceneLight.h"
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
		/** Emitter -> flight frame -> where it was over the ground, UE cm. */
		TMap<uint64, TMap<int32, FVector>> Paths;
		int64 StayChecks = 0;
		double FarthestFlown = 0.0;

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
					Model->bUseWorldSpace = true;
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

		/**
		 * A world space particle does not fly on with the craft. It keeps its place over the ground, less a lag that the game adds at random and
		 * that is at most the craft's own motion (EffectBehaviour.cs:113): one to two times the flown distance behind the emitter.
		 */
		void CheckStays(const FKspPlume& Plume, TMap<int32, FVector>& Path)
		{
			const FVector Here = Plume.Emitter.GetLocation() + Plume.Origin;
			Path.Add(Frame, Here);
			for (const FKspParticle& P : Plume.Particles)
			{
				const FVector* Birth = Path.Find(Frame - FMath::RoundToInt32(P.Age / 0.02f));
				const double Flown = Birth ? FVector::Dist(Here, *Birth) : 0.0;
				if (Flown < 100.0)
				{
					continue;
				}
				++StayChecks;
				FarthestFlown = FMath::Max(FarthestFlown, Flown / FKspAxis::CmPerMetre);
				const double Behind = FVector::DotProduct(Here - P.Position, Here - *Birth) / Flown, Own = P.Velocity.Size() * P.Age + 1.0;
				if (Behind < Flown - Own || Behind > 2.0 * Flown + Own)
				{
					Fail(FString::Printf(TEXT("part %u: a particle of age %.2f s is %.1f m behind its emitter, which has flown %.1f m"), Plume.State.PartId, P.Age, Behind / 100.0, Flown / 100.0));
				}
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
				if (E.Flags & KspFxEmitterFlag::Prefab)
				{
					continue;   // PREFAB_PARTICLE: compared by KspUe5.Effects.Legacy
				}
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
				if (Plume->Model && Plume->Model->bUseWorldSpace)
				{
					CheckStays(*Plume, Paths.FindOrAdd(Key));
				}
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
	AddInfo(FString::Printf(TEXT("%lld particles checked against their birthplace, the emitter up to %.0f m on"), Flight.StayChecks, Flight.FarthestFlown));
	TestTrue(TEXT("trails were left behind"), Flight.StayChecks > 10000 && Flight.FarthestFlown > 20.0);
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
	// with ue5/GameAssets/sounds the three Resources clips are there, so only a checkout without them has no component at all
	if (!FPaths::DirectoryExists(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("sounds"))))
	{
		TestEqual(TEXT("no component without a clip"), Flight.Components, int64(0));
	}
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

// ---- the older engine effects (WP-UE-16d) ----------------------------------
// These read the game's own particle prefabs (ue5/GameAssets/fx/particles.json) and are skipped, with a line in the log, without
// them.

namespace
{
	FString ParticlesFile()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("fx"), TEXT("particles.json")));
	}

	/** The range a new particle's lifetime or size may have. */
	void Range(const FKspPsMinMaxCurve& Curve, float& Low, float& High)
	{
		Low = Curve.Mode == 3 ? FMath::Min(Curve.MinScalar, Curve.Scalar) : Curve.Scalar;
		High = Curve.Mode == 3 ? FMath::Max(Curve.MinScalar, Curve.Scalar) : Curve.Scalar;
	}

	/** A flight of the stock Kerbal X that compares every older effect system with core's rows after every frame. */
	struct FLegacyFlight
	{
		struct FWindow
		{
			double Seconds = 0.0;
			float MinLife = TNumericLimits<float>::Max(), MaxLife = 0.0f;
		};

		FAutomationTestBase& T;
		FKspTestWorld World;
		UKspSimSubsystem* Subsystem = nullptr;
		int32 Frame = 0;
		TMultiMap<int32, TPair<FKey, bool>> Keys;
		TMap<uint64, FWindow> Windows;
		/** Emitter -> flight frame -> where it was over the ground, UE cm. */
		TMap<uint64, TMap<int32, FVector>> Paths;
		int64 StayChecks = 0;
		double FarthestFlown = 0.0;
		TSet<FString> PrefabsEmitting;

		int64 Rows = 0, Emitting = 0, Born = 0, CountChecks = 0, Positions = 0, Lights = 0, LightsOn = 0, Flames = 0, TrailChecks = 0, Errors = 0;
		int32 MostParticles = 0, MostSystems = 0, SystemsGone = 0;
		double MostTrailMetres = 0.0;
		TSet<uint64> Last;

		explicit FLegacyFlight(FAutomationTestBase& InT) : T(InT) {}

		~FLegacyFlight()
		{
			if (Subsystem)
			{
				Subsystem->StopSim();
			}
			T.TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
		}

		bool Start(const TCHAR* Name)
		{
			FKspGameConfig Config = KspTestPaths::MirrorGameConfig(Name);
			Config.ExtractionRoot = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets")));
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
			{
				T.AddError(TEXT("core is initialised with another configuration and a sim is running"));
				return false;
			}
			Subsystem = World.World->GetSubsystem<UKspSimSubsystem>();
			return Launch(Config, Name);
		}

		bool Launch(const FKspGameConfig& Config, const TCHAR* Name)
		{
			const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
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

		/**
		 * A world space particle keeps its place over the ground while the craft flies on: it is never farther from where its emitter was when
		 * it was born than its own start speed and forces can have taken it.
		 */
		void CheckStays(const FKspFxLegacy& Row, const FKspLegacySystem& System, TMap<int32, FVector>& Path)
		{
			const FKspParticleDef& Def = *System.Def;
			Path.Add(Frame, System.Step.Location);
			if (!Def.bWorldSpace || Def.bInherit || Def.SimulationSpeed != 1.0f)
			{
				return;
			}
			float Low, Speed, Force = 0.0f;
			Range(Def.StartSpeed, Low, Speed);
			for (const FKspPsMinMaxCurve* Axis : { &Def.ForceX, &Def.ForceY, &Def.ForceZ })
			{
				float High;
				Range(*Axis, Low, High);
				Force += Def.bForce ? FMath::Max(FMath::Abs(Low), FMath::Abs(High)) : 0.0f;
			}
			for (const FKspShurikenParticle& P : System.Sim.Particles)
			{
				const int32 Then = Frame - FMath::FloorToInt32(P.Age / 0.02f + 1e-3f);
				const FVector* From = Path.Find(Then - 1);
				const FVector* To = Path.Find(Then);
				if (!From || !To)
				{
					continue;
				}
				++StayChecks;
				const FVector At = System.Sim.PositionOf(P, System.Step);
				const double Moved = FMath::PointDistToSegment(At, *From, *To) / FKspAxis::CmPerMetre;
				const double Allowed = Speed * P.Age + 0.5 * Force * P.Age * P.Age + Def.Radius + Def.Length + Def.ShapePosition.Size() + 1.0;
				FarthestFlown = FMath::Max(FarthestFlown, FVector::Dist(At, System.Step.Location) / FKspAxis::CmPerMetre);
				if (Moved > Allowed)
				{
					Fail(FString::Printf(TEXT("%s: a particle of age %.2f s is %.1f m from its birthplace, %.1f m at most by its own motion"), *Row.Prefab, P.Age, Moved, Allowed));
				}
			}
		}

		void CheckSystem(const FKspFxLegacy& Row, const FKspLegacySystem& System)
		{
			const FKspParticleDef& Def = *System.Def;
			const uint64 Key = UKspEffectsView::KeyOf(Row.PartId, Row.ObjectId);
			FTransform On;
			bool bShown = false;
			const bool bPresent = Subsystem->FindPartNode(Row.PartId, Row.Node, On, bShown);
			if (!bPresent)
			{
				return;
			}
			++Positions;
			if (!System.Location.Equals(On.TransformPosition(Row.Local.GetLocation()), 0.01))
			{
				Fail(FString::Printf(TEXT("%s of part %u is not on its node"), *Row.Prefab, Row.PartId));
			}
			const bool bWant = bShown && (Row.Flags & KspFxLegacyFlag::Playing) && !(Row.Flags & KspFxLegacyFlag::NodeHidden);
			if (System.bEmitting != bWant)
			{
				Fail(FString::Printf(TEXT("%s of part %u: emitting %d, core %d"), *Row.Prefab, Row.PartId, int(System.bEmitting), int(bWant)));
			}
			const float Dt = 0.02f * Def.SimulationSpeed;
			float SizeLow, SizeHigh, LifeLow, LifeHigh;
			Range(Def.StartSize, SizeLow, SizeHigh);
			Range(Def.StartLifetime, LifeLow, LifeHigh);
			if (Row.Flags & KspFxLegacyFlag::SizesWritten)
			{
				SizeLow = FMath::Min(Row.StartSizeMin, Row.StartSizeMax);
				SizeHigh = FMath::Max(Row.StartSizeMin, Row.StartSizeMax);
				LifeLow = FMath::Min(Row.StartLifetimeMin, Row.StartLifetimeMax);
				LifeHigh = FMath::Max(Row.StartLifetimeMin, Row.StartLifetimeMax);
			}
			for (const FKspShurikenParticle& P : System.Sim.Particles)
			{
				if (P.Age < Dt * 0.999f)   // born this frame
				{
					++Born;
					if (P.Life < LifeLow - 1e-5f || P.Life > LifeHigh + 1e-5f || P.Size < SizeLow - 1e-5f || P.Size > SizeHigh + 1e-5f)
					{
						Fail(FString::Printf(TEXT("%s: new particle size %f life %f, core's %f..%f / %f..%f"), *Row.Prefab, P.Size, P.Life, SizeLow,
							SizeHigh, LifeLow, LifeHigh));
					}
				}
			}
			MostParticles = FMath::Max(MostParticles, System.Sim.Particles.Num());

			CheckStays(Row, System, Paths.FindOrAdd(Key));

			// live particles against rate x lifetime, once the system has emitted for longer than its longest particle lives
			FWindow& Window = Windows.FindOrAdd(Key);
			if (!System.bEmitting)
			{
				Window = FWindow();
				if (LifeHigh > 0.0f && System.Sim.Particles.Num() > 0)
				{
					for (const FKspShurikenParticle& P : System.Sim.Particles)
					{
						if (P.Age >= P.Life)
						{
							Fail(FString::Printf(TEXT("%s: a particle older than its life"), *Row.Prefab));
						}
					}
				}
				return;
			}
			++Emitting;
			PrefabsEmitting.Add(Row.Prefab);
			Window.Seconds += Dt;
			Window.MinLife = FMath::Min(Window.MinLife, LifeLow);
			Window.MaxLife = FMath::Max(Window.MaxLife, LifeHigh);
			const float Rate = Def.Rate.Scalar;
			if (Def.Bursts.IsEmpty() && Def.bLooping && Rate > 0.0f && Window.Seconds > Window.MaxLife * 1.2f + 0.2f)
			{
				++CountChecks;
				const float Low = FMath::Min(Rate * Window.MinLife - Rate * Dt - 2.0f, float(Def.MaxParticles));
				const float High = FMath::Min(Rate * Window.MaxLife + Rate * Dt + 2.0f, float(Def.MaxParticles));
				const int32 Count = System.Sim.Particles.Num();
				if (Count < Low || Count > High)
				{
					Fail(FString::Printf(TEXT("%s: %d live particles, rate %f x life %f..%f"), *Row.Prefab, Count, Rate, Window.MinLife, Window.MaxLife));
				}
			}

			// which way the particles went, against the part's up axis
			FVector Up = FVector::ZeroVector;
			for (const FKspPartState& Part : Subsystem->GetSim()->Parts())
			{
				if (Part.Id == Row.PartId)
				{
					Up = Part.Rotation.RotateVector(FVector::UpVector);
				}
			}
			if (System.Sim.Particles.Num() < 20 || Up.IsZero())
			{
				return;
			}
			FVector Mean = FVector::ZeroVector;
			for (const FKspShurikenParticle& P : System.Sim.Particles)
			{
				Mean += System.Sim.PositionOf(P, System.Step) - System.Step.Location;
			}
			Mean /= double(System.Sim.Particles.Num());
			if (!Def.bWorldSpace)
			{
				++Flames;
				// within 25 degrees of the craft's axis: a plume on the part's root instead of its thrust transform points sideways
				if (FVector::DotProduct(Mean.GetSafeNormal(), Up) >= -0.9)
				{
					Fail(FString::Printf(TEXT("%s: the flame is not on the exhaust side (mean %s cm)"), *Row.Prefab, *Mean.ToString()));
				}
			}
			// only until the first staging: a spent booster tumbles, and the up axis then no longer tells where it has been
			else if (Frame < 1800 && Subsystem->GetSim()->ActiveVessel() && Subsystem->GetSim()->ActiveVessel()->SurfaceSpeed > 100.0f && Window.Seconds > 1.0)
			{
				// a world space trail stays behind the climbing craft
				++TrailChecks;
				MostTrailMetres = FMath::Max(MostTrailMetres, -FVector::DotProduct(Mean, Up) / FKspAxis::CmPerMetre);
				if (FVector::DotProduct(Mean, Up) > -500.0)
				{
					Fail(FString::Printf(TEXT("%s: the trail is not left behind (mean %s cm)"), *Row.Prefab, *Mean.ToString()));
				}
			}
		}

		void Compare()
		{
			const UKspEffectsView* View = Subsystem->GetEffects();
			if (!View || !View->GetLibrary())
			{
				Fail(TEXT("no effects view or no particle library"));
				return;
			}
			FKspFxFrame Fx;
			Subsystem->GetSim()->ReadFx(Fx);
			TSet<uint64> Seen, SeenPrefab;
			for (const FKspFxLegacy& Row : Fx.Legacy)
			{
				if ((Row.Flags & KspFxLegacyFlag::Detached) || !(Row.Flags & KspFxLegacyFlag::Resolved))
				{
					continue;
				}
				const uint64 Key = UKspEffectsView::KeyOf(Row.PartId, Row.ObjectId);
				Seen.Add(Key);
				++Rows;
				const FKspLegacySystem* System = View->LegacySystems().Find(Key);
				if (!System || !System->Def || System->Def->Prefab != Row.Prefab || System->Def->Path != Row.ObjectPath)
				{
					Fail(FString::Printf(TEXT("no system for %s '%s' of part %u"), *Row.Prefab, *Row.ObjectPath, Row.PartId));
					continue;
				}
				if (System->Def->bLight)
				{
					++Lights;
					const UPointLightComponent* Light = System->Light.Get();
					const bool bOn = (Row.Flags & KspFxLegacyFlag::Enabled) && Row.Intensity > 0.0f && !(Row.Flags & KspFxLegacyFlag::NodeHidden);
					LightsOn += bOn ? 1 : 0;
					// a light value of 1: pi lux under the game's light (UKspSceneLight), 10 without it
					const float Unit = Subsystem->GetSceneLight() && Subsystem->GetSceneLight()->Last().IsSet() ? UE_PI : 10.0f;
					if (!Light || Light->IsVisible() != bOn || (bOn && FMath::Abs(Light->Intensity - Row.Intensity * Unit) > 1e-4f) ||
						FMath::Abs(Light->AttenuationRadius - System->Def->LightRange * 100.0f) > 1e-3f)
					{
						Fail(FString::Printf(TEXT("light %s of part %u differs from core"), *Row.Prefab, Row.PartId));
					}
				}
				if (System->Def->bSystem)
				{
					CheckSystem(Row, *System);
				}
			}
			for (const FKspFxEmitter& E : Fx.Emitters)
			{
				if (E.Flags & KspFxEmitterFlag::Prefab)
				{
					const uint64 Key = UKspEffectsView::KeyOf(E.PartId, E.Id);
					if (View->PrefabSystems().Find(Key))
					{
						SeenPrefab.Add(Key);
					}
				}
			}
			// nothing is kept that core no longer lists
			if (View->LegacySystems().Num() != Seen.Num() || View->PrefabSystems().Num() != SeenPrefab.Num())
			{
				Fail(FString::Printf(TEXT("%d systems for %d rows, %d prefab systems for %d"), View->LegacySystems().Num(), Seen.Num(),
					View->PrefabSystems().Num(), SeenPrefab.Num()));
			}
			MostSystems = FMath::Max(MostSystems, Seen.Num() + SeenPrefab.Num());
			for (const uint64 Key : Last)
			{
				SystemsGone += Seen.Contains(Key) ? 0 : 1;
			}
			Last = MoveTemp(Seen);
		}

		bool RunTo(int32 End, TFunctionRef<void()> After = [] {})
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
				After();
				++Frame;
			}
			return true;
		}

		int32 LiveParticles() const
		{
			int32 Count = 0;
			for (const TPair<uint64, FKspLegacySystem>& Pair : Subsystem->GetEffects()->LegacySystems())
			{
				Count += Pair.Value.Sim.Particles.Num();
			}
			return Count;
		}

		/** Components of the effects registered in the test world. */
		int32 Components() const
		{
			int32 Count = 0;
			for (TObjectIterator<UActorComponent> It; It; ++It)
			{
				if (It->GetWorld() == World.World && It->IsRegistered() && It->GetOwner() && It->GetOwner()->GetRootComponent() &&
					It->GetOwner()->GetRootComponent()->GetName() == TEXT("Effects"))
				{
					++Count;
				}
			}
			return Count;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsLegacyTest, "KspUe5.Effects.Legacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsLegacyTest::RunTest(const FString& Parameters)
{
	if (!FPaths::FileExists(ParticlesFile()))
	{
		AddInfo(TEXT("skipped: no ue5/GameAssets/fx/particles.json"));
		return true;
	}
	// part models and sounds of the mirror are empty files
	AddExpectedMessage(TEXT("effects: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	FLegacyFlight Flight(*this);
	if (!Flight.Start(TEXT("effects_legacy")))
	{
		return false;
	}
	Flight.Tap(EKeys::Z, 100);
	Flight.Tap(EKeys::T, 100);
	Flight.Tap(EKeys::SpaceBar, 100);
	// climb, stop, restart, then stage through the boosters and the core
	Flight.Tap(EKeys::X, 900);
	Flight.Tap(EKeys::Z, 1300);  // 400 frames after the cut: the longest smoke trail particle lives 7 s
	for (const int32 At : { 1800, 2000, 2200, 2400 })
	{
		Flight.Tap(EKeys::SpaceBar, At);
	}
	int32 AtStop = 0, Quiet = -1, Restarted = 0;
	if (!Flight.RunTo(2600, [&Flight, &AtStop, &Quiet, &Restarted]
		{
			if (Flight.Frame == 899)
			{
				AtStop = Flight.LiveParticles();
			}
			if (Flight.Frame == 1299)
			{
				Quiet = Flight.LiveParticles();
				for (const TPair<uint64, FKspLegacySystem>& Pair : Flight.Subsystem->GetEffects()->LegacySystems())
				{
					if (!Pair.Value.Sim.Particles.IsEmpty())
					{
						Flight.T.AddInfo(FString::Printf(TEXT("after the cut: %s part %u, %d particles, emitting %d, life %g..%g written %d"),
							*Pair.Value.Def->Prefab, Pair.Value.PartId, Pair.Value.Sim.Particles.Num(), int(Pair.Value.bEmitting), Pair.Value.Step.LifetimeMin,
							Pair.Value.Step.LifetimeMax, int(Pair.Value.Step.bSizes)));
					}
				}
			}
			if (Flight.Frame == 1500)
			{
				Restarted = Flight.LiveParticles();
			}
		}))
	{
		return false;
	}
	const FKspEffectsCost Cost = Flight.Subsystem->GetEffects()->GetCost();
	AddInfo(FString::Printf(TEXT("%lld row comparisons, %lld emitting, %lld new particles checked, %lld rate x lifetime checks, %lld node positions, ")
		TEXT("%lld light rows (%lld on), %lld flame and %lld trail direction checks (longest mean trail %.0f m), most particles %d in one system, ")
		TEXT("most systems %d, %d systems gone, stop %d -> %d -> restart %d, %lld mismatches; prefabs emitting: %s"),
		Flight.Rows, Flight.Emitting, Flight.Born, Flight.CountChecks, Flight.Positions, Flight.Lights, Flight.LightsOn, Flight.Flames,
		Flight.TrailChecks, Flight.MostTrailMetres, Flight.MostParticles, Flight.MostSystems, Flight.SystemsGone, AtStop, Quiet, Restarted,
		Flight.Errors, *FString::Join(Flight.PrefabsEmitting.Array(), TEXT(", "))));
	AddInfo(FString::Printf(TEXT("cost over %lld frames: simulation %.3f ms, mesh building %.3f ms per frame"), Cost.Frames,
		Cost.TotalSimulateMs / FMath::Max<int64>(1, Cost.Frames), Cost.TotalDrawMs / FMath::Max<int64>(1, Cost.Frames)));
	AddInfo(FString::Printf(TEXT("%lld particles checked against their birthplace, the farthest %.0f m behind its emitter"), Flight.StayChecks, Flight.FarthestFlown));
	TestTrue(TEXT("trails were left behind"), Flight.StayChecks > 100000 && Flight.FarthestFlown > 200.0);
	TestEqual(TEXT("mismatches between the systems and core"), Flight.Errors, int64(0));
	TestTrue(TEXT("flames and trails emitted"), Flight.Flames > 0 && Flight.TrailChecks > 0 && Flight.CountChecks > 0 && Flight.Born > 0);
	TestTrue(TEXT("stopped engines' particles die and come back"), AtStop > 0 && Quiet == 0 && Restarted > 0);

	// a reload of the scene: everything of the old one goes, the new one builds its own, no component stays behind
	const int32 Before = Flight.Components();
	Flight.Subsystem->StopSim();
	const int32 AfterStop = Flight.Components();
	const FKspGameConfig Config = FKspGame::GetConfig();
	Flight.Keys.Reset();
	Flight.Frame = 0;
	Flight.Last.Reset();
	Flight.Windows.Reset();
	if (!Flight.Launch(Config, TEXT("effects_legacy")))
	{
		return false;
	}
	Flight.Tap(EKeys::Z, 50);
	Flight.Tap(EKeys::SpaceBar, 50);
	if (!Flight.RunTo(300))
	{
		return false;
	}
	const int32 Again = Flight.Components();
	AddInfo(FString::Printf(TEXT("effect components: %d in flight, %d after StopSim, %d in the reloaded flight with %d systems, %d particles"), Before,
		AfterStop, Again, Flight.Subsystem->GetEffects()->LegacySystems().Num(), Flight.LiveParticles()));
	TestEqual(TEXT("no effect component survives the sim"), AfterStop, 0);
	TestTrue(TEXT("the reloaded flight draws again"), Again > 0 && Flight.LiveParticles() > 0);
	TestEqual(TEXT("mismatches after the reload"), Flight.Errors, int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspEffectsCurvesTest, "KspUe5.Effects.Curves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspEffectsCurvesTest::RunTest(const FString& Parameters)
{
	// synthetic: the Hermite segment (0,0) slope 0 -> (1,1) slope 0 is 3u^2 - 2u^3; a stepped key holds its value
	FKspPsCurve Curve;
	Curve.Keys = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f, std::numeric_limits<float>::infinity() }, { 2.0f, 3.0f, 0.0f, 0.0f } };
	TestEqual(TEXT("before the first key"), Curve.Evaluate(-1.0f), 0.0f);
	TestEqual(TEXT("quarter"), Curve.Evaluate(0.25f), 0.15625f);
	TestEqual(TEXT("stepped"), Curve.Evaluate(1.5f), 1.0f);
	TestEqual(TEXT("after the last key"), Curve.Evaluate(5.0f), 3.0f);
	FKspPsMinMaxCurve Constants;
	Constants.Mode = 3;
	Constants.MinScalar = 2.0f;
	Constants.Scalar = 6.0f;
	TestEqual(TEXT("two constants"), Constants.Evaluate(0.5f, 0.25f), 3.0f);
	FKspPsMinMaxCurve Scaled;
	Scaled.Mode = 1;
	Scaled.Scalar = 4.0f;
	Scaled.Max = Curve;
	TestEqual(TEXT("curve times scalar"), Scaled.Evaluate(0.25f, 0.9f), 0.625f);
	FKspPsGradient Gradient;
	Gradient.Colors = { { 0.0f, FLinearColor(1, 0, 0) }, { 1.0f, FLinearColor(0, 1, 0) } };
	Gradient.Alphas = { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };
	TestTrue(TEXT("gradient blends"), Gradient.Evaluate(0.25f).Equals(FLinearColor(0.75f, 0.25f, 0.0f, 0.5f)));
	Gradient.Mode = 1;
	TestTrue(TEXT("fixed gradient takes the next key"), Gradient.Evaluate(0.25f).Equals(FLinearColor(0, 1, 0, 1)));

	if (!FPaths::FileExists(ParticlesFile()))
	{
		AddInfo(TEXT("skipped the prefab values: no ue5/GameAssets/fx/particles.json"));
		return true;
	}
	FKspParticleLibrary Library;
	FString Error;
	if (!TestTrue(TEXT("particles.json reads"), Library.Load(ParticlesFile(), Error)))
	{
		return false;
	}
	// computed from the prefab data by ue5/Tools/shuriken_reference.py, which shares no code with KspShuriken.cpp
	struct FValue { const TCHAR* Prefab; const TCHAR* Module; const TCHAR* Name; float Time, Random, Value; };
	const FValue Values[] = {
		{ TEXT("fx_exhaustFlame_blue"), TEXT("SizeModule"), TEXT("curve"), 0.0f, 0.0f, 1.0f },
		{ TEXT("fx_exhaustFlame_blue"), TEXT("SizeModule"), TEXT("curve"), 0.13f, 0.25f, 0.872913381f },
		{ TEXT("fx_exhaustFlame_blue"), TEXT("SizeModule"), TEXT("curve"), 0.5f, 0.5f, 0.511205308f },
		{ TEXT("fx_exhaustFlame_blue"), TEXT("SizeModule"), TEXT("curve"), 0.87f, 0.75f, 0.149497235f },
		{ TEXT("fx_exhaustFlame_blue"), TEXT("SizeModule"), TEXT("curve"), 1.0f, 1.0f, 0.0224106163f },
		{ TEXT("fx_smokeTrail_light"), TEXT("SizeModule"), TEXT("curve"), 0.0f, 0.0f, 1.0f },
		{ TEXT("fx_smokeTrail_light"), TEXT("SizeModule"), TEXT("curve"), 0.13f, 0.25f, 1.47435911f },
		{ TEXT("fx_smokeTrail_light"), TEXT("SizeModule"), TEXT("curve"), 0.5f, 0.5f, 2.82445812f },
		{ TEXT("fx_smokeTrail_light"), TEXT("SizeModule"), TEXT("curve"), 0.87f, 0.75f, 4.17455713f },
		{ TEXT("fx_smokeTrail_light"), TEXT("SizeModule"), TEXT("curve"), 1.0f, 1.0f, 4.64891624f },
		{ TEXT("fx_smokeTrail_light"), TEXT("InitialModule"), TEXT("startSize"), 0.0f, 0.0f, 3.0f },
		{ TEXT("fx_smokeTrail_light"), TEXT("InitialModule"), TEXT("startSize"), 0.13f, 0.25f, 3.25f },
		{ TEXT("fx_smokeTrail_light"), TEXT("InitialModule"), TEXT("startSize"), 0.5f, 0.5f, 3.5f },
		{ TEXT("fx_smokeTrail_light"), TEXT("InitialModule"), TEXT("startSize"), 0.87f, 0.75f, 3.75f },
		{ TEXT("fx_smokeTrail_light"), TEXT("InitialModule"), TEXT("startSize"), 1.0f, 1.0f, 4.0f },
		{ TEXT("fx_smokeTrail_light"), TEXT("ForceModule"), TEXT("y"), 0.0f, 0.0f, -6.0f },
		{ TEXT("fx_smokeTrail_light"), TEXT("ForceModule"), TEXT("y"), 0.13f, 0.25f, -4.5f },
		{ TEXT("fx_smokeTrail_light"), TEXT("ForceModule"), TEXT("y"), 0.5f, 0.5f, -3.0f },
		{ TEXT("fx_smokeTrail_light"), TEXT("ForceModule"), TEXT("y"), 0.87f, 0.75f, -1.5f },
		{ TEXT("fx_smokeTrail_light"), TEXT("ForceModule"), TEXT("y"), 1.0f, 1.0f, 0.0f },
		{ TEXT("fx_exhaustFlame_yellow"), TEXT("UVModule"), TEXT("frameOverTime"), 0.0f, 0.0f, 0.0f },
		{ TEXT("fx_exhaustFlame_yellow"), TEXT("UVModule"), TEXT("frameOverTime"), 0.13f, 0.25f, 0.129986998f },
		{ TEXT("fx_exhaustFlame_yellow"), TEXT("UVModule"), TEXT("frameOverTime"), 0.5f, 0.5f, 0.499949992f },
		{ TEXT("fx_exhaustFlame_yellow"), TEXT("UVModule"), TEXT("frameOverTime"), 0.87f, 0.75f, 0.869912986f },
		{ TEXT("fx_exhaustFlame_yellow"), TEXT("UVModule"), TEXT("frameOverTime"), 1.0f, 1.0f, 0.999899983f },
		{ TEXT("fx_smokeTrail_medium"), TEXT("RotationModule"), TEXT("curve"), 0.0f, 0.0f, 0.0f },
		{ TEXT("fx_smokeTrail_medium"), TEXT("RotationModule"), TEXT("curve"), 0.13f, 0.25f, 0.218166158f },
		{ TEXT("fx_smokeTrail_medium"), TEXT("RotationModule"), TEXT("curve"), 0.5f, 0.5f, 0.436332315f },
		{ TEXT("fx_smokeTrail_medium"), TEXT("RotationModule"), TEXT("curve"), 0.87f, 0.75f, 0.654498473f },
		{ TEXT("fx_smokeTrail_medium"), TEXT("RotationModule"), TEXT("curve"), 1.0f, 1.0f, 0.87266463f },
	};
	int32 Checked = 0;
	for (const FValue& V : Values)
	{
		const FKspParticleDef* Def = Library.Find(V.Prefab, TEXT(""));
		if (!TestNotNull(V.Prefab, Def))
		{
			continue;
		}
		const FString Module = V.Module, Name = V.Name;
		const FKspPsMinMaxCurve* C = Module == TEXT("SizeModule") ? &Def->Size : Module == TEXT("InitialModule") ? &Def->StartSize
			: Module == TEXT("ForceModule") ? &Def->ForceY : Module == TEXT("UVModule") ? &Def->FrameOverTime : &Def->Rotation;
		TestTrue(FString::Printf(TEXT("%s %s %s at %g"), V.Prefab, V.Module, V.Name, V.Time),
			FMath::Abs(C->Evaluate(V.Time, V.Random) - V.Value) <= 1e-5f * FMath::Max(1.0f, FMath::Abs(V.Value)));
		++Checked;
	}
	struct FColour { const TCHAR* Prefab; float Time, R, G, B, A; };
	const FColour Colours[] = {
		{ TEXT("fx_exhaustFlame_blue"), 0.0f, 0.752941191f, 0.815686285f, 1.0f, 0.0f },
		{ TEXT("fx_exhaustFlame_blue"), 0.02f, 0.736941436f, 0.805019782f, 1.0f, 0.0822780605f },
		{ TEXT("fx_exhaustFlame_blue"), 0.3f, 0.545883026f, 0.678431751f, 1.0f, 0.415791521f },
		{ TEXT("fx_exhaustFlame_blue"), 0.6f, 0.508235599f, 0.654902221f, 1.0f, 0.377255723f },
		{ TEXT("fx_exhaustFlame_blue"), 0.93f, 0.369881623f, 0.538666053f, 0.95764681f, 0.122665397f },
		{ TEXT("fx_exhaustFlame_blue"), 1.0f, 0.321568638f, 0.498039216f, 0.941176474f, 0.0392156877f },
		{ TEXT("fx_smokeTrail_light"), 0.0f, 0.866666675f, 0.941176474f, 1.0f, 0.0f },
		{ TEXT("fx_smokeTrail_light"), 0.02f, 0.877333178f, 0.945882284f, 1.0f, 0.0422196179f },
		{ TEXT("fx_smokeTrail_light"), 0.3f, 1.0f, 1.0f, 1.0f, 0.137538287f },
		{ TEXT("fx_smokeTrail_light"), 0.6f, 1.0f, 1.0f, 1.0f, 0.0392156877f },
		{ TEXT("fx_smokeTrail_light"), 0.93f, 1.0f, 1.0f, 1.0f, 0.010980225f },
		{ TEXT("fx_smokeTrail_light"), 1.0f, 1.0f, 1.0f, 1.0f, 0.0f },
		{ TEXT("fx_exhaustFlame_yellow"), 0.0f, 1.0f, 1.0f, 1.0f, 1.0f },
		{ TEXT("fx_exhaustFlame_yellow"), 0.02f, 1.0f, 0.997555556f, 0.969111111f, 1.0f },
		{ TEXT("fx_exhaustFlame_yellow"), 0.3f, 1.0f, 0.963333336f, 0.536666669f, 1.0f },
		{ TEXT("fx_exhaustFlame_yellow"), 0.6f, 1.0f, 0.482352942f, 0.0f, 0.454901963f },
		{ TEXT("fx_exhaustFlame_yellow"), 0.93f, 0.803725491f, 0.259215693f, 0.0425490197f, 0.0156868736f },
		{ TEXT("fx_exhaustFlame_yellow"), 1.0f, 1.0f, 0.333333343f, 0.0f, 0.0f },
	};
	for (const FColour& V : Colours)
	{
		const FKspParticleDef* Def = Library.Find(V.Prefab, TEXT(""));
		if (!TestNotNull(V.Prefab, Def))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s colour over lifetime at %g"), V.Prefab, V.Time),
			Def->Color.Evaluate(V.Time, 0.5f).Equals(FLinearColor(V.R, V.G, V.B, V.A), 1e-5f));
		++Checked;
	}
	AddInfo(FString::Printf(TEXT("%d prefab values against ue5/Tools/shuriken_reference.py"), Checked));
	return true;
}

#endif
