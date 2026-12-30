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
	return FTransform(Drawn, ToWorld(Focus) + Drawn.RotateVector(Rotation.UnrotateVector(Position - Focus)));
}

bool FKspRenderAnchor::Update(const FVector& InFocus, uint32 FrameChangeSerial)
{
	Focus = InFocus;
	if (bValid && Serial == FrameChangeSerial && FVector::DistSquared(Focus, Origin) <= ThresholdCm * ThresholdCm)
	{
		return false;
	}
	Origin = Focus;
	Serial = FrameChangeSerial;
	bValid = true;
	++MoveCount;
	return true;
}
