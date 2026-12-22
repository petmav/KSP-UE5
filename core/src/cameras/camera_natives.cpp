// WP-UE-03: native Unity functions and the transform hierarchy of the camera rigs (see include/ksp/cameras/camera_natives.hpp).
// Everything here is per-operation float32 (native code); UNVERIFIED against the game (no capture), see the header.
#include "ksp/cameras/camera_natives.hpp"

#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/ucrt_libm.hpp"

namespace ksp::cameras {

void CameraNativeOps::Reset() {
    AngleAxis = [](float angle, const Vector3f& axis) { return UnityNative::AngleAxis(angle, axis); };
    Euler = [](const Vector3f& e) { return UnityNative::Euler(e); };
    Sinf = nullptr;
    Cosf = nullptr;
}

// Runtime/Math/Quaternion.h Dot (per operation, left to right)
float NativeDot(const Quaternionf& a, const Quaternionf& b) {
    float s = a.x * b.x;
    const float y = a.y * b.y;
    s = s + y;
    const float z = a.z * b.z;
    s = s + z;
    const float w = a.w * b.w;
    s = s + w;
    return s;
}

// Runtime/Math/Quaternion.h NormalizeSafe: identity when the magnitude is below Vector3f::epsilon (1e-5)
Quaternionf NativeNormalizeSafe(const Quaternionf& q) {
    const float mag = UnityNative::SqrtF(NativeDot(q, q));
    if (mag < 0.00001f) return Quaternionf::identity();
    return Quaternionf(q.x / mag, q.y / mag, q.z / mag, q.w / mag);
}

// QuaternionScripting::Lerp -> Runtime/Math/Quaternion.h Lerp(q1, q2, clamp01(t)): component lerp towards q2 (or -q2 when the dot is
// negative), then Normalize (q / |q|)
Quaternionf NativeLerp(const Quaternionf& a, const Quaternionf& b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float bx = b.x, by = b.y, bz = b.z, bw = b.w;
    if (NativeDot(a, b) < 0.0f) {
        bx = -bx;
        by = -by;
        bz = -bz;
        bw = -bw;
    }
    const float dx = bx - a.x, dy = by - a.y, dz = bz - a.z, dw = bw - a.w;
    const float tx = t * dx, ty = t * dy, tz = t * dz, tw = t * dw;
    const Quaternionf r(a.x + tx, a.y + ty, a.z + tz, a.w + tw);
    const float mag = UnityNative::SqrtF(NativeDot(r, r));
    return Quaternionf(r.x / mag, r.y / mag, r.z / mag, r.w / mag);
}

// Runtime/Math/Quaternion.h RotateVectorByQuat
Vector3f NativeRotateVector(const Quaternionf& q, const Vector3f& v) {
    const float x = q.x * 2.0f;
    const float y = q.y * 2.0f;
    const float z = q.z * 2.0f;
    const float xx = q.x * x;
    const float yy = q.y * y;
    const float zz = q.z * z;
    const float xy = q.x * y;
    const float xz = q.x * z;
    const float yz = q.y * z;
    const float wx = q.w * x;
    const float wy = q.w * y;
    const float wz = q.w * z;
    const float m00 = 1.0f - (yy + zz), m01 = xy - wz, m02 = xz + wy;
    const float m10 = xy + wz, m11 = 1.0f - (xx + zz), m12 = yz - wx;
    const float m20 = xz - wy, m21 = yz + wx, m22 = 1.0f - (xx + yy);
    Vector3f r;
    {
        const float a = m00 * v.x, b = m01 * v.y, c = m02 * v.z;
        const float s = a + b;
        r.x = s + c;
    }
    {
        const float a = m10 * v.x, b = m11 * v.y, c = m12 * v.z;
        const float s = a + b;
        r.y = s + c;
    }
    {
        const float a = m20 * v.x, b = m21 * v.y, c = m22 * v.z;
        const float s = a + b;
        r.z = s + c;
    }
    return r;
}

// Runtime/Math/Vector3.h Normalize (v / Magnitude(v), Magnitude = sqrt((x*x + y*y) + z*z))
Vector3f NativeNormalize(const Vector3f& v) {
    const float a = v.x * v.x, b = v.y * v.y, c = v.z * v.z;
    const float s = a + b;
    const float mag = UnityNative::SqrtF(s + c);
    return Vector3f(v.x / mag, v.y / mag, v.z / mag);
}

// Runtime/Math/Quaternion.h AxisAngleToQuaternion(axis, angle): half angle, sin / cos (the UCRT's sinf / cosf)
Quaternionf NativeAxisAngleRad(const Vector3f& axis, float radians) {
    const float half = radians * 0.5f;
    const float s = CameraNativeOps::Sinf ? CameraNativeOps::Sinf(half) : dotnet::NativeSinf(half);
    const float c = CameraNativeOps::Cosf ? CameraNativeOps::Cosf(half) : dotnet::NativeCosf(half);
    return Quaternionf(s * axis.x, s * axis.y, s * axis.z, c);
}

// ---- CameraTransform ------------------------------------------------------------------------------------------------------------

Vector3f CameraTransform::ParentPosition() const {
    if (sceneParent != nullptr) return sceneParent->position;
    if (cameraParent != nullptr) return cameraParent->position();
    return Vector3f::zero();
}

Quaternionf CameraTransform::ParentRotation() const {
    if (sceneParent != nullptr) return sceneParent->rotation;
    if (cameraParent != nullptr) return cameraParent->rotation();
    return Quaternionf::identity();
}

// Transform::GetPosition: parent position + parent rotation * localPosition (scale 1)
Vector3f CameraTransform::position() const {
    if (!HasParent()) return localPosition;
    const Vector3f r = NativeRotateVector(ParentRotation(), localPosition);
    const Vector3f p = ParentPosition();
    return Vector3f(p.x + r.x, p.y + r.y, p.z + r.z);
}

// Transform::GetRotation: parent rotation * localRotation (the native product of WP-17b)
Quaternionf CameraTransform::rotation() const {
    if (!HasParent()) return localRotation;
    return UnityNative::Multiply(ParentRotation(), localRotation);
}

// Transform::SetPosition: localPosition = InverseTransformPoint of the parent
void CameraTransform::SetPosition(const Vector3f& p) {
    if (!HasParent()) {
        localPosition = p;
        return;
    }
    const Vector3f pp = ParentPosition();
    localPosition = NativeRotateVector(UnityNative::Inverse(ParentRotation()), Vector3f(p.x - pp.x, p.y - pp.y, p.z - pp.z));
}

// Transform::SetRotation: SetLocalRotation(Inverse(parent.rotation) * q)
void CameraTransform::SetRotation(const Quaternionf& q) {
    if (!HasParent()) {
        SetLocalRotation(q);
        return;
    }
    SetLocalRotation(UnityNative::Multiply(UnityNative::Inverse(ParentRotation()), q));
}

// Transform::SetLocalRotation: NormalizeSafe
void CameraTransform::SetLocalRotation(const Quaternionf& q) { localRotation = NativeNormalizeSafe(q); }

Vector3f CameraTransform::TransformPoint(const Vector3f& p) const {
    const Vector3f r = NativeRotateVector(rotation(), p);
    const Vector3f pos = position();
    return Vector3f(pos.x + r.x, pos.y + r.y, pos.z + r.z);
}

Vector3f CameraTransform::TransformDirection(const Vector3f& d) const { return NativeRotateVector(rotation(), d); }

Vector3f CameraTransform::InverseTransformDirection(const Vector3f& d) const {
    return NativeRotateVector(UnityNative::Inverse(rotation()), d);
}

void CameraTransform::SetWorldKeepingPose(const Vector3f& worldPos, const Quaternionf& worldRot) {
    SetPosition(worldPos);
    SetRotation(worldRot);
}

// Transform::SetParent(parent, worldPositionStays): with worldPositionStays the world pose is kept (the local values are derived from
// it), else the local values are kept
void CameraTransform::SetParent(const PartTransform* parent, bool worldPositionStays) {
    const Vector3f wp = position();
    const Quaternionf wr = rotation();
    sceneParent = parent;
    cameraParent = nullptr;
    if (worldPositionStays) SetWorldKeepingPose(wp, wr);
}

void CameraTransform::SetParent(const CameraTransform* parent, bool worldPositionStays) {
    const Vector3f wp = position();
    const Quaternionf wr = rotation();
    sceneParent = nullptr;
    cameraParent = parent;
    if (worldPositionStays) SetWorldKeepingPose(wp, wr);
}

// UnityEngine.Transform.Rotate(axis, angle, relativeTo) (Unity/UnityEngine.CoreModule/UnityEngine/Transform.cs, line 393): the managed
// half (TransformDirection for Space.Self, angle * ((float)Math.PI / 180f) rounded as a float argument)
void CameraTransform::Rotate(const Vector3f& axis, float angle, Space relativeTo) {
    const float rad = f32store(fx(angle) * fx(0.0174532924f));
    if (relativeTo == Space::Self)
        RotateAroundInternal(TransformDirection(axis), rad);
    else
        RotateAroundInternal(axis, rad);
}

// Transform::RotateAround(worldAxis, rad): the axis in the transform's own frame, normalised when its square magnitude exceeds
// Vector3f::epsilon (1e-5), localRotation = NormalizeSafe(localRotation * AxisAngleToQuaternion(localAxis, rad))
void CameraTransform::RotateAroundInternal(const Vector3f& worldAxis, float radians) {
    const Vector3f localAxis = InverseTransformDirection(worldAxis);
    const float a = localAxis.x * localAxis.x, b = localAxis.y * localAxis.y, c = localAxis.z * localAxis.z;
    const float s = a + b;
    const float sqr = s + c;
    if (sqr > 0.00001f) {
        const Quaternionf q = NativeAxisAngleRad(NativeNormalize(localAxis), radians);
        SetLocalRotation(UnityNative::Multiply(localRotation, q));
    }
}

}  // namespace ksp::cameras
