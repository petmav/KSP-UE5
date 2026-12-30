#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/**
 * The camera's numbers where the game has them serialized (WP-UE-47, FKspEditorHall::ReadLimits): the prefab's VABCamera / SPHCamera
 * and the level's EditorBounds. Without the extraction the code defaults stand, as before. Metres and radians, Unity's axes.
 */
struct FKspEditorCameraLimits
{
	double MinHeight = 2.0, MaxHeight = 50.0, MinDistance = 3.0, MaxDistance = 35.0, StartDistance = 30.0;
	/** -1.45 .. 1.45 without the prefab: a player cannot go over the top. */
	double MinPitch = -1.45, MaxPitch = 1.45;
	double Sharpness = 10.0;
	double InitialHeight = 9.0, InitialPitch = 0.2859999, InitialHeading = 1.265998;
	/** SPH only. */
	double OffsetAtMinDistance = 0.5, OffsetAtMaxDistance = 2.0, MaxDisplaceX = 25.0, MaxDisplaceZ = 25.0;
	/** EditorBounds: the camera's distance and the box of its pivot. */
	bool bBounds = false;
	double BoundsMinDistance = 0.0, BoundsMaxDistance = 1000.0;
	FVector BoundsCenter = FVector::ZeroVector, BoundsExtent = FVector::ZeroVector;
};

/** The bindings VABCamera.Update reads (VABCamera.cs:138-188), with GameSettings' defaults (GameSettings.cs:1245-1251, :1333). */
struct FKspEditorCameraKeys
{
	using FCodes = TArray<int32, TInlineAllocator<2>>;
	FCodes ScrollUp = { 280 }, ScrollDown = { 281 }, ZoomIn = { 270 }, ZoomOut = { 269 };
	FCodes OrbitUp = { 273 }, OrbitDown = { 274 }, OrbitLeft = { 276 }, OrbitRight = { 275 };
	/** Editor_zoomScrollModifier. */
	FCodes WheelModifier = { 304, 303 };
	/** VAB_CAMERA_ORBIT_SENS and VAB_CAMERA_ZOOM_SENS (GameSettings.cs:970). */
	double OrbitSens = 0.04, ZoomSens = 0.1;

	/** The player's own, where a game is up; a name core does not answer keeps its value. */
	void Read();
};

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
	void Reset(int32 Facility, const FVector& SpawnPointUe, const FKspEditorCameraLimits* InLimits = nullptr);
	const FKspEditorCameraLimits& GetLimits() const { return Limits; }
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
	FKspEditorCameraKeys Keys;

private:
	void Target(FVector& OutLocation, FQuat& OutRotation) const;

	int32 Facility = 1;
	FKspEditorCameraLimits Limits;
	/** VABCamera.clampedScrollHeight: the height the wheel counts from after the bounds pushed the pivot back. */
	mutable double ClampedHeight = 0.0;
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};
