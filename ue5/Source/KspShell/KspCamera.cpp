#include "KspCamera.h"

namespace
{
	/**
	 * Unity's field of view is vertical. The component holds a horizontal one together with the aspect ratio it belongs to; with the
	 * constraint "maintain Y" Unreal takes the vertical field of view out of the pair again, whatever the window's shape is.
	 */
	constexpr float ViewAspect = 16.0f / 9.0f;

	float HorizontalFov(float VerticalDegrees)
	{
		return float(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(double(VerticalDegrees)) * 0.5) * double(ViewAspect))));
	}
}

void UKspCameraComponent::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
	Super::GetCameraView(DeltaTime, DesiredView);
	DesiredView.PerspectiveNearClipPlane = NearClipCm;
}

void UKspCameraComponent::SetPoseExact(const FVector& Location, const FQuat& Rotation)
{
	check(!GetAttachParent());
	// the cache keeps the quaternion beside the rotator, so the transform is built from the quaternion itself
	FRotationConversionCache Cache;
	const FRotator Rotator = Cache.QuatToRotator(Rotation);
	SetRelativeRotationCache(Cache);
	SetRelativeLocation_Direct(Location);
	SetRelativeRotation_Direct(Rotator);
	UpdateComponentToWorld();
}

AKspCamera::AKspCamera()
{
	View = CreateDefaultSubobject<UKspCameraComponent>(TEXT("View"));
	View->SetMobility(EComponentMobility::Movable);
	View->SetAspectRatio(ViewAspect);
	View->SetConstraintAspectRatio(false);
	View->bOverrideAspectRatioAxisConstraint = true;
	View->SetAspectRatioAxisConstraint(AspectRatio_MaintainYFOV);
	RootComponent = View;
}

bool AKspCamera::Apply(const FKspCameraState& State, const FKspRenderAnchor& Anchor)
{
	if (!State.bValid)
	{
		return false;
	}
	if (State.bMapValid)
	{
		View->SetPoseExact(State.MapPosition, State.MapRotation);
		View->SetFieldOfView(HorizontalFov(MapVerticalFov));
		View->NearClipCm = -1.0f;   // the scaled camera's near plane is a scene value core does not send
	}
	else
	{
		View->SetPoseExact(Anchor.ToWorld(State.Position), State.Rotation);
		View->SetFieldOfView(HorizontalFov(State.VerticalFov));
		View->NearClipCm = float(double(State.NearClip) * FKspAxis::CmPerMetre);
	}
	return true;
}
