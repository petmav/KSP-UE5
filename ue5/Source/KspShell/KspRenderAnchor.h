#pragma once

#include "CoreMinimal.h"

/**
 * The shell's render anchor (ue5/DESIGN.md 1.3, decision D6).
 *
 * Core exports every position as a double relative to the centre of the dominant body. The shell places every actor at
 * (position - anchor), so what Unreal renders stays near its world origin whatever the distance from the body's centre. The anchor
 * moves to the focus (the camera; the active vessel until the camera package lands) when the focus is more than 100 km from it, and at
 * every frame change of core (rotating <-> inertial axes, SOI change). There is no UWorld origin shift: all transforms are recomputed
 * from the snapshot every frame, so moving the anchor only costs the re-placement of static primitives.
 *
 * Positions are in UE axes and centimetres (FKspAxis).
 */
struct KSPSHELL_API FKspRenderAnchor
{
	static constexpr double ThresholdCm = 100.0 * 1000.0 * 100.0;
	static constexpr double PivotCm = 50.0 * 100.0;

	/** Moves the anchor to InFocus when there is none yet, when core's frame-change serial moved, or when InFocus is beyond the threshold. True when it moved. */
	bool Update(const FVector& InFocus, uint32 FrameChangeSerial);
	/** A dominant-body-relative position as an Unreal world position. */
	FVector ToWorld(const FVector& Position) const { return Position - Origin; }
	/**
	 * Where the surface of a body (its ground, sea and scatter) is drawn: the body's frame, turned about the pivot, near the focus of Update, to the
	 * nearest rotation the graphics card can hold. Unreal keeps the rotation of a primitive in 16 bit numbers (FCompressedTransform), up to
	 * 0.00005 off. Each quad of the ground got that error about its own middle, so the edges of two neighbours of 7 km stood 15 cm apart
	 * and the sky shone through as a thin line (WP-UE-64). With a rotation that is packed without loss the edges meet, and the whole body
	 * lies off by at most 0.00005 of the distance to the pivot: 5 cm in 1 km, a thirtieth of a pixel at any distance. The pivot follows the focus in
	 * steps (0.25 cm at the focus), so that a moving camera over resting ground does not move hundreds of quads in every frame.
	 */
	FTransform SurfaceFrame(const FVector& Position, const FQuat& Rotation) const;
	/** The rotation the graphics card uses for a primitive of this rotation. */
	static FQuat PackedRotation(const FQuat& Rotation);
	void Reset() { *this = FKspRenderAnchor(); }

	FVector Origin = FVector::ZeroVector;
	/** A focus of Update that is at most PivotCm away from the present one: the point of a body that SurfaceFrame leaves in its place. */
	FVector Pivot = FVector::ZeroVector;
	bool bValid = false;
	uint32 Serial = 0;
	/** Moves so far, the first placement included. */
	int32 MoveCount = 0;
};
