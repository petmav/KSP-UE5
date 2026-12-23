#!/usr/bin/env python3
"""WP-UE-10d: reference for the heat glow and the temperature gauge's edge highlight, written from the C#.

PhysicsGlobals.cs:2676 (GetBlackBodyRadiation), TemperatureGauge.cs:142 (GaugeUpdate), Part.cs:7116 (highlight alpha). The numbers of the
gradient and the thresholds come from the game's serialised PhysicsGlobals prefab (harness/golden/serialized). Unity's Gradient.Evaluate
is native: linear interpolation between the keys, one float32 rounding per operation, as core's GradientEvaluate does it (the same
assumption: not an independent check of that seam, which the terrain goldens cover).

Usage: python -I core/tools/wpue10d/ref_part_colors.py   (writes core/testdata/wpue10d/part_colors.csv)
"""
import hashlib
import json
import os
import struct

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
ORIGIN = "harness/golden/serialized/physicsglobals.serialized.json"


def f(x):  # float32 of a double
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return "%08x" % struct.unpack("<I", struct.pack("<f", x))[0]


def clamp01(x):
    return 0.0 if x < 0.0 else 1.0 if x > 1.0 else x


def find(node, key):
    if isinstance(node, dict):
        if key in node:
            return node[key]
        node = list(node.values())
    if isinstance(node, list):
        for v in node:
            r = find(v, key)
            if r is not None:
                return r
    return None


raw = open(os.path.join(ROOT, ORIGIN), "rb").read()
doc = json.loads(raw)
grad = find(doc, "blackBodyRadiation")
T_MIN, T_MAX = f(find(doc, "blackBodyRadiationMin")), f(find(doc, "blackBodyRadiationMax"))
ALPHA = f(find(doc, "blackBodyRadiationAlphaMult"))
EDGE = f(find(doc, "temperatureGaugeHighlightThreshold"))


def keys(prefix, count, channels):
    return [(f(f(grad["%stime%d" % (prefix, i)]) / f(65535.0)), [f(grad["key%d" % i][c]) for c in channels]) for i in range(count)]


def evaluate(ks, t):
    if t <= ks[0][0]:
        return ks[0][1]
    for (lo, a), (hi, b) in zip(ks, ks[1:]):
        if t <= hi:
            w = f(f(t - lo) / f(hi - lo))
            return [f(x + f(f(y - x) * w)) for x, y in zip(a, b)]
    return ks[-1][1]


COLOUR = keys("c", grad["m_NumColorKeys"], "rgb")
ALPHAS = keys("a", grad["m_NumAlphaKeys"], "a")


def black_body(temperature, part_mult):
    t = clamp01(f((temperature - T_MIN) / (T_MAX - T_MIN)))
    a = f(evaluate(ALPHAS, t)[0] * (ALPHA * part_mult))
    return evaluate(COLOUR, t) + [a]


def lerp_colour(a, b, t):
    t = clamp01(t)
    return [f(x + (y - x) * t) for x, y in zip(a, b)]


def edge(skin, skin_max, temp, temp_max, mult, mode):
    num = max(f(skin / skin_max), f(temp / temp_max))
    num = clamp01(num)
    start = f(EDGE * mult)
    if not (mode & 2 and num > start):
        return 0, [0.0, 0.0, 0.0, 0.0]
    ratio = clamp01(f((num - start) / (1.0 - start))) if start != 1.0 else 0.0
    red = [f(c * num) for c in (f(0.8980392), 0.0, 0.0, 1.0)]
    orange = [f(c * num) for c in (1.0, f(0.694), 0.0, 1.0)]
    return 1, lerp_colour(red, orange, ratio)


out = ["# written by core/tools/wpue10d/ref_part_colors.py from %s (sha256 %s)" % (ORIGIN, hashlib.sha256(raw).hexdigest()),
       "# heat,temperature,partMult,r,g,b,a   |   edge,skin,skinMax,temp,tempMax,mult,mode,limit,active,r,g,b,a   (floats as float32 bits)"]
temps = [0.0, 290.0, 798.0, 798.5, 900.0, 1000.0, 1108.0, 1200.0, 1500.0, 2000.0, 2400.0, 3000.0, 3833.7, 3900.0, 4500.0, 5500.0, 6999.0, 7000.0, 9000.0]
for mult in (1.0, 0.5, 0.0):
    for t in temps:
        out.append(",".join(["heat", bits(f(t)), bits(mult)] + [bits(c) for c in black_body(f(t), mult)]))
for skin, skin_max, temp, temp_max in ((300.0, 2000.0, 290.0, 2000.0), (1500.0, 2000.0, 300.0, 2000.0), (1500.5, 2000.0, 300.0, 2000.0),
                                       (1700.0, 2000.0, 300.0, 2000.0), (400.0, 2400.0, 1180.0, 1200.0), (2600.0, 2400.0, 500.0, 2000.0),
                                       (1999.0, 2000.0, 1999.0, 2000.0)):
    for mult, mode, limit in ((1.0, 3, 1.0), (0.5, 3, 0.6), (1.0, 1, 1.0), (1.2, 2, 1.0)):
        active, c = edge(skin, skin_max, temp, temp_max, f(mult), mode)
        if active:  # Part.cs:7116
            c = c[:3] + [f(c[3] * f(limit))]
        out.append(",".join(["edge", bits(skin), bits(skin_max), bits(temp), bits(temp_max), bits(f(mult)), str(mode), bits(f(limit)), str(active)]
                            + [bits(x) for x in c]))
path = os.path.join(ROOT, "core", "testdata", "wpue10d", "part_colors.csv")
open(path, "w", newline="\n").write("\n".join(out) + "\n")
print(path, len(out) - 2, "rows")
