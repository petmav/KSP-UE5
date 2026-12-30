#include "KspRenderAnchor.h"

#include "RenderTransform.h"

FQuat FKspRenderAnchor::PackedRotation(const FQuat& Rotation)
{
	const FRenderTransform Packed = FCompressedTransform(FRenderTransform(FMatrix44f(FRotationMatrix::Make(Rotation)))).ToRenderTransform();
	return FQuat(FMatrix(FVector(Packed.TransformRows[0]), FVector(Packed.TransformRows[1]), FVector(Packed.TransformRows[2]), FVector::ZeroVector)).GetNormalized();
}

FTransform FKspRenderAnchor::SurfaceFrame(const FVector& Position, const FQuat& Rotation) const
{
	const FQuat Drawn = PackedRotation(Rotation);
	return FTransform(Drawn, ToWorld(Pivot) + Drawn.RotateVector(Rotation.UnrotateVector(Position - Pivot)));
}

bool FKspRenderAnchor::Update(const FVector& InFocus, uint32 FrameChangeSerial)
{
	if (!bValid || FVector::DistSquared(InFocus, Pivot) > PivotCm * PivotCm)
	{
		Pivot = InFocus;
	}
	if (bValid && Serial == FrameChangeSerial && FVector::DistSquared(InFocus, Origin) <= ThresholdCm * ThresholdCm)
	{
		return false;
	}
	Origin = InFocus;
	Serial = FrameChangeSerial;
	bValid = true;
	++MoveCount;
	return true;
}
