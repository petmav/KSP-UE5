#include "KspCamera.h"
#include "KspCareerShell.h"
#include "KspSceneLight.h"
#include "KspSceneryView.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"

/**
 * The space center's picture (WP-UE-46). Core's space center runs no flight: its snapshot holds no body and no camera. So the shell gives
 * the scenery and the sky a Kerbin of its own, at rest at the origin, and circles the launch area with its own camera. Differences from
 * KSP's SpaceCenter scene: no terrain around the space center (core builds none there), and the sun stands fixed, 45 degrees over the
 * launch area (no day and night).
 */
void UKspSimSubsystem::PresentSpaceCenter(double Yaw, double Pitch, double Distance)
{
	if (!Sim)
	{
		return;
	}
	const FString Repo = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
	if (!Scenery)
	{
		Scenery = NewObject<UKspSceneryView>(this);
		Scenery->Init(GetWorld(), FKspGame::GetConfig().ExtractionRoot, Repo);
	}
	double Radius = 0.0;
	FVector UnityCity;
	FQuat UnityRotation;
	if (!Scenery->HomeCity(Radius, UnityCity, UnityRotation))
	{
		return;   // no extracted assets: the screen stays empty behind the bar
	}
	FKspBodyState Kerbin;
	Kerbin.Id = UKspSceneryView::BodyIndex;
	Kerbin.Flags = KspBodyFlag::PqsActive | KspBodyFlag::Dominant;
	Kerbin.PlanetFade = 0.0f;
	Kerbin.Radius = Radius;
	const FVector City = FKspAxis::PositionToUe(UnityCity);
	const FVector Up = City.GetSafeNormal();
	const FVector North = FKspAxis::PositionToUe(FVector(0.0, 1.0, 0.0)).GetSafeNormal();
	const KspSpaceCenterCamera::FPose Pose = KspSpaceCenterCamera::Orbit(City, Up, North, Yaw, Pitch, Distance);

	FKspCameraState View;
	View.bValid = true;
	View.Position = Pose.Position;
	View.Rotation = Pose.Rotation;
	View.VerticalFov = 60.0f;
	View.NearClip = 1.0f;
	Anchor.Update(View.Position, Sim->FrameState().FrameChangeSerial);
	if (!IsPresenting())
	{
		return;
	}
	const TArray<FKspBodyState> Bodies = { Kerbin };
	const FVector Eye = Anchor.ToWorld(View.Position);
	Scenery->Update(Anchor, Bodies, Eye, false);

	if (!Sky)
	{
		Sky = NewObject<UKspSkyView>(this);
		Sky->Init(GetWorld(), FKspGame::GetConfig().ExtractionRoot, Repo);
	}
	const FVector East = FVector::CrossProduct(North, Up).GetSafeNormal();
	FKspSkyFrame Frame;
	Frame.Bodies = Bodies;
	Frame.Anchor = Anchor;
	Frame.SunDirection = (Up + East).GetSafeNormal();
	Frame.CameraPosition = Eye;
	Frame.CameraForward = View.Rotation.GetForwardVector();
	Frame.VerticalFov = View.VerticalFov;
	if (!SceneLight)
	{
		SceneLight = NewObject<UKspSceneLight>(this);
		SceneLight->Init(GetWorld(), FKspGame::GetConfig().ExtractionRoot);
	}
	Frame.Light = SceneLight->UpdateScene(5 /* GameScenes.SPACECENTER */);
	Sky->SetSurfaceHaze(false);
	Sky->Update(Frame);

	UWorld* World = GetWorld();
	if (!Camera)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags = RF_Transient;
		Camera = World->SpawnActor<AKspCamera>(Params);
	}
	Camera->Apply(View, Anchor);
	if (APlayerController* Controller = World->GetFirstPlayerController())
	{
		if (Controller->GetViewTarget() != Camera)
		{
			Controller->SetViewTarget(Camera);
		}
	}
}
