#!/usr/bin/env python3
"""WP-38e: the procedural size of an asteroid or comet, written from the C# independently of core (ModuleAsteroid.cs:68,
ProceduralAsteroid.cs:34, ProceduralSpaceObject.cs:93, Simplex.cs, PQSMod_VertexSimplexHeight.cs, PQSMod_VertexSimplexHeightFlatten.cs).

The prefabs here are synthetic (no game data): --write makes tests/data/wp38e/space_objects/prefabs.cfg and tests/data/wp38e/volumes.tsv,
--check fails when the committed files differ from what this script makes."""
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "tests", "data", "wp38e")


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


class UnityRandom:  # xorshift128 as UnityEngine.Random
    def __init__(self, seed):
        s = seed & 0xFFFFFFFF
        self.s = [s]
        for _ in range(3):
            self.s.append((self.s[-1] * 1812433253 + 1) & 0xFFFFFFFF)

    def next(self):
        s0, s1, s2, s3 = self.s
        t = (s0 ^ (s0 << 11)) & 0xFFFFFFFF
        t ^= t >> 8
        s3 = s3 ^ (s3 >> 19) ^ t
        self.s = [s1, s2, self.s[3], s3]
        return s3

    def value(self):
        return f32(float(self.next() & 0x7FFFFF) / 8388607.0)

    def range_float(self, lo, hi):
        v = self.value()
        return f32(f32(v * lo) + f32(f32(1.0 - v) * hi))

    def range_int(self, lo, hi):
        return lo + self.next() % (hi - lo)


GRAD = [(1, 1, 0), (-1, 1, 0), (1, -1, 0), (-1, -1, 0), (1, 0, 1), (-1, 0, 1), (1, 0, -1), (-1, 0, -1), (0, 1, 1), (0, -1, 1), (0, 1, -1),
        (0, -1, -1)]
# Simplex.cs:23 p; the seed setter replaces the first 255 entries, the last one keeps this value
P_LAST = 180


def int32(x):
    return (x + 0x80000000) % 0x100000000 - 0x80000000


def fl(x):  # Simplex.cs:195 fastfloor: (int)x is int.MinValue for NaN and out of range (cvttsd2si), and the - 1 wraps
    n = int(x) if x == x and -2147483649.0 < x < 2147483648.0 else -0x80000000
    return n if x > 0.0 else int32(n - 1)


class Simplex:
    def __init__(self, rnd_seed, octaves, persistence, frequency, shared):
        rnd = UnityRandom(rnd_seed)
        for i in range(255):
            shared[i] = rnd.range_int(0, 255)
        self.perm = [shared[i & 255] for i in range(512)]
        self.octaves, self.persistence, self.frequency = octaves, persistence, frequency

    def value(self, xin, yin, zin):
        s = (xin + yin + zin) * (1.0 / 3.0)
        i, j, k = fl(xin + s), fl(yin + s), fl(zin + s)
        g3 = 1.0 / 6.0
        t = float(int32(i + j + k)) * g3
        x0, y0, z0 = xin - (i - t), yin - (j - t), zin - (k - t)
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
            (x0, y0, z0, (0, 0, 0)),
            (x0 - o1[0] + g3, y0 - o1[1] + g3, z0 - o1[2] + g3, o1),
            (x0 - o2[0] + 2.0 * g3, y0 - o2[1] + 2.0 * g3, z0 - o2[2] + 2.0 * g3, o2),
            (x0 - 1.0 + 3.0 * g3, y0 - 1.0 + 3.0 * g3, z0 - 1.0 + 3.0 * g3, (1, 1, 1)),
        ]
        p, ii, jj, kk = self.perm, i & 255, j & 255, k & 255
        n = []
        for x, y, z, o in corners:
            g = GRAD[p[ii + o[0] + p[jj + o[1] + p[kk + o[2]]]] % 12]
            tt = 0.6 - x * x - y * y - z * z
            if tt < 0.0:
                n.append(0.0)
            else:
                tt *= tt
                n.append(tt * tt * (g[0] * x + g[1] * y + g[2] * z))
        return 32.0 * (n[0] + n[1] + n[2] + n[3])

    def noise(self, x, y, z):
        total, amplitude, f, top, itr = 0.0, 1.0, self.frequency, 0.0, 0.0
        while itr < self.octaves:
            total += self.value(x * f, y * f, z * f) * amplitude
            f *= 2.0
            top += amplitude
            amplitude *= self.persistence
            itr += 1.0
            if total != total:  # NaN stays (octaves of hundreds: the frequency overflows)
                return total
        return total / top


def sphere(n):
    """n synthetic unit directions (a golden-angle spiral), as float32 like SphereBaseSO's vertices"""
    out = []
    for i in range(n):
        y = 1.0 - 2.0 * (i + 0.5) / n
        r = math.sqrt(1.0 - y * y)
        a = i * 2.399963229728653
        out.append((f32(r * math.cos(a)), f32(y), f32(r * math.sin(a))))
    return out


# synthetic prefabs: a plain noise ball, and one with a flattening mod, int / double values and a radius factor
PREFABS = {
    "PA_C": {"radius": 9.0, "mods": [
        {"type": "PQSMod_VertexSimplexHeight", "modEnabled": True, "seed": 3, "deformity": 2.0, "octaves": 4.0,
         "persistence": f32(0.4), "frequency": f32(0.35),
         "values": [("deformity", "double", 1.0, 1.5, f32(0.45)), ("seed", "int", -1.0e8, 1.0e8, 0.0)]}]},
    "PC_E": {"radius": 25.0, "mods": [
        {"type": "PQSMod_VertexSimplexHeight", "modEnabled": True, "seed": 11, "deformity": 5.0, "octaves": 4.0,
         "persistence": 0.5, "frequency": 0.5,
         "values": [("deformity", "double", 1.0, 1.5, f32(0.5)), ("seed", "int", -1.0e8, 1.0e8, 0.0)]},
        {"type": "PQSMod_VertexRidgedAltitudeCurve", "modEnabled": False, "seed": 0, "deformity": 3.0, "octaves": 1.0,
         "persistence": 0.5, "frequency": 1.0, "values": [("deformity", "float", 0.5, 2.0, f32(0.1))]},
        {"type": "PQSMod_VertexSimplexHeightFlatten", "modEnabled": True, "seed": 7, "deformity": 10.0, "cutoff": 0.5,
         "octaves": 3.0, "persistence": 0.5, "frequency": 1.0,
         "values": [("cutoff", "double", 0.4, 0.7, 0.0), ("deformity", "double", 1.0, 2.0, f32(0.3)),
                    ("seed", "int", -1.0e8, 1.0e8, 0.0), ("octaves", "double", 3.0, 6.0, 0.0)]}]},
}
VERTS = sphere(162)


def volume_of(prefab, seed, radius, shared):
    rnd = UnityRandom(seed)
    mods = [dict(m) for m in prefab["mods"]]
    for m in mods:
        for name, kind, lo, hi, factor in m["values"]:
            v = rnd.range_float(f32(lo), f32(hi))
            if factor != 0.0:
                v = f32(v * (radius * factor))
            m[name] = int(v) if kind == "int" else v
    noise = []
    for m in mods:
        ported = m["type"] in ("PQSMod_VertexSimplexHeight", "PQSMod_VertexSimplexHeightFlatten")
        noise.append(Simplex(m["seed"], m["octaves"], m["persistence"], m["frequency"], shared) if ported else None)
    num = 0.0
    for x, y, z in VERTS:
        h = float(radius)
        for m, s in zip(mods, noise):
            if not m["modEnabled"] or s is None:
                continue
            if m["type"] == "PQSMod_VertexSimplexHeight":
                h += s.noise(x, y, z) * m["deformity"]
            else:
                val = (s.noise(x, y, z) + 1.0) * 0.5
                if val > m["cutoff"]:
                    h += m["deformity"] * ((val - m["cutoff"]) * (1.0 / m["cutoff"]))
        num = f32(num + f32(h))
    num = f32(num / len(VERTS))
    c = f32(4.1887903)
    return f32(c * num * num * num)


def files():
    cfg = ["// synthetic prefabs of tools/wp38e/reference.py (no game data)", "SPHERE", "{", "\tname = test"]
    cfg += ["\tv = %.9g,%.9g,%.9g" % v for v in VERTS]
    cfg.append("}")
    for name, p in PREFABS.items():
        cfg += ["PREFAB", "{", "\tname = " + name, "\tradius = %.9g" % p["radius"], "\tvisualSphere = test"]
        for m in p["mods"]:
            cfg += ["\tMOD", "\t{", "\t\ttype = " + m["type"], "\t\tmodEnabled = %s" % m["modEnabled"]]
            cfg += ["\t\t%s = %.17g" % (k, m[k]) for k in ("seed", "deformity", "cutoff", "octaves", "persistence", "frequency") if k in m]
            for n, kind, lo, hi, factor in m["values"]:
                cfg += ["\t\tVALUE", "\t\t{", "\t\t\tname = " + n, "\t\t\ttype = " + kind, "\t\t\tminValue = %.9g" % f32(lo),
                        "\t\t\tmaxValue = %.9g" % f32(hi), "\t\t\tradiusFactor = %.9g" % factor, "\t\t}"]
            cfg.append("\t}")
        cfg.append("}")
    rows = ["# prefab\tseed\tradius\tvolume\tmass (density 0.03)"]
    shared = [0] * 255 + [P_LAST]
    for name, p in PREFABS.items():
        for seed in (1, 2, 17, -5, 123456, -87654321, 99999999, 1670586588, 107093222, 4242):
            radius = f32(p["radius"] * UnityRandom(seed).range_float(f32(0.75), f32(1.25)))
            v = volume_of(p, seed, radius, shared)
            rows.append("%s\t%d\t%.9g\t%.9g\t%.9g" % (name, seed, radius, v, f32(v * f32(0.03))))
    return {"space_objects/prefabs.cfg": "\n".join(cfg) + "\n", "volumes.tsv": "\n".join(rows) + "\n"}


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "--check"
    bad = 0
    for name, text in files().items():
        path = os.path.join(OUT, name)
        if mode == "--write":
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", newline="\n") as f:
                f.write(text)
        else:
            with open(path, newline=None) as f:
                if f.read() != text:
                    print("differs:", name)
                    bad = 1
    print("wp38e reference: %s" % ("written" if mode == "--write" else ("FAILED" if bad else "the committed files match")))
    return bad


if __name__ == "__main__":
    sys.exit(main())
