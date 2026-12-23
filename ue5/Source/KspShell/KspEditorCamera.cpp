#include "KspEditorCamera.h"

namespace
{
	// UnityEngine.KeyCode (KeyCode.cs) and GameSettings' defaults (GameSettings.cs:1245-1248, :1333)
	constexpr int32 KeyLeftShift = 304, KeyRightShift = 303, KeyMouseRight = 324, KeyMouseMiddle = 325;
	constexpr int32 KeyPageUp = 280, KeyPageDown = 281, KeyKeypadPlus = 270, KeyKeypadMinus = 269;
	constexpr int32 KeyUp = 273, KeyDown = 274, KeyRight = 275, KeyLeft = 276;

	// VABCamera.cs / SPHCamera.cs field initialisers
	constexpr double MinHeight = 2.0, MaxHeight = 50.0, MinDistance = 3.0, MaxDistance = 35.0, StartDistance = 30.0;
	constexpr double MinPitch = -30.0, MaxPitch = 60.0;   // radians in the code: only the height clamp bites
	/** GameSettings.VAB_CAMERA_ORBIT_SENS and VAB_CAMERA_ZOOM_SENS (GameSettings.cs:970). */
	constexpr double OrbitSens = 0.04, ZoomSens = 0.1;
	/** The prefabs' sharpness is not extracted (the code default 0.2 per second would take half a minute): a tenth of a second. */
	constexpr double Sharpness = 10.0;
	/** maxDisplaceX / maxDisplaceZ are prefab values: the neutral hall's own floor half size bounds the SPH's shift. */
	constexpr double MaxShift = 25.0;
}

void FKspEditorCamera::Reset(int32 InFacility, const FVector& SpawnPointUe)
{
	Facility = InFacility;
	// VABCamera.cs initialHeight / initialPitch / initialHeading; SPHCamera.cs:52-56
	Height = Facility == 2 ? 5.0 : 9.0;
	Pitch = Facility == 2 ? 0.3 : 0.2859999;
	Heading = Facility == 2 ? -3.9 : 1.265998;
	Offset = FVector2D::ZeroVector;
	Distance = StartDistance;
	Height = FMath::Clamp(SpawnPointUe.Z / FKspAxis::CmPerMetre, MinHeight, MaxHeight);
	Snap();
}

void FKspEditorCamera::Focus(double HeightM, double DistanceM)
{
	Height = FMath::Clamp(HeightM, MinHeight, MaxHeight);
	Distance = FMath::Clamp(DistanceM, MinDistance, MaxDistance);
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
	const bool bShift = Held(KeyLeftShift) || Held(KeyRightShift);
	if (!bPointerOverUi)
	{
		const double Wheel = Input.AxisScrollWheel;
		if (Wheel != 0.0)
		{
			// VAB: the wheel is the height, with the modifier the zoom; the SPH the other way round
			if (bShift != (Facility == 2))
			{
				Distance = FMath::Clamp(Distance - Wheel * 5.0, MinDistance, MaxDistance);
			}
			else
			{
				Height = FMath::Clamp(Height + Wheel * 5.0, MinHeight, MaxHeight);
			}
		}
		if (Held(KeyMouseRight) && !(Facility == 2 && bShift))
		{
			Heading += Input.AxisMouseX * OrbitSens;
			Pitch -= Input.AxisMouseY * OrbitSens;
		}
		if (Facility == 2 && (Held(KeyMouseMiddle) || (Held(KeyMouseRight) && bShift)))
		{
			const double Sens = FMath::Lerp(0.5, 2.0, FMath::Clamp((Distance - MinDistance) / (MaxDistance - MinDistance), 0.0, 1.0));
			// Quaternion.AngleAxis(camHdg, up) * (mouse x, 0, mouse y)
			const double X = Input.AxisMouseX * Sens, Z = Input.AxisMouseY * Sens;
			Offset.X = FMath::Clamp(Offset.X + FMath::Cos(Heading) * X + FMath::Sin(Heading) * Z, -MaxShift, MaxShift);
			Offset.Y = FMath::Clamp(Offset.Y - FMath::Sin(Heading) * X + FMath::Cos(Heading) * Z, -MaxShift, MaxShift);
		}
		else if (Facility == 1 && Held(KeyMouseMiddle))
		{
			Distance = FMath::Clamp(Distance - Input.AxisMouseY * ZoomSens, MinDistance, MaxDistance);
		}
	}
	if (Held(KeyPageUp) || Held(KeyPageDown))
	{
		Height = FMath::Clamp(Height + (Held(KeyPageUp) ? 0.1 : -0.1), MinHeight, MaxHeight);
	}
	if (Held(KeyKeypadPlus) || Held(KeyKeypadMinus))
	{
		Distance = FMath::Clamp(Distance + (Held(KeyKeypadPlus) ? -ZoomSens : ZoomSens), MinDistance, MaxDistance);
	}
	if (!(Facility == 2 && bShift))
	{
		Pitch += (Held(KeyUp) ? Dt : 0.0) - (Held(KeyDown) ? Dt : 0.0);
		Heading += (Held(KeyLeft) ? Dt : 0.0) - (Held(KeyRight) ? Dt : 0.0);
	}
	Pitch = FMath::Clamp(Pitch, FMath::Max(MinPitch, FMath::Atan2(MinHeight - Height, Distance)), MaxPitch);
	// a player cannot go over the top: the code's limit of 60 radians never bites in the game either, its mouse look does
	Pitch = FMath::Clamp(Pitch, -1.45, 1.45);

	FVector Goal;
	FQuat Turn;
	Target(Goal, Turn);
	const double Alpha = FMath::Clamp(Sharpness * Dt, 0.0, 1.0);
	Location = FMath::Lerp(Location, Goal, Alpha);
	Rotation = FQuat::Slerp(Rotation, Turn, Alpha);
}

void FKspEditorCamera::Target(FVector& OutLocation, FQuat& OutRotation) const
{
	// pivot.rotation = AngleAxis(hdg, up) * AngleAxis(pitch, right); the camera sits distance behind the pivot
	const FQuat Unity = FQuat(FVector(0.0, 1.0, 0.0), Heading) * FQuat(FVector(1.0, 0.0, 0.0), Pitch);
	const FVector Pivot(Facility == 2 ? Offset.X : 0.0, Height, Facility == 2 ? Offset.Y : 0.0);
	const FVector Position = Pivot + Unity.RotateVector(FVector(0.0, 0.0, -Distance));
	OutLocation = FKspAxis::PositionToUe(Position);
	OutRotation = FKspAxis::RotationToUe(Unity);
}

void FKspEditorCamera::Snap()
{
	Target(Location, Rotation);
}
