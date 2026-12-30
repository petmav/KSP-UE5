#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * The inside of the active vessel through the facade (WP-UE-66): kspcore_interior.h converted once to Unreal's axes and centimetres.
 * The frames are the vessel's (kspcore_interior.h): a model's root in the vessel, a prop's root in its model, a mesh's root below a
 * prop's (or the space's `model`) object. Every call is for a running flight, between frames.
 */

namespace KspIvaOutput
{
	inline constexpr int32 RotateFromInitial = 1, LocalRotation = 2, LocalPosition = 3, Active = 4, Emissive = 5, Light = 6, Text = 7,
		Animation = 8, Texture = 9;
}

namespace KspIvaButton
{
	inline constexpr int32 Down = 0, Up = 1, Drag = 2;
}

struct FKspInteriorState
{
	bool bRequested = false;
	/** CameraManager.CameraMode: 0 flight, 1 map, 3 IVA, 4 internal. */
	int32 CameraMode = 0;
	uint32 ActivePartId = 0;
	/** IVA: the kerbal looked through. */
	FString Kerbal;
	bool bCameraValid = false;
	/** Vessel frame. */
	FTransform Camera = FTransform::Identity;
	float Fov = 60.0f;
	/** cm */
	float NearClip = 10.0f;
};

struct FKspInteriorModel
{
	uint32 PartId = 0;
	FString Name;
	FTransform Root = FTransform::Identity;
	/** The `model` child the space's meshes hang under, in Root. */
	FTransform Holder = FTransform::Identity;
	bool bVisible = true;
};

struct FKspInteriorMesh
{
	int32 Model = 0, Prop = -1;
	FString Url, Parent;
	FTransform Local = FTransform::Identity;
	/** MODEL texture = <original name> , <new url>. */
	TArray<TPair<FString, FString>> Textures;
};

struct FKspInteriorProp
{
	int32 Model = 0, Prop = 0;
	FString Name;
	bool bHasModel = false;
	FTransform Local = FTransform::Identity;
};

struct FKspInteriorSeat
{
	int32 Model = 0, Seat = 0, Prop = -1;
	FString Transform, PortraitCamera, Crew;
	bool bSpawned = false, bAllowHelmet = false, bFemale = false, bVeteran = false;
	int32 Suit = 0;
	/** InternalSeat.kerbalOffset and kerbalScale, portraitOffset. */
	FVector Offset = FVector::ZeroVector, Scale = FVector::OneVector, PortraitOffset = FVector::ZeroVector;
};

struct FKspInteriorOutput
{
	int32 Model = 0, Prop = 0, Kind = 0;
	FString Target, Base, Text, Font, Align;
	/** RotateFromInitial, LocalRotation: the rotation. */
	FQuat Rotation = FQuat::Identity;
	/** LocalPosition: cm. */
	FVector Position = FVector::ZeroVector;
	/** Emissive, Light, Text: the colour (gamma space). */
	FLinearColor Color = FLinearColor::Black;
	float Value = 0.0f;
	bool bActive = false;
	bool bWrapping = false;
};

struct FKspInteriorButton
{
	int32 Id = 0, Model = 0, Prop = -1;
	FString Target;
	bool bTaps = false, bDoubleTaps = false, bDrags = false, bHasBox = false;
	/** In the target's frame, cm. */
	FBox Box = FBox(ForceInit);
};

class KSPCOREBRIDGE_API FKspInterior
{
public:
	static bool State(const FKspSim& Sim, FKspInteriorState& Out);
	static void Models(const FKspSim& Sim, TArray<FKspInteriorModel>& Out);
	static void Meshes(const FKspSim& Sim, TArray<FKspInteriorMesh>& Out);
	static void Props(const FKspSim& Sim, TArray<FKspInteriorProp>& Out);
	static void Seats(const FKspSim& Sim, TArray<FKspInteriorSeat>& Out);
	static void Outputs(const FKspSim& Sim, TArray<FKspInteriorOutput>& Out);
	static void Buttons(const FKspSim& Sim, TArray<FKspInteriorButton>& Out);
	/** The .mu of a mesh's url; empty when the game data has none. */
	static FString ModelFile(const FString& Url);

	static void Open(FKspSim& Sim);
	static void Exit(FKspSim& Sim);
	static void Next(FKspSim& Sim);
	/** Phase: KspIvaButton; a drag's deltas are Unity's "Mouse X" / "Mouse Y". */
	static void Button(FKspSim& Sim, int32 Id, int32 Phase, double DragX = 0.0, double DragY = 0.0);
	/** The eye of the IVA prefab as the game stores it (Unity metres); bFemaleOnly: kerbalFemale's. */
	static void Eye(FKspSim& Sim, const FVector3f& Unity, bool bFemaleOnly);
	/** minZoom, baseZoom, maxZoom, modZoom, minPitch, maxPitch, maxRot, initialZoom. */
	static void CameraLimits(FKspSim& Sim, TConstArrayView<float> Values);
};
