#!/usr/bin/env python3
"""WP-FIX-10: independent reference for flights away from Kerbin (capi.moon_flight).

    moon_flight_reference.py --catalog <body_catalog.json> --cases <out.tsv>
    moon_flight_reference.py --catalog <body_catalog.json> --judge <cases.tsv> --dump <dump.tsv>

Two-body motion and uniform rotation in float64, written from the textbook formulas; nothing is taken from kspcore. The constants (radius,
gravitational parameter, rotation, sphere of influence, orbit elements) are KSP's own, harness/golden/body_catalog/body_catalog.json
(captured from the game). Frames: `inertial` is right-handed with z along the bodies' axis (KSP's Zup at angle 0); Unity's axes are (x, z, y)
of it. A body turns by initialRotation + 360 UT / rotationPeriod degrees (CelestialBody.cs:544-571), its longitude 0 on +x at angle 0.
"""
import argparse
import json
import math
import sys

TAU = 2.0 * math.pi
DEG = math.pi / 180.0


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def add(a, b, k=1.0):
    return (a[0] + k * b[0], a[1] + k * b[1], a[2] + k * b[2])


def norm(a):
    return math.sqrt(dot(a, a))


def dist(a, b):
    return norm(add(a, b, -1.0))


def conj_turn(q, v):
    """conj(q) v q for a unit quaternion (x, y, z, w)"""
    n = math.sqrt(sum(c * c for c in q))
    x, y, z, w = -q[0] / n, -q[1] / n, -q[2] / n, q[3] / n
    t = (2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]))
    return (v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0])


def xzy(v):
    return (v[0], v[2], v[1])


class Body:
    pass


def load_bodies(path):
    with open(path, encoding="utf-8") as f:
        doc = json.load(f)
    tables = {t["name"]: t for t in doc["tables"]}

    def rows(name):
        t = tables[name]
        names = [c["name"] for c in t["columns"]]
        return [dict(zip(names, r)) for r in t["rows"]]

    bodies = {}
    for r in rows("bodies"):
        b = Body()
        b.name, b.index, b.parent = r["name"], int(r["flightGlobalsIndex"]), r["parent"]
        b.radius, b.gm = float(r["Radius"]), float(r["gravParameter"])
        b.period, b.angle0 = float(r["rotationPeriod"]), float(r["initialRotation"])
        b.soi = float(r["sphereOfInfluence"]) if r["sphereOfInfluence"] not in ("Infinity", None) else math.inf
        b.threshold = float(r["inverseRotThresholdAltitude"])
        b.elements = None
        bodies[b.name] = b
    for r in rows("orbits"):
        bodies[r["name"]].elements = dict(
            sma=float(r["semiMajorAxis"]), ecc=float(r["eccentricity"]), inc=float(r["inclination"]), lpe=float(r["argumentOfPeriapsis"]),
            lan=float(r["LAN"]), mna=float(r["meanAnomalyAtEpoch"]), eph=float(r["epoch"]))
    return bodies


# ---- two-body motion -----------------------------------------------------------------------------------------------------------------


def orbit_axes(e):
    lan, inc, lpe = e["lan"] * DEG, e["inc"] * DEG, e["lpe"] * DEG
    cl, sl, ci, si, cw, sw = math.cos(lan), math.sin(lan), math.cos(inc), math.sin(inc), math.cos(lpe), math.sin(lpe)
    return ((cl * cw - sl * sw * ci, sl * cw + cl * sw * ci, sw * si), (-cl * sw - sl * cw * ci, -sl * sw + cl * cw * ci, cw * si))


def kepler_state(e, gm, ut):
    """position and velocity at `ut` (ellipse or hyperbola)"""
    a, ecc = e["sma"], e["ecc"]
    n = math.sqrt(gm / abs(a) ** 3)
    m = e["mna"] + n * (ut - e["eph"])
    p, q = orbit_axes(e)
    if ecc < 1.0:
        m = math.remainder(m, TAU)
        x = m + ecc * math.sin(m) if ecc < 0.8 else math.copysign(math.pi, m)
        for _ in range(100):
            d = (x - ecc * math.sin(x) - m) / (1.0 - ecc * math.cos(x))
            x -= d
            if abs(d) < 1e-15:
                break
        b = a * math.sqrt(1.0 - ecc * ecc)
        rate = n / (1.0 - ecc * math.cos(x))
        px, py = a * (math.cos(x) - ecc), b * math.sin(x)
        vx, vy = -a * math.sin(x) * rate, b * math.cos(x) * rate
    else:
        x = math.asinh(m / ecc)
        for _ in range(200):
            d = (ecc * math.sinh(x) - x - m) / (ecc * math.cosh(x) - 1.0)
            x -= d
            if abs(d) < 1e-15 * max(1.0, abs(x)):
                break
        b = -a * math.sqrt(ecc * ecc - 1.0)
        rate = n / (ecc * math.cosh(x) - 1.0)
        px, py = a * (math.cosh(x) - ecc), b * math.sinh(x)
        vx, vy = a * math.sinh(x) * rate, b * math.cosh(x) * rate
    return (tuple(p[i] * px + q[i] * py for i in range(3)), tuple(p[i] * vx + q[i] * vy for i in range(3)))


def elements_of(r, v, gm, ut):
    """the elements through the state (r, v) at `ut` (mean anomaly given there)"""
    rl = norm(r)
    h = cross(r, v)
    hl = norm(h)
    sma = 1.0 / (2.0 / rl - dot(v, v) / gm)
    ev = add(tuple(c / gm for c in cross(v, h)), tuple(c / rl for c in r), -1.0)
    ecc = norm(ev)
    inc = math.acos(max(-1.0, min(1.0, h[2] / hl)))
    node = (-h[1], h[0], 0.0)
    if norm(node) < 1e-12 * hl:  # in the equator's plane, prograde or retrograde: the node is anywhere
        node = (1.0, 0.0, 0.0)
    nl = norm(node)
    node = tuple(c / nl for c in node)
    side = cross(tuple(c / hl for c in h), node)
    lan = math.atan2(node[1], node[0])
    if ecc > 1e-10:
        lpe = math.atan2(dot(ev, side), dot(ev, node))
        pe = tuple(c / ecc for c in ev)
    else:
        lpe, pe = 0.0, node
    pside = cross(tuple(c / hl for c in h), pe)
    nu = math.atan2(dot(r, pside), dot(r, pe))
    if ecc < 1.0:
        x = 2.0 * math.atan2(math.sqrt(1.0 - ecc) * math.sin(nu / 2.0), math.sqrt(1.0 + ecc) * math.cos(nu / 2.0))
        mna = x - ecc * math.sin(x)
    else:
        x = 2.0 * math.atanh(math.sqrt((ecc - 1.0) / (ecc + 1.0)) * math.tan(nu / 2.0))
        mna = ecc * math.sinh(x) - x
    return dict(sma=sma, ecc=ecc, inc=inc / DEG, lpe=math.degrees(lpe) % 360.0, lan=math.degrees(lan) % 360.0, mna=mna, eph=ut)


# ---- rotation ------------------------------------------------------------------------------------------------------------------------


def body_angle(b, ut):
    return (b.angle0 + 360.0 / b.period * ut) % 360.0


def surface_direction(lat, lon):
    return (math.cos(lat * DEG) * math.cos(lon * DEG), math.cos(lat * DEG) * math.sin(lon * DEG), math.sin(lat * DEG))


def upright(lat, lon):
    """the attitude (body-fixed, Unity's axes) that turns +y onto the local vertical the short way"""
    up = xzy(surface_direction(lat, lon))
    q = (up[2], 0.0, -up[0], 1.0 + up[1])
    n = math.sqrt(sum(c * c for c in q))
    return tuple(c / n for c in q)


def body_state_from(bodies, name, ancestor, ut):
    """position and velocity of body `name` relative to `ancestor`"""
    r = v = (0.0, 0.0, 0.0)
    while name != ancestor:
        b = bodies[name]
        p, w = kepler_state(b.elements, bodies[b.parent].gm, ut)
        r, v = add(r, p), add(v, w)
        name = b.parent
    return r, v


# ---- the situations ----------------------------------------------------------------------------------------------------------------

UT0 = 20000.0


def landed_case(bodies, name, body, lat, lon, frames=3250):
    b = bodies[body]
    lon_in = lon + body_angle(b, UT0)
    r = tuple(c * b.radius for c in surface_direction(lat, lon_in))
    v = cross((0.0, 0.0, TAU / b.period), r)
    return dict(name=name, kind="landed", ut=UT0, ref=b.index, frames=frames, every=50, warp=0, lat=lat, lon=lon, alt=0.0, rot=upright(lat, lon),
                **elements_of(r, v, b.gm, UT0))


def flying_case(bodies, name, body, r, v, frames, warp=0, every=50):
    b = bodies[body]
    rl = norm(r)
    lat = math.asin(r[2] / rl) / DEG
    lon = math.degrees(math.atan2(r[1], r[0])) - body_angle(b, UT0)
    lon = (lon + 180.0) % 360.0 - 180.0
    return dict(name=name, kind="orbit", ut=UT0, ref=b.index, frames=frames, every=every, warp=warp, lat=lat, lon=lon, alt=rl - b.radius,
                rot=upright(lat, lon), **elements_of(r, v, b.gm, UT0))


def descent_case(bodies, name, body, lat, lon, alt, down, east, frames=250):
    """over (lat, lon) at `alt` above the datum, falling at `down` and drifting at `east` m/s over the turning ground"""
    b = bodies[body]
    up = surface_direction(lat, lon + body_angle(b, UT0))
    r = tuple(c * (b.radius + alt) for c in up)
    to_east = cross((0.0, 0.0, 1.0), up)
    v = add(add(cross((0.0, 0.0, TAU / b.period), r), up, -down), to_east, east / norm(to_east))
    return dict(flying_case(bodies, name, body, r, v, frames), kind="descent")


def orbit_case(bodies, name, body, pe, ap, inc, nu, frames=3000):
    b = bodies[body]
    rp, ra = b.radius + pe, b.radius + ap
    e = dict(sma=(rp + ra) / 2.0, ecc=(ra - rp) / (ra + rp), inc=inc, lpe=40.0, lan=25.0, mna=0.0, eph=UT0)
    x = 2.0 * math.atan(math.sqrt((1.0 - e["ecc"]) / (1.0 + e["ecc"])) * math.tan(nu * DEG / 2.0))
    e["mna"] = x - e["ecc"] * math.sin(x)
    r, v = kepler_state(e, b.gm, UT0)
    return flying_case(bodies, name, body, r, v, frames)


def make_cases(bodies):
    cases = []
    for name, body, lat, lon in (("land_mun", "Mun", 5.0, 30.0), ("land_minmus", "Minmus", 0.0, 0.0), ("land_duna", "Duna", 5.0, 30.0),
                                 ("land_ike", "Ike", 5.0, 30.0), ("land_gilly", "Gilly", 5.0, 30.0), ("land_tylo", "Tylo", 5.0, 30.0)):
        cases.append(landed_case(bodies, name, body, lat, lon))
    cases.append(orbit_case(bodies, "orbit_mun_low", "Mun", 20000.0, 25000.0, 12.0, 60.0))
    cases.append(orbit_case(bodies, "orbit_mun_high", "Mun", 150000.0, 160000.0, 12.0, 60.0))
    cases.append(orbit_case(bodies, "orbit_minmus_low", "Minmus", 15000.0, 20000.0, 12.0, 60.0))
    cases.append(orbit_case(bodies, "orbit_ike_low", "Ike", 20000.0, 25000.0, 12.0, 60.0))
    # across the Mun's sphere of influence, 300 m/s along the line to its centre and 200 m/s across it
    mun = bodies["Mun"]
    mr, mv = body_state_from(bodies, "Mun", "Kerbin", UT0)
    side = tuple(c / norm(mr) for c in mr)
    along = tuple(c / norm(mv) for c in mv)
    for name, away, warp, frames in (("soi_in_physics", 3000.0, 0, 1500), ("soi_in_rails", 60000.0, 4, 600)):
        r = add(mr, side, -(mun.soi + away))
        v = add(add(mv, side, 300.0), along, 200.0)
        cases.append(flying_case(bodies, name, "Kerbin", r, v, frames, warp, 10))
    for name, away, warp, frames in (("soi_out_physics", 3000.0, 0, 1500), ("soi_out_rails", 60000.0, 4, 600)):
        r = tuple(-c * (mun.soi - away) for c in side)
        v = add(tuple(-c * 300.0 for c in side), along, 200.0)
        cases.append(flying_case(bodies, name, "Mun", r, v, frames, warp, 10))
    # the ground there is 2,333 m above the datum
    cases.append(descent_case(bodies, "descent_mun", "Mun", -2.0, 50.0, 3300.0, 20.0, 15.0))
    return cases


FIELDS = ("name", "kind", "ut", "ref", "frames", "every", "warp", "lat", "lon", "alt", "rx", "ry", "rz", "rw", "sma", "ecc", "inc", "lpe", "lan", "mna", "eph")


def write_cases(cases, path):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# " + " ".join(FIELDS) + "\n")
        for c in cases:
            c = dict(c, rx=c["rot"][0], ry=c["rot"][1], rz=c["rot"][2], rw=c["rot"][3])
            f.write(" ".join(c[k] if isinstance(c[k], str) else repr(c[k]) for k in FIELDS) + "\n")


def read_cases(path):
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            if not line.strip() or line.startswith("#"):
                continue
            c = dict(zip(FIELDS, line.split()))
            out.append({k: (v if k in ("name", "kind") else int(v) if k in ("ref", "frames", "every", "warp") else float(v)) for k, v in c.items()})
    return out


# ---- the judgement ------------------------------------------------------------------------------------------------------------------


def read_dump(path):
    samples, bodies = {}, {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split("\t")
            key = (p[1], int(p[2]), int(p[3]))
            if p[0] == "S":
                n = [float(x) for x in p[4:]]
                samples[key] = dict(ut=n[0], dom=int(n[1]), kind=int(n[2]), flags=int(n[3]), sit=int(n[4]), parts=int(n[5]), com=tuple(n[6:9]),
                                    root=tuple(n[9:12]), rot=tuple(n[12:16]), sky=tuple(n[16:20]))
            else:
                n = [float(x) for x in p[6:]]
                bodies.setdefault(key, {})[int(p[5])] = (tuple(n[0:3]), tuple(n[3:7]))
    return samples, bodies


def predicted(bodies, case, ut):
    """(body name, position, velocity) of the patched two-body flight of `case` at `ut`"""
    by_index = {b.index: b for b in bodies.values()}
    here = by_index[case["ref"]]
    e = {k: case[k] for k in ("sma", "ecc", "inc", "lpe", "lan", "mna", "eph")}
    mun = bodies["Mun"]
    if case["name"].startswith("soi"):
        def gap(t):
            r, _ = kepler_state(e, here.gm, t)
            if here.name == "Mun":
                return mun.soi - norm(r)
            return dist(r, kepler_state(mun.elements, here.gm, t)[0]) - mun.soi
        lo, hi = case["ut"], case["ut"]
        while gap(hi) > 0.0:
            hi += 5.0
        for _ in range(80):
            mid = (lo + hi) / 2.0
            lo, hi = (mid, hi) if gap(mid) > 0.0 else (lo, mid)
        if ut > hi:
            r, v = kepler_state(e, here.gm, hi)
            mr, mv = kepler_state(mun.elements, bodies["Kerbin"].gm, hi)
            sign = 1.0 if here.name == "Mun" else -1.0
            there = bodies["Kerbin"] if here.name == "Mun" else mun
            e = elements_of(add(r, mr, sign), add(v, mv, sign), there.gm, hi)
            here = there
    return (here.name,) + kepler_state(e, here.gm, ut)


def judge(bodies, cases, dump_path):
    samples, others = read_dump(dump_path)
    by_index = {b.index: b for b in bodies.values()}
    bad = 0
    for c in cases:
        for phase in (1, 2):
            keys = sorted(k for k in samples if k[0] == c["name"] and k[1] == phase)
            if not keys:
                continue
            worst_body = worst_turn = worst_orbit = drift = 0.0
            start = None
            wrong_body = 0
            series = []
            for k in keys:
                s = samples[k]
                dom = by_index[s["dom"]]
                # the rotation of the dominant body against the stars
                fixed = conj_turn(others[k][dom.index][1], s["root"])
                stars = xzy(conj_turn(s["sky"], s["root"]))
                turn = math.degrees(math.atan2(stars[1], stars[0]) - math.atan2(fixed[2], fixed[0])) - body_angle(dom, s["ut"])
                worst_turn = max(worst_turn, abs(math.remainder(turn, 360.0)))
                # the bodies around it
                for name in ("Kerbin", "Mun", "Minmus"):
                    a, d = name, dom.name
                    if d not in ("Kerbin", "Mun", "Minmus"):
                        continue
                    expected = add(body_state_from(bodies, a, "Kerbin", s["ut"])[0], body_state_from(bodies, d, "Kerbin", s["ut"])[0], -1.0)
                    got = xzy(conj_turn(s["sky"], others[k][bodies[a].index][0]))
                    worst_body = max(worst_body, dist(expected, got))
                if c["kind"] == "landed":
                    if start is None and k[2] >= 250:
                        start = fixed
                    if start is not None:
                        drift = max(drift, dist(fixed, start))
                        series.append(dist(fixed, start))
                else:
                    name, r, v = predicted(bodies, c, s["ut"])
                    got = xzy(conj_turn(s["sky"], s["com"]))
                    if name != dom.name:
                        wrong_body += 1
                        shift = body_state_from(bodies, dom.name, name, s["ut"])[0] if name == "Kerbin" else tuple(-x for x in body_state_from(bodies, name, dom.name, s["ut"])[0])
                        got = add(got, shift)
                    miss = dist(got, r)
                    worst_orbit = max(worst_orbit, miss)
                    series.append(miss)
            last = samples[keys[-1]]
            print("%-16s %d: end body %-7s kind %d sit %3d parts %2d  UT %.2f..%.2f | bodies %.4g m, turn %.3g deg | %s" % (
                c["name"], phase, by_index[last["dom"]].name, last["kind"], last["sit"], last["parts"], samples[keys[0]]["ut"], last["ut"], worst_body, worst_turn,
                "drift %.5f m" % drift if c["kind"] == "landed" else "off the two-body path %.4f m, other body in %d of %d" % (worst_orbit, wrong_body, len(keys))))
            if len(series) > 1:
                step = max(1, len(series) // 8)
                print("      " + " ".join("%.4f" % x for x in series[::step]))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--catalog", required=True)
    ap.add_argument("--cases")
    ap.add_argument("--judge")
    ap.add_argument("--dump")
    a = ap.parse_args()
    bodies = load_bodies(a.catalog)
    if a.cases:
        write_cases(make_cases(bodies), a.cases)
        return 0
    return 1 if judge(bodies, read_cases(a.judge), a.dump) else 0


if __name__ == "__main__":
    sys.exit(main())
