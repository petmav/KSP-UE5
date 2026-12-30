#!/usr/bin/env python3
"""Independent reference of the maneuver tool's numbers (WP-07b), written from the decompiled C#, standard library only.

Inputs: the stock bodies from harness/golden/serialized/celestial_bodies.serialized.json (the game's serialized prefab), and from the
dump of tests/test_transfer.cpp only what identifies a case (bodies, parking orbit, dates, flight times) and the world state that
AlignmentTime reads (the body frame's axes and position). Every compared number is recomputed here; none is taken back from the dump.

  transfer_reference.py --bodies <json> --dump <json>
"""
import argparse
import json
import math
import sys

PI = 3.141592653589793
TWO_PI = PI * 2.0
FLOAT_DEG2RAD = 0.01745329238474369          # Orbit.cs:771
G0 = 9.80665                                 # PhysicsGlobals.GravitationalAcceleration
G = 6.67408e-11                              # CelestialBody.cs:462
PORK = 292                                   # TransferTypeSimple.cs:31-33


# ---- vectors ----------------------------------------------------------------------------------------------------------------
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def norm(a): return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
def unit(a):
    m = norm(a)
    return (a[0] / m, a[1] / m, a[2] / m) if m > 1e-05 else (0.0, 0.0, 0.0)


def clamp_radians(a):                        # UtilMath.cs:155
    while a > TWO_PI:
        a -= TWO_PI
    while a < 0.0:
        a += TWO_PI
    return a


def clamp_two_pi(a):
    a = math.fmod(a, TWO_PI)
    return a + TWO_PI if a < 0.0 else a


class Body:
    def __init__(self, name):
        self.name = name
        self.parent = None
        self.children = []
        self.orbit = None
        self.radius = self.mass = self.mu = 0.0
        self.soi = math.inf
        self.rotates = False
        self.rotation_period = self.initial_rotation = 0.0


class Orbit:
    """Orbit.cs for elliptic orbits; vectors in the orbit (Zup) frame."""

    def __init__(self, inc, ecc, sma, lan, argpe, mna, epoch, body):
        self.inc, self.e, self.a, self.lan, self.argpe = inc, ecc, sma, lan, argpe
        self.mna, self.epoch, self.body = mna, epoch, body
        A, B, C = lan * (PI / 180.0), inc * (PI / 180.0), argpe * (PI / 180.0)   # Planetarium.cs:37, :55
        ca, sa, cb, sb, cc, sc = math.cos(A), math.sin(A), math.cos(B), math.sin(B), math.cos(C), math.sin(C)
        self.X = (ca * cc - sa * cb * sc, sa * cc + ca * cb * sc, sb * sc)
        self.Y = ((0.0 - ca) * sc - sa * cb * cc, (0.0 - sa) * sc + ca * cb * cc, sb * cc)
        self.Z = (sa * sb, (0.0 - ca) * sb, cb)
        self.n = math.sqrt(body.mu / (abs(sma) * abs(sma) * abs(sma)))
        self.obt0 = mna / self.n
        self.period = PI * 2.0 / self.n

    def obt(self, ut):                       # Orbit.cs:655
        t = math.fmod(ut - self.epoch + self.obt0, self.period)
        if t > self.period / 2.0:
            t -= self.period
        return t

    def true_anomaly(self, ut):              # Orbit.cs:861, :903
        m = self.obt(ut) * self.n
        e = self.e
        assert e < 0.8, "the stock bodies and the parking orbits are below 0.8"
        d = 1.0
        x = m + e * math.sin(m) + 0.5 * e * e * math.sin(2.0 * m)
        while abs(d) > 1e-07:
            y = x - e * math.sin(x)
            d = (m - y) / (1.0 - e * math.cos(x))
            x += d
        return 2.0 * math.atan2(math.sqrt(1.0 + e) * math.sin(x / 2.0), math.sqrt(1.0 - e) * math.cos(x / 2.0))

    def semi_latus(self): return self.a * (1.0 - self.e * self.e)

    def position(self, ta):                  # Orbit.cs:1102
        c, s = math.cos(ta), math.sin(ta)
        r = self.semi_latus() / (1.0 + self.e * c)
        return mul(add(mul(self.X, c), mul(self.Y, s)), r)

    def velocity(self, ta):                  # Orbit.cs:1144
        c, s = math.cos(ta), math.sin(ta)
        h = math.sqrt(self.body.mu / (self.a * (1.0 - self.e * self.e)))
        return add(mul(self.X, (0.0 - s) * h), mul(self.Y, (c + self.e) * h))

    def pos_at(self, ut): return self.position(self.true_anomaly(ut))
    def vel_at(self, ut): return self.velocity(self.true_anomaly(ut))

    def phase_angle(self, ut):               # Orbit.cs:776
        k = 1.0 if self.inc < 90.0 else -1.0
        x = FLOAT_DEG2RAD * (self.lan + self.argpe * k) + self.true_anomaly(ut) * k
        while x > TWO_PI:
            x -= TWO_PI
        while x < 0.0:
            x += TWO_PI
        return x


def load_bodies(path):
    data = json.load(open(path, encoding="utf-8"))
    assert data["systemScale"] == 1.0 and data["systemTimeScale"] == 1.0
    bodies = {}
    entries = sorted(data["bodies"], key=lambda b: (b["depth"], b["spawnOrder"]))
    for e in entries:
        c = e["celestialBody"]
        b = Body(c["bodyName"])
        b.radius = c["Radius"]
        b.mass = c["Radius"] * c["Radius"] * (c["GeeASL"] * G0) / G              # CelestialBody.cs:462
        b.mu = b.mass * G
        b.rotates = bool(c["rotates"])
        b.rotation_period = c["rotationPeriod"]
        b.initial_rotation = c.get("initialRotation", 0.0)
        bodies[b.name] = b
        parent = e.get("parent")
        if parent:
            p = bodies[parent]
            b.parent = p
            p.children.append(b)
            o = e["orbitDriver"]["orbit"]
            b.orbit = Orbit(o["inclination"], o["eccentricity"], o["semiMajorAxis"], o["LAN"], o["argumentOfPeriapsis"],
                            o["meanAnomalyAtEpoch"], o["epoch"], p)
            b.soi = b.orbit.a * math.pow(b.mass / p.mass, 0.4)                   # CelestialBody.cs:481
    return bodies


# ---- TransferMath -------------------------------------------------------------------------------------------------------------
def has_parent(body, other):                 # CelestialBody.cs:1024 (any ancestor)
    while body.parent is not None:
        if body.parent is other:
            return True
        body = body.parent
    return False


def same_soi(source, target):                # TransferMath.cs:399
    if not has_parent(target, source) and not has_parent(source, target) and source.parent is not None and target.parent is not None:
        # sic: the parent of the source is compared with the target itself, which here is never true
        return source.parent is target
    return True


def relative_inclination(a, b):
    c = max(-1.0, min(1.0, dot(unit(a.Z), unit(b.Z))))
    return math.acos(c) * 57.29578


class OriginNoise(Exception):
    pass


def alignment_time(source, target, start_ut, offset_deg, world):   # TransferMath.cs:16
    so, to = source.orbit, target.orbit
    sameSoi = same_soi(source, target)
    retro = relative_inclination(so, to) > 90.0

    def spin():
        return TWO_PI / to.period - (0.0 if (so.period == 0.0 or not so.body.rotates) else TWO_PI / so.period)

    def wrap(a, rate):
        if a > 0.0 and rate > 0.0:
            a -= TWO_PI
        if a < 0.0:
            a += TWO_PI
        return a

    if sameSoi:
        goal = clamp_radians(PI * (1.0 - math.pow((norm(so.pos_at(start_ut)) + to.a) / (2.0 * to.a), 1.5)))
        ref = so.body
        w = world[ref.name]
        p = so.pos_at(start_ut)
        # worldPos = referenceBody.position + Zup.WorldToLocal(relative position).xzy (Orbit.cs:1102), then
        # BodyFrame.WorldToLocal of that world vector, without swizzling it back (CelestialBody.cs:783: sic)
        zup = world["zup"]
        q = (dot(p, zup["x"]), dot(p, zup["y"]), dot(p, zup["z"]))
        wp = add(tuple(w["position"]), (q[0], q[2], q[1]))
        if norm(wp) < 1e-9 * norm(q):
            raise OriginNoise()           # the source body is at the world's origin: the longitude is that of rounding residue
        r = (dot(wp, w["x"]), dot(wp, w["y"]), dot(wp, w["z"]))
        # a zero frame makes C#'s division NaN and the longitude is then set to 0 (CelestialBody.cs:793)
        lon = math.atan2(r[1] / norm(r), r[0] / norm(r)) * (180.0 / PI) if norm(r) > 0.0 else 0.0
        src = FLOAT_DEG2RAD * (ref.initial_rotation + lon)                       # Orbit.cs:767
        if not ref.rotates and ref.rotation_period != 0.0:
            src += PI * 2.0 / ref.rotation_period * start_ut
        current = clamp_radians(to.phase_angle(start_ut) - src)
        rate = spin()
        a = wrap(current - (goal + offset_deg * (PI / 180.0)), rate)
    elif not retro:
        goal = clamp_radians(PI * (1.0 - math.pow((so.a + to.a) / (2.0 * to.a), 1.5)))
        current = clamp_radians(to.phase_angle(start_ut) - so.phase_angle(start_ut))
        rate = spin()
        a = wrap(current - (goal + offset_deg * (PI / 180.0)), rate)
    else:
        goal = TWO_PI - clamp_radians(PI * (1.0 - math.pow((so.a + to.a) / (2.0 * to.a), 1.5)))
        current = TWO_PI - clamp_radians(to.phase_angle(start_ut) - so.phase_angle(start_ut))
        a = current - (goal + offset_deg * (PI / 180.0))
        rate = TWO_PI / to.period + TWO_PI / so.period
    return abs(a / rate), goal, current


class NoBracket(Exception):
    pass


def root(f, a, b, tol):                      # TransferMath.cs:902
    fa, fb = f(a), f(b)
    if fa * fb >= 0.0:
        return math.nan
    if abs(fa) < abs(fb):
        a, b, fa, fb = b, a, fb, fa
    prev2 = sys.float_info.max
    c, fc = a, fa
    bisected = True
    while fb != 0.0 and abs(a - b) > tol:
        if fa == fc or fb == fc:
            s = b - fb * (b - a) / (fb - fa)
        else:
            s = a * fb * fc / (fa - fb) / (fa - fc) + b * fa * fc / (fb - fa) / (fb - fc) + c * fa * fb / (fc - fa) / (fc - fb)
        q = (3.0 * a + b) / 4.0
        if ((s > q and s < b) or (s < q and s > b)) and (not bisected or not abs(s - b) >= abs(b - c) / 2.0) and \
                (bisected or abs(s - b) < abs(c - prev2) / 2.0):
            if (bisected and abs(b - c) < tol) or (not bisected and abs(c - prev2) < tol):
                s = (a + b) / 2.0
                bisected = True
            else:
                bisected = False
        else:
            s = (a + b) / 2.0
            bisected = True
        fs = f(s)
        prev2 = c
        c, fc = b, fb
        if fa * fs < 0.0:
            b, fb = s, fs
        else:
            a, fa = s, fs
        if abs(fa) < abs(fb):
            a, b, fa, fb = b, a, fb, fa
    return b


def div(a, b):                               # IEEE double division, as the C# has it
    if b != 0.0:
        return a / b
    if a == 0.0 or math.isnan(a):
        return math.nan
    return math.copysign(math.inf, a) * math.copysign(1.0, b)


def sq(v):                                   # Math.Sqrt / Acos / Asin outside the domain: NaN
    return math.sqrt(v) if v >= 0.0 else math.nan


def acos(v):
    return math.acos(v) if -1.0 <= v <= 1.0 else math.nan


def asin(v):
    return math.asin(v) if -1.0 <= v <= 1.0 else math.nan


def superior_lambert(mu, r1, r2, tof):       # TransferMath.cs:1778
    m1, m2 = norm(r1), norm(r2)
    chord = abs(norm(sub(r2, r1)))
    s1 = m1 + m2 + chord
    s2 = m1 + m2 - chord
    k = math.sqrt(s2 / s1)
    if cross(r1, r2)[2] < 0.0:
        k = 0.0 - k
    T = 4.0 * tof * math.sqrt(mu / (s1 * s1 * s1))
    parabolic = 2.0 / 3.0 * (1.0 - k * k * k)

    def fy(x):
        v = math.sqrt(1.0 - k * k * (1.0 - x * x))
        return 0.0 - v if k < 0.0 else v

    def hyper(x):
        y = fy(x)
        a = math.sqrt(x * x - 1.0) if x * x - 1.0 >= 0.0 else math.nan
        b = math.sqrt(y * y - 1.0) if y * y - 1.0 >= 0.0 else math.nan
        return div(PI / 2.0 - math.atan(div(y, b)) - (PI / 2.0 - math.atan(div(x, a))) + x * a - y * b, a * a * a) - T

    def elliptic(x):
        y = fy(x)
        a = math.sqrt(1.0 - x * x) if 1.0 - x * x >= 0.0 else math.nan
        b = math.sqrt(1.0 - y * y) if 1.0 - y * y >= 0.0 else math.nan
        return div(PI / 2.0 - math.atan(div(x, a)) - math.atan(div(b, y)) - x * a + y * b, a * a * a) - T

    try:
        if abs(T - parabolic) < 1e-06:
            x = 1.0
            y = 1.0 if not k < 0.0 else -1.0
        elif T < parabolic:
            lo, hi = 1.0, 2.0
            while hyper(hi) > 0.0:
                lo = hi
                hi *= 2.0
            x = root(hyper, lo, hi, 1e-06)
            y = fy(x)
        else:
            minimum = math.acos(k) + k * math.sqrt(1.0 - k * k)
            if abs(T - minimum) < 1e-06:
                x = 0.0
                y = fy(x)
            else:
                lo, hi = 0.0, 1.0
                if T > minimum:
                    lo, hi = -1.0, 0.0
                x = root(elliptic, lo, hi, 1e-06)
                y = fy(x)
        p = math.sqrt(mu) * (y * (1.0 / math.sqrt(s2)) + x * (1.0 / math.sqrt(s1)))
        q = math.sqrt(mu) * (y * (1.0 / math.sqrt(s2)) - x * (1.0 / math.sqrt(s1)))
        v = mul(sub(r2, r1), p / chord)
        vf = sub(v, mul(r2, q / m2))
        vi = add(v, mul(r1, q / m1))
        return vi, vf
    except (ValueError, ZeroDivisionError, OverflowError):
        # C#: IEEE NaN / infinity instead of an exception
        nan = (math.nan, math.nan, math.nan)
        return nan, nan


def solve_lambert(park, source, target, ut, flight):   # TransferMath.cs:115
    around = source.orbit
    r1 = around.position(around.true_anomaly(ut))
    v1 = around.velocity(around.true_anomaly(ut))
    to = target.orbit
    ta = to.true_anomaly(ut + flight)
    r2, v2 = to.position(ta), to.velocity(ta)
    vi, vf = superior_lambert(to.body.mu, r1, r2, flight)
    out = {"startBurnTime": ut, "transferTime": flight}
    out["ejectionVelocity"] = sub(vi, v1)
    out["captureVelocity"] = sub(v2, vf)
    out["sourceVelocity"] = v1
    ev = norm(out["ejectionVelocity"])
    mu = source.mu
    r = norm(park.pos_at(ut))
    soi = source.soi
    v0 = math.sqrt(mu / r)
    arg = ev * ev + 2.0 * v0 * v0 - 2.0 * mu / soi
    vp = math.sqrt(arg) if arg >= 0.0 else math.nan
    out["vesselSpeed"] = v0
    e = r * vp * vp / mu - 1.0
    ap = r * (1.0 + e) / (1.0 - e)
    if ap > 0.0 and ap <= soi:
        out["ok"] = False
        return out
    z = out["ejectionVelocity"][2]
    if not z == 0.0:
        s = z / ev
        out["ejectionInclination"] = math.asin(s)
        mag = math.sqrt(v0 * v0 + vp * vp - 2.0 * v0 * vp * math.sqrt(1.0 - s * s))
    else:
        out["ejectionInclination"] = 0.0
        mag = vp - v0
    out["transferdV"] = mul(unit(out["ejectionVelocity"]), mag)
    out["ok"] = not math.isnan(ev)
    return out


def sign(v):
    return -1 if v < 0.0 else (1 if v > 0.0 else 0)


def ejection_angle_calc(vsoi, theta, prograde):        # TransferMath.cs:720
    x, y, z = unit(vsoi)
    c = math.cos(theta)
    k = (0.0 - x) / y
    a = 1.0 + k * k
    b = 2.0 * k * c / y
    d = c * c / (y * y) - 1.0
    root_ = sq(b * b - 4.0 * a * d)
    q = -0.5 * (b + root_) if not b < 0.0 else -0.5 * (b - root_)
    px = q / a
    py = k * px + c / y
    side = cross((px, py, 0.0), (x, y, z))[2]
    if math.isnan(side) or math.isnan(theta):
        return 0.0                            # Math.Sign(NaN) throws; KSP logs it and returns 0
    if sign(side) != sign(PI - theta):
        px = d / q
        py = k * px + c / y
    prograde = (prograde[0], prograde[1], 0.0)
    angle = acos(dot((px, py, 0.0), prograde))
    return PI * 2.0 - angle if cross((px, py, 0.0), prograde)[2] < 0.0 else angle


def finalize_lambert(park, source, target, ut, flight):   # TransferMath.cs:180, :354
    d = solve_lambert(park, source, target, ut, flight)
    if not d["ok"]:
        return d
    mu, soi = source.mu, source.soi
    ev = norm(d["ejectionVelocity"])
    v0 = d["vesselSpeed"]
    vp = math.sqrt(ev * ev + 2.0 * v0 * v0 - 2.0 * mu / soi)
    normal = vp * math.sin(d["ejectionInclination"])
    prograde = vp * math.cos(d["ejectionInclination"]) - v0
    r = mu / (v0 * v0)
    e = r * vp * vp / mu - 1.0
    theta = acos((r / (1.0 - e) * (1.0 - e * e) - soi) / (e * soi))
    theta += asin(vp * r / (ev * soi))
    angle = ejection_angle_calc(d["ejectionVelocity"], theta, unit(d["sourceVelocity"]))
    retro = target.orbit.a < source.orbit.a
    if retro:
        angle -= PI
        if angle < 0.0:
            angle += PI * 2.0
    d["ejectAngle"] = angle
    d["retrograde"] = retro
    d["transferdV"] = (0.0, normal, prograde)
    return d


def ejection_angle_now(park, ut, prograde):            # OrbitUtil.cs:36
    p = park.pos_at(ut)
    a = math.fmod((math.atan2(prograde[1], prograde[0]) - math.atan2(p[1], p[0])) * (180.0 / PI), 360.0)
    if a > 180.0:
        a -= 360.0
    if a < -180.0:
        a += 360.0
    return a


def porkchop(park, source, target, earliest, world):   # TransferTypeSimple.cs:362-454
    optimal = alignment_time(source, target, earliest, 0.0, world)[0]
    synodic = abs(1.0 / (1.0 / target.orbit.period - 1.0 / source.orbit.period))
    span = min(2.0 * synodic, 2.0 * source.orbit.period)
    start = park if park.body.parent is None else source.orbit
    a = (start.a + target.orbit.a) * 0.5
    hohmann = PI * math.sqrt(a * a * a / start.body.mu)
    low = max(hohmann - target.orbit.period, hohmann / 2.0)
    high = low + min(2.0 * target.orbit.period, hohmann)
    step_ut = span / (PORK - 1.0)
    step_t = (high - low) / (PORK - 1.0)
    best_ut, best, best_t = earliest + optimal, sys.float_info.max, sys.float_info.max
    for i in range(PORK):
        ut = earliest + i * step_ut
        for j in range(PORK):
            flight = high - j * step_t
            d = solve_lambert(park, source, target, ut, flight)
            if not d["ok"]:
                continue
            dv = norm(d["transferdV"])
            if dv != -1.0 and dv < best:
                best_ut, best, best_t = ut, dv, flight
    if best == sys.float_info.max:
        best_ut = earliest + optimal
    return best_ut, best_t


def snap_ejection(park, source, target, ut, flight):   # TransferTypeSimple.cs:456-500
    d = finalize_lambert(park, source, target, ut, flight)
    angle = d["ejectAngle"]
    if d["retrograde"]:
        angle = -PI + angle
    prograde = source.orbit.vel_at(ut)
    best, at = sys.float_info.max, ut
    for k in range(int(park.period)):
        x = ejection_angle_now(park, ut + k, prograde) * (PI / 180.0)
        if abs(x - angle) < best:
            best, at = abs(x - angle), ut + k
    return at, finalize_lambert(park, source, target, at, flight)


def return_periapsis(park, moon, planet, ut, dv):
    """Two conics, from vis-viva and Kepler's equation: the prograde burn `dv` in the parking orbit around the moon, the hyperbola
    to the edge of the moon's sphere of influence, then the orbit around the planet."""
    r0 = park.pos_at(ut)
    v0 = park.vel_at(ut)
    v = add(v0, mul(unit(v0), dv))
    mu = moon.mu
    h = cross(r0, v)
    evec = sub(mul(cross(v, h), 1.0 / mu), unit(r0))
    e = norm(evec)
    assert e > 1.0, "an escape"
    p = dot(h, h) / mu
    a = p / (1.0 - e * e)                        # negative
    ph = unit(evec)
    qh = unit(cross(h, ph))
    nu0 = math.atan2(dot(r0, qh), dot(r0, ph))
    nu1 = math.acos((p / moon.soi - 1.0) / e)    # outbound

    def time_from_periapsis(nu):
        H = 2.0 * math.atanh(math.sqrt((e - 1.0) / (e + 1.0)) * math.tan(nu / 2.0))
        return (e * math.sinh(H) - H) * math.sqrt((-a) ** 3 / mu)

    t1 = ut + time_from_periapsis(nu1) - time_from_periapsis(nu0)
    speed = math.sqrt(mu / p)
    r1 = mul(add(mul(ph, math.cos(nu1)), mul(qh, math.sin(nu1))), moon.soi)
    v1 = add(mul(ph, -math.sin(nu1) * speed), mul(qh, (e + math.cos(nu1)) * speed))
    r = add(r1, moon.orbit.pos_at(t1))
    w = add(v1, moon.orbit.vel_at(t1))
    sma = 1.0 / (2.0 / norm(r) - dot(w, w) / planet.mu)
    hh = cross(r, w)
    ecc = math.sqrt(max(0.0, 1.0 - dot(hh, hh) / (planet.mu * sma)))
    return sma * (1.0 - ecc)


# ---- comparison -----------------------------------------------------------------------------------------------------------------
class Check:
    def __init__(self):
        self.worst = {}
        self.failures = []

    def value(self, table, what, got, want, rel=1e-9, floor=1e-9):
        if isinstance(want, (tuple, list)):
            scale = max(norm(want), 1.0)
            for g, w in zip(got, want):
                self._one(table, what, g, w, rel, floor, scale)
        else:
            self._one(table, what, got, want, rel, floor, abs(want) if not math.isnan(want) else 1.0)

    def _one(self, table, what, got, want, rel, floor, scale):
        got = float(got)
        t = self.worst.setdefault(table, [0, 0.0, 0.0])
        t[0] += 1
        if math.isnan(want) or math.isnan(got):
            if not (math.isnan(want) and math.isnan(got)):
                self.failures.append(f"{table} {what}: core {got} reference {want}")
            return
        d = abs(got - want)
        t[1] = max(t[1], d)
        t[2] = max(t[2], d / scale if scale > 0 else 0.0)
        if d > floor and d > rel * scale:
            self.failures.append(f"{table} {what}: core {got!r} reference {want!r}")

    def true(self, table, what, ok):
        t = self.worst.setdefault(table, [0, 0.0, 0.0])
        t[0] += 1
        if not ok:
            self.failures.append(f"{table} {what}")


def run(bodies, dump):
    check = Check()
    world = {w["name"]: w for w in dump["world"]}
    world["zup"] = dump["zup"]
    excluded = []
    # Why KSP's plan misses these: a burn along the parking orbit stays about in the parking plane (z = 0 here), and at the
    # Hohmann arrival the target is farther from that plane than its sphere of influence.
    home = bodies["Kerbin"]
    for m in dump["missed"]:
        t = bodies[m["target"]]
        moon = t.orbit.body is home
        r1 = home.radius + 100000.0 if moon else home.orbit.a
        mu = home.mu if moon else bodies["Sun"].mu
        arrival = m["startBurnTime"] + math.pi * math.sqrt(((r1 + t.orbit.a) / 2.0) ** 3 / mu)
        height = abs(t.orbit.pos_at(arrival)[2])
        print(f"  miss Kerbin->{t.name}: at the Hohmann arrival the target is {height:.3g} m from the parking plane, "
              f"its sphere of influence is {t.soi:.3g} m")
        check.true("miss", f"Kerbin->{t.name} is out of the parking plane by more than its sphere of influence", height > t.soi)

    for w in dump["windows"]:
        s, t = bodies[w["source"]], bodies[w["target"]]
        what = f"{s.name}->{t.name} ut={w['ut']}"
        try:
            start = alignment_time(s, t, w["ut"], 10.0, world)[0]
            end = alignment_time(s, t, w["ut"], -10.0, world)[0]
        except OriginNoise:
            excluded.append(what)
            continue
        check.value("windows", what + " start", w["start"], start, floor=1e-5)
        check.value("windows", what + " end", w["end"], end, floor=1e-5)
    print(f"  windows excluded (source body at the world origin at that date): {len(excluded)}: {sorted(set(excluded))}")
    check.true("windows", "only the home world's moons at the current date are excluded",
               all(x.startswith("Kerbin->M") and x.endswith("ut=0.0") or x.startswith("Kerbin->M") and x.endswith("ut=0") for x in excluded))
    # the offered pairs (TransferTypeSimple.cs:1116): every one must have been in the dump
    pairs = {(w["source"], w["target"]) for w in dump["windows"]}
    offered = set()
    for s in bodies.values():
        if s.parent is None:
            continue
        targets = list(s.children)
        if s.parent.parent is not None:
            targets.append(s.parent)
        targets += [b for b in s.parent.children if b is not s]
        offered |= {(s.name, t.name) for t in targets}
    check.true("windows", f"offered pairs differ: missing {sorted(offered - pairs)[:5]} extra {sorted(pairs - offered)[:5]}", offered == pairs)

    for row in dump["lambert"]:
        s, t = bodies[row["source"]], bodies[row["target"]]
        p = row["park"]
        park = Orbit(p["inc"], p["ecc"], p["sma"], p["lan"], p["argPe"], p["mna"], p["epoch"], s)
        what = f"{s.name}->{t.name} ut={row['ut']} T={row['flight']:.0f}"
        d = solve_lambert(park, s, t, row["ut"], row["flight"])
        if not d["ok"]:
            check.true("lambert", what + " refused by the reference only", row["dv"] == -1.0)
            continue
        check.value("lambert", what + " dv", row["dv"], norm(d["transferdV"]), rel=1e-8, floor=1e-6)
        for key in ("transferdV", "ejectionVelocity", "captureVelocity"):
            check.value("lambert", f"{what} {key}", row[key], d[key], rel=1e-8, floor=1e-6)
        check.value("lambert", what + " speed", row["vesselSpeed"], d["vesselSpeed"])
        check.value("lambert", what + " inclination", row["ejectionInclination"], d["ejectionInclination"], rel=1e-8)
        f = finalize_lambert(park, s, t, row["ut"], row["flight"])
        got = row["final"]
        check.value("finalize", what + " transferdV", got["transferdV"], f["transferdV"], rel=1e-8, floor=1e-6)
        check.value("finalize", what + " ejectAngle", got["ejectAngle"], f["ejectAngle"], rel=1e-7, floor=1e-7)
        check.true("finalize", what + " retrograde", got["retrograde"] == f["retrograde"])

    for row in dump["search"]:
        s, t = bodies[row["source"]], bodies[row["target"]]
        p = row["park"]
        park = Orbit(p["inc"], p["ecc"], p["sma"], p["lan"], p["argPe"], p["mna"], p["epoch"], s)
        what = f"{s.name}->{t.name}"
        dv = row["transferdV"]
        if not same_soi(s, t):
            ut, flight = porkchop(park, s, t, row["ut"], world)
            at, f = snap_ejection(park, s, t, ut, flight)
            # these three are not touched by the intercept and correction stages
            check.value("search", what + " ejectionVelocity", row["ejectionVelocity"], f["ejectionVelocity"], rel=1e-8)
            check.value("search", what + " captureVelocity", row["captureVelocity"], f["captureVelocity"], rel=1e-8)
            check.value("search", what + " ejectAngle", row["ejectAngle"], f["ejectAngle"], rel=1e-7, floor=1e-7)
            if relative_inclination(s.orbit, t.orbit) <= 1.0:
                check.value("search", what + " startBurnTime", row["startBurnTime"], at, rel=1e-12, floor=1e-6)
                check.value("search", what + " transferTime", row["transferTime"], flight, rel=1e-12, floor=1e-6)
                check.value("search", what + " normal", dv[1], f["transferdV"][1], rel=1e-8, floor=1e-6)
                # the intercept stage takes 5 m/s steps off the prograde part (collision), then searches it in 1 and 0.1 m/s steps
                less = f["transferdV"][2] - dv[2]
                check.true("search", f"{what} prograde {dv[2]} vs {f['transferdV'][2]}", -200.0 <= less <= 250.0
                           and abs(less * 10.0 - round(less * 10.0)) < 1e-5)
                print(f"  search {what}: departure {at:.0f} s, flight {flight:.0f} s, prograde {less:.1f} m/s under the Lambert value")
            else:
                print(f"  search {what}: grid departure {at:.0f} s, core departs {row['startBurnTime']:.0f} s "
                      f"(correction {row['correction']}, found {row['found']})")
            continue
        # planet <-> moon: analytic checks on circular orbits
        r0 = park.a
        mag = norm(dv)
        if s.parent is t.parent:
            continue
        if t.parent is s:          # to a moon: a Hohmann transfer from the parking orbit
            r2 = t.orbit.a
            hohmann = math.sqrt(s.mu / r0) * (math.sqrt(2.0 * r2 / (r0 + r2)) - 1.0)
            if t.orbit.e == 0.0 and t.orbit.inc == 0.0:
                steps = (hohmann - mag) / 5.0
                check.true("moon", f"{what} dv {mag} vs Hohmann {hohmann}: {steps} steps",
                           -0.01 <= steps <= 10.01 and abs(steps - round(steps)) < 0.01)
                T = PI * math.sqrt(((r0 + r2) / 2.0) ** 3 / s.mu)
                # at departure the moon must be 180 degrees minus its motion during the flight ahead of the vessel
                v = park.pos_at(row["startBurnTime"])
                m = t.orbit.pos_at(row["startBurnTime"])
                lead = math.fmod(math.atan2(m[1], m[0]) - math.atan2(v[1], v[0]) + 2 * TWO_PI, TWO_PI)
                check.value("moon", what + " phase angle", lead, PI - TWO_PI * T / t.orbit.period, rel=1e-4, floor=1e-4)
                check.value("moon", what + " transferTime", row["transferTime"], T, rel=1e-4)
            else:                  # inclined target: the departure is a node of the two planes
                v = unit(park.pos_at(row["startBurnTime"]))
                check.value("moon", what + " node", dot(v, t.orbit.Z), 0.0, rel=1e-6, floor=1e-6)
        elif s.parent is t:        # back to the planet: ejection down to the transfer periapsis
            r = s.orbit.a
            rp = row["transferPe"]              # sic (TransferMath.cs:609): the altitude transferPe is aimed at as a radius
            out = math.sqrt(t.mu / r) * (1.0 - math.sqrt(2.0 * rp / (r + rp)))
            v_park = math.sqrt(s.mu / r0)
            v_peri = math.sqrt(2.0 * (0.5 * out * out - s.mu / s.soi + s.mu / r0))
            if s.orbit.e == 0.0 and s.orbit.inc == 0.0:
                steps = (v_peri - v_park - mag) / 5.0
                if abs(steps - round(steps)) > 0.02 or not -0.02 <= steps <= 10.02:
                    check.value("moon", what + " dv", mag, v_peri - v_park, rel=2e-3)
                else:
                    check.true("moon", what + " dv", True)
                pe = return_periapsis(park, s, t, row["startBurnTime"], mag)
                check.value("moon", what + " flown periapsis", row["flownPe"], pe, rel=2e-3)
                print(f"  {what}: the burn flown by the reference reaches a periapsis radius of {pe:.0f} m; KSP aims at {rp:.0f} m, "
                      f"the surface is at {t.radius:.0f} m")

    for name, (n, a, r) in sorted(check.worst.items()):
        print(f"  {name}: {n} values, max abs {a:.3g}, max rel {r:.3g}")
    for f in check.failures[:30]:
        print("FAIL", f)
    print(f"{len(check.failures)} failures")
    return 1 if check.failures else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--bodies", required=True)
    ap.add_argument("--dump", required=True)
    args = ap.parse_args()
    dump = json.load(open(args.dump, encoding="utf-8"), parse_constant=float)
    for row in dump["lambert"]:
        for d in (row, row["final"]):
            for k, v in d.items():
                if v == "nan":
                    d[k] = math.nan
                elif isinstance(v, list):
                    d[k] = [math.nan if x == "nan" else x for x in v]
    sys.exit(run(load_bodies(args.bodies), dump))
