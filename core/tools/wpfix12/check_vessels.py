#!/usr/bin/env python3
"""WP-FIX-12: the reference of capi.space_center_vessels, independent of core.

The craft that leaves the Mun's sphere of influence at the space center: its old elements (written into the save by the test) and the Mun's
orbit (harness/golden/body_catalog/body_catalog.json, read from KSP) give the moment of the crossing and the position and velocity around
Kerbin there; the elements the save has afterwards must give the same. The craft that falls onto the Mun must go when its orbit meets the
ground there (Vessel.cs:2768): between the lowest and the highest of the heights KSP gave around that place in the in-game capture
harness/captures/out2/terrain_height.json (one sample per degree, 3.5 km). The turn of the body under the orbit is checked with the craft on
the pad: its orbit has to give the latitude and longitude its save has.

usage: check_vessels.py <leaver.tsv> <body_catalog.json> <terrain_height.json>
"""
import importlib.util
import json
import math
import pathlib
import sys

FRAME = 0.02  # s, one step of the scene
AROUND = 2.0  # degrees, the captured heights looked at around the place of the crash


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


def over_ground(body, place, ut):
    """Latitude and longitude (degrees) and altitude of a place on an orbit; world axes are (x, z, y) of the z-up frame."""
    x, z, y = place(ut)
    r = math.hypot(x, y, z)
    turned = body["initialRotation"] + 360.0 * body["rotPeriodRecip"] * ut  # CelestialBody.cs:551
    return math.degrees(math.asin(z / r)), (math.degrees(math.atan2(y, x)) - turned + 180.0) % 360.0 - 180.0, r - body["Radius"]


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

    pad = rows["pad"]
    lat, lon, _ = over_ground(bodies["Kerbin"], lambda ut: position(pad[:7] + [mu["Kerbin"]], ut), pad[6])
    print(f"pad: {lat:.5f} {lon:.5f} from the orbit, {pad[8]:.5f} {pad[9]:.5f} in the save")
    ok = ok and abs(lat - pad[8]) < 1e-3 and abs(lon - pad[9]) < 1e-3

    gone, last_seen = rows["gone"]
    lat, lon, lowest = over_ground(bodies["Mun"], lambda ut: position(faller, ut), gone)
    highest = over_ground(bodies["Mun"], lambda ut: position(faller, ut), last_seen)[2]
    capture = json.loads(pathlib.Path(sys.argv[3]).read_text(encoding="utf-8"))
    samples = next(t for t in capture["tables"] if t["name"] == "samples")
    at = {c["name"]: i for i, c in enumerate(samples["columns"])}
    ground = [r[at["terrain_alt"]] for r in samples["rows"] if r[at["body"]] == "Mun" and abs(r[at["lat"]] - lat) <= AROUND
              and abs((r[at["lon"]] - lon + 180.0) % 360.0 - 180.0) <= AROUND]
    print(f"faller: last seen at {highest:.0f} m, gone at {lowest:.0f} m, latitude {lat:.2f}, longitude {lon:.2f}; "
          f"the ground around: {min(ground):.0f} to {max(ground):.0f} m ({len(ground)} samples)")
    ok = ok and len(ground) >= 9 and lowest <= max(ground) and highest >= min(ground)
    print("passed" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
