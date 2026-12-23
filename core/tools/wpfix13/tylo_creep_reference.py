"""WP-FIX-13: does a lander on legs slide down a slope at the speed KSP's tyre law gives for that slope?

`--cases` writes one landed situation for capi_moon_flight: Tylo, 3 S 60 E, where the Two-Stage Lander keeps sliding. `--judge` reads the
dump, takes the slope from the path the craft slid down (height lost over ground covered) and solves mu(s) = tan(slope) for the slip speed
s. mu is VehiclePhysics TireFriction's SmoothFriction (TireFriction.cs:201, CubicLerp between the adherent and the peak point) with the
leg's own points from its .cfg and the friction multiplier the craft file stores (ModuleWheelBase.cs:406-408). Nothing is taken from kspcore.

  python -I tylo_creep_reference.py --catalog <body_catalog.json> --cases <out.tsv>
  python -I tylo_creep_reference.py --catalog <body_catalog.json> --judge <dump.tsv> --leg <landingLegLT-2.cfg> --craft <craft>
"""
import argparse
import math
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "wpfix10"))
import moon_flight_reference as moon  # noqa: E402  (-I keeps the script's own directory out of the path)

TOL = 0.01  # of the speed; the lander's steady speed is compared, not a float of the port


def cfg_value(text, name):
    m = re.search(r"^\s*" + name + r"\s*=\s*([-0-9.eE]+)", text, re.M)
    if not m:
        raise SystemExit("no %s in the leg's cfg" % name)
    return float(m.group(1))


def multiplier(craft):
    with open(craft, encoding="utf-8-sig") as f:
        text = f.read()
    pairs = set(re.findall(r"name = ModuleWheelBase\b.*?autoFriction = (\w+)\s*frictionMultiplier = ([0-9.]+)", text, re.S))
    if len(pairs) != 1 or next(iter(pairs))[0] != "False":
        raise SystemExit("the craft's legs do not all store one fixed friction multiplier: %s" % pairs)
    return float(next(iter(pairs))[1])


def slip_speed(mu, adherent, peak):
    """the slip speed at which the smooth curve reaches `mu`, between the two points (bisection)"""
    (x0, y0), (x1, y1) = adherent, peak
    if not y0 < mu < y1:
        raise SystemExit("tan(slope) %.4f is outside the curve's rise %.4f .. %.4f" % (mu, y0, y1))
    lo, hi = x0, x1
    for _ in range(80):
        s = 0.5 * (lo + hi)
        t = (s - x0) / (x1 - x0)
        y = y0 * (2 * t ** 3 - 3 * t ** 2 + 1) + y1 * (-2 * t ** 3 + 3 * t ** 2)
        lo, hi = (s, hi) if y < mu else (lo, s)
    return lo


def rotate(q, v):
    x, y, z, w = q
    t = (2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]))
    return (v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0])


def path(dump, body):
    """(ut, position in the body's own axes) of the first flight's samples"""
    bodies, out = {}, []
    with open(dump, encoding="utf-8") as f:
        rows = [line.rstrip("\n").split("\t") for line in f]
    for r in rows:
        if r[0] == "B" and r[2] == "1" and int(r[5]) == body:
            bodies[r[3]] = ([float(x) for x in r[6:9]], [float(x) for x in r[9:13]])
    for r in rows:
        if r[0] == "S" and r[2] == "1":
            at, q = bodies[r[3]]
            root = [float(x) for x in r[13:16]]
            out.append((float(r[4]), rotate((-q[0], -q[1], -q[2], q[3]), [root[i] - at[i] for i in range(3)])))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--catalog", required=True)
    ap.add_argument("--cases")
    ap.add_argument("--judge")
    ap.add_argument("--leg")
    ap.add_argument("--craft")
    a = ap.parse_args()
    bodies = moon.load_bodies(a.catalog)
    if a.cases:
        moon.write_cases([moon.landed_case(bodies, "slope_tylo", "Tylo", -3.0, 60.0)], a.cases)
        return 0
    with open(a.leg, encoding="utf-8-sig") as f:
        leg = f.read()
    k = multiplier(a.craft)
    adherent = (cfg_value(leg, "adherentStart"), cfg_value(leg, "frictionAdherent") * k)
    peak = (cfg_value(leg, "peakStart"), cfg_value(leg, "frictionPeak") * k)
    samples = path(a.judge, bodies["Tylo"].index)
    half = samples[len(samples) // 2:]  # the slide is steady long before
    (t0, p0), (t1, p1) = half[0], half[-1]
    covered = math.dist(p0, p1)
    lost = moon.norm(p0) - moon.norm(p1)
    speed = covered / (t1 - t0)
    slope = math.asin(lost / covered)
    want = slip_speed(math.tan(slope), adherent, peak)
    off = abs(speed - want) / want
    print("slope %.3f deg, slides at %.4f m/s, the tyre law gives %.4f m/s (off by %.2f %%)" % (math.degrees(slope), speed, want, 100 * off))
    if off > TOL or math.degrees(slope) < 5.0:
        print("FAIL")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
