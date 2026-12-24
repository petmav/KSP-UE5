"""WP-FIX-19: why does a light rover with its brakes on creep down a slope inside the tyres' adherent range?

A stand-alone model of KSP's wheel law, written from the decompiled C# only (nothing is taken from kspcore): a rigid rover that can only
slide on a plane, `n` equal locked wheels, each with 1/n of the weight. Per tick (0.02 s), per wheel:
  external force   VehicleBase.cs:795-815   -tireImpulseRatio * (N / g) * v / dt + N * tan(slope) uphill
  the wheel block  Wheel.cs:128-242         in `substeps` steps (ModuleWheelBase.cs:469); the wheel's inertia is at least 0.01 (Wheel.cs:78-82)
  the low-pass     VehicleBase.cs:840-844   force += (new - force) * tireForceSharpness * dt
A wheel resists a rolling speed v with at least v / r * I / dt_substep / r (Wheel.cs:172, :189-221): the wheel counts as a mass of
I / r^2 * substeps. When all wheels together "weigh" more than the rover this overshoots in every tick, the force along the rolling direction
flips between the limits, and what it takes of the friction circle (Wheel.cs:225-232) is missing against the slope.

The friction points are the part's, times gee * 1.6 + 0.4 (ModuleWheelBase.cs:382, :406-408, automatic friction control). The curve is the smooth
one: ModuleWheelBase.cs:361 sets another model, but only the constructor makes the curve (TireFriction.cs:401-405); below the adherent slip
both are the same. The rover starts with 1 cm/s along the rolling direction, as it has after it settled on its wheels: from a dead rest on
a perfect balance nothing starts the cycle.

  python -I slope_creep_reference.py            the table: creep over slope and heading, with KSP's values and with each candidate cause taken away
  python -I slope_creep_reference.py --rover <mass t> <wheels> <radius m> <wheel mass t> <slope deg> <heading deg>
"""
import argparse
import math

DT = 0.02
G = 3.5316e12 / 600000.0 ** 2  # Kerbin at sea level: only the ratio of the forces to it counts
FRICTION_CONTROL = G / 9.80665 * 1.6 + 0.4
PUSH = 0.01


def sign(x):
    return 1.0 if x >= 0.0 else -1.0  # Mathf.Sign


def clamp(x, lo, hi):
    return lo if x < lo else hi if x > hi else x  # Mathf.Clamp


def inverse_lerp(a, b, x):
    return clamp((x - a) / (b - a), 0.0, 1.0) if a != b else 0.0


def curve(p, s):
    """TireFriction.cs SmoothFriction: flat to the adherent point, cubic to the peak and to the limit"""
    (ax, ay), (px, py), (lx, ly) = p
    if s <= ax:
        return ay
    for (x0, y0), (x1, y1) in (((ax, ay), (px, py)), ((px, py), (lx, ly))):
        if s < x1:
            t = (s - x0) / (x1 - x0)
            return y0 * (2 * t ** 3 - 3 * t ** 2 + 1) + y1 * (-2 * t ** 3 + 3 * t ** 2)
    return ly


def solve_symmetric(tsum, t, tmax):
    if tmax == 0.0 or ((tsum >= 0) == (tmax >= 0) and abs(tsum) > abs(tmax)):
        return tsum + (tmax - tsum) * inverse_lerp(0.0, tsum * 0.5, t)
    return tsum


class Wheel:
    def __init__(self, p, radius, mass, inertia_floor=0.01):
        self.p, self.r = p, radius
        self.inertia = max(mass * radius * radius * 0.5, inertia_floor)
        self.L = 0.0
        self.force = (0.0, 0.0)

    def step(self, v, fext, load, brake, substeps, sharpness):
        px = py = 0.0
        h = DT / substeps
        ad = self.p[0][0]
        for _ in range(substeps):
            w = self.L / self.inertia
            fwd = w * self.r - v[1]
            slip = math.hypot(v[0], fwd)
            tire = (0.0, 0.0)
            if slip >= 1e-6:
                k = -curve(self.p, slip) * load / slip
                tire = (k * v[0], k * fwd)
            ty = tire[1] * self.r
            adherent = slip < ad
            asx = asy = afy = 0.0
            if adherent:
                asx, asy = v[0], math.sqrt(ad * ad - v[0] * v[0])
                afy = -self.p[0][1] * load / ad * asy * sign(fwd)
                if abs(ty) < abs(afy * self.r):
                    ty = afy * self.r
            brk = brake * sign(-self.L)
            tsum = ty + brk
            t_lock, t_roll = -self.L / h, (v[1] / self.r - w) * self.inertia / h
            order = ((ty, t_roll), (brk, t_lock)) if not abs(t_lock) < abs(t_roll) and abs(abs(t_roll) - abs(t_lock)) >= 1e-6 else ((brk, t_lock), (ty, t_roll))
            for t, tmax in order:
                tsum = solve_symmetric(tsum, t, tmax)
            want = clamp(fext[1] * self.r, -brake, brake)
            share = ty * inverse_lerp(asy * sign(fwd), 0.0, fwd)
            if t_roll <= 0.0:
                least = max(ty, t_roll)
                out = max(want, share) - least if want < 0.0 else clamp(want, -least, -ty)
            else:
                least = min(ty, t_roll)
                out = min(want, share) - least if want > 0.0 else clamp(want, -ty, -least)
            fy = out / self.r
            if adherent:
                y = asy * fy / afy if afy != 0.0 else 0.0
                side = math.sqrt(ad * ad - y * y) if abs(y) < ad else 0.0
                total = math.hypot(side, y)
                x = curve(self.p, ad) * load / ad * side if total > 0.0 else 0.0
            else:
                x = abs(tire[0])
            px += clamp(fext[0], -x, x) * h
            py += fy * h
            self.L += tsum * h
        new = (px / DT, py / DT)
        a = 1.0 if sharpness is None else sharpness * DT
        self.force = tuple(o + (f - o) * a for o, f in zip(self.force, new))
        return self.force


def creep(mass, n, radius, wheel_mass, slope, heading, curve_points, substeps=8, sharpness=10.0, inertia_floor=0.01, brake=1000.0, seconds=20.0):
    """mean speed down the slope over the second half (m/s), largest speed of a tick (m/s)"""
    s, h = math.radians(slope), math.radians(heading)
    wheels = [Wheel(curve_points, radius, wheel_mass, inertia_floor) for _ in range(n)]
    load = mass * G * math.cos(s) / n
    down = (math.sin(h), math.cos(h))  # downhill in the wheels' axes (sideways, forward)
    v = [0.0, PUSH]
    ticks = int(seconds / DT)
    way, fastest = 0.0, 0.0
    for i in range(ticks):
        fade = inverse_lerp(1.0, 0.25, v[0] * v[0] + v[1] * v[1])
        fext = tuple(-0.5 * load / G * v[k] / DT - load * math.tan(s) * down[k] * fade for k in (0, 1))
        total = [0.0, 0.0]
        for w in wheels:
            f = w.step(v, fext, load, brake, substeps, sharpness)
            total[0] += f[0]
            total[1] += f[1]
        for k in (0, 1):
            v[k] += (total[k] / mass + G * math.sin(s) * down[k]) * DT
        if i >= ticks // 2:
            way += (v[0] * down[0] + v[1] * down[1]) * DT
            fastest = max(fastest, math.hypot(*v))
    return way / (seconds - ticks // 2 * DT), fastest


# GameData/Squad/Parts/Wheel/roverWheelS2/roverWheelS2.cfg (roverWheel2): radius and mass, and the friction points below; the sharpness is ModuleWheelBase.cs:98's
S2 = dict(radius=0.157, wheel_mass=0.04)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rover", nargs=6, type=float)
    ap.add_argument("--points", nargs=6, type=float, default=[0.5, 0.3, 3.0, 1.5, 6.0, 1.3], help="adherent, peak and limit of the part's cfg: slip, friction")
    ap.add_argument("--sharpness", type=float, default=10.0)
    a = ap.parse_args()
    p = tuple((x, y * FRICTION_CONTROL) for x, y in zip(a.points[0::2], a.points[1::2]))
    if a.rover:
        m, n, r, wm, slope, heading = a.rover
        print("%.4f mm/s down the slope, up to %.2f mm/s in a tick" % tuple(1e3 * x for x in creep(m, int(n), r, wm, slope, heading, p, sharpness=a.sharpness)))
        return
    print("| slope, heading | KSP's law | no inertia floor | one substep | no low-pass |  (mm/s down the slope)\n|---|---|---|---|---|")
    for heading in (0.0, 90.0):
        for slope in (0.0, 5.0, 15.0, 24.5):
            row = [creep(0.3, 4, slope=slope, heading=heading, curve_points=p, sharpness=s, substeps=n, inertia_floor=i, **S2)[0] * 1e3
                   for s, n, i in ((a.sharpness, 8, 0.01), (a.sharpness, 8, 0.0), (a.sharpness, 1, 0.01), (None, 8, 0.01))]
            print("| %.1f, %.0f | %s |" % (slope, heading, " | ".join("%.3f" % x for x in row)))


if __name__ == "__main__":
    main()
