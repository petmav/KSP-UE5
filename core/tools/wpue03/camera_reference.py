#!/usr/bin/env python3
"""WP-UE-03 independent reference: FlightCamera, CameraMouseLook, CameraManager (flight) and PlanetariumCamera.

Written from the decompiled C# (decompiled/KSP-Decompiled/Assembly-CSharp/FlightCamera.cs, PlanetariumCamera.cs, CameraMouseLook.cs,
CameraManager.cs, FlightGlobals.cs getFoR / getAltitudeAtPos / getUpAxis, KSPCameraUtil.cs, Mathfx.cs, AxisBinding*.cs, KeyBinding.cs,
GameSettings.cs) and Unity's managed code (decompiled/KSP-Decompiled/Unity/UnityEngine.CoreModule/UnityEngine/{Vector3, Quaternion,
Mathf, Transform}.cs), NOT from the C++ port. It generates seeded scripted sessions (mouse / key sequences, commands, a scripted world:
vessel poses, orbit values, a terrain sphere), replays them and writes the inputs and the expected camera state of every frame to
core/tests/data/wpue03_reference.json. tests/test_cameras.cpp replays the same inputs through the C++ port and compares bit for bit.

Float rules: managed float code follows the Mono rule (each expression evaluated in double, rounded to float32 where the source stores,
passes, returns or casts: F()); Unity natives are per-operation float32 (each operation rounded: computing one operation in double and
rounding is exact, 53 >= 2 * 24 + 2). The natives (Quaternion.Lerp / LookRotation / AngleAxis / Euler, the transform hierarchy, the
RotateAround of Transform.Rotate) have no C# source: they follow Unity's documented C++ formulation (the same model the C++ uses; see
include/ksp/cameras/camera_natives.hpp), so for them agreement is a consistency check. sinf / cosf of AngleAxis / Euler / RotateAround
are taken from the correctly rounded double (the C++ gate binds the same formulation; the UCRT binding is bounded in its own case).

Usage: python -I core/tools/wpue03/camera_reference.py [--out PATH] [--check]
"""
import argparse
import hashlib
import json
import math
import os
import random
import struct
import sys


HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(CORE, "tests", "data", "wpue03_reference.json")


# ---------------------------------------------------------------------------------------------------------------------------------
# float helpers
# ---------------------------------------------------------------------------------------------------------------------------------
def F(x):
    """round to float32 (a Mono store, or one native operation)"""
    # round to nearest, ties to even, like numpy.float32 (CI has no numpy); struct refuses what rounds past the largest float
    try:
        return struct.unpack("f", struct.pack("f", x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)


def bits(x):
    return struct.unpack("<I", struct.pack("<f", F(x)))[0]


def unbits(u):
    return struct.unpack("<f", struct.pack("<I", u))[0]


PI_F = F(math.pi)
DEG2RAD = F(PI_F / F(180.0))          # (float)Math.PI / 180f, folded by the compiler
HALF_PI = F(PI_F / F(2.0))            # (float)Math.PI / 2f
RAD2DEG = F(57.29578)


def sinf(x):
    return F(math.sin(x))


def cosf(x):
    return F(math.cos(x))


# ---- Mathf (Mathf.cs) -------------------------------------------------------------------------------------------------------------
def clamp(v, lo, hi):
    if v < lo:
        v = lo
    elif v > hi:
        v = hi
    return v


def clamp01(v):
    if v < 0.0:
        return 0.0
    if v > 1.0:
        return 1.0
    return v


def mlerp(a, b, t):          # Mathf.Lerp
    return F(a + (b - a) * clamp01(t))


def inverse_lerp(a, b, v):   # Mathf.InverseLerp
    if a != b:
        return clamp01(F((v - a) / (b - a)))
    return 0.0


def mmin(a, b):
    return a if a < b else b


def mmax(a, b):
    return a if a > b else b


def math_max(a, b):          # System.Math.Max (no NaN here)
    return a if a > b else b


# ---- Vector3 (managed) --------------------------------------------------------------------------------------------------------------
def v3(x, y, z):
    return (F(x), F(y), F(z))


ZERO = (0.0, 0.0, 0.0)
UP = (0.0, 1.0, 0.0)
RIGHT = (1.0, 0.0, 0.0)
FORWARD = (0.0, 0.0, 1.0)
BACK = (0.0, 0.0, -1.0)
QID = (0.0, 0.0, 0.0, 1.0)


def vadd(a, b):
    return (F(a[0] + b[0]), F(a[1] + b[1]), F(a[2] + b[2]))


def vsub(a, b):
    return (F(a[0] - b[0]), F(a[1] - b[1]), F(a[2] - b[2]))


def vneg(a):
    return (-a[0], -a[1], -a[2])


def vmul(a, d):
    return (F(a[0] * d), F(a[1] * d), F(a[2] * d))


def vdiv(a, d):
    return (F(a[0] / d), F(a[1] / d), F(a[2] / d))


def vdot(a, b):
    return F(a[0] * b[0] + a[1] * b[1] + a[2] * b[2])


def vcross(a, b):
    return (F(a[1] * b[2] - a[2] * b[1]), F(a[2] * b[0] - a[0] * b[2]), F(a[0] * b[1] - a[1] * b[0]))


def vmag(a):
    return F(math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]))


def vsqrmag(a):
    return F(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def vnormalized(a):          # Vector3.Normalize
    m = vmag(a)
    if m > F(1e-05):
        return vdiv(a, m)
    return ZERO


def vlerp(a, b, t):          # Vector3.Lerp
    t = clamp01(t)
    return (F(a[0] + (b[0] - a[0]) * t), F(a[1] + (b[1] - a[1]) * t), F(a[2] + (b[2] - a[2]) * t))


def project_on_plane(v, n):  # Vector3.ProjectOnPlane
    num = vdot(n, n)
    if num < 1.401298e-45:
        return v
    num2 = vdot(v, n)
    return (F(v[0] - n[0] * num2 / num), F(v[1] - n[1] * num2 / num), F(v[2] - n[2] * num2 / num))


def smooth_damp(current, target, vel, smooth_time, max_speed, dt):  # Vector3.SmoothDamp (Vector3.cs:186)
    smooth_time = mmax(F(0.0001), smooth_time)
    num4 = F(2.0 / smooth_time)
    num5 = F(num4 * dt)
    num6 = F(1.0 / (1.0 + num5 + F(0.48) * num5 * num5 + F(0.235) * num5 * num5 * num5))
    n7 = F(current[0] - target[0])
    n8 = F(current[1] - target[1])
    n9 = F(current[2] - target[2])
    vector = target
    num10 = F(max_speed * smooth_time)
    num11 = F(num10 * num10)
    num12 = F(n7 * n7 + n8 * n8 + n9 * n9)
    if num12 > num11:
        num13 = F(math.sqrt(num12))
        n7 = F(n7 / num13 * num10)
        n8 = F(n8 / num13 * num10)
        n9 = F(n9 / num13 * num10)
    tx = F(current[0] - n7)
    ty = F(current[1] - n8)
    tz = F(current[2] - n9)
    n14 = F((vel[0] + num4 * n7) * dt)
    n15 = F((vel[1] + num4 * n8) * dt)
    n16 = F((vel[2] + num4 * n9) * dt)
    vx = F((vel[0] - num4 * n14) * num6)
    vy = F((vel[1] - num4 * n15) * num6)
    vz = F((vel[2] - num4 * n16) * num6)
    rx = F(tx + (n7 + n14) * num6)
    ry = F(ty + (n8 + n15) * num6)
    rz = F(tz + (n9 + n16) * num6)
    n20 = F(vector[0] - current[0])
    n21 = F(vector[1] - current[1])
    n22 = F(vector[2] - current[2])
    n23 = F(rx - vector[0])
    n24 = F(ry - vector[1])
    n25 = F(rz - vector[2])
    if n20 * n23 + n21 * n24 + n22 * n25 > 0.0:
        rx, ry, rz = vector
        vx = F(n23 / dt)
        vy = F(n24 / dt)
        vz = F(n25 / dt)
    return (rx, ry, rz), (vx, vy, vz)


# ---- Quaternion (managed operators) ---------------------------------------------------------------------------------------------
def qmul(l, r):              # Quaternion.cs:176
    lx, ly, lz, lw = l
    rx, ry, rz, rw = r
    return (F(lw * rx + lx * rw + ly * rz - lz * ry), F(lw * ry + ly * rw + lz * rx - lx * rz),
            F(lw * rz + lz * rw + lx * ry - ly * rx), F(lw * rw - lx * rx - ly * ry - lz * rz))


def qrot(q, p):              # Quaternion.cs:181
    x, y, z, w = q
    num = F(x * 2.0)
    num2 = F(y * 2.0)
    num3 = F(z * 2.0)
    num4 = F(x * num)
    num5 = F(y * num2)
    num6 = F(z * num3)
    num7 = F(x * num2)
    num8 = F(x * num3)
    num9 = F(y * num3)
    num10 = F(w * num)
    num11 = F(w * num2)
    num12 = F(w * num3)
    return (F((1.0 - (num5 + num6)) * p[0] + (num7 - num12) * p[1] + (num8 + num11) * p[2]),
            F((num7 + num12) * p[0] + (1.0 - (num4 + num6)) * p[1] + (num9 - num10) * p[2]),
            F((num8 - num11) * p[0] + (num9 + num10) * p[1] + (1.0 - (num4 + num5)) * p[2]))


# ---- natives (per-operation float32) -------------------------------------------------------------------------------------------------
def n_sqrt(x):
    return F(math.sqrt(x))


def n_dot4(a, b):
    s = F(a[0] * b[0])
    s = F(s + F(a[1] * b[1]))
    s = F(s + F(a[2] * b[2]))
    return F(s + F(a[3] * b[3]))


def n_inverse(q):
    return (-q[0], -q[1], -q[2], q[3])


def n_normalize_safe(q):
    m = n_sqrt(n_dot4(q, q))
    if m < F(1e-05):
        return QID
    return (F(q[0] / m), F(q[1] / m), F(q[2] / m), F(q[3] / m))


def n_qlerp(a, b, t):        # Quaternion.Lerp: clamp01(t), sign alignment, component lerp, Normalize
    t = clamp01(t)
    if n_dot4(a, b) < 0.0:
        b = (-b[0], -b[1], -b[2], -b[3])
    r = tuple(F(a[i] + F(t * F(b[i] - a[i]))) for i in range(4))
    m = n_sqrt(n_dot4(r, r))
    return tuple(F(r[i] / m) for i in range(4))


def n_qmul(l, r):            # the native product of the transform hierarchy (x = ((ly*rz - lz*ry) + lw*rx) + rw*lx, cyclic)
    out = [0.0] * 4
    for c in range(3):
        j, k = (c + 1) % 3, (c + 2) % 3
        cross = F(F(l[j] * r[k]) - F(l[k] * r[j]))
        acc = F(cross + F(l[3] * r[c]))
        out[c] = F(acc + F(r[3] * l[c]))
    d0, d1, d2 = F(l[0] * r[0]), F(l[1] * r[1]), F(l[2] * r[2])
    out[3] = F(F(F(l[3] * r[3]) - d0) - F(d1 + d2))
    return tuple(out)


def n_rotate(q, v):          # RotateVectorByQuat
    x, y, z = F(q[0] * 2.0), F(q[1] * 2.0), F(q[2] * 2.0)
    xx, yy, zz = F(q[0] * x), F(q[1] * y), F(q[2] * z)
    xy, xz, yz = F(q[0] * y), F(q[0] * z), F(q[1] * z)
    wx, wy, wz = F(q[3] * x), F(q[3] * y), F(q[3] * z)
    m = ((F(1.0 - F(yy + zz)), F(xy - wz), F(xz + wy)),
         (F(xy + wz), F(1.0 - F(xx + zz)), F(yz - wx)),
         (F(xz - wy), F(yz + wx), F(1.0 - F(xx + yy))))
    return tuple(F(F(F(m[i][0] * v[0]) + F(m[i][1] * v[1])) + F(m[i][2] * v[2])) for i in range(3))


def n_normalize3(v):
    s = F(F(F(v[0] * v[0]) + F(v[1] * v[1])) + F(v[2] * v[2]))
    m = n_sqrt(s)
    return (F(v[0] / m), F(v[1] / m), F(v[2] / m))


def angle_axis(angle, axis):  # AxisAngleToQuaternionSafe(axis, Deg2Rad(angle)): deg / 360 * 2 * kPI
    rad = F(F(F(angle / F(360.0)) * F(2.0)) * PI_F)
    mag = n_sqrt(F(F(F(axis[0] * axis[0]) + F(axis[1] * axis[1])) + F(axis[2] * axis[2])))
    if mag > F(1e-06):
        half = F(rad * F(0.5))
        w = cosf(half)
        s = F(sinf(half) / mag)
        return (F(s * axis[0]), F(s * axis[1]), F(s * axis[2]), w)
    return QID


def axis_angle_rad(axis, rad):  # AxisAngleToQuaternion (unit axis)
    half = F(rad * F(0.5))
    s, c = sinf(half), cosf(half)
    return (F(s * axis[0]), F(s * axis[1]), F(s * axis[2]), c)


def euler(e):                # Quaternion.Euler(Vector3): euler * Deg2Rad (managed), then EulerToQuaternion: (qY * qX) * qZ
    ex, ey, ez = F(e[0] * DEG2RAD), F(e[1] * DEG2RAD), F(e[2] * DEG2RAD)
    hx, hy, hz = F(ex / F(2.0)), F(ey / F(2.0)), F(ez / F(2.0))
    qx = (sinf(hx), 0.0, 0.0, cosf(hx))
    qy = (0.0, sinf(hy), 0.0, cosf(hy))
    qz = (0.0, 0.0, sinf(hz), cosf(hz))

    def mul(l, r):  # per-operation, the source order lw*rx + lx*rw + ly*rz - lz*ry
        return (F(F(F(F(l[3] * r[0]) + F(l[0] * r[3])) + F(l[1] * r[2])) - F(l[2] * r[1])),
                F(F(F(F(l[3] * r[1]) + F(l[1] * r[3])) + F(l[2] * r[0])) - F(l[0] * r[2])),
                F(F(F(F(l[3] * r[2]) + F(l[2] * r[3])) + F(l[0] * r[1])) - F(l[1] * r[0])),
                F(F(F(F(l[3] * r[3]) - F(l[0] * r[0])) - F(l[1] * r[1])) - F(l[2] * r[2])))
    return mul(mul(qy, qx), qz)


def matrix_to_quaternion(m):
    trace = F(F(m[0][0] + m[1][1]) + m[2][2])
    q = [0.0] * 4
    if trace > 0.0:
        root = n_sqrt(F(trace + 1.0))
        q[3] = F(0.5 * root)
        root = F(0.5 / root)
        q[0] = F(F(m[2][1] - m[1][2]) * root)
        q[1] = F(F(m[0][2] - m[2][0]) * root)
        q[2] = F(F(m[1][0] - m[0][1]) * root)
    else:
        nxt = [1, 2, 0]
        i = 0
        if m[1][1] > m[0][0]:
            i = 1
        if m[2][2] > m[i][i]:
            i = 2
        j = nxt[i]
        k = nxt[j]
        root = n_sqrt(F(F(F(m[i][i] - m[j][j]) - m[k][k]) + 1.0))
        q[i] = F(0.5 * root)
        root = F(0.5 / root)
        q[3] = F(F(m[k][j] - m[j][k]) * root)
        q[j] = F(F(m[j][i] + m[i][j]) * root)
        q[k] = F(F(m[k][i] + m[i][k]) * root)
    mag = n_sqrt(F(F(F(F(q[0] * q[0]) + F(q[1] * q[1])) + F(q[2] * q[2])) + F(q[3] * q[3])))
    return tuple(F(c / mag) for c in q)


def look_rotation(fwd, up):  # LookRotationToMatrix + MatrixToQuaternion
    z = list(fwd)
    mag = n_sqrt(F(F(F(z[0] * z[0]) + F(z[1] * z[1])) + F(z[2] * z[2])))
    if mag < F(1e-05):
        return QID
    z = [F(c / mag) for c in z]
    x = [F(F(up[1] * z[2]) - F(up[2] * z[1])), F(F(up[2] * z[0]) - F(up[0] * z[2])), F(F(up[0] * z[1]) - F(up[1] * z[0]))]
    mag = n_sqrt(F(F(F(x[0] * x[0]) + F(x[1] * x[1])) + F(x[2] * x[2])))
    if mag < F(1e-05):
        return QID
    x = [F(c / mag) for c in x]
    y = [F(F(z[1] * x[2]) - F(z[2] * x[1])), F(F(z[2] * x[0]) - F(z[0] * x[2])), F(F(z[0] * x[1]) - F(z[1] * x[0]))]
    sqr = F(F(F(y[0] * y[0]) + F(y[1] * y[1])) + F(y[2] * y[2]))
    dist = F(sqr - 1.0)
    if dist < 0.0:
        dist = -dist
    if not dist < F(1e-06):
        return QID
    m = [[x[r], y[r], z[r]] for r in range(3)]
    return matrix_to_quaternion(m)


# ---- the transform hierarchy (Transform.cs + the native model) ------------------------------------------------------------------------
class Scene:
    """a scene transform (a vessel's / part's / map object's): world pose only"""

    def __init__(self, pos=ZERO, rot=QID):
        self.pos, self.rot = pos, rot


class Tr:
    def __init__(self):
        self.parent = None          # Scene or Tr
        self.lp = ZERO
        self.lr = QID

    def ppos(self):
        return self.parent.pos if isinstance(self.parent, Scene) else self.parent.position()

    def prot(self):
        return self.parent.rot if isinstance(self.parent, Scene) else self.parent.rotation()

    def position(self):
        if self.parent is None:
            return self.lp
        r = n_rotate(self.prot(), self.lp)
        p = self.ppos()
        return (F(p[0] + r[0]), F(p[1] + r[1]), F(p[2] + r[2]))

    def rotation(self):
        if self.parent is None:
            return self.lr
        return n_qmul(self.prot(), self.lr)

    def set_position(self, p):
        if self.parent is None:
            self.lp = p
            return
        pp = self.ppos()
        self.lp = n_rotate(n_inverse(self.prot()), (F(p[0] - pp[0]), F(p[1] - pp[1]), F(p[2] - pp[2])))

    def set_rotation(self, q):
        if self.parent is None:
            self.set_local_rotation(q)
        else:
            self.set_local_rotation(n_qmul(n_inverse(self.prot()), q))

    def set_local_rotation(self, q):
        self.lr = n_normalize_safe(q)

    def up(self):
        return qrot(self.rotation(), UP)

    def right(self):
        return qrot(self.rotation(), RIGHT)

    def transform_point(self, p):
        r = n_rotate(self.rotation(), p)
        pos = self.position()
        return (F(pos[0] + r[0]), F(pos[1] + r[1]), F(pos[2] + r[2]))

    def set_parent(self, parent, stays):
        wp, wr = self.position(), self.rotation()
        self.parent = parent
        if stays:
            self.set_position(wp)
            self.set_rotation(wr)

    def rotate(self, axis, angle, self_space):  # Transform.cs:393
        rad = F(angle * DEG2RAD)
        if self_space:
            axis = n_rotate(self.rotation(), axis)
        self.rotate_around(axis, rad)

    def rotate_around(self, world_axis, rad):
        local = n_rotate(n_inverse(self.rotation()), world_axis)
        sqr = F(F(F(local[0] * local[0]) + F(local[1] * local[1])) + F(local[2] * local[2]))
        if sqr > F(1e-05):
            q = axis_angle_rad(n_normalize3(local), rad)
            self.set_local_rotation(n_qmul(self.lr, q))


# ---------------------------------------------------------------------------------------------------------------------------------
# the input (Input / GameSettings bindings / InputLockManager as far as the cameras read them)
# ---------------------------------------------------------------------------------------------------------------------------------
KC = dict(Tab=9, Escape=27, BackQuote=96, Backslash=92, V=118, C=99, KeypadMinus=269, KeypadPlus=270, UpArrow=273, DownArrow=274,
          RightArrow=275, LeftArrow=276, RightAlt=307, LeftAlt=308, LeftShift=304)
# GameSettings.SetDefaultValues (GameSettings.cs:1241-1354): the camera bindings, no lock mask
BIND = dict(CAMERA_MODE=[KC["C"]], CAMERA_NEXT=[KC["V"]], ZOOM_IN=[KC["KeypadPlus"]], ZOOM_OUT=[KC["KeypadMinus"]],
            CAMERA_ORBIT_UP=[KC["UpArrow"]], CAMERA_ORBIT_DOWN=[KC["DownArrow"]], CAMERA_ORBIT_LEFT=[KC["LeftArrow"]],
            CAMERA_ORBIT_RIGHT=[KC["RightArrow"]], CAMERA_RESET=[KC["BackQuote"]], CAMERA_MOUSE_TOGGLE=[KC["Backslash"]],
            MODIFIER_KEY=[KC["LeftAlt"], KC["RightAlt"]])
FLT_CAMERA_ORBIT_SENS = F(0.04)   # GameSettings.cs:972-974
FLT_CAMERA_ZOOM_SENS = F(0.5)
FLT_CAMERA_WOBBLE = F(0.1)
CAMERA_DOUBLECLICK_MOUSELOOK = False


class Input:
    def __init__(self):
        self.held, self.down = set(), set()
        self.mb_held = self.mb_down = 0
        self.axes = {}
        self.dbl = 0
        self.locks = {}           # InputLockManager: lock id -> mask

    def key(self, name):          # KeyBinding.GetKey (no lock mask: never locked)
        return any(k in self.held for k in BIND[name])

    def key_down(self, name):
        return any(k in self.down for k in BIND[name])

    def axis(self, name):
        return self.axes.get(name, 0.0)

    def wheel(self):              # AXIS_MOUSEWHEEL: AxisBinding("Mouse ScrollWheel", ..., false, sens 1, deadzone 0, scale 1)
        v = F(self.axis("Mouse ScrollWheel") * 1.0)
        if abs(v) < 0.0:
            v = 0.0
        else:
            if v > 0.0:
                v = F((v - 0.0) * (1.0 / (1.0 - 0.0)))
            if v < 0.0:
                v = F((v + 0.0) * (1.0 / (1.0 - 0.0)))
        if v > 0.0:
            v = F(math.pow(clamp01(v), 1.0))
        if v < 0.0:
            v = F(0.0 - F(math.pow(clamp01(abs(v)), 1.0)))
        return v                  # the secondary binding ("None") is 0: |p| >= |s| keeps the primary

    def mouse(self, b):
        return (self.mb_held >> b) & 1 == 1

    def mouse_down(self, b):
        return (self.mb_down >> b) & 1 == 1

    def double_click(self, b):
        return (self.dbl >> b) & 1 == 1

    def lock_mask(self):
        m = 0
        for v in self.locks.values():
            m |= v
        return m

    def unlocked(self, mask):     # InputLockManager.IsUnlocked
        return (self.lock_mask() & mask) == 0


CAMERAMODES = 0x100
CAMERACONTROLS = 0x400
ALL = 0xFFFFFFFFFFFFFFF
MOUSELOOK_LOCK = 0x1800000 | 0x2000000000 | 0x4000000000 | 0x8000000000 | 0x10000000000 | 0x800000000000 | 0x8000000000000 | 0x10000000000000


class MouseLook:  # CameraMouseLook.cs
    def __init__(self, inp):
        self.inp = inp
        self.locked = False

    def get(self, arbitrary=False):
        i = self.inp
        if not i.key_down("CAMERA_MOUSE_TOGGLE") and (not CAMERA_DOUBLECLICK_MOUSELOOK or not i.double_click(1)) and \
                not (not self.locked and arbitrary):
            if self.locked:
                if i.mouse_down(1) or i.double_click(0) or i.double_click(2) or KC["Escape"] in i.down:
                    self.set(False)
                    if i.mouse(1):
                        return True
                return self.locked
            return i.mouse(1)
        self.set(not self.locked)
        return self.locked

    def set(self, lock):
        if lock and not self.locked:
            self.inp.locks["CameraMouseLook"] = MOUSELOOK_LOCK
        if not lock and self.locked:
            self.inp.locks.pop("CameraMouseLook", None)
        self.locked = lock


# ---------------------------------------------------------------------------------------------------------------------------------
# the scripted world of a flight session
# ---------------------------------------------------------------------------------------------------------------------------------
class VesselW:
    def __init__(self, idx):
        self.idx = idx
        self.tr = Scene()          # vesselTransform
        self.ref = None            # ReferenceTransform (None = the vessel transform)
        self.com = ZERO
        self.eva = self.landed = False
        self.ecc = 0.0
        self.pea = 0.0
        self.atm = 0.0
        self.alt = 0.0
        self.radar = 0.0
        self.av = None             # rigidbody angular velocity, None = no Rigidbody
        self.size = (F(2.0), F(10.0), F(2.0))
        self.active_in_hierarchy = True


class PartW:
    def __init__(self):
        self.tr = Scene()
        self.offset = ZERO
        self.vessel = 0
        self.root = False


class World:
    def __init__(self):
        self.body_pos = (0.0, 0.0, 0.0)
        self.body_radius = 600000.0
        self.terrain = None        # terrain sphere radius (None: the raycast never hits)
        self.vessels = [VesselW(0), VesselW(1)]
        self.part = PartW()
        self.active = 0
        self.speed = 0.0
        self.vel = (0.0, 0.0, 0.0)
        self.target = None         # FlightGlobals.fetch.VesselTarget transform position
        self.pause = False
        self.ui_showing = True
        self.over_ui = False

    def body_alt(self, p):         # getAltitudeAtPos(Vector3, body): (float)(Vector3d.Distance((Vector3d)p, body.position) - Radius)
        d = math.sqrt((p[0] - self.body_pos[0]) ** 2 + (p[1] - self.body_pos[1]) ** 2 + (p[2] - self.body_pos[2]) ** 2)
        return F(d - self.body_radius)

    def raycast(self, origin, direction, max_dist):
        """the fixture terrain: a sphere of radius `terrain` around the body centre, hit along the ray (double maths, the point rounded
        to float); the C++ fixture computes the same formula"""
        if self.terrain is None:
            return None
        ox, oy, oz = origin[0] - self.body_pos[0], origin[1] - self.body_pos[1], origin[2] - self.body_pos[2]
        dx, dy, dz = direction
        b = ox * dx + oy * dy + oz * dz
        c = ox * ox + oy * oy + oz * oz - self.terrain * self.terrain
        disc = b * b - c
        if disc < 0.0:
            return None
        t = -b - math.sqrt(disc)
        if t < 0.0 or t > max_dist:
            return None
        return (F(origin[0] + dx * t), F(origin[1] + dy * t), F(origin[2] + dz * t))


# ---------------------------------------------------------------------------------------------------------------------------------
# FlightCamera
# ---------------------------------------------------------------------------------------------------------------------------------
AUTO, FREE, ORBITAL, CHASE, LOCKED = range(5)
T_NONE, T_VESSEL, T_PART, T_TRANSFORM = range(4)
SRF_NORTH, SRF_VEL, SRF_HDG, OBT_ABS, OBT_PLN, OBT_VEL, OBT_CTR, SHP_REL = range(8)
CH_PARKED, CH_VELOCITY, CH_SRFUP, CH_YUP, CH_NULL = range(5)
CAMERA_DEPTH_TO_UNLOCK = None  # PhysicsGlobals.CameraDepthToUnlock: set per run (the C++ reads PhysicsGlobals)


class FlightCam:
    def __init__(self, world, inp, mlook):
        self.w, self.i, self.ml = world, inp, mlook
        # serialized fields (FlightCamera.cs:45-216)
        self.minPitch, self.maxPitch = F(-0.95), F(1.55)
        self.startDistance, self.maxDistance, self.minDistance = F(30.0), F(150000.0), F(3.0)
        self.minDistOnDestroy, self.maxDistOnDestroy = F(75.0), F(400.0)
        self.minHeightAtMaxDist, self.minHeightAtMinDist = F(10000.0), F(10.0)
        self.minHeight = 0.0
        self.orbitSensitivity, self.zoomScaleFactor, self.sharpness = F(0.05), F(1.2), F(10.0)
        self.pivotTranslateSharpness, self.orientationSharpness, self.cameraWobbleSensitivity = F(0.5), F(0.05), F(0.1)
        self.camPitch = self.camHdg = self.cameraAlt = 0.0
        self.fovDefault, self.fovMin, self.fovMax, self.FieldOfView = F(60.0), F(20.0), F(160.0), F(60.0)
        self.backoffFactor, self.backoffPadding = F(1.5), F(10.0)
        self.mainFov = F(60.0)
        self.near = F(0.21)
        self.vesselTarget = None   # vessel index
        self.partTarget = False
        self.targetMode = T_NONE
        self.target = None         # 'pivot' or a Scene
        self.mode, self.autoMode = AUTO, FREE
        self.FoRMode = SRF_NORTH
        self.updateActive = True
        self.FoR = self.tgtFoR = self.lastFoR = QID
        self.distance = 0.0
        self.endPos = ZERO
        self.terrainPitch = self.meshPitch = self.endPitch = self.localPitch = self.lastLocalPitch = 0.0
        self.offsetPitch = self.offsetHdg = 0.0
        self.nextMove = ZERO
        self.FoRlerp = 0.0
        self.chaseMode, self.chasePrev = CH_PARKED, CH_NULL
        self.chaseFwd = self.chaseFUp = self.chaseOrt = ZERO
        self.upAxis = ZERO
        self.pivot = Tr()
        self.cam = Tr()
        self.cam.set_parent(self.pivot, True)  # Start: base.transform.parent = pivot
        self.messages = 0
        self.gameobject_active = True

    # ---- world access ----
    def av(self):
        return self.w.vessels[self.w.active]

    def vt(self, idx):
        return self.w.vessels[idx].tr

    def alt_at(self, p):
        return self.w.body_alt(p)

    # FlightGlobals.getFoR (FlightGlobals.cs:1594) with ActiveVessel.ReferenceTransform and mainBody
    def flightglobals_for(self, mode):
        v = self.av()
        ref = v.ref if v.ref is not None else v.tr
        b = self.w.body_pos
        d = (ref.pos[0] - b[0], ref.pos[1] - b[1], ref.pos[2] - b[2])
        m = math.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
        up = (F(d[0] / m), F(d[1] / m), F(d[2] / m)) if m > 0.0 else ZERO
        if mode == SRF_NORTH:
            return look_rotation(qrot(angle_axis(F(90.0), vcross(UP, up)), vneg(up)), up)
        if mode == SHP_REL:
            return look_rotation(qrot(ref.rot, UP), vneg(qrot(ref.rot, FORWARD)))
        if mode == OBT_CTR:
            return look_rotation(vneg(up), UP)
        return QID

    def get_camera_for(self, mode):
        self.FoRMode = mode
        return self.flightglobals_for(mode)

    def update_for(self, q, t):
        self.tgtFoR = q
        h = mlerp(0.0, 1.0, F(t * t * (3.0 - 2.0 * t)))  # Mathfx.Hermite(0, 1, t)
        self.FoR = n_qlerp(self.lastFoR, self.tgtFoR, h)

    def auto_mode_for(self, idx):  # FlightCamera.cs:831
        v = self.w.vessels[idx]
        if v.landed:
            return FREE
        if v.ecc < 1.0:
            if v.pea > 0.0 and v.atm < 0.009999999776482582:
                return ORBITAL
            return FREE
        if v.alt > self.w.body_radius * 0.5:
            return ORBITAL
        return FREE

    # ---- targets (FlightCamera.cs:409) ----
    def set_target(self, tgt, keep, mode, owner_vessel=None, owner_part=False):
        self.endPos = ZERO
        self.vesselTarget = None
        self.partTarget = False
        if mode != T_NONE and tgt is not None:
            self.target = tgt
            if mode == T_VESSEL and owner_vessel is not None:
                self.vesselTarget = owner_vessel
                self.targetMode = T_VESSEL
                self.cameraWobbleSensitivity = 0.0 if self.w.vessels[owner_vessel].eva else FLT_CAMERA_WOBBLE
                self.endPos = self.w.vessels[owner_vessel].com
                self.pivot.set_parent(tgt, keep)
                if not keep:
                    self.pivot.lp = self.endPos
            elif owner_part:
                self.partTarget = True
                self.targetMode = T_PART
                self.cameraWobbleSensitivity = FLT_CAMERA_WOBBLE
                self.endPos = self.w.part.offset
                self.pivot.set_parent(tgt, keep)
                if not keep:
                    self.pivot.lp = self.endPos
            else:
                self.targetMode = T_TRANSFORM
                self.endPos = ZERO
                self.pivot.set_parent(tgt, False)
                self.pivot.lp = self.endPos
                self.distance = clamp(self.distance, self.minDistOnDestroy, self.maxDistOnDestroy)
        else:
            self.targetMode = T_NONE
            self.target = "pivot"
            self.distance = clamp(self.distance, self.minDistOnDestroy, self.maxDistOnDestroy)
            self.endPos = self.pivot.position()
            self.pivot.set_parent(None, True)
            self.mode = FREE

    def set_target_vessel(self, idx):
        self.set_target(self.vt(idx), False, T_VESSEL, owner_vessel=idx)

    def set_target_part(self):
        p = self.w.part
        self.set_target(p.tr, False, T_PART, owner_vessel=(p.vessel if p.root else None), owner_part=True)

    def target_active_vessel(self):  # :907
        if self.av().active_in_hierarchy:
            self.set_target_vessel(self.w.active)
        else:
            self.set_target(None, False, T_TRANSFORM)

    def on_target_destroyed(self):   # :919
        if self.targetMode == T_VESSEL:
            if self.vesselTarget != self.w.active:
                self.target_active_vessel()
                return
        elif self.targetMode == T_PART and self.partTarget:
            pv = self.w.part.vessel
            if self.w.part.root:
                if pv != self.w.active:
                    self.target_active_vessel()
                else:
                    self.set_target(None, False, T_NONE)
            else:
                self.set_target_vessel(pv)
            return
        self.set_target(None, False, T_NONE)

    # ---- modes / fov ----
    def set_mode(self, m):           # :503
        self.mode = m
        self.messages += 1
        if m == AUTO:
            self.autoMode = self.auto_mode_for(self.w.active)
        self.lastFoR = self.FoR
        self.FoRlerp = 0.0
        self.offsetHdg = 0.0
        self.offsetPitch = 0.0

    def set_mode_immediate(self, m):
        self.set_mode(m)
        self.FoRlerp = 1.0

    def set_next_mode(self):         # :531
        if self.i.unlocked(CAMERAMODES):
            if self.targetMode != T_VESSEL or self.vesselTarget != self.w.active:
                self.set_target_vessel(self.w.active)
            self.set_mode((self.mode + 1) % 5)

    def set_fov(self, f):
        self.mainFov = f
        self.FieldOfView = f

    def set_distance(self, d):
        self.distance = clamp(d, self.minDistance, self.maxDistance)

    def set_distance_immediate(self, d):
        self.distance = clamp(d, self.minDistance, self.maxDistance)
        self.cam.lp = vmul(BACK, self.distance)

    def adjust_distance_to_fit(self, idx):  # :1076, KSPCameraUtil.GetDistanceToFit
        s = self.w.vessels[idx].size
        tan = F(math.tan(F(self.FieldOfView * DEG2RAD * 0.5)))
        fit = F(mmax(s[0], mmax(s[1], s[2])) * 0.5 * (1.0 / tan))
        data = mmax(F(fit * self.backoffFactor + self.backoffPadding), self.distance)
        self.set_distance(data)

    def on_vessel_change(self, idx):  # :1060
        self.pivot.set_parent(self.vt(idx), True)
        self.cam.set_parent(self.pivot, True)
        self.adjust_distance_to_fit(idx)

    def startup(self):               # :301
        self.near = F(0.21)
        self.camPitch, self.camHdg = F(0.2), F(0.3)
        self.offsetHdg = self.offsetPitch = 0.0
        self.mode = AUTO
        self.distance = self.startDistance
        self.adjust_distance_to_fit(self.w.active)
        self.cam.lp = vmul(BACK, self.distance)
        self.cam.set_local_rotation(QID)
        self.orbitSensitivity, self.zoomScaleFactor = FLT_CAMERA_ORBIT_SENS, FLT_CAMERA_ZOOM_SENS
        self.cameraWobbleSensitivity = FLT_CAMERA_WOBBLE
        self.lastFoR = self.flightglobals_for(OBT_ABS if self.auto_mode_for(self.w.active) == ORBITAL else SRF_NORTH)
        self.FoRlerp = 1.0
        self.set_target_vessel(self.w.active)
        self.set_fov(self.FieldOfView)

    # ---- per frame ----
    def late_update(self, udt):      # :561
        if not self.gameobject_active:
            return
        w, i = self.w, self.i
        if self.vesselTarget is not None:
            self.cameraAlt = self.alt_at(self.cam.position())
        elif self.partTarget:
            self.cameraAlt = self.alt_at(self.cam.position())
            if w.part.vessel != w.active and vsqrmag(vsub(self.cam.position(), self.av().tr.pos)) > 4000000.0:
                self.set_target_vessel(w.active)
                return
        else:
            self.cameraAlt = self.alt_at(self.cam.position())
        if not self.updateActive or self.target is None or (w.pause and w.ui_showing):
            return
        nm = [0.0, 0.0, 0.0]
        if i.unlocked(CAMERACONTROLS) or (w.pause and not w.ui_showing):
            if i.wheel() != 0.0 and not w.over_ui:
                if i.key("MODIFIER_KEY"):
                    self.FieldOfView = clamp(F(self.FieldOfView + i.wheel() * 5.0), self.fovMin, self.fovMax)
                    self.set_fov(self.FieldOfView)
                else:
                    nm[2] = F(clamp(F(self.distance * (1.0 - i.wheel())), self.minDistance, self.maxDistance) - self.distance)
            if i.key("ZOOM_IN"):
                if i.key("MODIFIER_KEY"):
                    self.FieldOfView = clamp(F(self.FieldOfView + 5.0 * udt), self.fovMin, self.fovMax)
                    self.set_fov(self.FieldOfView)
                else:
                    nm[2] = F(clamp(F(self.distance / (1.0 + self.zoomScaleFactor * F(0.04))), self.minDistance, self.maxDistance) - self.distance)
            if i.key("ZOOM_OUT"):
                if i.key("MODIFIER_KEY"):
                    self.FieldOfView = clamp(F(self.FieldOfView - 5.0 * udt), self.fovMin, self.fovMax)
                    self.set_fov(self.FieldOfView)
                else:
                    nm[2] = F(clamp(F(self.distance * (1.0 + self.zoomScaleFactor * F(0.04))), self.minDistance, self.maxDistance) - self.distance)
            if self.ml.get():
                nm[1] = F(i.axis("Mouse X") * self.orbitSensitivity)
                nm[0] = F(i.axis("Mouse Y") * self.orbitSensitivity)
            nm[1] = F(nm[1] + 0.0 * self.orbitSensitivity)  # AXIS_CAMERA_HDG / PITCH: unbound ("None") = 0
            nm[0] = F(nm[0] + 0.0 * self.orbitSensitivity)
            if i.mouse(2):
                self.offsetHdg = F(self.offsetHdg + i.axis("Mouse X") * self.orbitSensitivity * 0.5)
                self.offsetPitch = F(self.offsetPitch - i.axis("Mouse Y") * self.orbitSensitivity * 0.5)
            if i.double_click(2):
                self.offsetHdg = self.offsetPitch = 0.0
                self.set_fov(self.fovDefault)
            lo, hi = F((0.0 - self.mainFov) * 0.5 * DEG2RAD), F(self.mainFov * 0.5 * DEG2RAD)
            self.offsetPitch = clamp(self.offsetPitch, lo, hi)
            self.offsetHdg = clamp(self.offsetHdg, lo, hi)
            if i.key("CAMERA_ORBIT_UP"):
                nm[0] = F(-1.0 * udt)
            if i.key("CAMERA_ORBIT_DOWN"):
                nm[0] = F(1.0 * udt)
            if i.key("CAMERA_ORBIT_LEFT"):
                nm[1] = F(1.0 * udt)
            if i.key("CAMERA_ORBIT_RIGHT"):
                nm[1] = F(-1.0 * udt)
        self.nextMove = tuple(nm)
        self.FoRlerp = clamp01(F(self.FoRlerp + udt * self.orientationSharpness))
        if self.mode == AUTO:
            if self.autoMode == ORBITAL:
                self.update_for(self.get_camera_for(OBT_ABS), self.FoRlerp)
            elif self.autoMode == FREE:
                self.update_for(self.get_camera_for(SRF_NORTH), self.FoRlerp)
            am = self.auto_mode_for(w.active)
            if self.autoMode != am:
                self.lastFoR = self.FoR
                self.FoRlerp = 0.0
                self.autoMode = am
        elif self.mode == FREE:
            self.update_for(self.get_camera_for(SRF_NORTH), self.FoRlerp)
        elif self.mode == ORBITAL:
            if self.av().radar < 2000.0:
                self.set_mode((self.mode + 1) % 4)
            else:
                self.update_for(self.get_camera_for(OBT_ABS), self.FoRlerp)
        elif self.mode == CHASE:
            self.update_for(self.chase_for(w.active), self.FoRlerp)
        elif self.mode == LOCKED:
            if self.av().eva:
                self.set_mode(FREE)
            else:
                self.update_for(self.get_camera_for(SHP_REL), self.FoRlerp)
        if self.FoRlerp != 1.0:
            self.set_cam_coords(self.cam.position())
        self.camPitch = F(self.camPitch - self.nextMove[0])
        self.camHdg = F(self.camHdg + self.nextMove[1])
        self.distance = F(self.distance + self.nextMove[2])
        self.update_transform(udt)

    def chase_for(self, idx):        # :852
        self.chaseBase = self.auto_mode_for(idx)
        base = self.get_camera_for(OBT_ABS) if self.chaseBase == ORBITAL else self.get_camera_for(SRF_NORTH)
        self.chaseFUp = qrot(base, UP)
        self.chaseFwd = qrot(base, FORWARD)
        w = self.w
        if w.target is not None:
            self.chaseOrt = vnormalized(vsub(w.target, self.vt(idx).pos))
            if self.chaseMode == CH_YUP or abs(vdot(self.chaseOrt, self.chaseFUp)) < F(0.7):
                self.chaseFwd = project_on_plane(self.chaseOrt, self.chaseFUp)
                self.chaseMode = CH_YUP
            if self.chaseBase == ORBITAL and (self.chaseMode == CH_SRFUP or abs(vdot(self.chaseOrt, self.chaseFUp)) > F(0.9)):
                self.chaseFUp = self.chaseFwd
                self.chaseFwd = project_on_plane(self.chaseOrt, self.chaseFwd)
                self.chaseMode = CH_SRFUP
        elif w.speed > 5.0:
            vx, vy, vz = w.vel
            m = math.sqrt(vx * vx + vy * vy + vz * vz)
            vn = (F(vx / m), F(vy / m), F(vz / m)) if m > 0.0 else ZERO
            self.chaseOrt = vn
            if abs(vdot(self.chaseOrt, self.chaseFUp)) < F(0.99):
                self.chaseFwd = project_on_plane(vn, self.chaseFUp)
                self.chaseMode = CH_VELOCITY
            else:
                self.chaseMode = CH_PARKED
        else:
            self.chaseMode = CH_PARKED
        if self.chasePrev != self.chaseMode:
            self.FoRlerp = 0.0
            self.lastFoR = self.FoR
            self.chasePrev = self.chaseMode
        return look_rotation(self.chaseFwd, self.chaseFUp)

    def get_rotation(self, pitch, hdg):  # :1142
        return qmul(qmul(self.tgtFoR, angle_axis(F(hdg * RAD2DEG), UP)), angle_axis(F(pitch * RAD2DEG), RIGHT))

    def set_cam_coords(self, wpos):  # :1105
        v = vsub(wpos, self.pivot.position())
        mag = vmag(v)
        v = vnormalized(v)
        v = qrot(n_inverse(self.FoR), v)
        self.camHdg = F(F(math.atan2(F(0.0 - v[2]), v[0])) - HALF_PI)
        self.camPitch = F(math.atan2(v[1], F(math.sqrt(F(v[0] * v[0] + v[2] * v[2])))))
        self.distance = mag
        self.pivot.set_rotation(self.get_rotation(self.camPitch, self.camHdg))

    def update_transform(self, udt):  # :732
        w, av = self.w, self.av()
        b = w.body_pos
        d = (av.tr.pos[0] - b[0], av.tr.pos[1] - b[1], av.tr.pos[2] - b[2])
        m = math.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
        self.upAxis = (F(d[0] / m), F(d[1] / m), F(d[2] / m)) if m > 0.0 else ZERO
        self.terrainPitch = self.minPitch
        self.meshPitch = self.minPitch
        self.minHeight = mlerp(self.minHeightAtMinDist, self.minHeightAtMaxDist, inverse_lerp(self.minDistance, self.maxDistance, self.distance))
        self.camPitch = mmin(self.maxPitch, self.camPitch)
        if self.FoRMode in (SRF_HDG, SRF_NORTH, SRF_VEL):
            origin = vadd(self.pivot.position(), vmul(self.upAxis, self.distance))
            hit = w.raycast(origin, vneg(self.upAxis), F(self.distance * 2.0))
            if hit is not None:
                self.meshPitch = F(math.atan2(F(self.alt_at(hit) + self.minHeight - self.alt_at(self.pivot.position())),
                                              F(self.distance * F(math.cos(self.camPitch)))))
                self.terrainPitch = mmax(self.terrainPitch, self.meshPitch)
        if self.targetMode == T_NONE:
            num = self.alt_at(self.pivot.transform_point(self.endPos))
            self.endPos = ZERO
        elif self.targetMode == T_VESSEL:
            num = self.alt_at(self.pivot.transform_point(self.endPos))
            self.endPos = w.vessels[self.vesselTarget].com
        elif self.targetMode == T_PART:
            num = self.alt_at(self.pivot.transform_point(self.endPos))
            self.endPos = w.part.offset
        else:
            num = self.alt_at(self.pivot.transform_point(self.endPos))
            self.endPos = ZERO
        if num > CAMERA_DEPTH_TO_UNLOCK:
            a = math.atan2(self.minHeight - num, self.distance * F(math.cos(self.camPitch)))
            self.endPitch = F(math_max(self.camPitch, math_max(self.terrainPitch, a)))
        else:
            self.endPitch = math_max(self.camPitch, self.terrainPitch)
        rot = qmul(qmul(self.FoR, angle_axis(F(self.camHdg * RAD2DEG), UP)), angle_axis(F(self.endPitch * RAD2DEG), RIGHT))
        self.pivot.set_rotation(rot)
        if self.targetMode != T_NONE:
            self.pivot.lp = vlerp(self.pivot.lp, self.endPos, F(self.pivotTranslateSharpness * udt))
        if self.target != "pivot" and self.target is not None:
            rb = self.rigidbody_of(self.target)
            if rb is not None:
                pr = self.pivot.rotation()
                local = vnormalized(qrot(n_inverse(pr), rb))
                tup = qrot(self.target.rot, UP)
                e = vmul(vmul(project_on_plane(local, tup), vmag(rb)), self.cameraWobbleSensitivity)
                self.pivot.set_rotation(qmul(self.pivot.rotation(), euler(e)))
        fxpos = vmul(BACK, self.distance)
        fxrot = look_rotation(vneg(self.cam.lp), UP)
        self.cam.lp = vlerp(self.cam.lp, fxpos, F(self.sharpness * udt))
        self.cam.set_local_rotation(fxrot)
        if self.terrainPitch > self.minPitch and self.camPitch < self.terrainPitch:
            self.localPitch = mmax(mmin(F(self.camPitch - self.endPitch), 0.0), F(-0.87964594))
            if self.localPitch <= F(-0.87964594):
                self.camPitch = self.lastLocalPitch
            else:
                self.lastLocalPitch = self.camPitch
            self.cam.rotate(RIGHT, F(self.localPitch * RAD2DEG), True)
        else:
            self.camPitch = self.endPitch
            self.localPitch = 0.0
            self.lastLocalPitch = 0.0
        self.cam.rotate(self.pivot.up(), F(self.offsetHdg * RAD2DEG), False)
        self.cam.rotate(RIGHT, F(self.offsetPitch * RAD2DEG), True)

    def rigidbody_of(self, scene):
        for v in self.w.vessels:
            if v.tr is scene:
                return v.av
        return None  # a part transform / scene object: no Rigidbody in the fixture

    def state(self):
        cp, cr = self.cam.position(), self.cam.rotation()
        pp, pr = self.pivot.position(), self.pivot.rotation()
        fl = list(cp) + list(cr) + list(pp) + list(pr) + list(self.FoR) + [
            self.camPitch, self.camHdg, self.distance, self.endPitch, self.FoRlerp, self.FieldOfView, self.offsetHdg, self.offsetPitch,
            self.cameraAlt, self.minHeight, self.terrainPitch, self.localPitch]
        ints = [self.mode, self.autoMode, self.targetMode, self.FoRMode, self.messages]
        return [bits(x) for x in fl] + ints


# CameraManager.Update (CameraManager.cs:62) for the flight camera: CAMERA_MODE (no IVA: SetCameraFlight), CAMERA_NEXT
def camera_manager_update(cm, fc, inp, world):
    if not inp.unlocked(CAMERAMODES) or world.pause:
        return
    if inp.key("MODIFIER_KEY") and inp.key_down("CAMERA_MODE"):
        pass
    elif inp.key_down("CAMERA_MODE"):
        if cm["current"] in (0, 3):
            set_camera_flight(cm, fc)
    if inp.key_down("CAMERA_NEXT"):
        if cm["current"] == 0:
            fc.set_next_mode()


def set_camera_flight(cm, fc):     # CameraManager.cs:160
    fc.gameobject_active = True
    fc.mainFov = fc.FieldOfView    # EnableCamera
    fc.set_fov(fc.FieldOfView)     # ResumeFoV
    fc.updateActive = True
    cm["previous"] = cm["current"]
    cm["current"] = 0
    if cm["existingFov"] > 0.0:
        fc.set_fov(cm["existingFov"])
    fc.near = F(0.21)


def set_camera_map(cm, fc):        # CameraManager.cs:196
    if cm["current"] == 0:
        cm["existingFov"] = fc.FieldOfView
    fc.gameobject_active = False
    cm["previous"] = cm["current"]
    cm["current"] = 1
    fc.near = F(0.21)


# ---------------------------------------------------------------------------------------------------------------------------------
# PlanetariumCamera
# ---------------------------------------------------------------------------------------------------------------------------------
INV_SCALE = F(1.0 / F(6000.0))     # ScaledSpace.InverseScaleFactor = 1f / scaleFactor


class MapObj:
    def __init__(self, name, body=False, vessel=False, radius=0.0, sma=0.0, soi=0.0):
        self.name, self.body, self.vessel = name, body, vessel
        self.radius, self.sma, self.soi = radius, sma, soi
        self.tr = Scene()


class MapCam:
    def __init__(self, inp, mlook, targets):
        self.i, self.ml = inp, mlook
        self.minPitch, self.maxPitch = F(-0.95), F(0.95)
        self.startDistance, self.maxDistance, self.minDistance = F(30.0), F(150000.0), F(3.0)
        self.orbitSensitivity, self.zoomScaleFactor, self.sharpness = F(0.5), F(1.2), F(10.0)
        self.camPitch = self.camHdg = 0.0
        self.targets = targets
        self.target = None
        self.tab = False
        self.minRadiusDistance = 0.0
        self.translateSmooth = F(0.1)
        self.cameraVel = ZERO
        self.distance = 0.0
        self.endPos = ZERO
        self.endRot = QID
        self.enabled = True
        self.pivot = Tr()
        self.cam = Tr()
        self.cam.set_parent(self.pivot, True)   # Awake / CreatePivot
        self.messages = 0
        self.active_vessel = None
        self.home = None
        self.pause = False
        self.ira = 0.0

    def start(self):                 # :140
        self.distance = self.startDistance
        self.cam.lp = vmul(BACK, self.distance)
        self.set_target(self.target)

    def set_distance(self, d):
        self.distance = clamp(d, self.minDistance, self.maxDistance)

    def set_target(self, tgt):       # :375
        if tgt is None:
            return
        self.target = tgt
        self.pivot.set_parent(tgt.tr, True)
        self.endPos = ZERO
        if tgt.body:
            self.minRadiusDistance = F(F(tgt.radius) * INV_SCALE * 2.0)
            if self.distance < self.minRadiusDistance:
                self.distance = self.minRadiusDistance
        else:
            self.minRadiusDistance = 0.0
            if tgt.vessel:
                a = F(F(tgt.sma) * INV_SCALE * 0.5)
                self.distance = clamp(self.distance, mmax(a, self.minDistance), self.maxDistance)
        self.cameraVel = ZERO
        self.distance = clamp(self.distance, mmax(self.minDistance, self.minRadiusDistance), self.maxDistance)
        self.messages += 1

    def set_target_idx(self, idx):   # :364
        if 0 <= idx < len(self.targets):
            self.set_target(self.targets[idx])
            return idx
        self.set_target(self.active_vessel)
        return -1

    def find_nearest(self, pos):     # :418
        res, num = None, F(3.4028234663852886e38)
        for m in self.targets:
            if m is None or not m.body:
                continue
            s = vsqrmag(vsub(pos, m.tr.pos))
            if s < num:
                num, res = s, m
        return res

    def remove_target(self, t):      # :345
        if t in self.targets:
            self.targets.remove(t)
        if t is self.target:
            self.set_target(self.find_nearest(self.pivot.position()))

    def activate(self):
        self.cam.set_parent(self.pivot, True)
        self.enabled = True

    def deactivate(self):
        self.cam.set_parent(None, True)
        self.pivot.set_parent(None, True)
        self.pivot.set_local_rotation(QID)
        self.enabled = False

    def orbit(self, dt):
        self.endRot = angle_axis(F(self.camHdg * RAD2DEG + F(self.ira)), UP)
        self.pivot.set_rotation(self.endRot)
        self.pivot.rotate(self.cam.right(), F(self.camPitch * RAD2DEG), False)
        self.cam.lp = vlerp(self.cam.lp, vmul(BACK, self.distance), F(self.sharpness * dt))
        self.cam.set_local_rotation(look_rotation(vneg(self.cam.lp), UP))

    def late_update(self, dt):       # :191
        if not self.enabled or self.target is None or self.pause:
            return
        i = self.i
        if i.unlocked(CAMERACONTROLS) and i.key_down("CAMERA_RESET"):
            if self.active_vessel is not None:
                self.set_target(self.active_vessel)
                a = F(F(self.target.sma) * INV_SCALE * 0.5)
                self.set_distance(clamp(self.distance, mmax(a, self.minDistance), self.maxDistance))
            else:
                self.set_target(self.home)
                self.set_distance(clamp(self.distance, self.startDistance, F(self.target.soi * 1.5 * INV_SCALE)))
        if i.unlocked(CAMERACONTROLS):
            if self.tab and KC["Tab"] in i.down and KC["LeftShift"] not in i.held:
                idx = self.targets.index(self.target) if self.target in self.targets else -1
                self.set_target(self.targets[(idx + 1) % len(self.targets)])
            if self.tab and KC["Tab"] in i.down and KC["LeftShift"] in i.held:
                idx = self.targets.index(self.target) if self.target in self.targets else -1
                self.set_target(self.targets[idx - 1 + (len(self.targets) if idx - 1 < 0 else 0)])
            lo = mmax(self.minDistance, self.minRadiusDistance)
            if i.wheel() != 0.0:
                self.distance = clamp(F(self.distance * (1.0 - i.wheel() * self.zoomScaleFactor)), lo, self.maxDistance)
            if i.key("ZOOM_IN"):
                self.distance = clamp(F(self.distance / (1.0 + self.zoomScaleFactor * F(0.04))), mmax(self.minDistance, self.minRadiusDistance), self.maxDistance)
            if i.key("ZOOM_OUT"):
                self.distance = clamp(F(self.distance * (1.0 + self.zoomScaleFactor * F(0.04))), mmax(self.minDistance, self.minRadiusDistance), self.maxDistance)
            if self.ml.get():
                self.camHdg = F(self.camHdg + i.axis("Mouse X") * self.orbitSensitivity)
                self.camPitch = F(self.camPitch - i.axis("Mouse Y") * self.orbitSensitivity)
            self.camHdg = F(self.camHdg - 0.0 * self.orbitSensitivity)
            self.camPitch = F(self.camPitch - 0.0 * self.orbitSensitivity)
            if i.key("CAMERA_ORBIT_UP"):
                self.camPitch = F(self.camPitch + 1.0 * dt)
            if i.key("CAMERA_ORBIT_DOWN"):
                self.camPitch = F(self.camPitch - 1.0 * dt)
            if i.key("CAMERA_ORBIT_LEFT"):
                self.camHdg = F(self.camHdg + 1.0 * dt)
            if i.key("CAMERA_ORBIT_RIGHT"):
                self.camHdg = F(self.camHdg - 1.0 * dt)
            self.camPitch = clamp(self.camPitch, self.minPitch, self.maxPitch)
            self.orbit(dt)
        if (i.lock_mask() & ALL) == ALL:
            self.orbit(dt)
        self.pivot.lp, self.cameraVel = smooth_damp(self.pivot.lp, self.endPos, self.cameraVel, self.translateSmooth, float("inf"), dt)

    def state(self):
        cp, cr = self.cam.position(), self.cam.rotation()
        pp, pr = self.pivot.position(), self.pivot.rotation()
        fl = list(cp) + list(cr) + list(pp) + list(pr) + list(self.cameraVel) + [self.camPitch, self.camHdg, self.distance, self.minRadiusDistance]
        ti = self.targets.index(self.target) if self.target in self.targets else -1
        return [bits(x) for x in fl] + [ti, self.messages, 1 if self.enabled else 0]


# ---------------------------------------------------------------------------------------------------------------------------------
# sessions
# ---------------------------------------------------------------------------------------------------------------------------------
def fnv64(values):
    h = 14695981039346656037
    for v in values:
        for byte in struct.pack("<I", v & 0xFFFFFFFF):
            h ^= byte
            h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return "%016x" % h


def qnorm(q):
    m = math.sqrt(sum(c * c for c in q))
    return tuple(F(c / m) for c in q)


def rand_quat(rng):
    q = (rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1))
    return qnorm(q)


def fbits3(v):
    return [bits(c) for c in v]


FLIGHT_MODES = ["AUTO", "FREE", "ORBITAL", "CHASE", "LOCKED"]


def make_flight_session(rng, mode_name, k):
    """the scripted inputs and world of one flight session (frames of the world are deltas: absent fields keep their value)"""
    n = 90
    orbital = mode_name == "ORBITAL" or (mode_name in ("AUTO", "CHASE") and k % 3 == 1)
    # the active vessel starts near the origin (KSP's floating origin follows it) above a body of radius 600 km: the body centre lies
    # below it along a random up direction, at the vessel's altitude
    up = qrot(rand_quat(rng), UP)
    if orbital:
        alt = rng.uniform(80000, 2e6)
    elif k % 5 == 4:
        alt = rng.uniform(3000, 30000)
    else:
        alt = rng.uniform(2, 250)
    p0 = (F(rng.uniform(-2, 2)), F(rng.uniform(-2, 2)), F(rng.uniform(-2, 2)))
    radius = 600000.0
    body = {"pos": [p0[i] - up[i] * (radius + alt) for i in range(3)], "radius": radius}
    sessions = {"name": "%s_%02d" % (mode_name, k), "mode": mode_name, "body": body, "depth": bits(F(rng.choice([-50.0, 0.0, 15.0])))}
    # the fixture terrain: a sphere around the body centre near the vessel (above or below it), none in orbit and in some sessions
    sessions["terrain"] = None if orbital or k % 4 == 3 else radius + alt + rng.uniform(-60.0, 25.0)
    vs = []
    for vi in range(2):
        v = {"pos": fbits3(p0) if vi == 0 else
             fbits3((F(p0[0] + rng.uniform(-300, 300)), F(p0[1] + rng.uniform(-50, 50)), F(p0[2] + rng.uniform(-300, 300)))),
             "rot": fbits3(rand_quat(rng)), "com": fbits3((F(rng.uniform(-0.5, 0.5)), F(rng.uniform(-1, 6)), F(rng.uniform(-0.5, 0.5)))),
             "size": fbits3((F(rng.uniform(1, 6)), F(rng.uniform(2, 40)), F(rng.uniform(1, 6)))),
             "eva": 1 if (vi == 1 and k % 5 == 2) else 0, "landed": 1 if (not orbital and k % 2 == 0) else 0,
             "ecc": rng.choice([0.01, 0.3, 0.95, 1.4]) if orbital else rng.uniform(0.0, 0.99),
             "pea": rng.uniform(70000, 900000) if orbital else rng.uniform(-600000, 50000),
             "atm": 0.0 if orbital else rng.uniform(0.0, 1.0),
             "alt": alt, "radar": alt if orbital else rng.uniform(5, 3000),
             "av": fbits3((F(rng.uniform(-0.4, 0.4)), F(rng.uniform(-0.4, 0.4)), F(rng.uniform(-0.4, 0.4)))) if k % 3 != 0 else None,
             "ref": fbits3(rand_quat(rng)) if k % 4 == 1 else None}
        vs.append(v)
    sessions["vessels"] = vs
    sessions["part"] = {"pos": fbits3((F(rng.uniform(-3, 3)), F(rng.uniform(-3, 8)), F(rng.uniform(-3, 3)))), "rot": fbits3(rand_quat(rng)),
                        "offset": fbits3((F(rng.uniform(-0.3, 0.3)), F(rng.uniform(-0.3, 0.3)), F(rng.uniform(-0.3, 0.3)))),
                        "vessel": rng.choice([0, 1]), "root": rng.choice([0, 1])}
    sessions["target"] = None
    if mode_name == "CHASE" and k % 2 == 1:
        # the target vessel at a chosen angle to the chase frame's up axis (the surface up, or world up for the orbital frame): around the
        # 0.7 / 0.9 / 0.99 thresholds of GetChaseFoR
        fup = UP if orbital else up
        tang = vnormalized(vcross(fup, qrot(rand_quat(rng), FORWARD)))
        d = rng.choice([0.65, 0.68, 0.72, 0.75, 0.88, 0.92, 0.95, -0.69, -0.71, 0.2])
        if orbital:  # the Target_SrfUp switch (|dot| > 0.9 against the orbital frame's up)
            d = [0.92, 0.95, 0.905, -0.93][(k // 6) % 4]
        r = rng.uniform(80, 900)
        sessions["target"] = fbits3(tuple(F(p0[i] + r * (d * fup[i] + math.sqrt(1 - d * d) * tang[i])) for i in range(3)))
    frames = []
    wobble = [(rng.uniform(-0.002, 0.002), rng.uniform(-0.002, 0.002), rng.uniform(-0.002, 0.002)) for _ in range(2)]
    drift = [(rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5)) for _ in range(2)]
    held = set()
    for f in range(n):
        fr = {"dt": bits(F(rng.choice([0.02, 0.016666668, 0.033333335, rng.uniform(0.005, 0.05)])))}
        # keys: hold / release camera keys; mouse look (right button), middle button offsets, wheel
        if rng.random() < 0.12:
            key = rng.choice([KC["UpArrow"], KC["DownArrow"], KC["LeftArrow"], KC["RightArrow"], KC["KeypadPlus"], KC["KeypadMinus"],
                              KC["LeftAlt"]])
            if key in held:
                held.discard(key)
            else:
                held.add(key)
        down = []
        if rng.random() < 0.04:
            down.append(KC["Backslash"])  # CAMERA_MOUSE_TOGGLE
        if mode_name != "AUTO" and rng.random() < 0.03:
            down.append(KC["V"])          # CAMERA_NEXT (CameraManager.Update -> SetNextMode)
        if rng.random() < 0.02:
            down.append(KC["C"])          # CAMERA_MODE
        if rng.random() < 0.01:
            down.append(KC["Escape"])
        fr["keys"] = sorted(held | set(down))
        fr["down"] = sorted(down)
        mb = 0
        if rng.random() < 0.45:
            mb |= 2
        if rng.random() < 0.2:
            mb |= 4
        fr["mb"] = mb
        fr["mbd"] = 2 if (mb & 2 and rng.random() < 0.2) else 0
        fr["ax"] = [bits(F(rng.uniform(-6, 6))), bits(F(rng.uniform(-6, 6) + (8.0 if (k + f // 20) % 3 == 0 else 0.0))),
                    bits(F(rng.choice([0.0, 0.0, 0.0, 0.1, -0.1, rng.uniform(-1.5, 1.5)])))]
        fr["dbl"] = (4 if rng.random() < 0.03 else 0) | (1 if rng.random() < 0.02 else 0)
        # commands before the frame's LateUpdate
        cmds = []
        if f == 2:
            if mode_name == "AUTO":
                cmds.append(["setMode", 0])
            else:
                cmds.append(["setModeImmediate" if k % 2 == 0 else "setMode", FLIGHT_MODES.index(mode_name)])
        r = rng.random()
        if f > 5 and r < 0.02:
            cmds.append(["setMode", FLIGHT_MODES.index(mode_name)])
        elif f > 5 and r < 0.03:
            cmds.append(["SetDistance", bits(F(rng.uniform(1, 2000)))])
        elif f > 5 and r < 0.04:
            cmds.append(["SetDistanceImmediate", bits(F(rng.uniform(1, 500)))])
        elif f > 5 and r < 0.05:
            cmds.append(["SetFoV", bits(F(rng.uniform(20, 120)))])
        elif f > 10 and r < 0.055 and k % 5 == 4:
            cmds.append(["SetTargetPart"])
        elif f > 10 and r < 0.06 and k % 5 == 3:
            cmds.append(["ClearTarget"])
        elif f > 10 and r < 0.065 and k % 6 == 5:
            cmds.append(["SwitchVessel"])
        elif f > 10 and r < 0.07:
            cmds.append(["TargetDestroyed"])
        elif f > 10 and r < 0.075:
            cmds.append(["TargetActiveVessel"])
        if f == n // 2 and k % 7 == 6:
            cmds.append(["Map", 1])
        if f == n // 2 + 6 and k % 7 == 6:
            cmds.append(["Map", 0])
        fr["cmd"] = cmds
        # the world moves: positions drift, rotations turn, speed / orbit values change sometimes
        wd = {}
        for vi in range(2):
            if rng.random() < 0.7:
                p = [unbits(c) for c in vs[vi]["pos"]] if f == 0 else None
                wd.setdefault("v%d" % vi, {})["dp"] = fbits3((F(drift[vi][0] * rng.uniform(0, 1)), F(drift[vi][1] * rng.uniform(0, 1)),
                                                              F(drift[vi][2] * rng.uniform(0, 1))))
            if rng.random() < 0.7:
                wd.setdefault("v%d" % vi, {})["rot"] = fbits3(qnorm(tuple(c + rng.uniform(-0.01, 0.01) for c in rand_quat(random.Random(f * 7 + vi)))))
            if rng.random() < 0.05:
                wd.setdefault("v%d" % vi, {})["landed"] = rng.choice([0, 1])
            if rng.random() < 0.05:
                wd.setdefault("v%d" % vi, {})["radar"] = rng.uniform(5, 4000) if not orbital else rng.uniform(1000, 3000)
            if rng.random() < 0.04:
                wd.setdefault("v%d" % vi, {})["pea"] = rng.uniform(-6e5, 9e5)
            if rng.random() < 0.3 and vs[vi]["av"] is not None:
                wd.setdefault("v%d" % vi, {})["av"] = fbits3(tuple(F(c + rng.uniform(-0.05, 0.05)) for c in wobble[vi]))
        if rng.random() < 0.3:
            wd["spd"] = rng.choice([0.0, 3.0, rng.uniform(5.0, 2500.0)])
            wd["vel"] = [rng.uniform(-300, 300), rng.uniform(-300, 300), rng.uniform(-300, 300)]
        if rng.random() < 0.02:
            wd["pause"] = rng.choice([0, 1])
        if rng.random() < 0.02:
            wd["overui"] = rng.choice([0, 1])
        fr["w"] = wd
        frames.append(fr)
    sessions["frames"] = frames
    return sessions


def load_world(s):
    w = World()
    w.body_pos = tuple(s["body"]["pos"])
    w.body_radius = s["body"]["radius"]
    w.terrain = s["terrain"]
    for vi, v in enumerate(s["vessels"]):
        vw = w.vessels[vi]
        vw.tr = Scene(tuple(unbits(c) for c in v["pos"]), tuple(unbits(c) for c in v["rot"]))
        vw.ref = Scene(vw.tr.pos, tuple(unbits(c) for c in v["ref"])) if v["ref"] is not None else None
        vw.com = tuple(unbits(c) for c in v["com"])
        vw.size = tuple(unbits(c) for c in v["size"])
        vw.eva, vw.landed = bool(v["eva"]), bool(v["landed"])
        vw.ecc, vw.pea, vw.atm, vw.alt, vw.radar = v["ecc"], v["pea"], v["atm"], v["alt"], v["radar"]
        vw.av = tuple(unbits(c) for c in v["av"]) if v["av"] is not None else None
    p = s["part"]
    w.part.tr = Scene(tuple(unbits(c) for c in p["pos"]), tuple(unbits(c) for c in p["rot"]))
    w.part.offset = tuple(unbits(c) for c in p["offset"])
    w.part.vessel, w.part.root = p["vessel"], bool(p["root"])
    w.target = tuple(unbits(c) for c in s["target"]) if s["target"] is not None else None
    return w


def apply_world_delta(w, wd):
    for vi in range(2):
        d = wd.get("v%d" % vi)
        if not d:
            continue
        vw = w.vessels[vi]
        if "dp" in d:  # the vessel moves: position += delta (float, as a fixture), the reference transform follows
            dp = tuple(unbits(c) for c in d["dp"])
            vw.tr.pos = (F(vw.tr.pos[0] + dp[0]), F(vw.tr.pos[1] + dp[1]), F(vw.tr.pos[2] + dp[2]))
        if "rot" in d:
            vw.tr.rot = tuple(unbits(c) for c in d["rot"])
        if vw.ref is not None:
            vw.ref.pos = vw.tr.pos
        for key, attr in (("landed", "landed"), ("radar", "radar"), ("pea", "pea")):
            if key in d:
                setattr(vw, attr, bool(d[key]) if key == "landed" else d[key])
        if "av" in d:
            vw.av = tuple(unbits(c) for c in d["av"])
    if "spd" in wd:
        w.speed = wd["spd"]
        w.vel = tuple(wd["vel"])
    if "pause" in wd:
        w.pause = bool(wd["pause"])
    if "overui" in wd:
        w.over_ui = bool(wd["overui"])


def run_flight(s):
    global CAMERA_DEPTH_TO_UNLOCK
    CAMERA_DEPTH_TO_UNLOCK = unbits(s["depth"])
    w = load_world(s)
    inp = Input()
    ml = MouseLook(inp)
    fc = FlightCam(w, inp, ml)
    cm = {"current": 0, "previous": 0, "existingFov": -1.0}
    fc.startup()
    states = [fc.state()]
    for fr in s["frames"]:
        apply_world_delta(w, fr["w"])
        inp.held = set(fr["keys"])
        inp.down = set(fr["down"])
        inp.mb_held, inp.mb_down = fr["mb"], fr["mbd"]
        inp.axes = {"Mouse X": unbits(fr["ax"][0]), "Mouse Y": unbits(fr["ax"][1]), "Mouse ScrollWheel": unbits(fr["ax"][2])}
        inp.dbl = fr["dbl"]
        udt = unbits(fr["dt"])
        for c in fr["cmd"]:
            name = c[0]
            if name == "setMode":
                fc.set_mode(c[1])
            elif name == "setModeImmediate":
                fc.set_mode_immediate(c[1])
            elif name == "SetDistance":
                fc.set_distance(unbits(c[1]))
            elif name == "SetDistanceImmediate":
                fc.set_distance_immediate(unbits(c[1]))
            elif name == "SetFoV":
                fc.set_fov(unbits(c[1]))
            elif name == "SetTargetPart":
                fc.set_target_part()
            elif name == "ClearTarget":
                fc.set_target(None, False, T_NONE)
            elif name == "TargetActiveVessel":
                fc.target_active_vessel()
            elif name == "TargetDestroyed":
                fc.on_target_destroyed()
            elif name == "SwitchVessel":  # FlightGlobals.SetActiveVessel: onVesselChange, then FlightCamera.SetTarget(vessel)
                w.active = 1 - w.active
                fc.on_vessel_change(w.active)
                fc.set_target_vessel(w.active)
            elif name == "Map":
                if c[1]:
                    set_camera_map(cm, fc)
                else:
                    set_camera_flight(cm, fc)
        camera_manager_update(cm, fc, inp, w)
        fc.late_update(udt)
        states.append(fc.state())
    return states


def make_map_session(rng, k):
    n = 90
    bodies = [MapObj("Kerbin", body=True, radius=600000.0, soi=84159286.0), MapObj("Mun", body=True, radius=200000.0, soi=2429559.1)]
    vessel = MapObj("Kerbal X", vessel=True, sma=rng.uniform(6.5e5, 3e6))
    s = {"name": "MAP_%02d" % k, "mode": "MAP", "tab": 1 if k % 2 == 1 else 0,
         "targets": [{"name": m.name, "body": int(m.body), "vessel": int(m.vessel), "radius": m.radius, "sma": m.sma, "soi": m.soi}
                     for m in bodies + [vessel]],
         "initial": rng.choice([0, 1, 2]), "active_vessel": 2 if k % 4 != 3 else -1, "home": 0,
         "ira": bits(F(rng.uniform(0, 360)))}
    # scaled-space poses of the three map objects (MapObject.transform), frame 0 and per-frame motion
    s["poses"] = [{"pos": fbits3((F(rng.uniform(-50, 50)), F(rng.uniform(-50, 50)), F(rng.uniform(-50, 50)))), "rot": fbits3(rand_quat(rng))}
                  for _ in range(3)]
    frames = []
    held = set()
    for f in range(n):
        fr = {"dt": bits(F(rng.choice([0.02, 0.016666668, rng.uniform(0.005, 0.05)])))}
        if rng.random() < 0.12:
            key = rng.choice([KC["UpArrow"], KC["DownArrow"], KC["LeftArrow"], KC["RightArrow"], KC["KeypadPlus"], KC["KeypadMinus"],
                              KC["LeftShift"]])
            held.symmetric_difference_update({key})
        down = []
        if rng.random() < 0.04:
            down.append(KC["BackQuote"])  # CAMERA_RESET
        if rng.random() < 0.05:
            down.append(KC["Tab"])
        if rng.random() < 0.03:
            down.append(KC["Backslash"])
        fr["keys"] = sorted(held | set(down))
        fr["down"] = sorted(down)
        mb = 2 if rng.random() < 0.5 else 0
        fr["mb"] = mb
        fr["mbd"] = 2 if (mb and rng.random() < 0.2) else 0
        fr["ax"] = [bits(F(rng.uniform(-3, 3))), bits(F(rng.uniform(-3, 3))), bits(F(rng.choice([0.0, 0.0, 0.1, -0.1, rng.uniform(-0.5, 0.5)])))]
        fr["dbl"] = 0
        cmds = []
        r = rng.random()
        if f > 3 and r < 0.03:
            cmds.append(["SetTargetIdx", rng.choice([-1, 0, 1, 2, 5])])
        elif f > 3 and r < 0.04:
            cmds.append(["SetDistance", bits(F(rng.uniform(1, 5e4)))])
        elif f > 3 and r < 0.045:
            cmds.append(["Deactivate"])
        elif f > 3 and r < 0.06:
            cmds.append(["Activate"])
        elif f > 3 and r < 0.065 and k % 5 == 4:
            cmds.append(["RemoveVessel"])
        if rng.random() < 0.02:
            cmds.append(["Pause", rng.choice([0, 1])])
        fr["cmd"] = cmds
        wd = {}
        for t in range(3):
            if rng.random() < 0.5:
                wd["p%d" % t] = fbits3((F(rng.uniform(-0.05, 0.05)), F(rng.uniform(-0.05, 0.05)), F(rng.uniform(-0.05, 0.05))))
        if rng.random() < 0.1:
            wd["ira"] = bits(F(rng.uniform(0, 360)))
        fr["w"] = wd
        frames.append(fr)
    s["frames"] = frames
    return s


def run_map(s):
    targets = []
    for t in s["targets"]:
        targets.append(MapObj(t["name"], body=bool(t["body"]), vessel=bool(t["vessel"]), radius=t["radius"], sma=t["sma"], soi=t["soi"]))
    for m, p in zip(targets, s["poses"]):
        m.tr = Scene(tuple(unbits(c) for c in p["pos"]), tuple(unbits(c) for c in p["rot"]))
    inp = Input()
    ml = MouseLook(inp)
    mc = MapCam(inp, ml, list(targets))
    mc.tab = bool(s["tab"])
    mc.active_vessel = targets[s["active_vessel"]] if s["active_vessel"] >= 0 else None
    mc.home = targets[s["home"]]
    mc.ira = unbits(s["ira"])
    mc.target = targets[s["initial"]]
    mc.start()
    states = [mc.state()]
    for fr in s["frames"]:
        for t in range(3):
            d = fr["w"].get("p%d" % t)
            if d:
                dp = tuple(unbits(c) for c in d)
                p = targets[t].tr.pos
                targets[t].tr.pos = (F(p[0] + dp[0]), F(p[1] + dp[1]), F(p[2] + dp[2]))
        if "ira" in fr["w"]:
            mc.ira = unbits(fr["w"]["ira"])
        inp.held = set(fr["keys"])
        inp.down = set(fr["down"])
        inp.mb_held, inp.mb_down = fr["mb"], fr["mbd"]
        inp.axes = {"Mouse X": unbits(fr["ax"][0]), "Mouse Y": unbits(fr["ax"][1]), "Mouse ScrollWheel": unbits(fr["ax"][2])}
        inp.dbl = fr["dbl"]
        dt = unbits(fr["dt"])
        for c in fr["cmd"]:
            if c[0] == "SetTargetIdx":
                mc.set_target_idx(c[1])
            elif c[0] == "SetDistance":
                mc.set_distance(unbits(c[1]))
            elif c[0] == "Deactivate":
                mc.deactivate()
            elif c[0] == "Activate":
                mc.activate()
            elif c[0] == "RemoveVessel":
                mc.remove_target(targets[2])
                if mc.active_vessel is targets[2]:
                    mc.active_vessel = None
            elif c[0] == "Pause":
                mc.pause = bool(c[1])
        mc.late_update(dt)
        states.append(mc.state())
    return states


def build(per_mode):
    rng = random.Random(20261220)
    out = {"origin": "core/tools/wpue03/camera_reference.py (seed 20261220): scripted sessions; expected values from this independent "
                     "Python port of FlightCamera.cs / PlanetariumCamera.cs / CameraMouseLook.cs / CameraManager.cs",
           "flight": [], "map": []}
    total = 0
    for mode_name in FLIGHT_MODES:
        for k in range(per_mode):
            s = make_flight_session(rng, mode_name, k)
            states = run_flight(s)
            s["expect"] = [fnv64(st) for st in states]
            s["final"] = states[-1]
            s["checkpoints"] = {str(i): states[i] for i in range(0, len(states), 15)}
            out["flight"].append(s)
            total += len(states)
    for k in range(per_mode):
        s = make_map_session(rng, k)
        states = run_map(s)
        s["expect"] = [fnv64(st) for st in states]
        s["final"] = states[-1]
        s["checkpoints"] = {str(i): states[i] for i in range(0, len(states), 15)}
        out["map"].append(s)
        total += len(states)
    out["frames_total"] = total
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--per-mode", type=int, default=20)
    ap.add_argument("--check", action="store_true", help="regenerate and compare with the committed file")
    a = ap.parse_args()
    out = build(a.per_mode)
    text = json.dumps(out, separators=(",", ":"), sort_keys=True)
    if a.check:
        with open(a.out, encoding="utf-8") as f:
            same = f.read() == text
        print("identical" if same else "DIFFERENT")
        return 0 if same else 1
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("%s: %d flight + %d map sessions, %d frames, sha256 %s" % (a.out, len(out["flight"]), len(out["map"]), out["frames_total"],
                                                                     hashlib.sha256(text.encode()).hexdigest()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
