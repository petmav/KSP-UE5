"""Reference values for the Unreal test KspUe5.Effects.Curves (WP-UE-16d).

Reads GameAssets/fx/particles.json and evaluates a handful of its MinMaxCurves and MinMaxGradients with its own code (shares
nothing with ue5/Source/KspShell/KspShuriken.cpp): the cubic Hermite basis written as a Bezier curve, gradients by linear search.
Prints the C++ table rows that KspEffectsTests.cpp holds:  python -I ue5/Tools/shuriken_reference.py ue5/GameAssets/fx/particles.json
"""
import json
import sys


def hermite(keys, t):
    """Unity's AnimationCurve, as the Bezier with control points a third of the span along each tangent."""
    if t <= keys[0]["time"]:
        return keys[0]["value"]
    if t >= keys[-1]["time"]:
        return keys[-1]["value"]
    for a, b in zip(keys, keys[1:]):
        if a["time"] <= t < b["time"]:
            span = b["time"] - a["time"]
            u = (t - a["time"]) / span
            p0, p3 = a["value"], b["value"]
            p1 = p0 + a["outSlope"] * span / 3.0
            p2 = p3 - b["inSlope"] * span / 3.0
            v = 1.0 - u
            return v * v * v * p0 + 3 * v * v * u * p1 + 3 * v * u * u * p2 + u * u * u * p3
    raise ValueError(t)


def curve(c, t, r):
    state = c["minMaxState"]
    if state == 0:
        return c["scalar"]
    if state == 1:
        return hermite(c["maxCurve"]["m_Curve"], t) * c["scalar"]
    if state == 2:
        lo = hermite(c["minCurve"]["m_Curve"], t) * c["scalar"]
        hi = hermite(c["maxCurve"]["m_Curve"], t) * c["scalar"]
        return lo + (hi - lo) * r
    return c["minScalar"] + (c["scalar"] - c["minScalar"]) * r


def channel(g, t, count, times, names):
    keys = [(g[times + str(i)] / 65535.0, [g["key%d" % i][n] for n in names]) for i in range(g[count])]
    if t <= keys[0][0]:
        return keys[0][1]
    for (t0, v0), (t1, v1) in zip(keys, keys[1:]):
        if t <= t1:
            u = (t - t0) / (t1 - t0) if t1 > t0 else 1.0
            return [x + (y - x) * u for x, y in zip(v0, v1)]
    return keys[-1][1]


def gradient(g, t):
    return channel(g, t, "m_NumColorKeys", "ctime", "rgb") + channel(g, t, "m_NumAlphaKeys", "atime", "a")


def main(path):
    with open(path, encoding="utf-8") as f:
        prefabs = json.load(f)["prefabs"]

    def data(prefab, path_):
        return next(o for o in prefabs[prefab]["objects"] if o["path"] == path_)["particleSystem"]["data"]

    curves = [
        ("fx_exhaustFlame_blue", "", "SizeModule", "curve"),
        ("fx_smokeTrail_light", "", "SizeModule", "curve"),
        ("fx_smokeTrail_light", "", "InitialModule", "startSize"),
        ("fx_smokeTrail_light", "", "ForceModule", "y"),
        ("fx_exhaustFlame_yellow", "", "UVModule", "frameOverTime"),
        ("fx_smokeTrail_medium", "", "RotationModule", "curve"),
    ]
    for prefab, path_, module, name in curves:
        c = data(prefab, path_)[module][name]
        for t, r in ((0.0, 0.0), (0.13, 0.25), (0.5, 0.5), (0.87, 0.75), (1.0, 1.0)):
            print('{ TEXT("%s"), TEXT("%s"), TEXT("%s"), %sf, %sf, %.9ef },' % (prefab, module, name, t, r, curve(c, t, r)))
    print("// gradients: prefab, time, r, g, b, a")
    for prefab in ("fx_exhaustFlame_blue", "fx_smokeTrail_light", "fx_exhaustFlame_yellow"):
        g = data(prefab, "")["ColorModule"]["gradient"]
        assert g["minMaxState"] == 1, g["minMaxState"]
        for t in (0.0, 0.02, 0.3, 0.6, 0.93, 1.0):
            print('{ TEXT("%s"), %sf, %.9ef, %.9ef, %.9ef, %.9ef },' % ((prefab, t) + tuple(gradient(g["maxGradient"], t))))


if __name__ == "__main__":
    main(sys.argv[1])
