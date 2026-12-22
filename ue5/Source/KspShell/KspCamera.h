#pragma once

#include "Camera/CameraComponent.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KspRenderAnchor.h"
#include "KspSim.h"

#include "KspCamera.generated.h"

/** A camera component with its own near clip plane (Unreal's component has none for a perspective view). */
UCLASS()
class KSPSHELL_API UKspCameraComponent : public UCameraComponent
{
	GENERATED_BODY()

public:
	/** Unreal units; zero or less: the engine's r.SetNearClipPlane. */
	float NearClipCm = -1.0f;

	/**
	 * The world pose of the unattached component, exactly. SetWorldLocationAndRotation drops a rotation change below
	 * SCENECOMPONENT_ROTATOR_TOLERANCE (1e-4 degrees), which a slowly turning camera stays under from one frame to the next.
	 */
	void SetPoseExact(const FVector& Location, const FQuat& Rotation);

	virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;
};

/**
 * The game's one camera (WP-UE-09, ue5/DESIGN.md 5.2). It takes the pose, field of view and near clip of core's camera controllers
 * every frame and computes no behaviour of its own. KSP's stacked local cameras collapse into it.
 */
UCLASS()
class KSPSHELL_API AKspCamera : public AActor
{
	GENERATED_BODY()

public:
	/** The field of view of the map view: CameraManager.SetCameraMap writes ScaledCamera.SetFoV(60). */
	static constexpr float MapVerticalFov = 60.0f;

	AKspCamera();

	/**
	 * Applies one snapshot: the flight camera relative to the render anchor, or in map view the map camera in scaled units (the world
	 * origin is then the dominant body's centre). False and nothing changed while the state is not valid.
	 */
	bool Apply(const FKspCameraState& State, const FKspRenderAnchor& Anchor);

	const UKspCameraComponent* GetKspComponent() const { return View; }
	UKspCameraComponent* GetKspComponent() { return View; }

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UKspCameraComponent> View;
};
