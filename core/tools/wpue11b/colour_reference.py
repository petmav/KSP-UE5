"""WP-UE-11 independent reference for the PQS vertex colours.

Written from the decompiled C# (Assembly-CSharp), not from the C++ port; it never reads a C++ output. Inputs: the mod
parameters of core/data/terrain/pqs_prefab.json, the height maps of core/data/terrain/maps, and seeded vertex inputs
generated here. Outputs: tests/data/wpue11b_reference.json, which tests/test_pqs_colors.cpp replays through the C++ mods
of the stock PQS spheres (0 ULP).

    python -I tools/wpue11b/colour_reference.py [--check] [--cs <Assembly-CSharp dir>]

Arithmetic: Mono float rule (float expressions in double, rounded where stored). Native Unity code without C# source
(UnityEngine.Random, AnimationCurve, Gradient) is re-stated here from its documented behaviour in per-operation float32.

Colour maps: two sets of cases. "bodies" (all 15) bind every colour-map key to a STAND-IN, the first width*height*bpp bytes
of an extracted height map read at 1 to 4 bytes per pixel: MapSO.GetPixelColor's four layouts run even though the game's maps
have only 1, 3 and 4. "realMapBodies" (the seven bodies that sample a colour map) use the game's own maps of
core/data/terrain/maps, on the same vertex inputs.
"""

import argparse
import hashlib
import json
import math
import os
import random
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(CORE, "tools", "wp11"))
import libnoise_reference as libnoise  # noqa: E402  (WP-11's independent LibNoise port: Voronoi)

TERRAIN = os.path.join(CORE, "data", "terrain")
OUT = os.path.join(CORE, "tests", "data", "wpue11b_reference.json")
VERTICES = 240
SEED = 20261222


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def hf(x):
    return "%08x" % struct.unpack("I", struct.pack("f", x))[0]


def hd(x):
    return "%016x" % struct.unpack("Q", struct.pack("d", x))[0]


def clamp01(t):
    return 0.0 if t < 0.0 else (1.0 if t > 1.0 else t)


# ---- UnityEngine.Color (Color.cs) ----
def color(d):
    return (f32(d["r"]), f32(d["g"]), f32(d["b"]), f32(d["a"]))


def c_lerp(a, b, t):  # Color.cs:171
    t = clamp01(f32(t))
    return tuple(f32(x + (y - x) * t) for x, y in zip(a, b))


def c_add(a, b):
    return tuple(f32(x + y) for x, y in zip(a, b))


def c_mul(a, s):
    s = f32(s)
    return tuple(f32(x * s) for x in a)


def m_lerp(a, b, t):  # Mathf.Lerp
    return f32(a + (b - a) * clamp01(t))


# ---- UnityEngine.Random (native: xorshift128) ----
class UnityRandom:
    def __init__(self, seed):
        self.s = [seed & 0xFFFFFFFF]
        for i in range(3):
            self.s.append((self.s[i] * 1812433253 + 1) & 0xFFFFFFFF)

    def next(self):
        s0, s3 = self.s[0], self.s[3]
        t = (s0 ^ (s0 << 11)) & 0xFFFFFFFF
        t ^= t >> 8
        n = s3 ^ (s3 >> 19) ^ t
        self.s = [self.s[1], self.s[2], s3, n]
        return n

    def range_int(self, lo, hi):
        return lo + self.next() % (hi - lo)


# ---- Simplex.cs ----
GRAD3 = []
PERM0 = []


def load_simplex_tables(cs):
    s = open(os.path.join(cs, "Simplex.cs"), encoding="utf-8-sig").read()
    grad = s[s.index("grad3 = new int[12][]"):s.index("private static int[] p =")]
    for row in re.findall(r"new int\[3\]\s*\{([^}]*)\}", grad):
        GRAD3.append([int(v) for v in row.split(",")])
    body = re.search(r"private static int\[\] p = new int\[256\]\s*\{(.*?)\};", s, re.S).group(1)
    PERM0.extend(int(v) for v in body.replace("\n", " ").split(",") if v.strip())
    assert len(GRAD3) == 12 and len(PERM0) == 256


class Simplex:
    P = None  # private static int[] p

    def __init__(self, seed, octaves, persistence, frequency):  # :190
        if Simplex.P is None:
            Simplex.P = list(PERM0)
        rnd = UnityRandom(int(seed))  # set_seed :155
        for i in range(255):
            Simplex.P[i] = rnd.range_int(0, 255)
        self.perm = [Simplex.P[i & 0xFF] for i in range(512)]
        self.octaves, self.persistence, self.frequency = float(octaves), float(persistence), float(frequency)

    def value(self, xin, yin, zin):
        def fastfloor(x):
            return int(x) if x > 0.0 else int(x) - 1

        F3 = 1.0 / 3.0
        s = (xin + yin + zin) * F3
        i, j, k = fastfloor(xin + s), fastfloor(yin + s), fastfloor(zin + s)
        G3 = 1.0 / 6.0
        t = float(i + j + k) * G3
        x0, y0, z0 = xin - (float(i) - t), yin - (float(j) - t), zin - (float(k) - t)
        if x0 >= y0:
            if y0 >= z0:
                o1, o2 = (1, 0, 0), (1, 1, 0)
            elif x0 >= z0:
                o1, o2 = (1, 0, 0), (1, 0, 1)
            else:
                o1, o2 = (0, 0, 1), (1, 0, 1)
        elif y0 < z0:
            o1, o2 = (0, 0, 1), (0, 1, 1)
        elif x0 < z0:
            o1, o2 = (0, 1, 0), (0, 1, 1)
        else:
            o1, o2 = (0, 1, 0), (1, 1, 0)
        corners = [
            ((0, 0, 0), (x0, y0, z0)),
            (o1, (x0 - float(o1[0]) + G3, y0 - float(o1[1]) + G3, z0 - float(o1[2]) + G3)),
            (o2, (x0 - float(o2[0]) + 2.0 * G3, y0 - float(o2[1]) + 2.0 * G3, z0 - float(o2[2]) + 2.0 * G3)),
            ((1, 1, 1), (x0 - 1.0 + 3.0 * G3, y0 - 1.0 + 3.0 * G3, z0 - 1.0 + 3.0 * G3)),
        ]
        ii, jj, kk = i & 0xFF, j & 0xFF, k & 0xFF
        p = self.perm
        n = []
        for (a, b, c), (x, y, z) in corners:
            g = GRAD3[p[ii + a + p[jj + b + p[kk + c]]] % 12]
            tt = 0.6 - x * x - y * y - z * z
            if tt < 0.0:
                n.append(0.0)
            else:
                tt *= tt
                n.append(tt * tt * (float(g[0]) * x + float(g[1]) * y + float(g[2]) * z))
        return 32.0 * (n[0] + n[1] + n[2] + n[3])

    def noise(self, v):  # :365
        total, amplitude, f, max_amplitude, itr = 0.0, 1.0, self.frequency, 0.0, 0.0
        while itr < self.octaves:
            total += self.value(v[0] * f, v[1] * f, v[2] * f) * amplitude
            f *= 2.0
            max_amplitude += amplitude
            amplitude *= self.persistence
            itr += 1.0
        return total / max_amplitude

    def normalized(self, v):
        return (self.noise(v) + 1.0) * 0.5


# ---- AnimationCurve.Evaluate (native; unweighted keys, clamped ends) ----
def curve_eval(curve, t):
    keys = curve["m_Curve"]
    assert curve.get("m_PreInfinity", 2) == 2 and curve.get("m_PostInfinity", 2) == 2
    if len(keys) == 1 or t < f32(keys[0]["time"]):
        return f32(keys[0]["value"])
    if t >= f32(keys[-1]["time"]):
        return f32(keys[-1]["value"])
    lhs = max(i for i in range(len(keys)) if f32(keys[i]["time"]) <= t)
    L, R = keys[lhs], keys[lhs + 1]
    assert not (L.get("weightedMode", 0) & 2) and not (R.get("weightedMode", 0) & 1)
    dx = f32(f32(R["time"]) - f32(L["time"]))
    dy = f32(f32(R["value"]) - f32(L["value"]))
    length = f32(1e-4) if f32(1e-4) > dx else dx
    m1 = f32(L["outSlope"])
    d1 = f32(length * f32(R["inSlope"]))
    d0 = f32(length * m1)
    inv = f32(1.0 / f32(length * length))
    a = f32(f32(f32(f32(d1 + d0) - dy) - dy) * inv)
    a = f32(a / length)
    b = f32(f32(dy + dy) + dy)
    b = f32(f32(f32(f32(b - d0) - d0) - d1) * inv)
    u = f32(t - f32(L["time"]))
    r = f32(f32(u * a) + b)
    r = f32(f32(r * u) + m1)
    return f32(f32(r * u) + f32(L["value"]))


# ---- Gradient.Evaluate (native, unverified against the game): Blend mode ----
def gradient_eval(g, time):
    assert g["m_Mode"] == 0
    t = clamp01(time)

    def seg(prefix, n):
        times = [f32(g["%s%d" % (prefix, i)] / 65535.0) for i in range(n)]
        after = [i for i in range(n) if t <= times[i]]
        if not after:
            return n - 1, n - 1, 0.0
        b = after[0]
        if b == 0:
            return 0, 0, 0.0
        return b - 1, b, f32(f32(t - times[b - 1]) / f32(times[b] - times[b - 1]))

    keys = [color(g["key%d" % i]) for i in range(8)]
    a, b, u = seg("ctime", g["m_NumColorKeys"])
    rgb = [f32(keys[a][c] + f32(f32(keys[b][c] - keys[a][c]) * u)) for c in range(3)]
    a, b, u = seg("atime", g["m_NumAlphaKeys"])
    return (rgb[0], rgb[1], rgb[2], f32(keys[a][3] + f32(f32(keys[b][3] - keys[a][3]) * u)))


# ---- MapSO.cs ----
BYTE2FLOAT = f32(0.003921569)


class Map:
    def __init__(self, data, width, height, bpp):
        assert len(data) == width * height * bpp
        self.data, self.width, self.height, self.bpp = data, width, height, bpp

    def byte(self, i):
        return f32(BYTE2FLOAT * float(self.data[i]))

    def pixel_color(self, x, y):  # :601
        i = x * self.bpp + y * self.width * self.bpp
        if self.bpp == 3:
            return (self.byte(i), self.byte(i + 1), self.byte(i + 2), 1.0)
        if self.bpp == 4:
            return (self.byte(i), self.byte(i + 1), self.byte(i + 2), self.byte(i + 3))
        v = self.byte(i)
        return (v, v, v, self.byte(i + 1) if self.bpp == 2 else 1.0)

    def coords(self, x, y):  # :780
        x, y = abs(x - math.floor(x)), abs(y - math.floor(y))
        cx, cy = x * float(self.width), y * float(self.height)
        min_x, max_x = math.floor(cx), math.ceil(cx)
        min_y, max_y = math.floor(cy), math.ceil(cy)
        mid_x, mid_y = f32(cx - float(min_x)), f32(cy - float(min_y))
        if max_x == self.width:
            max_x = 0
        if max_y == self.height:
            max_y = 0
        return min_x, max_x, min_y, max_y, mid_x, mid_y

    def color_at(self, u, v):  # :684
        x0, x1, y0, y1, mx, my = self.coords(u, v)
        return c_lerp(c_lerp(self.pixel_color(x0, y0), self.pixel_color(x1, y0), mx),
                      c_lerp(self.pixel_color(x0, y1), self.pixel_color(x1, y1), mx), my)

    def float_at(self, u, v):  # :696 (greyscale maps only: the stock land-control height maps)
        assert self.bpp == 1
        x0, x1, y0, y1, mx, my = self.coords(u, v)
        g = lambda x, y: self.byte(x + y * self.width)
        return m_lerp(m_lerp(g(x0, y0), g(x1, y0), mx), m_lerp(g(x0, y1), g(x1, y1), mx), my)


# ---- stand-in colour maps ----
# colour-map key -> (height map whose bytes stand in, width, height, bytes per pixel)
STAND_INS = {
    "munColorMap2.19982": ("munHeightMap2.19983", 1024, 512, 3),
    "desertplanetmoon_coloroverlay.19925": ("desertplanet_height.19917", 1024, 512, 4),
    "rockymoon_color.19984": ("rockymoon_height.19985", 1024, 512, 3),
    "gilly_coloraddition.19924": ("genericoffset.19987", 256, 128, 1),
    "eve_coloraddition.19922": ("eve_height_new.19923", 1024, 512, 2),
    "duna_coloraddition.19918": ("desertplanet_height.19917", 1024, 512, 3),
    "pyramidcolor.19920": ("pyramid.19919", 512, 512, 4),
    "bigcrater.19915": ("moho_height.19981", 512, 512, 4),
}


class Maps:
    def __init__(self, real=False):
        self.real = real
        manifest = json.load(open(os.path.join(TERRAIN, "manifest.json"), encoding="utf-8"))
        self.info = {m["key"]: m for m in manifest["maps"]}
        self.raw = {}

    def bytes_of(self, key):
        if key not in self.raw:
            self.raw[key] = open(os.path.join(TERRAIN, self.info[key]["bin"]), "rb").read()
        return self.raw[key]

    def height(self, key):
        m = self.info[key]
        return Map(self.bytes_of(key), m["width"], m["height"], m["bpp"])

    def colour(self, key):
        if self.real:
            return self.height(key)  # the same MapSO container: width, height, bytes per pixel and data of the manifest
        src, w, h, bpp = STAND_INS[key]
        return Map(self.bytes_of(src)[: w * h * bpp], w, h, bpp)


# ---- the mods ----
class Vertex:
    pass


class Mod:
    writes = True  # writes the vertex colour in OnVertexBuild

    def __init__(self, cls, f, sphere):
        self.cls, self.f, self.sphere = cls, f, sphere


class LandControl(Mod):  # PQSLandControl.cs
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        self.writes = bool(f["createColors"])
        self.classes = []
        for lc in f["landClasses"]:  # OnSetup :662
            c = {"lc": lc}
            lat = lc["latitudeRange"]
            double = {"startStart": 1.0 - lat["endEnd"], "startEnd": 1.0 - lat["endStart"],
                      "endStart": 1.0 - lat["startEnd"], "endEnd": 1.0 - lat["startStart"]}
            c["alt"], c["lat"], c["lon"], c["dbl"] = lc["altitudeRange"], lat, lc["longitudeRange"], double
            c["coverage"] = Simplex(lc["coverageSeed"], lc["coverageOctaves"], f32(lc["coveragePersistance"]), f32(lc["coverageFrequency"]))
            c["noise"] = Simplex(lc["noiseSeed"], lc["noiseOctaves"], f32(lc["noisePersistance"]), f32(lc["noiseFrequency"]))
            self.classes.append(c)
        self.alt = Simplex(f["altitudeSeed"], f["altitudeOctaves"], f32(f["altitudePersistance"]), f32(f["altitudeFrequency"]))
        self.lat = Simplex(f["latitudeSeed"], f["latitudeOctaves"], f32(f["latitudePersistance"]), f32(f["latitudeFrequency"]))
        self.lon = Simplex(f["longitudeSeed"], f["longitudeOctaves"], f32(f["longitudePersistance"]), f32(f["longitudeFrequency"]))
        self.heightMap = self.sphere.maps.height(f["heightMap"]["map"]) if f["useHeightMap"] else None

    @staticmethod
    def lerp_range(r, point):  # LerpRange.Setup / Lerp
        startDelta = 1.0 / (r["startEnd"] - r["startStart"]) if r["startEnd"] != r["startStart"] else math.inf
        endDelta = 1.0 / (r["endEnd"] - r["endStart"]) if r["endEnd"] != r["endStart"] else math.inf
        if not (point <= r["startStart"]) and point < r["endEnd"]:
            if point < r["startEnd"]:
                return (point - r["startStart"]) * startDelta
            if point <= r["endStart"]:
                return 1.0
            if point < r["endEnd"]:
                return 1.0 - (point - r["endStart"]) * endDelta
        return 0.0

    def build_height(self, d):  # :737
        f = self.f
        d.color = (0.0, 0.0, 0.0, 1.0)
        if f["useHeightMap"]:
            vHeight = self.heightMap.float_at(d.u, d.v)
        else:
            vHeight = (d.vertHeight - self.sphere.radius) / f32(f["vHeightMax"])
        vHeight += f32(f["altitudeBlend"]) * self.alt.noise(d.dir)
        if vHeight > 1.0:
            vHeight = 1.0
        vLat = d.v + f32(f["latitudeBlend"]) * self.lat.noise(d.dir)
        vLat = 1.0 if vLat > 1.0 else (0.0 if vLat < 0.0 else vLat)
        vLon = d.u + f32(f["longitudeBlend"]) * self.lon.noise(d.dir)
        vLon = 1.0 if vLon > 1.0 else (0.0 if vLon < 0.0 else vLon)
        self.vHeight = vHeight
        self.list, total = [], 0.0
        for c in self.classes:
            lc = c["lc"]
            alt = self.lerp_range(c["alt"], vHeight)
            lat = self.lerp_range(c["lat"], vLat)
            if lc["latitudeDouble"]:
                lat = max(self.lerp_range(c["dbl"], vLat), lat)
            lon = self.lerp_range(c["lon"], vLon)
            delta = alt * lat * lon
            blend = f32(lc["coverageBlend"])
            delta = delta * c["coverage"].normalized(d.dir) * blend + delta * (1.0 - blend)  # Lerp :885
            if delta != 0.0:
                total += delta
                self.list.append([c, delta])
        for e in self.list:
            lc = e[0]["lc"]
            e[1] /= total
            if e[1] > 0.0:
                if lc["minimumRealHeight"] != 0.0 and d.vertHeight - self.sphere.radius < lc["minimumRealHeight"]:
                    d.vertHeight = self.sphere.radius + e[1] * lc["minimumRealHeight"]
                d.vertHeight += e[1] * lc["alterRealHeight"]

    def build(self, d):  # :809
        if not self.writes:
            return
        altered = self.vHeight
        for c, delta in self.list:
            lc = c["lc"]
            if delta > 0.0:
                t = f32(f32(lc["noiseBlend"]) * c["noise"].normalized(d.dir))
                d.color = c_add(d.color, c_mul(c_lerp(color(lc["color"]), color(lc["noiseColor"]), t), delta))
                altered += delta * f32(lc["alterApparentHeight"])
        altered = 1.0 if altered > 1.0 else (0.0 if altered < 0.0 else altered)
        d.color = d.color[:3] + (f32(altered),)


class VertexColorMap(Mod):  # PQSMod_VertexColorMap.cs:13
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        self.map = sphere.maps.colour(f["vertexColorMap"]["map"])

    def build(self, d):
        d.color = self.map.color_at(d.u, d.v)


class VertexColorMapBlend(VertexColorMap):  # PQSMod_VertexColorMapBlend.cs:20
    def build(self, d):
        d.color = c_lerp(d.color, self.map.color_at(d.u, d.v), f32(self.f["blend"]))


class HeightColorMap(Mod):  # PQSMod_HeightColorMap.cs:67
    def build(self, d):
        lcs = self.f["landClasses"]
        h = (d.vertHeight - self.sphere.radiusMin) / self.sphere.radiusDelta
        index = len(lcs) - 1
        for i, lc in enumerate(lcs):
            if h >= lc["altStart"] and not (h > lc["altEnd"]):
                index = i
                break
        lc = lcs[index]
        target = color(lc["color"])
        if lc["lerpToNext"]:
            target = c_lerp(target, color(lcs[index + 1]["color"]), f32((h - lc["altStart"]) / (lc["altEnd"] - lc["altStart"])))
        d.color = c_lerp(d.color, target, f32(self.f["blend"]))


class VertexSimplexNoiseColor(Mod):  # PQSMod_VertexSimplexNoiseColor.cs:40
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        self.simplex = Simplex(f["seed"], f["octaves"], f["persistence"], f["frequency"])

    def build(self, d):
        n = f32((self.simplex.noise(d.dir) + 1.0) / 2.0)
        d.color = c_lerp(d.color, c_lerp(color(self.f["colorStart"]), color(self.f["colorEnd"]), n), f32(self.f["blend"]))


class VoronoiCraters(Mod):  # PQSMod_VoronoiCraters.cs
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        self.simplex = Simplex(f["simplexSeed"], f["simplexOctaves"], f["simplexPersistence"], f["simplexFrequency"])

    def build_height(self, d):  # :61, the r it leaves for the colour (the height itself is not this gate's)
        f = self.f
        vor = f32(libnoise.voronoi(d.dir[0], d.dir[1], d.dir[2], f["voronoiFrequency"], f["voronoiDisplacement"], f["voronoiSeed"], True))
        spx = f32(self.simplex.noise(d.dir))
        jtt = f32(spx * f32(f["jitter"]) * curve_eval(f["jitterCurve"], vor))
        self.r = f32(vor + jtt)

    def build(self, d):  # :71
        f = self.f
        self.r = f32(self.r * f32(f["rFactor"]) + f32(f["rOffset"]))
        if f["DebugColorMapping"]:
            d.color = c_lerp((1.0, 0.0, 1.0, 1.0), d.color, self.r)
        else:
            d.color = c_lerp(d.color, gradient_eval(f["craterColourRamp"], self.r), f32((1.0 - self.r) * f32(f["colorOpacity"])))


class VertexPlanet(Mod):  # PQSMod_VertexPlanet.cs
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        seed = f["seed"]

        def wrapper(w, s):
            return Simplex(s, w["octaves"], w["persistance"], w["frequency"])

        self.colorNoise = [wrapper(lc["colorNoiseMap"], seed + i + 10) for i, lc in enumerate(f["landClasses"])]  # :226
        self.terrainType = wrapper(f["terrainType"], seed + 2)  # :235 (num++ order: continental, ruggedness, terrainType)

    def build(self, d):  # :293
        f = self.f
        if f["buildHeightColors"]:
            n = f32((d.vertHeight - self.sphere.radius) / f["colorDeformity"])
            d.color = (n, n, n, d.color[3])
            return
        num2 = f32((d.vertHeight - self.sphere.radius) / f["colorDeformity"])
        d1 = self.terrainType.normalized(d.dir)
        tHeight = clamp01(f32((d.preSmooth + d1 * f["terrainType"]["deformity"]) * num2))
        lcs = f["landClasses"]
        index = 0  # :328
        for i, lc in enumerate(lcs):
            if tHeight >= lc["fractalStart"] and not (tHeight > lc["fractalEnd"]):
                index = i
                break

        def noisy(i):
            lc = lcs[i]
            return c_lerp(color(lc["baseColor"]), color(lc["colorNoise"]),
                          f32(lc["colorNoiseAmount"] * self.colorNoise[i].normalized(d.dir)))

        lc = lcs[index]
        c1 = noisy(index)
        if lc["lerpToNext"]:
            c1 = c_lerp(c1, noisy(index + 1), f32((tHeight - lc["fractalStart"]) / (lc["fractalEnd"] - lc["fractalStart"])))
        d.color = c1[:3] + (f32(d.preSmooth),)


class MapDecal(Mod):  # PQSMod_MapDecal.cs:243 (PQSMod_MapDecalTangent.cs:241: the same)
    def __init__(self, cls, f, sphere):
        super().__init__(cls, f, sphere)
        key = f["colorMap"]["map"] if f["colorMap"] else None
        self.writes = key is not None
        self.map = sphere.maps.colour(key) if key else None
        self.smoothColor = f32(f["smoothColor"])

    def smoothing(self, u, v):  # :214
        lo, hi = self.smoothColor, f32(1.0 - self.smoothColor)
        cr = f32(1.0 / self.smoothColor) if self.smoothColor else math.inf
        su = f32(u * cr) if u < lo else (f32((1.0 - u) * cr) if u > hi else 1.0)
        sv = f32(v * cr) if v < lo else (f32((1.0 - v) * cr) if v > hi else 1.0)
        return min(su, sv)

    def build(self, d):
        active, u, v = d.decal[self.index]
        if not active:
            if self.f["DEBUG_HighlightInclusion"]:
                raise AssertionError("debug highlight needs quadActive")
            return
        if self.map is not None:
            c1 = self.map.color_at(u, v)
            s = f32(c1[3] * self.smoothing(u, v))
            if s > 0.0:
                d.color = (m_lerp(d.color[0], c1[0], s), m_lerp(d.color[1], c1[1], s), m_lerp(d.color[2], c1[2], s), d.color[3])


class AltitudeAlpha(Mod):  # PQSMod_AltitudeAlpha.cs:22
    def build(self, d):
        h = (d.vertHeight - self.sphere.radius) / self.f["atmosphereDepth"]
        d.color = d.color[:3] + (f32(1.0 - h) if self.f["invert"] else f32(h),)


CLASSES = {
    "PQSLandControl": LandControl, "PQSMod_VertexColorMap": VertexColorMap, "PQSMod_VertexColorMapBlend": VertexColorMapBlend,
    "PQSMod_HeightColorMap": HeightColorMap, "PQSMod_VertexSimplexNoiseColor": VertexSimplexNoiseColor,
    "PQSMod_VoronoiCraters": VoronoiCraters, "PQSMod_VertexPlanet": VertexPlanet, "PQSMod_MapDecal": MapDecal,
    "PQSMod_MapDecalTangent": MapDecal, "PQSMod_AltitudeAlpha": AltitudeAlpha,
}


class Sphere:
    def __init__(self, radius, maps):
        self.radius, self.maps = radius, maps


def unit(rng):
    while True:
        v = [rng.uniform(-1.0, 1.0) for _ in range(3)]
        n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
        if 0.1 < n <= 1.0:
            return (v[0] / n, v[1] / n, v[2] / n)


def body_case(b, maps):
    rng = random.Random("%d/%s" % (SEED, b["bodyName"]))
    radius = float(b["pqs"]["radius"])
    sphere = Sphere(radius, maps)
    span = float(b["pqs"]["mapMaxHeight"]) or radius * 0.02
    sphere.radiusMin = radius - 0.25 * span
    sphere.radiusDelta = 1.5 * span
    Simplex.P = None
    mods = []
    for index, m in enumerate(b["mods"]):  # PQS.SetupMods: enabled mods, stably by order (writers have distinct orders)
        f = m["fields"]
        if m["class"] not in CLASSES or not f["modEnabled"] or not m["activeSelf"] or f.get("modExpansionDisabled"):
            continue
        mod = CLASSES[m["class"]](m["class"], f, sphere)
        mod.index, mod.order = index, f["order"]
        mods.append(mod)
    mods.sort(key=lambda x: x.order)
    orders = [m.order for m in mods if m.writes]
    assert len(set(orders)) == len(orders), (b["bodyName"], "two colour writers with one order", orders)
    writers = [m for m in mods if m.writes]
    lcs_alt = [lc["altStart"] for m in mods if m.cls == "PQSMod_HeightColorMap" for lc in m.f["landClasses"]]
    carry = (0.0, 0.0, 0.0, 0.0)
    rows = []
    for k in range(VERTICES):
        d = Vertex()
        d.dir = unit(rng)
        # u, v as PQS.BuildVertexMapCoords ranges them (u = longitude / pi / 2, v = latitude / pi + 1/2); edges included
        d.u = rng.uniform(-0.25, 0.75) if k >= 4 else [0.0, 0.75, -0.25, 0.5][k]
        d.v = rng.uniform(0.0, 1.0) if k >= 4 else [0.0, 1.0, 0.5, 0.999999][k]
        h = rng.uniform(-0.3, 1.2)
        if lcs_alt and k % 8 == 0:
            h = lcs_alt[(k // 8) % len(lcs_alt)]  # the class boundaries
        d.vertHeight = sphere.radiusMin + h * sphere.radiusDelta
        d.preSmooth = rng.uniform(-0.2, 1.2)
        d.decal = {}
        for m in mods:
            if isinstance(m, MapDecal):
                active = rng.random() < 0.75
                u, v = f32(rng.uniform(0.0, 1.0)), f32(rng.uniform(0.0, 1.0))
                if k % 5 == 0:  # inside the colour-smoothing border
                    u = f32(rng.uniform(0.0, m.smoothColor or 0.01))
                d.decal[m.index] = (active, u, v)
        row = {"dir": [hd(x) for x in d.dir], "u": hd(d.u), "v": hd(d.v), "h": hd(d.vertHeight), "pre": hd(d.preSmooth),
               "decal": [[i, int(a), hf(u), hf(v)] for i, (a, u, v) in sorted(d.decal.items())]}
        d.color = carry  # PQS.vbData persists from vertex to vertex
        for m in mods:
            if hasattr(m, "build_height"):
                m.build_height(d)
        row["heightOut"] = hd(d.vertHeight)
        steps = []
        for m in writers:
            m.build(d)
            steps.append("".join(hf(c) for c in d.color))
        carry = d.color
        row["colors"] = steps
        rows.append(row)
    keys = []
    for m in b["mods"]:
        for field in ("vertexColorMap", "colorMap"):
            if m["fields"].get(field) and m["class"] in CLASSES:
                keys.append(m["fields"][field]["map"])
    return {"body": b["bodyName"], "radiusMin": hd(sphere.radiusMin), "radiusDelta": hd(sphere.radiusDelta),
            "writers": [[m.index, m.cls] for m in writers], "colourMaps": sorted(set(keys)), "vertices": rows}


def generate(cs):
    load_simplex_tables(cs)
    libnoise.RV[:] = libnoise.load_vectors(cs)
    maps = Maps()
    prefab_path = os.path.join(TERRAIN, "pqs_prefab.json")
    prefab = json.load(open(prefab_path, encoding="utf-8"))
    bodies = [body_case(b, maps) for b in prefab["bodies"] if "mods" in b]
    real = Maps(real=True)
    sampled = {c["body"] for c in bodies if c["colourMaps"]}
    real_bodies = [body_case(b, real) for b in prefab["bodies"] if "mods" in b and b["bodyName"] in sampled]
    used = sorted({k for c in real_bodies for k in c["colourMaps"]})
    assert len(real_bodies) == 7 and used == sorted(STAND_INS), (sampled, used)
    doc = {"provenance": {"generator": "core/tools/wpue11b/colour_reference.py", "seed": SEED,
                          "prefab": "core/data/terrain/pqs_prefab.json",
                          "prefab_sha256": hashlib.sha256(open(prefab_path, "rb").read().replace(b"\r\n", b"\n")).hexdigest()},
           "standIns": {k: {"source": v[0], "width": v[1], "height": v[2], "bpp": v[3]} for k, v in sorted(STAND_INS.items())},
           "bodies": bodies,
           "realMapBodies": real_bodies}
    return json.dumps(doc, separators=(",", ":"), sort_keys=True) + "\n"


def main():
    ap = argparse.ArgumentParser()
    default_cs = os.path.join(CORE, "..", "decompiled", "KSP-Decompiled", "Assembly-CSharp")
    ap.add_argument("--cs", default=default_cs)
    ap.add_argument("--check", action="store_true", help="compare with the committed file instead of writing it")
    args = ap.parse_args()
    text = generate(args.cs)
    if args.check:
        old = open(OUT, encoding="utf-8").read().replace("\r\n", "\n")
        print("identical" if old == text else "DIFFERENT")
        return 0 if old == text else 1
    open(OUT, "w", encoding="utf-8", newline="\n").write(text)
    print("wrote", OUT, len(text), "bytes, sha256", hashlib.sha256(text.encode()).hexdigest())
    return 0


if __name__ == "__main__":
    sys.exit(main())
