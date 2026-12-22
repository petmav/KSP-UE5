// WP-UE-03: the native (UnityPlayer.dll) Unity functions the camera controllers call, and a minimal model of the Unity Transform
// hierarchy the cameras build (FlightCamera: "main camera pivot" -> the camera; PlanetariumCamera: "Scaled Camera Pivot" -> the camera).
//
// Numerics. Managed Unity code (Vector3 / Quaternion operators, Mathf, Transform.up / forward / right, Transform.Rotate's managed half,
// decompiled/KSP-Decompiled/Unity/UnityEngine.CoreModule/UnityEngine/Transform.cs) follows the Mono float rule through
// ksp/unity/vector.hpp and ksp/unity/quaternion.hpp. The natives below are per-operation float32 C++ with NO C# source; they are written
// from Unity's documented C++ formulation (Runtime/Math/Quaternion.h Lerp / NormalizeSafe / AxisAngleToQuaternion / RotateVectorByQuat,
// Runtime/Transform/Transform.cpp SetRotation / SetLocalRotation / RotateAround / SetParent) and are UNVERIFIED against the game: no
// capture of Quaternion.Lerp, Transform.Rotate or the transform hierarchy exists (STATUS.md WP-UE-03 "Natives"). The gate's independent
// Python reference (tools/wpue03/camera_reference.py) uses the same formulation, so for these functions agreement is a consistency
// check, not evidence about Unity.
//
// The transform model: a CameraTransform has a parent (a PartTransform of the scene: a vessel, a part, a scene object; or another
// CameraTransform; or none), localPosition, localRotation, localScale 1. World pose = parent pose composed with the local one (native
// quaternion product UnityNative::Multiply, native RotateVectorByQuat). The world setters write the local values Unity derives.
#pragma once

#include <functional>

#include "ksp/parts/part.hpp"
#include "ksp/unity/quaternion.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/unity/vector.hpp"

namespace ksp::cameras {

// The two natives with a UCRT libm dependency (sinf / cosf). Production binding: the capture-verified UnityNative::AngleAxis and
// UnityNative::Euler. The gate rebinds them to the reference's formulation (half-angle sinf / cosf rounded from the correctly rounded
// double) because an independent Python cannot reproduce the UCRT's single-precision sinf / cosf bit for bit (the same arrangement as
// VehiclePhysics::NativeOps, tests/test_wheels.cpp); tests/test_cameras.cpp bounds the difference between the two bindings.
struct CameraNativeOps {
    static inline std::function<Quaternionf(float angleDegrees, const Vector3f& axis)> AngleAxis = [](float angle, const Vector3f& axis) {
        return UnityNative::AngleAxis(angle, axis);
    };
    static inline std::function<Quaternionf(const Vector3f& eulerDegrees)> Euler = [](const Vector3f& e) { return UnityNative::Euler(e); };
    // AxisAngleToQuaternion(axis, radians) of Transform::RotateAround: sinf / cosf of the half angle
    static inline std::function<float(float)> Sinf;  // unset = ksp::dotnet::NativeSinf
    static inline std::function<float(float)> Cosf;  // unset = ksp::dotnet::NativeCosf
    static void Reset();
};

// ---- native quaternion / vector functions (per-operation float32) ------------------------------------------------------------------
float NativeDot(const Quaternionf& a, const Quaternionf& b);          // ((x*x' + y*y') + z*z') + w*w'
Quaternionf NativeNormalizeSafe(const Quaternionf& q);                // identity when |q| < 1e-5, else q / |q|
Quaternionf NativeLerp(const Quaternionf& a, const Quaternionf& b, float t);  // Quaternion.Lerp: t clamped to [0, 1], sign-aligned, normalised
Vector3f NativeRotateVector(const Quaternionf& q, const Vector3f& v);  // RotateVectorByQuat
Vector3f NativeNormalize(const Vector3f& v);                           // v / |v|
Quaternionf NativeAxisAngleRad(const Vector3f& unitAxis, float radians);  // AxisAngleToQuaternion

// ---- the transform hierarchy -----------------------------------------------------------------------------------------------------
class CameraTransform {
public:
    // parent: at most one of the two is set (none = a scene root)
    const PartTransform* sceneParent = nullptr;
    const CameraTransform* cameraParent = nullptr;
    Vector3f localPosition = Vector3f::zero();
    Quaternionf localRotation = Quaternionf::identity();

    bool HasParent() const { return sceneParent != nullptr || cameraParent != nullptr; }
    Vector3f ParentPosition() const;
    Quaternionf ParentRotation() const;

    Vector3f position() const;              // Transform.position
    Quaternionf rotation() const;           // Transform.rotation
    void SetPosition(const Vector3f& p);    // Transform.position = p
    void SetRotation(const Quaternionf& q); // Transform.rotation = q: localRotation = NormalizeSafe(Inverse(parent.rotation) * q)
    void SetLocalRotation(const Quaternionf& q);  // Transform.localRotation = q (NormalizeSafe)

    // managed properties (Transform.cs:103-126): rotation * Vector3.up / forward / right with the managed Quaternion operator
    Vector3f up() const { return rotation() * Vector3f(0.0f, 1.0f, 0.0f); }
    Vector3f forward() const { return rotation() * Vector3f(0.0f, 0.0f, 1.0f); }
    Vector3f right() const { return rotation() * Vector3f(1.0f, 0.0f, 0.0f); }

    Vector3f TransformPoint(const Vector3f& p) const;          // native: position + rotation * p (scale 1)
    Vector3f TransformDirection(const Vector3f& d) const;      // native: rotation * d
    Vector3f InverseTransformDirection(const Vector3f& d) const;  // native: Inverse(rotation) * d

    // Transform.SetParent(parent, worldPositionStays) / Transform.parent = parent (worldPositionStays true)
    void SetParent(const PartTransform* parent, bool worldPositionStays);
    void SetParent(const CameraTransform* parent, bool worldPositionStays);

    // Transform.Rotate(axis, angle, relativeTo) (Transform.cs:393): Space.Self turns the axis with TransformDirection first, then the
    // native RotateAroundInternal(axis, angle * Deg2Rad)
    enum class Space { World, Self };
    void Rotate(const Vector3f& axis, float angle, Space relativeTo);
    void RotateAroundInternal(const Vector3f& worldAxis, float radians);  // Transform::RotateAround

private:
    void SetWorldKeepingPose(const Vector3f& worldPos, const Quaternionf& worldRot);
};

}  // namespace ksp::cameras
