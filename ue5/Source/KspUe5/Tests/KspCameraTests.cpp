// Headless automation test of the camera application (WP-UE-09). Run:
//   Scripts\test.ps1 -Filter KspUe5.Camera
#include "CoreMinimal.h"
#include "KspCamera.h"
#include "KspInputDevice.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTestPaths.h"
#include "KspTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "SceneView.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** The axis map written out again, on core's own values: UE (X, Y, Z) = Unity (Z, X, Y), one unit of core = 100 of Unreal. */
	FVector ExpectedPosition(const double* P) { return FVector(P[2] * 100.0, P[0] * 100.0, P[1] * 100.0); }
	FQuat ExpectedRotation(const double* Q) { return FQuat(Q[2], Q[0], Q[1], Q[3]).GetNormalized(); }

	/** The angle between two rotations, radians (accurate for small angles). */
	double AngleBetween(const FQuat& A, const FQuat& B)
	{
		const FQuat D = A.Inverse() * B;
		return 2.0 * FMath::Atan2(FVector(D.X, D.Y, D.Z).Size(), FMath::Abs(D.W));
	}
}

// The acceptance of DESIGN row WP-UE-09: in every frame of a scripted session the camera component holds core's camera pose, converted,
// within 1e-6 m and 1e-6 rad, and the view Unreal builds from it has core's vertical field of view and near clip. The session goes
// through the input device: V through the flight camera's modes, a right-button drag, the wheel, M into the map, a drag and the wheel
// there, M back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspCameraPoseParityTest, "KspUe5.Camera.PoseParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspCameraPoseParityTest::RunTest(const FString& Parameters)
{
	const FKspGameConfig Config = KspTestPaths::MirrorGameConfig(TEXT("camera"));
	const FString Craft = FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("analysis"), TEXT("physics"), TEXT("craft"), TEXT("PhysProf-M2.craft"));
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	{
		FKspTestWorld TestWorld;
		UKspSimSubsystem* Subsystem = TestWorld.World->GetSubsystem<UKspSimSubsystem>();
		FString Error;
		if (!Subsystem || !Subsystem->StartSandboxFlight(Config, TEXT("camera"), Craft, TEXT("LaunchPad"), Error))
		{
			AddError(FString::Printf(TEXT("StartSandboxFlight failed: %s"), *Error));
			return false;
		}
		Subsystem->FixedFrameDt = 0.02;
		Subsystem->PresentOverride = true;

		// an invalid state leaves the view alone
		{
			AKspCamera* Probe = TestWorld.World->SpawnActor<AKspCamera>();
			Probe->GetKspComponent()->SetWorldLocation(FVector(1.0, 2.0, 3.0));
			TestFalse(TEXT("valid = 0 is not applied"), Probe->Apply(FKspCameraState(), FKspRenderAnchor()));
			TestEqual(TEXT("valid = 0 leaves the pose"), Probe->GetKspComponent()->GetComponentLocation(), FVector(1.0, 2.0, 3.0));
			Probe->Destroy();
		}

		const int32 LastFrame = 420;
		int32 Frame = 0;
		Subsystem->InputSource = [&Frame, Subsystem](FKspInputFrame& Input)
		{
			if (Subsystem->GetSim()->CurrentScene() != KspScene::Flight)
			{
				return false;
			}
			FKspInputDevice* Device = Subsystem->GetInputDevice();
			auto Tap = [Device](const FKey& Key) { Device->KeyDown(Key); Device->KeyUp(Key); };
			if (Frame == 40 || Frame == 80 || Frame == 120 || Frame == 160)
			{
				Tap(EKeys::V);
			}
			if (Frame == 190 || Frame == 330)
			{
				Device->KeyDown(EKeys::RightMouseButton);
			}
			if ((Frame > 190 && Frame < 210) || (Frame > 330 && Frame < 350))
			{
				Device->MouseMoved(FVector2D(4.0, -1.0));
			}
			if (Frame == 210 || Frame == 350)
			{
				Device->KeyUp(EKeys::RightMouseButton);
			}
			if (Frame == 230 || Frame == 370)
			{
				Device->MouseWheel(-1.0f);
			}
			if (Frame == 280 || Frame == 400)
			{
				Tap(EKeys::M);
			}
			Device->TakeFrame(Input, FIntPoint(1280, 720), FVector2D(640.0, 360.0), true, false, float(Frame) * 0.02f);
			++Frame;
			return true;
		};

		double MaxPosition = 0.0, MaxAngle = 0.0, MaxViewPosition = 0.0, MaxViewAngle = 0.0, MaxFov = 0.0, MaxNear = 0.0;
		int32 Compared = 0, MapFrames = 0, Entries = 0;
		bool bWasMap = false;
		TArray<int32> Modes;
		double DistanceBeforeWheel = 0.0, DistanceAfterWheel = 0.0, MapDistanceBeforeWheel = 0.0, MapDistanceAfterWheel = 0.0;
		// core's own distances (the value the wheel sets; the camera eases towards it)
		float Flight0 = 0.0f, Flight1 = 0.0f, Map0 = 0.0f, Map1 = 0.0f, Unused = 0.0f;
		FQuat BeforeDrag = FQuat::Identity, AfterDrag = FQuat::Identity, MapBeforeDrag = FQuat::Identity, MapAfterDrag = FQuat::Identity;
		for (int32 Tick = 0; Tick <= LastFrame && Subsystem->GetSim(); ++Tick)
		{
			TestWorld.Tick(0.02f);
			const FKspSim* Sim = Subsystem->GetSim();
			if (!Sim || !Sim->Camera().bValid)
			{
				continue;
			}
			const FKspCameraState& State = Sim->Camera();
			const AKspCamera* Camera = Subsystem->GetCamera();
			if (!Camera)
			{
				AddError(TEXT("core has a camera and the shell has none"));
				break;
			}
			const UKspCameraComponent* Component = Camera->GetKspComponent();
			const bool bMap = State.bMapValid;
			const FVector Position = bMap ? ExpectedPosition(State.UnityMapPosition)
				: ExpectedPosition(State.UnityPosition) - Subsystem->GetAnchor().Origin;
			const FQuat Rotation = ExpectedRotation(bMap ? State.UnityMapRotation : State.UnityRotation);
			MaxPosition = FMath::Max(MaxPosition, (Component->GetComponentLocation() - Position).Size() / 100.0);
			MaxAngle = FMath::Max(MaxAngle, AngleBetween(Component->GetComponentQuat(), Rotation));

			// what Unreal renders with: the view info of the component and the projection it gives for two window shapes
			FMinimalViewInfo View;
			const_cast<UKspCameraComponent*>(Component)->GetCameraView(0.02f, View);
			MaxViewPosition = FMath::Max(MaxViewPosition, (View.Location - Position).Size() / 100.0);
			MaxViewAngle = FMath::Max(MaxViewAngle, AngleBetween(View.Rotation.Quaternion(), Rotation));
			const double Vertical = bMap ? 60.0 : double(State.VerticalFov);
			for (const FIntPoint& Window : { FIntPoint(1280, 720), FIntPoint(800, 600) })
			{
				const FIntRect Rect(FIntPoint::ZeroValue, Window);
				FSceneViewProjectionData Projection;
				Projection.SetViewRectangle(Rect);
				FMinimalViewInfo ViewCopy = View;
				FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(ViewCopy, AspectRatio_MaintainXFOV, Rect, Projection);
				const double Got = FMath::RadiansToDegrees(2.0 * FMath::Atan(1.0 / Projection.ProjectionMatrix.M[1][1]));
				MaxFov = FMath::Max(MaxFov, FMath::Abs(Got - Vertical));
			}
			if (!bMap)
			{
				MaxNear = FMath::Max(MaxNear, FMath::Abs(double(View.GetFinalPerspectiveNearClipPlane()) - double(State.NearClip) * 100.0));
			}
			++Compared;

			MapFrames += bMap ? 1 : 0;
			Entries += (bMap && !bWasMap) ? 1 : 0;
			bWasMap = bMap;
			if (!bMap && (Modes.IsEmpty() || Modes.Last() != State.Mode))
			{
				Modes.Add(State.Mode);
			}
			// input frame N is the one run by the tick after which Frame == N + 1
			const int32 Ran = Frame - 1;
			const FKspVesselState* Vessel = Sim->ActiveVessel();
			const double Distance = Vessel ? (State.Position - Vessel->Com).Size() : 0.0;
			if (Ran == 229) { Sim->CameraDistances(Flight0, Unused); }
			if (Ran == 230) { Sim->CameraDistances(Flight1, Unused); }
			if (Ran == 369) { Sim->CameraDistances(Unused, Map0); }
			if (Ran == 370) { Sim->CameraDistances(Unused, Map1); }
			if (Ran == 185) { BeforeDrag = State.Rotation; }
			if (Ran == 225) { AfterDrag = State.Rotation; DistanceBeforeWheel = Distance; }
			if (Ran == 275) { DistanceAfterWheel = Distance; }
			if (Ran == 325) { MapBeforeDrag = State.MapRotation; }
			if (Ran == 365) { MapAfterDrag = State.MapRotation; MapDistanceBeforeWheel = State.MapPosition.Size(); }
			if (Ran == 395) { MapDistanceAfterWheel = State.MapPosition.Size(); }
		}
		FString ModeList;
		for (int32 Mode : Modes)
		{
			ModeList += FString::Printf(TEXT("%d "), Mode);
		}
		AddInfo(FString::Printf(TEXT("%d frames compared, %d in map view; flight camera modes %s"), Compared, MapFrames, *ModeList));
		AddInfo(FString::Printf(TEXT("component: position max %.3g m, angle max %.3g rad; view info: %.3g m, %.3g rad, vertical fov %.3g deg, near clip %.3g cm"),
			MaxPosition, MaxAngle, MaxViewPosition, MaxViewAngle, MaxFov, MaxNear));
		AddInfo(FString::Printf(TEXT("camera-vessel distance %.1f -> %.1f cm over the wheel; map camera %.1f -> %.1f units"), DistanceBeforeWheel,
			DistanceAfterWheel, MapDistanceBeforeWheel, MapDistanceAfterWheel));

		AddInfo(FString::Printf(TEXT("core's distances over one wheel notch: flight %.6g -> %.6g m, map %.6g -> %.6g units"), Flight0, Flight1, Map0, Map1));

		TestTrue(TEXT("frames were compared"), Compared >= LastFrame - 5);
		TestTrue(TEXT("component position within 1e-6 m"), MaxPosition <= 1e-6);
		TestTrue(TEXT("component rotation within 1e-6 rad"), MaxAngle <= 1e-6);
		TestTrue(TEXT("view position within 1e-6 m"), MaxViewPosition <= 1e-6);
		TestTrue(TEXT("view rotation within 1e-6 rad"), MaxViewAngle <= 1e-6);
		TestTrue(TEXT("vertical field of view"), MaxFov <= 1e-4);
		TestTrue(TEXT("near clip"), MaxNear <= 1e-4);
		// the modes V cycles through on the pad (ORBITAL is skipped below 2 km)
		TestEqual(TEXT("flight camera modes, in order"), Modes, TArray<int32>({ 0, 1, 3, 4, 0 }));
		TestTrue(TEXT("M entered the map and left it"), MapFrames > 100 && Entries == 1 && !bWasMap);
		TestTrue(TEXT("the right-button drag turned the flight camera"), AngleBetween(BeforeDrag, AfterDrag) > 0.1);
		// One notch is 0.1 of "Mouse ScrollWheel": the flight camera's distance grows by that factor (FlightCamera.cs:596), the map
		// camera's by 0.1 * zoomScaleFactor 1.2 (PlanetariumCamera.cs:250).
		TestTrue(TEXT("one notch sets the flight distance to 1.1 times"), FMath::Abs(Flight1 / Flight0 - 1.1f) <= 1e-5f);
		TestTrue(TEXT("one notch sets the map distance to 1.12 times"), FMath::Abs(Map1 / Map0 - 1.12f) <= 1e-5f);
		// The camera itself stops after one ease step: V was pressed seconds earlier, so FoRlerp (0.05 per second, FlightCamera.cs:672)
		// is still below 1 and every LateUpdate reads the distance back from the camera's position (FlightCamera.cs:722-728). The step
		// is sharpness 10 * 0.02 s = 0.2 of the way: 1 + 0.1 * 0.2 = 1.02.
		TestTrue(TEXT("the flight camera moved out by one ease step"), FMath::Abs(DistanceAfterWheel / DistanceBeforeWheel - 1.02) <= 1e-4);
		TestTrue(TEXT("the right-button drag turned the map camera"), AngleBetween(MapBeforeDrag, MapAfterDrag) > 0.1);
		TestTrue(TEXT("the wheel moved the map camera out"), MapDistanceAfterWheel > 1.01 * MapDistanceBeforeWheel);
		Subsystem->StopSim();
	}
	TestTrue(TEXT("core shuts down once the sim is gone"), FKspGame::Shutdown());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
