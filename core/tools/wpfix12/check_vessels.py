#!/usr/bin/env python3
"""WP-FIX-12: the reference of capi.space_center_vessels, independent of core.

The craft that leaves the Mun's sphere of influence at the space center: its old elements (written into the save by the test) and the Mun's
orbit (harness/golden/body_catalog/body_catalog.json, read from KSP) give the moment of the crossing and the position and velocity around
Kerbin there; the elements the save has afterwards must give the same. The craft that falls onto the Mun must be gone when its orbit is
under the highest ground, and not before.

usage: check_vessels.py <leaver.tsv> <body_catalog.json>
"""
import importlib.util
import json
import math
import pathlib
import sys

FRAME = 0.02  # s, one step of the scene
MUN_TOP = 7100.0  # m, above the Mun's highest ground (7061 m); under its lowest there is nothing


def tracking():
    """The two-body solution of the tracking station's reference (position of elements at a time)."""
    path = pathlib.Path(__file__).resolve().parents[1] / "wp44c" / "check_tracking.py"
    spec = importlib.util.spec_from_file_location("check_tracking", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def table(catalog, name):
    t = next(t for t in catalog["tables"] if t["name"] == name)
    names = [c["name"] for c in t["columns"]]
    return {row[0]: dict(zip(names, row)) for row in t["rows"]}


def velocity(place, ut, h=1.0):
    a, b = place(ut - h), place(ut + h)
    return tuple((q - p) / (2 * h) for p, q in zip(a, b))


def main():
    rows = {}
    for line in pathlib.Path(sys.argv[1]).read_text().splitlines():
        name, *values = line.split("\t")
        rows[name] = [float(v) for v in values]
    catalog = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding="utf-8"))
    bodies, orbits = table(catalog, "bodies"), table(catalog, "orbits")
    column = {k.lower(): k for k in bodies["Mun"]}
    mu = {n: bodies[n][column["gravparameter"]] for n in ("Mun", "Kerbin")}
    soi, radius = bodies["Mun"][column["sphereofinfluence"]], bodies["Mun"][column["radius"]]
    position = tracking().position
    o = orbits["Mun"]
    mun = [o["semiMajorAxis"], o["eccentricity"], o["inclination"], o["argumentOfPeriapsis"], o["LAN"], o["meanAnomalyAtEpoch"], o["epoch"], mu["Kerbin"]]
    before, after, faller = rows["before"][:7] + [mu["Mun"]], rows["after"][:7] + [mu["Kerbin"]], rows["faller"][:7] + [mu["Mun"]]
    ok = rows["before"][7] == bodies["Mun"]["flightGlobalsIndex"] and rows["after"][7] == bodies["Kerbin"]["flightGlobalsIndex"]

    low, high = before[6], before[6] + 3600.0  # from inside the sphere of influence to outside it
    assert math.hypot(*position(before, low)) < soi < math.hypot(*position(before, high))
    while high - low > 1e-9 * high:
        mid = 0.5 * (low + high)
        low, high = (mid, high) if math.hypot(*position(before, mid)) < soi else (low, mid)
    late = after[6] - high
    old = lambda ut: tuple(m + v for m, v in zip(position(mun, ut), position(before, ut)))
    new = lambda ut: position(after, ut)
    off = math.dist(old(after[6]), new(after[6]))
    speed = math.dist(velocity(old, after[6]), velocity(new, after[6]))
    print(f"leaver: crosses at UT {high:.4f}, new orbit from {late:+.6f} s after it, {off:.3g} m and {speed:.3g} m/s off the old one")
    ok = ok and -FRAME <= late <= FRAME and off < 0.01 and speed < 1e-3

    gone, last_seen = rows["gone"]
    lowest = math.hypot(*position(faller, gone)) - radius
    highest = math.hypot(*position(faller, last_seen)) - radius
    print(f"faller: last seen at {highest:.0f} m, gone at {lowest:.0f} m above the Mun's zero")
    ok = ok and lowest < MUN_TOP and highest > -500.0
    print("passed" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
