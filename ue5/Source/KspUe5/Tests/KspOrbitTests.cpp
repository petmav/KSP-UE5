// WP-UE-18: the Kerbal X flown from the KSC pad to orbit inside Unreal, headless. Run:
//   Scripts\test.ps1 -Filter KspUe5.Slice.KerbalXToOrbit
// The pilot is the one of ctest capi.kerbalx_orbit (core/tests/capi/kerbalx_pilot.h): it reads the snapshot and the HUD / map view-models and
// acts only through keys, here pressed on FKspInputDevice as key events. The two flights run the same core, so their final state hashes and
// frame counts must be equal. That takes the game's music on both sides: MusicLogic draws from the random generator the asteroids are spawned
// with (MusicLogic.cs:469).
#include "CoreMinimal.h"
#include "KspAudioSubsystem.h"
#include "KspInputDevice.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "KspView.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../../../../core/tests/capi/kerbalx_pilot.h"

namespace
{
	FKey OrbitKey(int Code)
	{
		switch (Code)
		{
		case KX_KEY_SPACE: return EKeys::SpaceBar;
		case KX_KEY_COMMA: return EKeys::Comma;
		case KX_KEY_PERIOD: return EKeys::Period;
		case KX_KEY_A: return EKeys::A;
		case KX_KEY_D: return EKeys::D;
		case KX_KEY_M: return EKeys::M;
		case KX_KEY_S: return EKeys::S;
		case KX_KEY_T: return EKeys::T;
		case KX_KEY_W: return EKeys::W;
		case KX_KEY_X: return EKeys::X;
		case KX_KEY_Z: return EKeys::Z;
		default: return EKeys::Invalid;
		}
	}

	// What the player sees, from the bridge's copies of the snapshot and the views; lengths and vectors back in core's axes and metres.
	bool OrbitObserve(const FKspSim& Sim, FKspHudData& Hud, FKspMapData& Map, kx_obs& Out)
	{
		FMemory::Memzero(Out);
		const FKspVesselState* Vessel = Sim.ActiveVessel();
		if (!Vessel)
		{
			return false;
		}
		Sim.ReadHud(Hud);
		Sim.ReadMap(Map);
		Out.ut = Sim.FrameState().Ut;
		Out.warp_index = Sim.FrameState().WarpIndex;
		Out.part_count = int(Vessel->PartCount);
		const FVector Com = FKspAxis::PositionToUnity(Vessel->Com);
		Out.com[0] = Com.X; Out.com[1] = Com.Y; Out.com[2] = Com.Z;
		const FQuat Rotation = FKspAxis::RotationToUnity(Vessel->RootRotation);
		Out.rotation[0] = Rotation.X; Out.rotation[1] = Rotation.Y; Out.rotation[2] = Rotation.Z; Out.rotation[3] = Rotation.W;
		for (const FKspBodyState& Body : Sim.Bodies())
		{
			if (Body.Id == Sim.FrameState().DominantBodyId)
			{
				Out.body_radius = Body.Radius;
			}
		}
		Out.altitude = Vessel->Altitude;
		Out.surface_speed = Vessel->SurfaceSpeed;
		Out.vertical_speed = Vessel->VerticalSpeed;
		if (Hud.Staging.bValid)
		{
			Out.current_stage = Hud.Staging.CurrentStage;
			if (Hud.Staging.bDeltaVReady && Hud.Staging.Stages.IsValidIndex(Out.current_stage) && Hud.Staging.Stages[Out.current_stage].bHasDeltaV)
			{
				Out.stage_dv = Hud.Staging.Stages[Out.current_stage].DvActual;
				Out.stage_burn = Hud.Staging.Stages[Out.current_stage].BurnTime;
			}
			Out.total_dv_vac = Hud.Staging.TotalDvVac;
		}
		if (Hud.Flight.bValid)
		{
			Out.throttle = Hud.Flight.Throttle;
			Out.sas = Hud.Flight.bSas;
		}
		for (const FKspResourceRow& Row : Hud.Resources)
		{
			if (Row.Name == TEXT("Liquid Fuel"))
			{
				Out.fuel_rate = Row.Rate;
			}
		}
		for (const FKspPatch& Patch : Map.Patches)
		{
			if (!Patch.bFlightPlan && Patch.Index == 0)
			{
				Out.apsides = 1;
				Out.ap_alt = Patch.Ap.Size() - Out.body_radius;   // the map data is in core's metres already
				Out.pe_alt = Patch.Pe.Size() - Out.body_radius;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspSliceKerbalXToOrbitTest, "KspUe5.Slice.KerbalXToOrbit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspSliceKerbalXToOrbitTest::RunTest(const FString& Parameters)
{
	const FString Repo = KspTestPaths::RepoRoot();
	const FString HashFile = FPaths::Combine(KspTestPaths::CoreBuildDir(), TEXT("tests"), TEXT("capi_kerbalx_orbit_work"), TEXT("final.hash"));
	TArray<FString> Expected;
	if (!FFileHelper::LoadFileToStringArray(Expected, *HashFile) || Expected.Num() < 2)
	{
		AddError(FString::Printf(TEXT("no hash file of the ctest twin at %s: run ctest -R capi.kerbalx_orbit in the core build (Scripts\\test.ps1 does)"), *HashFile));
		return false;
	}

	const FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("kerbalx_orbit"));
	const FString Craft = FPaths::Combine(Repo, TEXT("harness"), TEXT("inputs"), TEXT("Ships"), TEXT("VAB"), TEXT("Kerbal X.craft"));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}

	{
		FKspTestWorld TestWorld;
		UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
		if (!TestNotNull(TEXT("the game world has the sim subsystem"), Subsystem))
		{
			return false;
		}
		// the audio map of the ctest twin, whether or not the game's own was extracted; its invented clips need a sound to stand in for them
		UKspAudioSubsystem* Audio = TestWorld.World->GetSubsystem<UKspAudioSubsystem>();
		if (!TestNotNull(TEXT("the game world has the audio subsystem"), Audio))
		{
			return false;
		}
		Audio->MapFile = FPaths::Combine(Repo, TEXT("core"), TEXT("tests"), TEXT("data"), TEXT("wp49b"), TEXT("audio_map.json"));
		FKspClip Silence;
		Silence.SampleRate = 22050;
		Silence.Channels = 1;
		Silence.Pcm.SetNumZeroed(11024);
		Audio->StandInClip = Silence;
		FString Error;
		if (!Subsystem->StartSandboxFlight(Config, TEXT("kerbalx_orbit"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
			return false;
		}
		Subsystem->FixedFrameDt = 0.02;

		kx_pilot Pilot;
		kx_pilot_init(&Pilot);
		kx_keys Keys;
		FMemory::Memzero(Keys);
		int32 FlightFrame = 0;
		Subsystem->InputSource = [&Keys, &FlightFrame, Subsystem](FKspInputFrame& Input)
		{
			if (Subsystem->GetSim()->CurrentScene() != KspScene::Flight)
			{
				return false;
			}
			FKspInputDevice* Device = Subsystem->GetInputDevice();
			for (int32 I = 0; I < Keys.up_count; ++I)
			{
				Device->KeyUp(OrbitKey(Keys.up[I]));
			}
			for (int32 I = 0; I < Keys.down_count; ++I)
			{
				Device->KeyDown(OrbitKey(Keys.down[I]));
			}
			Device->TakeFrame(Input, FIntPoint(1280, 720), FVector2D(0.0, 720.0), true, false, float(FlightFrame) * 0.02f);
			++FlightFrame;
			return true;
		};

		TestWorld.Tick(0.02f);   // core reports the requested FLIGHT scene and the subsystem answers
		const FKspSim* Sim = Subsystem->GetSim();
		if (!TestNotNull(TEXT("the sim runs after the first frame"), Sim))
		{
			return false;
		}
		// as the ctest twin (core/tests/capi/capi_autosave_off.h): a save marks landed debris at the KSC, which then vanishes, and the state hash is another one
		Subsystem->MutableSim()->SubmitCommand(121 /* KSPCORE_CMD_FLIGHT_AUTOSAVE */, 0);

		FKspHudData Hud;
		FKspMapData Map;
		kx_obs Obs;
		FMemory::Memzero(Obs);
		TArray<double> CoreMs[KX_PHASES], TickMs[KX_PHASES];
		int32 PartsMin[KX_PHASES], PartsMax[KX_PHASES];
		for (int32 I = 0; I < KX_PHASES; ++I)
		{
			PartsMin[I] = MAX_int32;
			PartsMax[I] = 0;
		}
		int32 Frames = 0, PreviousParts = 0, LastStagePress = -1000000;
		while (Frames < 120000 && Pilot.phase != KX_DONE && Pilot.phase != KX_FAILED)
		{
			for (int32 I = 0; I < Keys.down_count; ++I)
			{
				if (Keys.down[I] == KX_KEY_SPACE)
				{
					LastStagePress = Frames;
				}
			}
			const double CoreBefore = Subsystem->GetCoreSeconds();
			const double T0 = FPlatformTime::Seconds();
			TestWorld.Tick(0.02f);
			const double Tick = FPlatformTime::Seconds() - T0;
			Sim = Subsystem->GetSim();
			if (!Sim || !OrbitObserve(*Sim, Hud, Map, Obs))
			{
				AddError(FString::Printf(TEXT("no active vessel at frame %d"), Frames));
				break;
			}
			const int32 Phase = Pilot.phase;
			CoreMs[Phase].Add(1000.0 * (Subsystem->GetCoreSeconds() - CoreBefore));
			TickMs[Phase].Add(1000.0 * Tick);
			PartsMin[Phase] = FMath::Min(PartsMin[Phase], Obs.part_count);
			PartsMax[Phase] = FMath::Max(PartsMax[Phase], Obs.part_count);
			if (PreviousParts && Obs.part_count != PreviousParts)
			{
				AddInfo(FString::Printf(TEXT("frame %d: parts %d -> %d, altitude %.0f m, stage %d"), Frames, PreviousParts, Obs.part_count, Obs.altitude,
					Obs.current_stage));
				TestTrue(TEXT("parts are lost only by staging"), Frames - LastStagePress <= 5);
			}
			PreviousParts = Obs.part_count;
			kx_pilot_step(&Pilot, &Obs, &Keys);
			if (Pilot.phase != Phase)
			{
				AddInfo(FString::Printf(TEXT("frame %d: %hs, UT %.1f, altitude %.0f m, Ap %.0f m, Pe %.0f m, parts %d"), Frames,
					kx_phase_name[Pilot.phase], Obs.ut, Obs.altitude, Pilot.ap_alt, Pilot.pe_alt, Obs.part_count));
			}
			++Frames;
		}

		for (int32 I = 0; I < KX_PHASES; ++I)
		{
			const int32 N = CoreMs[I].Num();
			if (!N)
			{
				continue;
			}
			double CoreSum = 0.0, TickSum = 0.0;
			for (int32 J = 0; J < N; ++J)
			{
				CoreSum += CoreMs[I][J];
				TickSum += TickMs[I][J];
			}
			CoreMs[I].Sort();
			TickMs[I].Sort();
			AddInfo(FString::Printf(TEXT("phase %hs: %d frames, parts %d..%d, core %.3f ms/frame mean, worst 1%% from %.3f, max %.3f; world tick %.3f mean, worst 1%% from %.3f"),
				kx_phase_name[I], N, PartsMin[I], PartsMax[I], CoreSum / N, CoreMs[I][N - 1 - N / 100], CoreMs[I][N - 1], TickSum / N, TickMs[I][N - 1 - N / 100]));
		}

		TestEqual(TEXT("the pilot finished its programme"), int32(Pilot.phase), int32(KX_DONE));
		TestTrue(FString::Printf(TEXT("periapsis %.0f m above 70 km"), Obs.pe_alt), Obs.pe_alt > 70000.0);
		TestEqual(TEXT("the game's music ran along, without a warning"), Audio->GetWarningCount(), 0);
		Sim = Subsystem->GetSim();
		if (!TestNotNull(TEXT("the sim ran every frame"), Sim))
		{
			return false;
		}
		const FString Hash = FString::Printf(TEXT("%016llx"), Sim->SnapshotHash());
		AddInfo(FString::Printf(TEXT("state hash through Unreal %s after %d frames, ctest twin %s after %s; Ap %.0f m, Pe %.0f m"), *Hash, Frames,
			*Expected[0], *Expected[1], Obs.ap_alt, Obs.pe_alt));
		TestEqual(TEXT("frame count equals the ctest twin's"), Frames, FCString::Atoi(*Expected[1]));
		TestEqual(TEXT("final state hash equals the ctest twin's"), Hash, Expected[0].TrimStartAndEnd());
		Subsystem->StopSim();
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
