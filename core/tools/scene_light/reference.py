"""Independent reference for core's scene light (WP-UE-11e): DynamicAmbientLight.cs and Sun.cs written out again in Python.

Written from the C# alone (decompiled/KSP-Decompiled/Assembly-CSharp/DynamicAmbientLight.cs:66, Sun.cs:136); it shares no code with
core. Arithmetic follows the Mono float rule: an expression is evaluated in double and rounded once where it is stored.

Body values (atmosphericAmbientColor, Radius, sea level pressure, pressure curve) are read from the prefab dump
harness/golden/serialized/celestial_bodies.serialized.json (sha256 written into the output). The scene values are NOT the game's:
they are chosen for the test (the game's are extracted on the user's machine and never committed).

    python -I core/tools/scene_light/reference.py > core/tests/data/wpue11e/scene_light_reference.txt
"""
import hashlib
import json
import math
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
DUMP = os.path.join(HERE, "..", "..", "..", "harness", "golden", "serialized", "celestial_bodies.serialized.json")


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return "%08x" % struct.unpack("<I", struct.pack("<f", x))[0]


def clamp01(t):
    return 0.0 if t < 0.0 else 1.0 if t > 1.0 else t


def lerp(a, b, t):          # Mathf.Lerp, Color.Lerp per channel
    return f32(a + (b - a) * clamp01(t))


def inverse_lerp(a, b, v):  # Mathf.InverseLerp
    return clamp01(f32((v - a) / (b - a))) if a != b else 0.0


def boost(colour, factor):
    if factor >= 0.0:
        return [lerp(c, 1.0, factor) for c in colour]
    return [lerp(c, 0.0, abs(factor)) for c in colour]


def ambient(c):
    factor = c["boost"]
    if c["map"]:
        factor = c["boost_map"]
    elif c["editor"]:
        factor = c["boost_edit"]
    scene = c["scene"]
    if c["disable"]:
        return boost(scene, factor), 0.0, 0
    if not c["ready"]:
        return list(scene), 0.0, 0
    fraction = 0.0
    if c["map"]:
        a, source = c["vacuum"], 2
    else:
        if c["pressure"] != 0.0:
            fraction = clamp01(f32(c["pressure"] / c["sea"]))
        a, source = [lerp(v, b, fraction) for v, b in zip(c["vacuum"], c["body"])], 1
    return boost(a, factor), fraction, source


def sun(c):
    if not c["has_body"]:
        return c["intensity"], 1.0, 1.0
    altitude = max(c["altitude"], 0.0)
    angle = math.acos(c["radius"] / (c["radius"] + altitude))
    scalar = f32(0.0 - f32(math.sin(f32(angle))))
    day_night = f32(1.0 - abs(scalar))
    start = f32(scalar + c["fade_start"] * day_night)
    end = f32(scalar - c["fade_end"] * day_night)
    u, f = c["up"], c["forward"]
    local = f32(-u[0] * f[0] - u[1] * f[1] - u[2] * f[2])
    fade = inverse_lerp(end, start, local)
    return lerp(0.0, c["intensity"], fade), local, fade


def hermite(keys, t):
    """Unity AnimationCurve between two keys (unweighted tangents), to choose the static pressures of the cases."""
    if t <= keys[0]["time"]:
        return keys[0]["value"]
    for a, b in zip(keys, keys[1:]):
        if t <= b["time"]:
            d = b["time"] - a["time"]
            s = (t - a["time"]) / d
            return ((2 * s ** 3 - 3 * s ** 2 + 1) * a["value"] + (s ** 3 - 2 * s ** 2 + s) * d * a["outSlope"]
                    + (-2 * s ** 3 + 3 * s ** 2) * b["value"] + (s ** 3 - s ** 2) * d * b["inSlope"])
    return keys[-1]["value"]


def main():
    with open(DUMP, "rb") as f:
        raw = f.read()
    bodies = {b["celestialBody"]["bodyName"]: b["celestialBody"] for b in json.loads(raw)["bodies"]}

    def colour(name):
        c = bodies[name]["atmosphericAmbientColor"]
        return [f32(c[k]) for k in "rgb"]

    def pressure(name, altitude):
        curve = bodies[name]["atmospherePressureCurve"]
        keys = curve["fCurve"]["m_Curve"]
        return hermite(keys, altitude) * (1.0 if not bodies[name]["atmospherePressureCurveIsNormalized"] else
                                          bodies[name]["atmospherePressureSeaLevel"])

    sea = float(bodies["Kerbin"]["atmospherePressureSeaLevel"])
    vacuum = [f32(0.06)] * 3                       # chosen for the test
    scene = [f32(0.21), f32(0.22), f32(0.23)]     # chosen for the test
    base = dict(vacuum=vacuum, scene=scene, body=colour("Kerbin"), disable=0, ready=1, map=0, editor=0,
                pressure=pressure("Kerbin", 72.0), sea=sea, boost=0.0, boost_map=0.0, boost_edit=0.0)
    cases = []

    def add(name, **kw):
        c = dict(base)
        c.update(kw)
        cases.append((name, c))

    add("kerbin_pad")
    add("kerbin_5km", pressure=pressure("Kerbin", 5000.0))
    add("kerbin_20km", pressure=pressure("Kerbin", 20000.0))
    add("kerbin_vacuum", pressure=0.0)
    add("kerbin_over_pressure", pressure=sea * 1.5)
    add("map", map=1)
    add("mun_no_atmosphere", body=colour("Mun"), pressure=0.0, sea=101.325)
    add("duna_low", body=colour("Duna"), sea=float(bodies["Duna"]["atmospherePressureSeaLevel"]), pressure=3.0)
    add("eve_low", body=colour("Eve"), sea=float(bodies["Eve"]["atmospherePressureSeaLevel"]), pressure=400.0)
    add("boost_up", boost=f32(0.35))
    add("boost_down", boost=f32(-0.4))
    add("boost_over_one", boost=f32(1.7))
    add("boost_map_only", map=1, boost=f32(0.9), boost_map=f32(0.25))
    add("boost_editor", ready=0, editor=1, disable=1, boost=f32(0.9), boost_edit=f32(-0.5))
    add("not_ready_keeps_scene", ready=0, boost=f32(0.5))
    add("disabled_dynamic", disable=1, boost=f32(0.2))

    print("# written by core/tools/scene_light/reference.py from the C#; floats are IEEE-754 binary32 hex")
    print("# body values from harness/golden/serialized/celestial_bodies.serialized.json sha256 " + hashlib.sha256(raw).hexdigest())
    for name, c in cases:
        colour_out, fraction, source = ambient(c)
        numbers = [bits(f32(v)) for v in c["vacuum"] + c["scene"] + c["body"]]
        print("ambient", name, *numbers, c["disable"], c["ready"], c["map"], c["editor"], repr(c["pressure"]), repr(c["sea"]),
              bits(c["boost"]), bits(c["boost_map"]), bits(c["boost_edit"]), *[bits(v) for v in colour_out], bits(fraction), source)

    radius = float(bodies["Kerbin"]["Radius"])

    def direction(zenith_degrees):
        z = math.radians(zenith_degrees)
        return [f32(0.0), f32(1.0), f32(0.0)], [f32(-math.sin(z)), f32(-math.cos(z)), f32(0.0)]

    for name, zenith, altitude in (("noon", 0.0, 72.0), ("pad_low_sun", 85.0, 72.0), ("pad_horizon", 90.0, 72.0),
                                   ("pad_dusk", 92.0, 72.0), ("night", 180.0, 72.0), ("night_side", 120.0, 72.0),
                                   ("km20_below_flat_horizon", 100.0, 20000.0), ("orbit_dusk", 115.0, 100000.0),
                                   ("orbit_night", 140.0, 100000.0), ("under_the_sea", 91.0, -300.0)):
        up, forward = direction(zenith)
        c = dict(intensity=f32(0.9), fade_start=0.0, fade_end=f32(0.1), has_body=1, radius=radius, altitude=altitude, up=up,
                 forward=forward)
        out = sun(c)
        print("sun", name, bits(c["intensity"]), bits(c["fade_start"]), bits(c["fade_end"]), 1, repr(radius), repr(altitude),
              *[bits(v) for v in up + forward], *[bits(v) for v in out])
    print("sun no_main_body", bits(f32(0.9)), bits(0.0), bits(f32(0.1)), 0, repr(0.0), repr(0.0), *[bits(0.0)] * 6,
          bits(f32(0.9)), bits(1.0), bits(1.0))


if __name__ == "__main__":
    main()
