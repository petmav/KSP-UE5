#!/usr/bin/env python3
"""WP-FIX-30: an independent reference for CBAttributeMapSO.GetAtt (CBAttributeMapSO.cs:54-156, MapSO.cs:601 and :780), written from the
decompiled C# and fed with the pixels and attribute tables read straight from the game (not from core's catalog or .kspbiome files).

    <harness>/tools-cache/venv/Scripts/python.exe -I core/tools/wpfix30/biome_reference.py <game root> core/testdata/biomes/reference.tsv [--lib <harness lib>]

Read-only on the game (KSP_x64_Data/sharedassets9.assets, MonoBehaviour CBAttributeMapSO). Float values are Mono's: computed in double,
rounded to float32 where C# stores them.

Lines (tab separated): map, lat, lon (radians, C99 hex doubles), attribute index, attribute name, the pixel colour r g b (hex floats).
Points per map: uniform over the sphere; on and between pixels where the colour changes; both poles; the date line and the seam of the map's
own x coordinate (longitude 90); angles far outside a circle (a "reach biome" contract passes degrees as radians, ReachBiome.cs:85).
Lines starting with "#map" give the size of each map, the FNV-1a of its pixels and the number of its colours.
"""
import argparse
import math
import os
import random
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "ue5", "Tools"))
import ksp_unity  # noqa: E402

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "wp15"))
import abundance_reference as ore  # noqa: E402  (ResourceMap.GetAbundance again, independent of core)

# body name -> (map asset, flightGlobalsIndex) for the ore rows (CelestialBody.flightGlobalsIndex of the game's PSystem)
ORE_BODIES = {"Kerbin": ("kerbin_biome", 1), "Mun": ("mun_biome", 2), "Minmus": ("minmus_biome", 3)}

ASSET = "sharedassets9.assets"


def f32(v):
    return struct.unpack("f", struct.pack("f", v))[0]


BYTE2FLOAT = f32(0.003921569)


def sqr_mag(a, b):  # RGBColorSqrMag
    num = f32(a[0] - b[0])
    num2 = f32(num * num)
    num = f32(a[1] - b[1])
    num3 = f32(num2 + num * num)
    num = f32(a[2] - b[2])
    return f32(num3 + num * num)


def lerp(a, b, t):
    t = min(max(t, 0.0), 1.0)
    return [f32(a[i] + (b[i] - a[i]) * t) for i in range(3)]


class Map:
    def __init__(self, t):
        self.name = t["m_Name"]
        self.data = bytes(t["_data"])
        self.w, self.h = t["_width"], t["_height"]
        assert t["_bpp"] == 3 and len(self.data) == self.w * self.h * 3
        self.attributes = [(a["name"], [a["mapColor"][k] for k in "rgb"]) for a in t["Attributes"]]
        self.exact = bool(t["exactSearch"])
        self.non_exact = t["nonExactThreshold"]
        self.near_thresh = t["neighborColorThresh"]

    def pixel(self, x, y):
        i = x * 3 + y * self.w * 3
        return [f32(BYTE2FLOAT * self.data[i + k]) for k in range(3)]

    def bilinear(self, x, y):
        x = abs(x - math.floor(x))
        y = abs(y - math.floor(y))
        cx = x * self.w
        min_x, max_x = math.floor(cx), math.ceil(cx)
        mid_x = f32(cx - min_x)
        if max_x == self.w:
            max_x = 0
        cy = y * self.h
        min_y, max_y = math.floor(cy), math.ceil(cy)
        mid_y = f32(cy - min_y)
        if max_y == self.h:
            max_y = 0
        return min_x, max_x, min_y, max_y, mid_x, mid_y

    def pixel_color(self, x, y):
        min_x, max_x, min_y, max_y, mid_x, mid_y = self.bilinear(x, y)
        near = [self.pixel(min_x, min_y), self.pixel(max_x, min_y), self.pixel(min_x, max_y), self.pixel(max_x, max_y)]
        not_near = [all(not (sqr_mag(c, n) < self.near_thresh) for n in near) for _, c in self.attributes]
        blend = lerp(lerp(near[0], near[1], mid_x), lerp(near[2], near[3], mid_x), mid_y)
        if all(not_near):
            return blend, [False] * len(self.attributes)
        result, best = near[0], float("inf")
        for c in near[:3]:
            d = [f32(c[i] - blend[i]) for i in range(3)]
            mag = f32(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
            if mag < best:
                best, result = mag, c
        return result, not_near

    def get_att(self, lat, lon):
        lon -= math.pi / 2.0
        if lon < 0.0:
            lon += math.pi * 2.0
        lon = math.fmod(lon, math.pi * 2.0)
        y = lat * (1.0 / math.pi) + 0.5
        x = 1.0 - lon * (1.0 / (2.0 * math.pi))
        colour, not_near = self.pixel_color(x, y)
        result = 0
        if self.exact:
            for i, (_, c) in enumerate(self.attributes):
                if not not_near[i] and c == colour:
                    result = i
                    break
        else:
            best = float("inf")
            for i, (_, c) in enumerate(self.attributes):
                if not_near[i]:
                    continue
                d = sqr_mag(colour, c)
                if d < best and (self.non_exact == -1.0 or d < self.non_exact):
                    result, best = i, d
        return result, colour


def points(m, rng):
    half = math.pi / 2.0

    def lonlat(px, py):  # the position whose map coordinate is (px / width, py / height)
        lon = (1.0 - px / m.w) * 2.0 * math.pi + half
        return (py / m.h - 0.5) * math.pi, lon - (2.0 * math.pi if lon > math.pi else 0.0)

    for _ in range(450):
        yield math.asin(rng.uniform(-1.0, 1.0)), rng.uniform(-math.pi, math.pi)
    borders = 0
    while borders < 600:
        x, y = rng.randrange(m.w), rng.randrange(1, m.h - 1)
        # walk east until the colour changes
        here = m.data[(y * m.w + x) * 3:(y * m.w + x) * 3 + 3]
        for step in range(1, 200):
            nx = (x + step) % m.w
            if m.data[(y * m.w + nx) * 3:(y * m.w + nx) * 3 + 3] != here:
                px = (x + step - 1) % m.w
                yield lonlat(px + rng.choice([0.0, 0.25, 0.5, 0.75, rng.random()]), y + rng.choice([0.0, 0.5, rng.random(), rng.random()]))
                borders += 1
                break
    for lat in (half, -half, half - 1e-9, -half + 1e-9, half - 1.0 / m.h, -half + 1.0 / m.h):
        for lon in (-math.pi, -half, 0.0, half, math.pi, rng.uniform(-math.pi, math.pi)):
            yield lat, lon
    for lon in (math.pi, -math.pi, math.pi - 1e-12, -math.pi + 1e-12, half, half - 1e-12, half + 1e-12, -3.0 * math.pi / 2.0, 3.0 * math.pi):
        for _ in range(4):
            yield rng.uniform(-half, half), lon
    for _ in range(80):
        yield rng.uniform(-90.0, 90.0), rng.uniform(-180.0, 360.0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("game_root")
    ap.add_argument("out")
    ap.add_argument("--lib")
    a = ap.parse_args()
    game = ksp_unity.Game(a.game_root, a.lib)
    lines = []
    total = 0
    maps = {}
    for key in game.all("MonoBehaviour", file=ASSET):
        if game.mb_class(key) != "CBAttributeMapSO":
            continue
        t = game.tt(key)
        m = Map(t)
        h = 0xcbf29ce484222325
        for b in m.data:
            h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
        colours = len({m.data[i:i + 3] for i in range(0, len(m.data), 3)})
        maps[m.name] = m
        lines.append("#map\t%s\t%d\t%d\t%016x\t%d" % (m.name, m.w, m.h, h, colours))
        rng = random.Random("wpfix30/" + m.name)
        for lat, lon in points(m, rng):
            att, c = m.get_att(lat, lon)
            lines.append("\t".join([m.name, float(lat).hex(), float(lon).hex(), str(att), m.attributes[att][0],
                                    c[0].hex(), c[1].hex(), c[2].hex()]))
            total += 1
    # ore abundance where the biome comes from the map: unlocked biome, with variance (the noise depends on the position), CheckForLock
    cfgs = ore.load_resource_configs()
    save = open(os.path.join(ore.CORE, "testdata", "saves", "physprofile", "persistent.sfs"), encoding="utf-8").read()
    seed = int(re.search(r"GameSeed = (-?\d+)", save).group(1))
    lines.append("#seed\t%d" % seed)
    for body, (asset, body_id) in ORE_BODIES.items():
        m, rng = maps[asset], random.Random("wpfix30/ore/" + body)
        for _ in range(60):
            lat, lon = math.degrees(math.asin(rng.uniform(-1.0, 1.0))), rng.uniform(-180.0, 180.0)
            biome = m.attributes[m.get_att(ore.deg2rad(ore.clamp_lat(lat)), ore.deg2rad(ore.clamp_lon(lon)))[0]][0]
            v = ore.abundance(cfgs, seed, body, body_id, "Ore", 0, biome, lat, lon, True, False, True, ore.st(1.0))
            lines.append("\t".join(["#ore", body, lat.hex(), lon.hex(), biome, "%08x" % struct.unpack("<I", struct.pack("<f", v))[0]]))
    # the biome under the KSC launch pad, for tools/wp28c/processing_flight_reference.py (one biome all around it)
    m = maps["kerbin_biome"]
    lat0, lon0 = -0.0972, -74.5576
    around = {m.attributes[m.get_att(ore.deg2rad(lat0 + i * 0.001), ore.deg2rad(lon0 + k * 0.001))[0]][0] for i in range(-2, 3) for k in range(-2, 3)}
    assert len(around) == 1, around
    lines.append("#pad\tKerbin\t%s\t%s\t%s" % (lat0.hex(), lon0.hex(), around.pop()))
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("maps", sum(1 for x in lines if x.startswith("#map")), "points", total)


if __name__ == "__main__":
    main()
