// WP-UE-65: reentry flames, transonic vapour, the engines' ground effect. State against core, on and off, frame cost, pictures.
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "KspAirFxView.h"
#include "KspCamera.h"
#include "KspDebug.h"
#include "KspEffectsView.h"
#include "KspFx.h"
#include "KspFxAir.h"
#include "KspInputDevice.h"
#include "KspPartModel.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestShot.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace KspAirFxTest
{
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
			FKspGame::Shutdown();   // the next test brings its own saves folder
		}

		const FKspSim& Sim() const { return *Shell->GetSim(); }

		bool Start(const TCHAR* Save, const TCHAR* CraftName)
		{
			FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
			Config.SavesDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ksp"), Save, TEXT("saves")));
			Config.GuidSeed = 4242;
			IFileManager::Get().DeleteDirectory(*Config.SavesDir, false, true);   // no save of an earlier run
			const FString Craft = FPaths::Combine(Config.GameRoot, TEXT("Ships"), TEXT("VAB"), CraftName);
			if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config))
			{
				FKspGame::Shutdown();
			}
			FString Error;
			if (!FPaths::FileExists(Craft) || !Shell->StartSandboxFlight(Config, Save, Craft, TEXT("LaunchPad"), Error))
			{
				T.AddError(FString::Printf(TEXT("cannot fly %s: %s (a game copy is needed: -KspGameRoot)"), *Craft, *Error));
				return false;
			}
			Shell->FixedFrameDt = 0.02;
			Shell->PresentOverride = true;
			Shell->InputSource = [this](FKspInputFrame& Input)
			{
				Shell->GetInputDevice()->TakeFrame(Input, FIntPoint(1280, 720), FVector2D::ZeroVector, true, false, float(Clock));
				return true;
			};
			Step(150);
			return T.TestNotNull(TEXT("the sim runs"), Shell->GetSim()) && T.TestNotNull(TEXT("the air effects view"), Shell->GetAirFx());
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

		/** Full throttle, SAS and the first stage. The space bar does nothing until the flight takes staging, so it is pressed until an engine sounds. */
		bool Ignite()
		{
			Tap(EKeys::Z);
			Tap(EKeys::T);
			for (int32 Try = 0; Try < 20; ++Try)
			{
				Tap(EKeys::SpaceBar);
				Step(5);
				FKspFxFrame Fx;
				Sim().ReadFx(Fx);
				if (Fx.Audio.ContainsByPredicate([](const FKspFxAudio& A) { return (A.Flags & KspFxAudioFlag::Playing) != 0; }))
				{
					T.AddInfo(FString::Printf(TEXT("ignition after %d press(es)"), Try + 1));
					return true;
				}
			}
			const FKspVesselState* Active = Sim().ActiveVessel();
			T.AddError(FString::Printf(TEXT("no engine started: paused %d, situation %d, altitude %.1f, UT %.2f, warp %.0f"), Sim().FrameState().bPaused,
				Active ? Active->Situation : -1, Active ? Active->Altitude : 0.0, Sim().FrameState().Ut, Sim().FrameState().WarpRate));
			return false;
		}

		bool Console(const FString& Line)
		{
			const FKspConsoleReply Reply = FKspDebug::Execute(*Shell->MutableSim(), Line);
			return T.TestEqual(Line + TEXT(": ") + Reply.Text, Reply.Status, int32(KspConsoleStatus::Ok));
		}

		FKspAirFx Air() const
		{
			FKspAirFx Out;
			Sim().ReadAirFx(Out);
			return Out;
		}

		/** The middle and size of the active vessel's part positions, world. */
		FBox Box() const
		{
			FBox B(ForceInit);
			const FKspVesselState* Active = Sim().ActiveVessel();
			for (const FKspPartState& Part : Sim().Parts())
			{
				if (Active && Part.VesselId == Active->Id)
				{
					B += Shell->GetAnchor().ToWorld(Part.Position);
				}
			}
			return B;
		}

		FVector Up() const
		{
			for (const FKspBodyState& Body : Sim().Bodies())
			{
				if (Body.Flags & KspBodyFlag::Dominant)
				{
					return (Box().GetCenter() - Shell->GetAnchor().ToWorld(Body.Position)).GetSafeNormal();
				}
			}
			return FVector::UpVector;
		}

		/** Seen from `Away` (unit) at `Metres` from `At`. */
		TArray<FLinearColor> Picture(const TCHAR* Name, const FVector& At, const FVector& Away, double Metres)
		{
			if (!FApp::CanEverRender())
			{
				return TArray<FLinearColor>();
			}
			if (!Shot)
			{
				Shot = MakeUnique<FKspShot>(World.World);
			}
			const FVector From = At + Away.GetSafeNormal() * Metres * 100.0;
			const FRotator Facing = FRotationMatrix::MakeFromXZ(At - From, Up()).Rotator();
			USceneCaptureComponent::UpdateDeferredCaptures(World.World->Scene);   // the flames' depth picture
			const TArray<FLinearColor> Pixels = Shot->Take(World.World, From, Facing, 40.0);
			Shot->SavePng(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Shots"), TEXT("wpue65"), FString(Name) + TEXT(".png")));
			return Pixels;
		}

		static int32 Differing(const TArray<FLinearColor>& A, const TArray<FLinearColor>& B)
		{
			int32 Count = 0;
			for (int32 I = 0; I < A.Num() && I < B.Num(); ++I)
			{
				if (FMath::Abs(A[I].R - B[I].R) + FMath::Abs(A[I].G - B[I].G) + FMath::Abs(A[I].B - B[I].B) > 0.02f)
				{
					++Count;
				}
			}
			return Count;
		}
	};

	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAirFxReentryTest, "KspUe5.AirFx.Reentry", KspAirFxTest::Flags)
bool FKspAirFxReentryTest::RunTest(const FString& Parameters)
{
	KspAirFxTest::FFlight F(*this);
	if (!F.Start(TEXT("airfx_reentry"), TEXT("Jumping Flea.craft")))
	{
		return false;
	}
	const UKspAirFxView& View = *F.Shell->GetAirFx();
	TestEqual(TEXT("no flames on the pad"), View.GetFlameMeshes(), 0);
	TestFalse(TEXT("no glow on the pad"), View.IsLightOn());
	const double IdleMs = View.GetUpdateMs();

	if (!F.Console(TEXT("/setorbit Kerbin 660000 0.05 0 0 0 0 force")))
	{
		return false;
	}
	for (int32 I = 0; I < 8; ++I)
	{
		F.Step(25);
		if (const FKspVesselState* Now = F.Sim().ActiveVessel())
		{
			AddInfo(FString::Printf(TEXT("after setorbit %d: altitude %.0f m, surface speed %.0f m/s, Mach %.2f, situation %d, flags %u, air %u %.3f"), (I + 1) * 25,
				Now->Altitude, Now->SurfaceSpeed, Now->Mach, Now->Situation, Now->Flags, F.Air().Flags, F.Air().FxScalar));
		}
	}
	const FKspAirFx Air = F.Air();
	AddInfo(FString::Printf(TEXT("flags %u, FxScalar %.3f, state %.3f, lod %d, length %.2f m, intensity %.3f, light %.2f"), Air.Flags, Air.FxScalar, Air.State,
		Air.ShaderLod, Air.Length, Air.Intensity, Air.LightIntensity));
	TestTrue(TEXT("core shows flames"), (Air.Flags & KspAirFxFlag::Flames) != 0);
	TestTrue(TEXT("reentry, not vapour"), Air.State > 0.99f);
	TestTrue(TEXT("flames on the ship's meshes"), View.GetFlameMeshes() > 0);
	TestEqual(TEXT("one instance per pass"), View.GetCopies(), (Air.ShaderLod <= 0 ? 20 : Air.ShaderLod == 1 ? 10 : 5) - 1);
	TestEqual(TEXT("the view holds core's frame"), View.GetLast().Intensity, Air.Intensity);
	TestEqual(TEXT("the view holds core's length"), View.GetLast().Length, Air.Length);

	// AerodynamicsFX.airspeedNoise, through the effects view's voices
	bool bNoise = false;
	if (const UKspEffectsView* Effects = F.Shell->GetEffects())
	{
		for (const TPair<uint64, FKspVoice>& Voice : Effects->Voices())
		{
			if (Voice.Value.State.Clip == TEXT("reentry_burn"))
			{
				bNoise = Voice.Value.bPlaying && Voice.Value.Component.IsValid() && Voice.Value.AppliedVolume == Air.Volume;
			}
		}
	}
	TestTrue(TEXT("the airspeed noise plays at core's volume"), bNoise);
	const FVector At = F.Box().GetCenter();
	const FVector Flow = Air.Flow;
	const FVector Side = FVector::CrossProduct(Flow, F.Up()).GetSafeNormal();
	F.Picture(TEXT("reentry_side"), At, Side, 22.0);
	F.Picture(TEXT("reentry_behind"), At, (Flow + F.Up() * 0.25).GetSafeNormal(), 22.0);
	F.Picture(TEXT("reentry_front"), At, (-Flow + Side * 0.6).GetSafeNormal(), 22.0);
	IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.AeroFxDepth"))->Set(0);
	F.Step(2);
	F.Picture(TEXT("reentry_side_nodepth"), F.Box().GetCenter(), Side, 22.0);
	IConsoleManager::Get().FindConsoleVariable(TEXT("ksp.AeroFxDepth"))->Set(1);

	// frame cost: the view's own work and the time to draw the same picture with and without the copies
	double OnMs = 0.0;
	for (int32 I = 0; I < 60; ++I)
	{
		F.Step();
		OnMs += View.GetUpdateMs();
	}
	// the ship has flown on by kilometres since `At` was taken: the pictures with and without are of one instant, about where it is now
	const FVector Now = F.Box().GetCenter();
	const FVector Abeam = FVector::CrossProduct(F.Air().Flow, F.Up()).GetSafeNormal();
	const auto Draw = [&F, &Now, &Abeam]()
	{
		if (!F.Shot)
		{
			return 0.0;
		}
		F.Shot->Take(F.World.World, Now + Abeam * 2200.0, (-Abeam).Rotation(), 40.0);
		const double Before = FPlatformTime::Seconds();
		for (int32 I = 0; I < 40; ++I)
		{
			F.Shot->Take(F.World.World, Now + Abeam * 2200.0, (-Abeam).Rotation(), 40.0);
		}
		return (FPlatformTime::Seconds() - Before) / 40.0 * 1000.0;
	};
	const double DrawOn = Draw();
	const TArray<FLinearColor> With = F.Picture(TEXT("reentry_day_on"), Now, Abeam, 22.0);
	// effect off: the copies and the glow light
	TArray<USceneComponent*> Effect;
	for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
	{
		if (It->GetWorld() == F.World.World && It->IsVisible())
		{
			Effect.Add(*It);
		}
	}
	const int32 Copies = Effect.Num();
	for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
	{
		if (It->GetWorld() == F.World.World && It->IsVisible() && It->LightingChannels.bChannel1 && !It->LightingChannels.bChannel0)
		{
			Effect.Add(*It);
		}
	}
	TestEqual(TEXT("one glow light"), Effect.Num() - Copies, 1);
	for (USceneComponent* Component : Effect)
	{
		Component->SetVisibility(false);
	}
	const double DrawOff = Draw();
	const TArray<FLinearColor> Without = F.Picture(TEXT("reentry_day_off"), Now, Abeam, 22.0);
	// and without the ship: what differs from the picture before is the ship as the sun lights it
	TArray<USceneComponent*> Ship;
	for (const FKspPartState& Part : F.Sim().Parts())
	{
		if (const FKspPartInstance* Instance = F.Shell->GetPartInstance(Part.Id))
		{
			for (const TWeakObjectPtr<USceneComponent>& Node : Instance->Nodes)
			{
				if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Node.Get()); Mesh && Mesh->IsVisible())
				{
					Ship.Add(Mesh);
					Mesh->SetVisibility(false);
				}
			}
		}
	}
	const TArray<FLinearColor> Sky = F.Picture(TEXT("reentry_day_noship"), Now, Abeam, 22.0);
	for (USceneComponent* Component : Ship)
	{
		Component->SetVisibility(true);
	}
	for (USceneComponent* Component : Effect)
	{
		Component->SetVisibility(true);
	}
	AddInfo(FString::Printf(TEXT("view update %.3f ms with flames, %.3f ms without; drawing a picture %.2f ms with, %.2f ms without the copies (%d)"),
		OnMs / 60.0, IdleMs, DrawOn, DrawOff, Copies));
	if (With.Num())
	{
		const int32 Flames = KspAirFxTest::FFlight::Differing(With, Without);
		const int32 Seen = KspAirFxTest::FFlight::Differing(Without, Sky);
		AddInfo(FString::Printf(TEXT("%d pixels differ with the flames, %d with the ship and no effect"), Flames, Seen));
		TestTrue(TEXT("the flames are in the picture"), Flames > 2000);
		TestTrue(TEXT("the ship is seen with the effect off"), Seen > 2000);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAirFxGroundTest, "KspUe5.AirFx.Ground", KspAirFxTest::Flags)
bool FKspAirFxGroundTest::RunTest(const FString& Parameters)
{
	KspAirFxTest::FFlight F(*this);
	if (!F.Start(TEXT("airfx_ground"), TEXT("Kerbal X.craft")))
	{
		return false;
	}
	const UKspAirFxView& View = *F.Shell->GetAirFx();
	TestTrue(TEXT("the extraction is there (Tools/extract_air_fx.py)"), View.HasParticleData());
	TestEqual(TEXT("no ground effect without thrust"), View.GetSurfaceSystems(), 0);
	F.Ignite();
	F.Step(60);
	const FKspAirFx Air = F.Air();
	int32 Playing = 0;
	for (const FKspAirPad& Pad : Air.Pads)
	{
		Playing += (Pad.Flags & KspAirFxFlag::Playing) != 0;
		AddInfo(FString::Printf(TEXT("pad receiver %d: flags %u, scale %.2f, start alpha %.2f"), Pad.Receiver, Pad.Flags, Pad.FxScale, Pad.StartAlpha));
	}
	AddInfo(FString::Printf(TEXT("pad: %d surface instance(s), %d pad receiver(s) (%d playing), %d particle systems"), Air.Surfaces.Num(), Air.Pads.Num(), Playing,
		View.GetSurfaceSystems()));
	if (const UKspEffectsView* Effects = F.Shell->GetEffects())
	{
		for (const TPair<uint64, FKspLegacySystem>& Guest : Effects->GuestSystems())
		{
			const FKspShurikenSystem& System = Guest.Value.Sim;
			const int32 Count = System.Particles.Num();
			AddInfo(FString::Printf(TEXT("guest %u/%u: %d particle(s), emitter %.1f m from the ship, first particle %s, size %.1f, alpha %.3f"), Guest.Value.PartId,
				Guest.Value.Id, Count, FVector::Dist(Guest.Value.Location, F.Box().GetCenter()) / 100.0,
				Count ? *System.Particles[0].Position.ToString() : TEXT("-"), Count ? System.Particles[0].Size : 0.0f,
				Count ? System.Particles[0].Color.A : 0.0f));
			// LaunchPadFX's systems are simulated in their own space: where the oldest particle and the emitter are over the pad
			const FVector Up = F.Up();
			FVector Mean = FVector::ZeroVector;
			for (const FKspShurikenParticle& Particle : System.Particles)
			{
				Mean += Guest.Value.Rotation.RotateVector(FKspAxis::PositionToUe(Particle.Position)) / Count;
			}
			const FVector Emitter = Guest.Value.Location - F.Box().GetCenter();
			AddInfo(FString::Printf(TEXT("guest %u/%u: the emitter %.1f m over the middle of the ship, the particles' mean %.1f m further up and %.1f m aside"),
				Guest.Value.PartId, Guest.Value.Id, FVector::DotProduct(Emitter, Up) / 100.0, FVector::DotProduct(Mean, Up) / 100.0,
				(Mean - Up * FVector::DotProduct(Mean, Up)).Size() / 100.0));
		}
	}
	TestTrue(TEXT("the engines hit something over the pad"), Air.Surfaces.Num() > 0 || Playing > 0);
	TestTrue(TEXT("its particle systems run"), View.GetSurfaceSystems() > 0);
	const FVector Up = F.Up();
	const FVector Side = FVector::CrossProduct(Up, FVector::ForwardVector).GetSafeNormal();
	F.Picture(TEXT("pad"), F.Box().GetCenter() - Up * 500.0, (Side + Up * 0.3).GetSafeNormal(), 110.0);

	return true;
}

// the Kerbal X stood upright over a place before its engines are lit
static bool KspAirFxOverPlace(FAutomationTestBase& T, const TCHAR* Name, const TCHAR* Place, int32 Kind)
{
	KspAirFxTest::FFlight F(T);
	if (!F.Start(*FString::Printf(TEXT("airfx_%s"), Name), TEXT("Kerbal X.craft")) || !F.Console(Place))
	{
		return false;
	}
	F.Step(2);
	// the first picture while the rocket is still close to where it was put
	F.Ignite();
	int32 Most = 0;
	for (int32 Picture = 0; Picture < 2; ++Picture)
	{
		F.Step(Picture ? 30 : 10);
		const FKspAirFx Now = F.Air();
		int32 OfKind = 0;
		float Scale = 0.0f;
		for (const FKspAirSurface& S : Now.Surfaces)
		{
			if (S.Kind == Kind && (S.Flags & KspAirFxFlag::Emitting) != 0)
			{
				++OfKind;
				Scale = FMath::Max(Scale, S.FxScale);
			}
		}
		Most = FMath::Max(Most, OfKind);
		const FKspVesselState* Active = F.Sim().ActiveVessel();
		T.AddInfo(FString::Printf(TEXT("%s: %d surface instance(s), %d emitting of the kind, scale %.2f, %d particle systems, root at %.1f m"), Name,
			Now.Surfaces.Num(), OfKind, Scale, F.Shell->GetAirFx()->GetSurfaceSystems(), Active ? Active->Altitude : 0.0));
		const FVector Up = F.Up();
		const FVector Side = FVector::CrossProduct(Up, FVector::ForwardVector).GetSafeNormal();
		F.Picture(*FString::Printf(TEXT("%s_%d"), Name, Picture), F.Box().GetCenter() - Up * 500.0, (Side + Up * 0.3).GetSafeNormal(), 110.0);
	}
	T.TestTrue(FString::Printf(TEXT("the effect of the %s"), Name), Most > 0);
	// a flight that ends while core still holds a vessel it has just placed leaves the next flight of the process without staging or
	// orbital speed (seen with /setposition; the hold outlives the sim), so it runs on until that is over
	F.Step(200);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAirFxGrassTest, "KspUe5.AirFx.Grass", KspAirFxTest::Flags)
bool FKspAirFxGrassTest::RunTest(const FString& Parameters)
{
	KspAirFxOverPlace(*this, TEXT("grass"), TEXT("/setposition Kerbin -0.02 -74.70 32 90 90 force"), KspAirFxFlag::Terrain);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAirFxWaterTest, "KspUe5.AirFx.Water", KspAirFxTest::Flags)
bool FKspAirFxWaterTest::RunTest(const FString& Parameters)
{
	KspAirFxOverPlace(*this, TEXT("water"), TEXT("/setposition Kerbin -0.10 -74.20 34 90 90 asl force"), KspAirFxFlag::Water);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspAirFxVapourTest, "KspUe5.AirFx.Vapour", KspAirFxTest::Flags)
bool FKspAirFxVapourTest::RunTest(const FString& Parameters)
{
	KspAirFxTest::FFlight F(*this);
	if (!F.Start(TEXT("airfx_vapour"), TEXT("Kerbal X.craft")))
	{
		return false;
	}
	const UKspAirFxView& View = *F.Shell->GetAirFx();
	F.Ignite();
	// the game's intensity grows from nothing at the threshold: a picture where it appears on an ascent, and one well past it
	int32 Shots = 0;
	float Mach = 0.0f;
	const float Wanted[] = { 1.0f };
	for (int32 I = 0; I < 400 && Shots < 1; ++I)
	{
		F.Step(20);
		const FKspVesselState* Active = F.Sim().ActiveVessel();
		if (!Active)
		{
			break;
		}
		Mach = Active->Mach;
		const FKspAirFx Air = F.Air();
		if (Mach >= Wanted[Shots] && (Air.Flags & KspAirFxFlag::Flames) != 0)
		{
			AddInfo(FString::Printf(TEXT("Mach %.2f at %.0f m: FxScalar %.3f, state %.3f, intensity %.3f, length %.2f m, volume %.2f"), Mach, Active->Altitude,
				Air.FxScalar, Air.State, Air.Intensity, Air.Length, Air.Volume));
			TestTrue(TEXT("copies on the ship"), View.GetFlameMeshes() > 0);
			const FVector Side = FVector::CrossProduct(Air.Flow, FVector::ForwardVector).GetSafeNormal();
			F.Picture(*FString::Printf(TEXT("mach_%d"), Shots), F.Box().GetCenter(), Side, 45.0);
			if (Shots == 0)
			{
				TestTrue(TEXT("vapour, not flames"), Air.State < 0.5f);
				TestFalse(TEXT("no glow light in vapour"), View.IsLightOn());
			}
			++Shots;
		}
	}
	if (Shots == 0)
	{
		AddError(FString::Printf(TEXT("no vapour: Mach %.2f at the end"), Mach));
	}
	// fast and low (500 m/s over the ground at 2 km): the air is thick, the game's vapour is at its strongest
	if (!F.Console(TEXT("/setorbit Kerbin 313162 0.92233 0 0 0 3.14159 force")))
	{
		return true;
	}
	for (int32 I = 0; I < 300; ++I)
	{
		F.Step(1);
		if ((F.Air().Flags & KspAirFxFlag::Flames) != 0 && F.Sim().ActiveVessel() && F.Sim().ActiveVessel()->SurfaceSpeed > 100.0f)
		{
			break;
		}
	}
	F.Step(10);
	if (const FKspVesselState* Active = F.Sim().ActiveVessel())
	{
		const FKspAirFx Air = F.Air();
		AddInfo(FString::Printf(TEXT("low and fast: %.0f m/s, Mach %.2f at %.0f m: FxScalar %.3f, state %.3f, intensity %.3f, length %.2f m, volume %.2f, copies on %d meshes"),
			Active->SurfaceSpeed, Active->Mach, Active->Altitude, Air.FxScalar, Air.State, Air.Intensity, Air.Length, Air.Volume, View.GetFlameMeshes()));
		TestTrue(TEXT("strong vapour low and fast"), Air.Intensity > 0.02f && Air.State < 0.5f);
		const FVector Side = FVector::CrossProduct(Air.Flow, F.Up()).GetSafeNormal();
		F.Picture(TEXT("vapour_low"), F.Box().GetCenter(), Side, 75.0);
	}
	F.Step(200);   // as above: the placed vessel is let go before the flight ends
	return true;
}

#endif
