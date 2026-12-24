#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/**
 * The editor camera (core has none: WP-41a's guide, "orbit, zoom and the height slider are the shell's"), after VABCamera.cs and
 * SPHCamera.cs with their code defaults (the prefabs' values are not extracted). Right drag orbits, the wheel moves up and down
 * (VAB) or zooms (SPH), Shift + wheel does the other (GameSettings.Editor_zoomScrollModifier), a middle drag zooms (VAB) or shifts
 * the view (SPH). State is in Unity's world (metres, y up), the pose is handed out in Unreal's.
 */
class KSPSHELL_API FKspEditorCamera
{
public:
	/** A new scene: VABCamera.ResetCamera and PlaceCamera(spawn point, startDistance). Facility 1 VAB, 2 SPH. */
	void Reset(int32 Facility, const FVector& SpawnPointUe);
	/** PlaceCamera on a loaded craft (VABCamera.cs SetInitialCameraPosition): look at this height from this far. Metres. */
	void Focus(double HeightM, double DistanceM);
	/** One frame's input, before core's frame. bPointerOverUi: the wheel and drags belong to a widget. */
	void Update(const FKspInputFrame& Input, double Dt, bool bPointerOverUi);
	/** The pose moves at once to where the controls point (tests, scene start). */
	void Snap();

	FVector GetLocation() const { return Location; }
	FQuat GetRotation() const { return Rotation; }
	static constexpr double VerticalFovDegrees = 60.0;
	static constexpr double NearClipCm = 10.0;
	/** Tests and screenshots set the orbit: heading and pitch in radians, distance and height in metres. */
	void Orbit(double InHeading, double InPitch, double InDistance, double InHeight);

	double Heading = 0.0, Pitch = 0.0, Distance = 30.0, Height = 5.0;
	/** SPH only: the pivot's shift on the floor (metres, Unity x and z). */
	FVector2D Offset = FVector2D::ZeroVector;

private:
	void Target(FVector& OutLocation, FQuat& OutRotation) const;

	int32 Facility = 1;
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};
