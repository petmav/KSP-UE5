#include "KspEditorCamera.h"

#include "KspSettings.h"

namespace
{
	// UnityEngine.KeyCode (KeyCode.cs) and GameSettings' defaults (GameSettings.cs:1245-1248, :1333)
	constexpr int32 KeyLeftShift = 304, KeyRightShift = 303, KeyMouseRight = 324, KeyMouseMiddle = 325;
}

void FKspEditorCameraKeys::Read()
{
	const auto Binding = [](const TCHAR* Name, FCodes& Out)
	{
		FCodes Read;
		if (FKspSettings::KeyCodes(Name, Read))
		{
			Out = Read;
		}
	};
	Binding(TEXT("SCROLL_VIEW_UP"), ScrollUp);
	Binding(TEXT("SCROLL_VIEW_DOWN"), ScrollDown);
	Binding(TEXT("ZOOM_IN"), ZoomIn);
	Binding(TEXT("ZOOM_OUT"), ZoomOut);
	Binding(TEXT("CAMERA_ORBIT_UP"), OrbitUp);
	Binding(TEXT("CAMERA_ORBIT_DOWN"), OrbitDown);
	Binding(TEXT("CAMERA_ORBIT_LEFT"), OrbitLeft);
	Binding(TEXT("CAMERA_ORBIT_RIGHT"), OrbitRight);
	Binding(TEXT("Editor_zoomScrollModifier"), WheelModifier);
	const auto Number = [](const TCHAR* Name, double& Out)
	{
		const FString Text = FKspGame::IsInitialised() ? FKspGame::GetSetting(Name) : FString();
		if (!Text.IsEmpty())
		{
			Out = FCString::Atod(*Text);
		}
	};
	Number(TEXT("VAB_CAMERA_ORBIT_SENS"), OrbitSens);
	Number(TEXT("VAB_CAMERA_ZOOM_SENS"), ZoomSens);
}

void FKspEditorCamera::Reset(int32 InFacility, const FVector& SpawnPointUe, const FKspEditorCameraLimits* InLimits)
{
	Facility = InFacility;
	Limits = FKspEditorCameraLimits();
	if (InLimits)
	{
		Limits = *InLimits;
	}
	else if (Facility == 2)
	{
		// SPHCamera.cs:52-56
		Limits.InitialHeight = 5.0;
		Limits.InitialPitch = 0.3;
		Limits.InitialHeading = -3.9;
	}
	Height = Limits.InitialHeight;
	Pitch = Limits.InitialPitch;
	Heading = Limits.InitialHeading;
	Offset = FVector2D::ZeroVector;
	Distance = Limits.StartDistance;
	// VABCamera.cs:117-121 PlaceCamera(rootPartSpawnPoint, startDistance)
	Height = FMath::Clamp(SpawnPointUe.Z / FKspAxis::CmPerMetre, Limits.MinHeight, Limits.MaxHeight);
	ClampedHeight = Height;
	Snap();
}

void FKspEditorCamera::Focus(double HeightM, double DistanceM)
{
	Height = FMath::Clamp(HeightM, Limits.MinHeight, Limits.MaxHeight);
	Distance = FMath::Clamp(DistanceM, Limits.MinDistance, Limits.MaxDistance);
}

void FKspEditorCamera::Orbit(double InHeading, double InPitch, double InDistance, double InHeight)
{
	Heading = InHeading;
	Pitch = InPitch;
	Distance = InDistance;
	Height = InHeight;
	Snap();
}

void FKspEditorCamera::Update(const FKspInputFrame& Input, double Dt, bool bPointerOverUi)
{
	const auto Held = [&Input](int32 Code) { return Input.KeysHeld.Contains(Code); };
	const auto Any = [&Held](const FKspEditorCameraKeys::FCodes& Codes) { return Codes.ContainsByPredicate(Held); };
	const bool bShift = Held(KeyLeftShift) || Held(KeyRightShift);
	if (!bPointerOverUi)
	{
		const double Wheel = Input.AxisScrollWheel;
		if (Wheel != 0.0)
		{
			// VAB: the wheel is the height, with the modifier the zoom; the SPH the other way round
			if (Any(Keys.WheelModifier) != (Facility == 2))
			{
				Distance = FMath::Clamp(Distance - Wheel * 5.0, Limits.MinDistance, Limits.MaxDistance);
			}
			else
			{
				Height = FMath::Clamp(ClampedHeight + Wheel * 5.0, Limits.MinHeight, Limits.MaxHeight);
			}
		}
		if (Held(KeyMouseRight) && !(Facility == 2 && bShift))
		{
			Heading += Input.AxisMouseX * Keys.OrbitSens;
			Pitch -= Input.AxisMouseY * Keys.OrbitSens;
		}
		if (Facility == 2 && (Held(KeyMouseMiddle) || (Held(KeyMouseRight) && bShift)))
		{
			const double Sens = FMath::Lerp(Limits.OffsetAtMinDistance, Limits.OffsetAtMaxDistance, FMath::Clamp((Distance - Limits.MinDistance) / (Limits.MaxDistance - Limits.MinDistance), 0.0, 1.0));
			// Quaternion.AngleAxis(camHdg, up) * (mouse x, 0, mouse y)
			const double X = Input.AxisMouseX * Sens, Z = Input.AxisMouseY * Sens;
			Offset.X = FMath::Clamp(Offset.X + FMath::Cos(Heading) * X + FMath::Sin(Heading) * Z, -Limits.MaxDisplaceX, Limits.MaxDisplaceX);
			Offset.Y = FMath::Clamp(Offset.Y - FMath::Sin(Heading) * X + FMath::Cos(Heading) * Z, -Limits.MaxDisplaceZ, Limits.MaxDisplaceZ);
		}
		else if (Facility == 1 && Held(KeyMouseMiddle))
		{
			Distance = FMath::Clamp(Distance - Input.AxisMouseY * Keys.ZoomSens, Limits.MinDistance, Limits.MaxDistance);
		}
	}
	if (Any(Keys.ScrollUp) || Any(Keys.ScrollDown))
	{
		Height = FMath::Clamp(ClampedHeight + (Any(Keys.ScrollUp) ? 0.1 : -0.1), Limits.MinHeight, Limits.MaxHeight);
	}
	if (Any(Keys.ZoomIn) || Any(Keys.ZoomOut))
	{
		Distance = FMath::Clamp(Distance + (Any(Keys.ZoomIn) ? -Keys.ZoomSens : Keys.ZoomSens), Limits.MinDistance, Limits.MaxDistance);
	}
	if (!(Facility == 2 && bShift))
	{
		Pitch += (Any(Keys.OrbitUp) ? Dt : 0.0) - (Any(Keys.OrbitDown) ? Dt : 0.0);
		Heading += (Any(Keys.OrbitLeft) ? Dt : 0.0) - (Any(Keys.OrbitRight) ? Dt : 0.0);
	}
	// VABCamera.cs:221 (SPHCamera.cs:221): not below the lowest height
	Pitch = FMath::Clamp(Pitch, FMath::Max(Limits.MinPitch, FMath::Atan2(Limits.MinHeight - Height, Distance)), Limits.MaxPitch);
	// EditorBounds.ClampCameraDistance (EditorBounds.cs:79)
	if (Limits.bBounds)
	{
		Distance = FMath::Clamp(Distance, Limits.BoundsMinDistance, Limits.BoundsMaxDistance);
	}

	FVector Goal;
	FQuat Turn;
	Target(Goal, Turn);
	const double Alpha = FMath::Clamp(Limits.Sharpness * Dt, 0.0, 1.0);
	Location = FMath::Lerp(Location, Goal, Alpha);
	Rotation = FQuat::Slerp(Rotation, Turn, Alpha);
}

void FKspEditorCamera::Target(FVector& OutLocation, FQuat& OutRotation) const
{
	// pivot.rotation = AngleAxis(hdg, up) * AngleAxis(pitch, right); the camera sits distance behind the pivot
	const FQuat Unity = FQuat(FVector(0.0, 1.0, 0.0), Heading) * FQuat(FVector(1.0, 0.0, 0.0), Pitch);
	FVector Pivot(0.0, Height, 0.0);
	if (Facility == 2)
	{
		// SPHCamera.cs:236
		Pivot.X = FMath::Clamp(Offset.X, -Limits.MaxDisplaceX, Limits.MaxDisplaceX);
		Pivot.Z = FMath::Clamp(Offset.Y, -Limits.MaxDisplaceZ, Limits.MaxDisplaceZ);
	}
	ClampedHeight = Height;
	if (Limits.bBounds)
	{
		// EditorBounds.ClampToCameraBounds (EditorBounds.cs:57): the box of the pivot, taller by the camera's longest distance when
		// it looks up or down
		const FVector Forward = Unity.RotateVector(FVector(0.0, 0.0, 1.0));
		const FVector& C = Limits.BoundsCenter;
		const FVector& E = Limits.BoundsExtent;
		Pivot.X = FMath::Clamp(Pivot.X, -E.X, E.X);
		Pivot.Z = FMath::Clamp(Pivot.Z, -E.Z, E.Z);
		const double Low = C.Y - E.Y - Limits.BoundsMaxDistance * FMath::Clamp(1.0 - Forward.Y, 0.0, 1.0);
		const double High = C.Y + E.Y + Limits.BoundsMaxDistance * FMath::Clamp(1.0 + Forward.Y, 0.0, 1.0);
		if (Pivot.Y < Low)
		{
			ClampedHeight -= Pivot.Y - Low;
		}
		if (Pivot.Y > High)
		{
			ClampedHeight -= Pivot.Y - High;
		}
		Pivot.Y = FMath::Clamp(Pivot.Y, Low, High);
	}
	const FVector Position = Pivot + Unity.RotateVector(FVector(0.0, 0.0, -Distance));
	OutLocation = FKspAxis::PositionToUe(Position);
	OutRotation = FKspAxis::RotationToUe(Unity);
}

void FKspEditorCamera::Snap()
{
	Target(Location, Rotation);
}
