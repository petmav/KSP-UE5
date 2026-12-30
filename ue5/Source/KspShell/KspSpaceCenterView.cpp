#include "KspCamera.h"
#include "KspCareerShell.h"
#include "KspSceneLight.h"
#include "KspScatterView.h"
#include "KspSceneryView.h"
#include "KspSimSubsystem.h"
#include "KspSkyView.h"
#include "KspTerrainView.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"

/**
 * The space center's picture (WP-UE-46). Core's space center runs no flight: its snapshot holds no body. So the shell gives the scenery
 * and the sky a Kerbin of its own, at rest at the origin, seen from the camera core moves (kspcore_camera.h). The ground, the sea and
 * the trees around the space center are core's quads as in flight (WP-UE-64). Difference from KSP's SpaceCenter scene: the sun stands
 * fixed, 45 degrees over the launch area (no day and night).
 */
void UKspSimSubsystem::PresentSpaceCenter()
{
	if (!Sim)
	{
		return;
	}
	const bool bPresent = IsPresenting();
	if (bPresent)
	{
		// each quad is told once: taken every frame, whatever is missing below
		ApplyTerrain();
		ApplyOcean();
		ApplyScatter();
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
	const FKspSceneCamera Pose = Sim->SceneCamera();
	if (!Pose.bValid || Pose.Kind != 3)
	{
		return;
	}
	const FVector Up = FKspAxis::PositionToUe(UnityCity).GetSafeNormal();
	const FVector North = FKspAxis::PositionToUe(FVector(0.0, 1.0, 0.0)).GetSafeNormal();

	FKspCameraState View;
	View.bValid = true;
	View.Position = Pose.Position;
	View.Rotation = Pose.Rotation;
	View.VerticalFov = Pose.VerticalFov;
	View.NearClip = Pose.NearClip;
	Anchor.Update(View.Position, Sim->FrameState().FrameChangeSerial);
	if (!bPresent)
	{
		return;
	}
	const TArray<FKspBodyState> Bodies = { Kerbin };
	const FVector Eye = Anchor.ToWorld(View.Position);
	Terrain->Place(Anchor, Bodies);
	if (Ocean)
	{
		Ocean->Place(Anchor, Bodies);
	}
	if (Scatter)
	{
		Scatter->Place(Anchor, Bodies);
	}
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
	if (Sim->Ocean().bPresent && bOceanHasMaterial)
	{
		Frame.OceanFade = Sim->Ocean().PlanetOpacity;
	}
	Sky->SetSurfaceHaze(bGroundHasTextures && GroundMaterialBody == Kerbin.Id);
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
		ApplyCursorLock(*Controller);
	}
}
