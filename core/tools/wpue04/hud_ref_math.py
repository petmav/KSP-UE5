"""WP-UE-04 reference, part 1: runtime numerics written from the decompiled C# and Unity's documented native formulations.

No kspcore code is imported or run. Managed UnityEngine float code follows the Mono rule (an expression is evaluated in double and
rounded to float32 where the C# stores, passes, returns or casts a float); Unity's native Quaternion functions (Euler, LookRotation,
AngleAxis, Inverse, eulerAngles' QuaternionToEuler) are per-operation float32. check_natives() compares the native functions with
the in-game capture harness/captures/out/math_shim_native.json (CAPTURE-SPEC C3), which is what makes them evidence and not a copy.
.NET number formatting follows Mono's NumberFormatter: 17 significant digits, rounded half up to 15 (double) or 7 (float), then to
the format's decimals.
"""
import json
import math
import os
import struct
from decimal import Decimal, ROUND_HALF_UP, ROUND_HALF_EVEN

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE
while not os.path.exists(os.path.join(ROOT, "harness", "compare", "compare.py")):
    parent = os.path.dirname(ROOT)
    if parent == ROOT:
        raise SystemExit("project root not found")
    ROOT = parent

_FS = struct.Struct("<f")
_DS = struct.Struct("<d")
FLT_MAX = 3.4028234663852886e38
INF = float("inf")


def f32(x):
    """round a double to float32 (IEEE nearest even)"""
    try:
        return _FS.unpack(_FS.pack(x))[0]
    except OverflowError:
        if abs(x) < 3.4028235677973366e38:
            return math.copysign(FLT_MAX, x)
        return math.copysign(INF, x)


def fhex(x):
    return "%08x" % struct.unpack("<I", _FS.pack(x))[0]


def dhex(x):
    return "%016x" % struct.unpack("<Q", _DS.pack(x))[0]


def from_fhex(h):
    return struct.unpack("<f", int(h, 16).to_bytes(4, "little"))[0]


def from_dhex(h):
    return struct.unpack("<d", int(h, 16).to_bytes(8, "little"))[0]


# ---- float32 per-operation helpers (native code) --------------------------------------------------------------------
def fadd(a, b):
    return f32(a + b)


def fsub(a, b):
    return f32(a - b)


def fmul(a, b):
    return f32(a * b)


def fdiv(a, b):
    if b == 0.0:
        if a == 0.0 or a != a:
            return float("nan")
        return math.copysign(INF, a) * math.copysign(1.0, b)
    return f32(a / b)


def fsqrt(a):
    return f32(math.sqrt(a)) if a >= 0 else float("nan")


# Runtime maths of the game that Python cannot reproduce bit for bit on its own: Unity's native sinf / cosf (ucrtbase.dll) and
# System.Math.Acos (the VS2013 CRT, msvcr120_clr0400.dll). On Windows they are called through ctypes (LIBM = "crt"); elsewhere the
# host's correctly rounded functions stand in (LIBM = "host": the test then compares the values that flow from them within a bound).
_UCRT = _MSVCR = None
try:
    import ctypes
    _sysdir = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
    _UCRT = ctypes.CDLL(os.path.join(_sysdir, "ucrtbase.dll"))
    for _fn in ("sinf", "cosf"):
        getattr(_UCRT, _fn).restype = ctypes.c_float
        getattr(_UCRT, _fn).argtypes = [ctypes.c_float]
    for _name in ("msvcr120_clr0400.dll", "msvcr120.dll"):
        try:
            _MSVCR = ctypes.CDLL(os.path.join(_sysdir, _name))
            break
        except OSError:
            pass
    if _MSVCR is not None:
        _MSVCR.acos.restype = ctypes.c_double
        _MSVCR.acos.argtypes = [ctypes.c_double]
except (OSError, ImportError):
    _UCRT = None
LIBM = "crt" if (_UCRT is not None and _MSVCR is not None) else "host"


def sinf(x):
    return _UCRT.sinf(x) if LIBM == "crt" else f32(math.sin(x))


def cosf(x):
    return _UCRT.cosf(x) if LIBM == "crt" else f32(math.cos(x))


def crt_acos(x):  # System.Math.Acos
    return _MSVCR.acos(x) if LIBM == "crt" else math.acos(x)


def atan2f(y, x):
    r = math.atan2(y, x)
    if r == 0.0:
        r = math.copysign(0.0, y)
    return f32(r)


def asinf(x):
    return f32(math.asin(max(-1.0, min(1.0, x)))) if -1.0 <= x <= 1.0 else float("nan")


# ---- managed Vector3 (UnityEngine.CoreModule Vector3.cs, Mono rule) -------------------------------------------------
ZERO = (0.0, 0.0, 0.0)
UP = (0.0, 1.0, 0.0)
RIGHT = (1.0, 0.0, 0.0)
FORWARD = (0.0, 0.0, 1.0)
F_1EM5 = f32(1e-05)
MATHF_EPSILON = 1.401298464324817e-45  # Mathf.Epsilon (FloatMinDenormal; x86 without flush-to-zero)


def v_add(a, b):  # Vector3.cs operator+
    return (f32(a[0] + b[0]), f32(a[1] + b[1]), f32(a[2] + b[2]))


def v_sub(a, b):
    return (f32(a[0] - b[0]), f32(a[1] - b[1]), f32(a[2] - b[2]))


def v_neg(a):  # IL neg: IEEE negation
    return (-a[0], -a[1], -a[2])


def v_mul(a, d):  # Vector3 * float
    return (f32(a[0] * d), f32(a[1] * d), f32(a[2] * d))


def v_div(a, d):
    return (f32(a[0] / d), f32(a[1] / d), f32(a[2] / d))


def v_mag(a):  # (float)Math.Sqrt(x * x + y * y + z * z)
    return f32(math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]))


def v_normalize(a):  # Vector3.Normalize
    m = v_mag(a)
    if m > F_1EM5:
        return v_div(a, m)
    return ZERO


def v_dot(a, b):
    return f32(a[0] * b[0] + a[1] * b[1] + a[2] * b[2])


def v_cross(l, r):
    return (f32(l[1] * r[2] - l[2] * r[1]), f32(l[2] * r[0] - l[0] * r[2]), f32(l[0] * r[1] - l[1] * r[0]))


def v_project_on_plane(v, n):  # Vector3.cs:341
    num = v_dot(n, n)
    if num < MATHF_EPSILON:
        return v
    num2 = v_dot(v, n)
    return (f32(v[0] - n[0] * num2 / num), f32(v[1] - n[1] * num2 / num), f32(v[2] - n[2] * num2 / num))


def v_neq(l, r):  # Vector3.cs operator!= (approximate)
    a, b, c = f32(l[0] - r[0]), f32(l[1] - r[1]), f32(l[2] - r[2])
    num4 = f32(a * a + b * b + c * c)
    return not (num4 < f32(9.9999994e-11))


def clamp01(v):  # Mathf.Clamp01
    if v < 0.0:
        return 0.0
    if v > 1.0:
        return 1.0
    return v


def inverse_lerp(a, b, value):  # Mathf.InverseLerp
    if a != b:
        return clamp01(f32((value - a) / (b - a)))
    return 0.0


# ---- Vector3d (Assembly-CSharp Vector3d.cs) -------------------------------------------------------------------------
def d_add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def d_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def d_mul(a, d):
    return (a[0] * d, a[1] * d, a[2] * d)


def d_mag(a):
    return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def d_normalized(a):  # Vector3d.Normalize: value / magnitude when magnitude > 0
    m = d_mag(a)
    if m > 0.0:
        return (a[0] / m, a[1] / m, a[2] / m)
    return (0.0, 0.0, 0.0)


def to_f(a):  # implicit operator Vector3(Vector3d)
    return (f32(a[0]), f32(a[1]), f32(a[2]))


# ---- managed Quaternion (Quaternion.cs, Mono rule) ------------------------------------------------------------------
def q_mul(l, r):  # Quaternion.cs:176
    lx, ly, lz, lw = l
    rx, ry, rz, rw = r
    return (f32(lw * rx + lx * rw + ly * rz - lz * ry), f32(lw * ry + ly * rw + lz * rx - lx * rz),
            f32(lw * rz + lz * rw + lx * ry - ly * rx), f32(lw * rw - lx * rx - ly * ry - lz * rz))


def q_rot(q, p):  # Quaternion.cs:181 (locals are float stores)
    x, y, z, w = q
    num = f32(x * 2.0)
    num2 = f32(y * 2.0)
    num3 = f32(z * 2.0)
    num4 = f32(x * num)
    num5 = f32(y * num2)
    num6 = f32(z * num3)
    num7 = f32(x * num2)
    num8 = f32(x * num3)
    num9 = f32(y * num3)
    num10 = f32(w * num)
    num11 = f32(w * num2)
    num12 = f32(w * num3)
    return (f32((1.0 - (num5 + num6)) * p[0] + (num7 - num12) * p[1] + (num8 + num11) * p[2]),
            f32((num7 + num12) * p[0] + (1.0 - (num4 + num6)) * p[1] + (num9 - num10) * p[2]),
            f32((num8 - num11) * p[0] + (num9 + num10) * p[1] + (1.0 - (num4 + num5)) * p[2]))


# ---- native Quaternion functions (UnityPlayer.dll, per-operation float32) -------------------------------------------
IDENT = (0.0, 0.0, 0.0, 1.0)
KPI = f32(math.pi)


def nq_inverse(q):  # Quaternion.Inverse: the conjugate (C3 rows)
    return (-q[0], -q[1], -q[2], q[3])


def nq_mul(l, r):  # native operator* (Runtime/Math/Quaternion.h), left to right per operation
    lx, ly, lz, lw = l
    rx, ry, rz, rw = r
    x = fsub(fadd(fadd(fmul(lw, rx), fmul(lx, rw)), fmul(ly, rz)), fmul(lz, ry))
    y = fsub(fadd(fadd(fmul(lw, ry), fmul(ly, rw)), fmul(lz, rx)), fmul(lx, rz))
    z = fsub(fadd(fadd(fmul(lw, rz), fmul(lz, rw)), fmul(lx, ry)), fmul(ly, rx))
    w = fsub(fsub(fsub(fmul(lw, rw), fmul(lx, rx)), fmul(ly, ry)), fmul(lz, rz))
    return (x, y, z, w)


DEG2RAD_MANAGED = f32(math.pi / 180.0)  # (float)Math.PI / 180f folded by the C# compiler


def nq_euler(e):
    """Quaternion.Euler(Vector3): managed euler * ((float)Math.PI / 180f), native EulerToQuaternion: (qY * qX) * qZ."""
    ex, ey, ez = (f32(e[0] * DEG2RAD_MANAGED), f32(e[1] * DEG2RAD_MANAGED), f32(e[2] * DEG2RAD_MANAGED))
    cx, sx = cosf(fdiv(ex, 2.0)), sinf(fdiv(ex, 2.0))
    cy, sy = cosf(fdiv(ey, 2.0)), sinf(fdiv(ey, 2.0))
    cz, sz = cosf(fdiv(ez, 2.0)), sinf(fdiv(ez, 2.0))
    qx = (sx, 0.0, 0.0, cx)
    qy = (0.0, sy, 0.0, cy)
    qz = (0.0, 0.0, sz, cz)
    return nq_mul(nq_mul(qy, qx), qz)


def nq_angle_axis(angle, axis):
    """Quaternion.AngleAxis: AxisAngleToQuaternionSafe(axis, Deg2Rad(angle)); Deg2Rad = deg / 360 * 2 * kPI."""
    rad = fmul(fmul(fdiv(angle, 360.0), 2.0), KPI)
    mag = fsqrt(fadd(fadd(fmul(axis[0], axis[0]), fmul(axis[1], axis[1])), fmul(axis[2], axis[2])))
    if mag > f32(0.000001):
        half = fmul(rad, 0.5)
        w = cosf(half)
        s = fdiv(sinf(half), mag)
        return (fmul(s, axis[0]), fmul(s, axis[1]), fmul(s, axis[2]), w)
    return IDENT


def _matrix_to_quaternion(m):
    """Runtime/Math/Quaternion.cpp MatrixToQuaternion (Shoemake), then q / |q|."""
    trace = fadd(fadd(m[0][0], m[1][1]), m[2][2])
    q = [0.0, 0.0, 0.0, 0.0]
    if trace > 0.0:
        root = fsqrt(fadd(trace, 1.0))
        q[3] = fmul(0.5, root)
        root = fdiv(0.5, root)
        q[0] = fmul(fsub(m[2][1], m[1][2]), root)
        q[1] = fmul(fsub(m[0][2], m[2][0]), root)
        q[2] = fmul(fsub(m[1][0], m[0][1]), root)
    else:
        nxt = (1, 2, 0)
        i = 0
        if m[1][1] > m[0][0]:
            i = 1
        if m[2][2] > m[i][i]:
            i = 2
        j = nxt[i]
        k = nxt[j]
        root = fsqrt(fadd(fsub(fsub(m[i][i], m[j][j]), m[k][k]), 1.0))
        q[i] = fmul(0.5, root)
        root = fdiv(0.5, root)
        q[3] = fmul(fsub(m[k][j], m[j][k]), root)
        q[j] = fmul(fadd(m[j][i], m[i][j]), root)
        q[k] = fmul(fadd(m[k][i], m[i][k]), root)
    mag = fsqrt(fadd(fadd(fadd(fmul(q[0], q[0]), fmul(q[1], q[1])), fmul(q[2], q[2])), fmul(q[3], q[3])))
    return (fdiv(q[0], mag), fdiv(q[1], mag), fdiv(q[2], mag), fdiv(q[3], mag))


def nq_look_rotation(fwd, up):
    """Quaternion.LookRotation(forward, upwards): LookRotationToMatrix (z = forward / |forward|, x = up x z / |x|, y = z x x),
    identity when |forward| or |x| < 1e-5 or | |y|^2 - 1 | >= 1e-6; then MatrixToQuaternion."""
    eps = f32(0.00001)
    mag = fsqrt(fadd(fadd(fmul(fwd[0], fwd[0]), fmul(fwd[1], fwd[1])), fmul(fwd[2], fwd[2])))
    if mag < eps:
        return IDENT
    z = (fdiv(fwd[0], mag), fdiv(fwd[1], mag), fdiv(fwd[2], mag))
    x = (fsub(fmul(up[1], z[2]), fmul(up[2], z[1])), fsub(fmul(up[2], z[0]), fmul(up[0], z[2])),
         fsub(fmul(up[0], z[1]), fmul(up[1], z[0])))
    mag = fsqrt(fadd(fadd(fmul(x[0], x[0]), fmul(x[1], x[1])), fmul(x[2], x[2])))
    if mag < eps:
        return IDENT
    x = (fdiv(x[0], mag), fdiv(x[1], mag), fdiv(x[2], mag))
    y = (fsub(fmul(z[1], x[2]), fmul(z[2], x[1])), fsub(fmul(z[2], x[0]), fmul(z[0], x[2])),
         fsub(fmul(z[0], x[1]), fmul(z[1], x[0])))
    sq = fadd(fadd(fmul(y[0], y[0]), fmul(y[1], y[1])), fmul(y[2], y[2]))
    dist = fsub(sq, 1.0)
    if dist < 0.0:
        dist = -dist
    if not (dist < f32(0.000001)):
        return IDENT
    m = [[x[r], y[r], z[r]] for r in range(3)]
    return _matrix_to_quaternion(m)


def nq_euler_angles(q):
    """Quaternion.eulerAngles: native QuaternionToEuler (matrix, YXZ, asin / atan2 with the 0.999 limits), managed * 57.29578f and
    Internal_MakePositive (Quaternion.cs:240)."""
    x, y, z, w = q
    x2, y2, z2 = fmul(x, 2.0), fmul(y, 2.0), fmul(z, 2.0)
    xx, yy, zz = fmul(x, x2), fmul(y, y2), fmul(z, z2)
    xy, xz, yz = fmul(x, y2), fmul(x, z2), fmul(y, z2)
    wx, wy, wz = fmul(w, x2), fmul(w, y2), fmul(w, z2)
    m00 = fsub(1.0, fadd(yy, zz))
    m01 = fsub(xy, wz)
    m02 = fadd(xz, wy)
    m10 = fadd(xy, wz)
    m11 = fsub(1.0, fadd(xx, zz))
    m12 = fsub(yz, wx)
    m22 = fsub(1.0, fadd(xx, yy))
    if m12 < f32(0.999):
        if m12 > f32(-0.999):
            vx = asinf(-m12)
            vy = atan2f(m02, m22)
            vz = atan2f(m10, m11)
        else:
            vx = fmul(KPI, 0.5)
            vy = atan2f(m01, m00)
            vz = 0.0
    else:
        vx = fmul(-KPI, 0.5)
        vy = atan2f(-m01, m00)
        vz = 0.0
    e = [f32(vx * f32(57.29578)), f32(vy * f32(57.29578)), f32(vz * f32(57.29578))]
    lo = f32(-0.005729578)
    hi = f32(360.0 + lo)
    for i in range(3):
        if e[i] < lo:
            e[i] = f32(e[i] + 360.0)
        elif e[i] > hi:
            e[i] = f32(e[i] - 360.0)
    return tuple(e)


def check_natives():
    """compare the native functions above with the C3 capture; returns {fn: (rows, mismatches)}"""
    d = json.load(open(os.path.join(ROOT, "harness", "captures", "out", "math_shim_native.json"), encoding="utf-8"))
    t = d["tables"][0]
    cols = [c["name"] for c in t["columns"]]
    res = {}
    for row in t["rows"]:
        r = dict(zip(cols, row))
        fn = r["fn"]
        a = [from_fhex(r["a%d_hex" % i]) if r.get("a%d_hex" % i) else None for i in range(14)]
        want = [r["r%d_hex" % i].lower() if r.get("r%d_hex" % i) else None for i in range(16)]
        if fn == "Quaternion.Euler":
            got = nq_euler((a[0], a[1], a[2]))
        elif fn == "Quaternion.LookRotation(fwd,up)":
            got = nq_look_rotation((a[0], a[1], a[2]), (a[3], a[4], a[5]))
        elif fn == "Quaternion.LookRotation(fwd)":
            got = nq_look_rotation((a[0], a[1], a[2]), UP)
        elif fn == "Quaternion.eulerAngles":
            got = nq_euler_angles((a[0], a[1], a[2], a[3]))
        elif fn == "Quaternion.Euler.eulerAngles":
            got = nq_euler_angles((a[0], a[1], a[2], a[3]))  # the row holds the Euler result quaternion
        elif fn == "Quaternion.Inverse":
            got = nq_inverse((a[0], a[1], a[2], a[3]))
        elif fn == "Quaternion.AngleAxis":
            got = nq_angle_axis(a[0], (a[1], a[2], a[3]))
        else:
            continue
        ok = all(fhex(g) == w for g, w in zip(got, want))
        n, bad = res.get(fn, (0, 0))
        res[fn] = (n + 1, bad + (0 if ok else 1))
    return res


def c3_quaternions():
    """recorded game quaternions: the results of the C3 rows Euler / LookRotation / AngleAxis / FromToRotation (in file order)"""
    d = json.load(open(os.path.join(ROOT, "harness", "captures", "out", "math_shim_native.json"), encoding="utf-8"))
    t = d["tables"][0]
    cols = [c["name"] for c in t["columns"]]
    out = []
    for row in t["rows"]:
        r = dict(zip(cols, row))
        if r["fn"] in ("Quaternion.Euler", "Quaternion.LookRotation(fwd,up)", "Quaternion.AngleAxis", "Quaternion.FromToRotation"):
            out.append(tuple(from_fhex(r["r%d_hex" % i]) for i in range(4)))
    return out


def c3_euler_args():
    """recorded game floats: the (x, y) arguments of the C3 Quaternion.Euler rows"""
    d = json.load(open(os.path.join(ROOT, "harness", "captures", "out", "math_shim_native.json"), encoding="utf-8"))
    t = d["tables"][0]
    cols = [c["name"] for c in t["columns"]]
    out = []
    for row in t["rows"]:
        r = dict(zip(cols, row))
        if r["fn"] == "Quaternion.Euler":
            out.append((from_fhex(r["a0_hex"]), from_fhex(r["a1_hex"])))
    return out


# ---- System.Math -----------------------------------------------------------------------------------------------------
def math_round_digits(value, digits):
    """Math.Round(value, digits) = InternalRound(value, digits, ToEven) (Mono mscorlib Math.cs): |value| < 1e16 is scaled by
    10^digits, rounded to even (Math.Round(double)), divided back."""
    if abs(value) < 1e16:
        p = (1.0, 10.0, 100.0, 1000.0, 10000.0, 100000.0, 1000000.0, 10000000.0, 100000000.0, 1000000000.0, 10000000000.0,
             100000000000.0, 1000000000000.0, 10000000000000.0, 100000000000000.0, 1000000000000000.0)[digits]
        v = value * p
        v = round_half_even(v)
        return v / p
    return value


def round_half_even(x):
    if x != x or x in (INF, -INF):
        return x
    f = math.floor(x)
    diff = x - f
    if diff > 0.5:
        r = f + 1.0
    elif diff < 0.5:
        r = f
    else:
        r = f if (f % 2.0) == 0.0 else f + 1.0
    if r == 0.0:
        return math.copysign(0.0, x)
    return r


# ---- Mono number formatting ------------------------------------------------------------------------------------------
def _sig_round(dec, sig):
    """round a positive Decimal half up to `sig` significant digits"""
    if dec == 0:
        return dec
    e = dec.adjusted()
    q = Decimal(1).scaleb(e - sig + 1)
    return dec.quantize(q, rounding=ROUND_HALF_UP)


def _digits(value, is_float):
    """Mono NumberFormatter: 17 correctly rounded significant digits, then half up to 15 (double) / 7 (float)"""
    d = abs(Decimal(value))
    d17 = _sig_round(d, 17)
    return _sig_round(d17, 7 if is_float else 15)


def fmt_fixed(value, decimals, is_float=False):
    """value.ToString("F<decimals>") / the digit part of "0.0", "N0"; returns (negative, integer digits, fraction digits)"""
    d = _digits(value, is_float)
    d = d.quantize(Decimal(1).scaleb(-decimals), rounding=ROUND_HALF_UP)
    neg = math.copysign(1.0, value) < 0 and d != 0
    s = format(d, "f")
    ip, _, fp = s.partition(".")
    return neg, ip, fp


def fmt_custom(value, fmt, is_float=False):
    """the custom patterns [0#]+(.[0#]+)? and "N<d>"""
    if fmt.startswith("N"):
        dec = int(fmt[1:]) if len(fmt) > 1 else 2
        neg, ip, fp = fmt_fixed(value, dec, is_float)
        g = "{:,}".format(int(ip))
        return ("-" if neg else "") + g + ("." + fp if dec > 0 else "")
    ipat, _, fpat = fmt.partition(".")
    min_int = ipat.count("0")
    min_frac = fpat.count("0")
    max_frac = len(fpat)
    neg, ip, fp = fmt_fixed(value, max_frac, is_float)
    while len(fp) > min_frac and fp.endswith("0"):
        fp = fp[:-1]
    ip = ip.zfill(min_int)
    if min_int == 0 and ip == "0":
        ip = ""
    out = ip + ("." + fp if fp else "")
    if out == "":
        out = "0"
    if neg and any(c not in "0." for c in out):
        out = "-" + out
    return out


# ---- localisation (Squad/Localization/dictionary.cfg, en-us) ----------------------------------------------------------
_DICT = None


def loc(key, *args):
    """Localizer.Format(key, args): the en-us text with <<n>> replaced (only plain arguments are used here)"""
    global _DICT
    if _DICT is None:
        _DICT = {}
        path = os.path.join(ROOT, "core", "testdata", "GameData-mirror", "GameData", "Squad", "Localization", "dictionary.cfg")
        inside = False
        depth = 0
        for line in open(path, encoding="utf-8-sig"):
            s = line.strip()
            if s == "en-us":
                inside = True
                continue
            if inside:
                if s == "{":
                    depth += 1
                    continue
                if s == "}":
                    depth -= 1
                    if depth == 0:
                        inside = False
                    continue
                if "=" in s and s.startswith("#"):
                    k, _, v = s.partition("=")
                    _DICT[k.strip()] = v.strip()
    text = _DICT[key]
    for i, a in enumerate(args):
        text = text.replace("<<%d>>" % (i + 1), a)
    return text
