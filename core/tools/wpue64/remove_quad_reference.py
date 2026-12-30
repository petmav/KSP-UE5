#!/usr/bin/env python3
"""WP-UE-64 independent reference for PQSMod_RemoveQuadMap (the ocean spheres of Eve and Laythe).

Written from the decompiled C# (PQSMod_RemoveQuadMap.cs, MapSO.cs:696 and :780), not from the C++ port; it never reads a C++ output. The
sphere, its quads and the vertex map coordinates are WP-12a's Python reference (tools/wp12/pqs_ref_*.py). Inputs: the ocean settings of
tests/data/wpue64/pqs/ocean_spheres.json and the game's own height maps of core/data/terrain/maps. Output: tests/data/wpue64_reference.json,
replayed by tests/test_pqs_ocean.cpp:

  whole   every quad of the sphere at one level: 1 = stays, 0 = is never drawn; the order is Xp Xn Yp Yn Zp Zn, then the child digits
  flights the quads that are built after the first frames below a target near a coast, by name, with the same flag

    python -I tools/wpue64/remove_quad_reference.py [--check]
"""
import argparse
import hashlib
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(CORE, "tools", "wp12"))
from pqs_ref_math import check_natives, check_x87, f32  # noqa: E402
from pqs_ref_sphere import REQ, Mod, Sphere, Target, UVPlanetRelativePosition  # noqa: E402
from pqs_ref_tree import MeshCache, Pool  # noqa: E402

SETTINGS = os.path.join(CORE, "tests", "data", "wpue64", "pqs", "ocean_spheres.json")
OUT = os.path.join(CORE, "tests", "data", "wpue64_reference.json")
MAPS = os.path.join(CORE, "data", "terrain", "maps")
MAP_OF = {"Eve": "eve_height_new.19923", "Laythe": "oceanmoon_height.19931"}  # core/data/kerbol_body_assets.json
FACES = ("Xp", "Xn", "Yp", "Yn", "Zp", "Zn")
WHOLE_LEVEL = 5
FLIGHT_FRAMES = 3
# (latitude, longitude in the map: u * 360 degrees, altitude) of the targets: high land, where the mod removes quads, and a plain sea
FLIGHTS = {"Eve": [(-1.4, 104.8, 900.0), (-66.1, 44.0, 30000.0), (24.0, 200.0, 500.0)],
           "Laythe": [(22.5, 297.0, 700.0), (-59.0, 63.0, 25000.0), (28.0, 100.0, 400.0)]}


class Map:
    """a MapSO of depth 1"""

    def __init__(self, key, width, height):
        with open(os.path.join(MAPS, key + ".bin"), "rb") as f:
            self.data = f.read()
        self.width, self.height = width, height
        if len(self.data) != width * height:
            raise SystemExit("%s: %d bytes" % (key, len(self.data)))
        self.byte2float = f32(0.003921569)

    def grey(self, x, y):  # MapSO.cs:562
        return f32(self.byte2float * self.data[x + y * self.width])

    def pixel(self, x, y):  # MapSO.cs:696, ConstructBilinearCoords :780
        x = abs(x - math.floor(x))
        y = abs(y - math.floor(y))
        cx = x * self.width
        x0, x1 = math.floor(cx), math.ceil(cx)
        tx = f32(cx - x0)
        if x1 == self.width:
            x1 = 0
        cy = y * self.height
        y0, y1 = math.floor(cy), math.ceil(cy)
        ty = f32(cy - y0)
        if y1 == self.height:
            y1 = 0
        low = self.lerp(self.grey(x0, y0), self.grey(x1, y0), tx)
        return self.lerp(low, self.lerp(self.grey(x0, y1), self.grey(x1, y1), tx), ty)

    @staticmethod
    def lerp(a, b, t):  # Mathf.Lerp
        return f32(a + (b - a) * min(max(t, 0.0), 1.0))


class RemoveQuadMap(Mod):  # PQSMod_RemoveQuadMap.cs
    def __init__(self, order, height_map, lowest, highest):
        super().__init__(order, True, 0)
        self.map, self.lowest, self.highest = height_map, f32(lowest), f32(highest)
        self.stays = False

    def OnSetup(self):
        self.requirements = REQ["VertexMapCoords"]

    def OnQuadPreBuild(self, q):
        self.stays = False

    def OnVertexBuild(self, d):
        if not self.stays:
            h = self.map.pixel(d.u, d.v)
            self.stays = self.lowest <= h <= self.highest

    def OnQuadBuilt(self, q):
        q.isForcedInvisible = not self.stays


def ocean(body, entry, height_map):
    p = entry["pqs"]
    mods = []
    for m in entry["mods"]:
        f = m["fields"]
        if not f["modEnabled"]:
            continue
        if m["class"] == "PQSMod_RemoveQuadMap":
            mods.append(RemoveQuadMap(f["order"], height_map, f["minHeight"], f["maxHeight"]))
        elif m["class"] == "PQSMod_UVPlanetRelativePosition":
            mods.append(UVPlanetRelativePosition(f["order"]))
    s = Sphere(entry["gameObject"], p["radius"], mods, Pool(MeshCache(), 64, 64))
    for k in ("minLevel", "maxLevel", "subdivisionThreshold", "collapseSeaLevelValue", "collapseAltitudeValue", "collapseAltitudeMax",
              "visRadSeaLevelValue", "visRadAltitudeValue", "visRadAltitudeMax", "minDetailDistance", "maxDetailDistance"):
        setattr(s, k, p[k])
    s.maxQuadLenghtsPerFrame, s.maxFrameTime = f32(p["maxQuadLenghtsPerFrame"]), f32(p["maxFrameTime"])
    s.surfaceRelativeQuads = bool(p["surfaceRelativeQuads"])
    return s


def at(lat, lon, r):  # the inverse of PQS.cs:2294
    a, o = math.radians(lat), math.radians(lon)
    return (math.cos(a) * math.sin(o) * r, math.sin(a) * r, math.cos(a) * math.cos(o) * r)


def leaves(s):
    out, stack = [], [q for q in s.quads]
    while stack:
        q = stack.pop()
        if q.isSubdivided:
            stack += q.subNodes
        else:
            out.append(q)
    return out


def path_index(q, name):
    face, digits = q.name[len(name) + 1:len(name) + 3], q.name[len(name) + 3:]
    if len(digits) != WHOLE_LEVEL:
        raise SystemExit("%s is not of level %d" % (q.name, WHOLE_LEVEL))
    return FACES.index(face) * 4 ** WHOLE_LEVEL + int(digits, 4)


def reference(settings):
    out = {}
    for body in sorted(MAP_OF):
        entry = settings["oceans"][body]
        height_map = Map(MAP_OF[body], 4096, 2048)
        s = ocean(body, entry, height_map)
        s.minLevel, s.maxLevel, s.subdivisionThreshold = WHOLE_LEVEL - 1, WHOLE_LEVEL, 1e6  # UpdateQuadsInit divides every quad
        s.SetTarget(Target((s.radius * 1.5, 0.0, 0.0)))
        s.Start()
        flags = ["?"] * (6 * 4 ** WHOLE_LEVEL)
        for q in leaves(s):
            q.Build()
            flags[path_index(q, s.name)] = "0" if q.isForcedInvisible else "1"
        if "?" in flags:
            raise SystemExit(body + ": not every quad is there")
        flights = []
        for lat, lon, alt in FLIGHTS[body]:
            s = ocean(body, entry, height_map)
            target = at(lat, lon, s.radius + alt)
            s.SetTarget(Target(target))
            s.Start()
            s.ActivateSphere()
            for _ in range(FLIGHT_FRAMES):
                s.FrameUpdate()
            quads = {q.name: 0 if q.isForcedInvisible else 1 for q in leaves(s) if q.isBuilt}
            flights.append({"target": [float(c).hex() for c in target], "quads": quads})
        out[body] = {"map": MAP_OF[body], "mapSha256": hashlib.sha256(height_map.data).hexdigest(), "level": WHOLE_LEVEL,
                     "whole": "".join(flags), "stay": flags.count("1"), "flights": flights}
        print("%s: %d of %d quads of level %d stay; at the start of the flights %s" % (
            body, flags.count("1"), len(flags), WHOLE_LEVEL,
            ", ".join("%d of %d" % (sum(f["quads"].values()), len(f["quads"])) for f in flights)))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="compare with the committed file, write nothing")
    a = ap.parse_args()
    check_natives()
    check_x87()
    with open(SETTINGS, encoding="utf-8") as f:
        settings = json.load(f)
    text = json.dumps({"schema": "wpue64-remove-quad/1", "tool": "core/tools/wpue64/remove_quad_reference.py",
                       "bodies": reference(settings)}, indent=0, sort_keys=True) + "\n"
    if a.check:
        with open(OUT, encoding="utf-8", newline="") as f:
            if f.read() != text:
                raise SystemExit("tests/data/wpue64_reference.json differs")
        print("identical")
        return 0
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("%s: sha256 %s" % (OUT, hashlib.sha256(text.encode()).hexdigest()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
