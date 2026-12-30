#!/usr/bin/env python3
"""WP-09b: the procedural mesh and colliders of an asteroid or comet, written from the C# independently of core (ProceduralAsteroid.cs:34,
ProceduralComet.cs:30, ProceduralSpaceObject.cs:93, SphereBaseSO.cs:305, SpaceObjectCollider.cs:525, ModuleAsteroid.cs:68,
ModuleComet.cs:183, ColorHSV.cs:99). The prefab data is the game's (core/testdata/space_objects/prefabs.cfg); Simplex and
UnityEngine.Random are tools/wp38e/reference.py's. Managed float arithmetic follows Mono: double expressions, rounded at each store.

--write makes core/tests/data/wp09b/space_object_mesh.json, --check fails when the committed file differs from what this script makes."""
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "wp38e"))
from reference import P_LAST, Simplex, UnityRandom, f32  # noqa: E402

CORE = os.path.join(HERE, "..", "..")
PREFABS = os.path.join(CORE, "testdata", "space_objects", "prefabs.cfg")
OUT = os.path.join(CORE, "tests", "data", "wp09b", "space_object_mesh.json")
FLT_MAX = 3.4028234663852886e38

# (case, prefab, seed, comet, optimizeCollider, secondary)
CASES = [("A%s" % c, "PA_%s" % c, 1000 + 77 * i, False, False, False) for i, c in enumerate("ABCDEFGHI")]
CASES += [("C%s" % c, "PC_%s" % c, -4000 - 91 * i, True, False, False) for i, c in enumerate("ABCDEFGHI")]
CASES += [("opt_%s" % c, "PC_%s" % c, 31 + i, True, True, False) for i, c in enumerate("ACEGI")]
CASES += [("glow_A", "PA_A", 1670586588, False, False, True), ("glow_C", "PC_B", 107093222, True, True, True)]
DETAIL = "AA"  # every vertex and solid of this case is written out, the others as hashes


def parse(path):
    """a minimal ConfigNode reader: {name: [value]}, [(child name, node)]"""
    root = ({}, [])
    stack, pending = [root], None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.split("//")[0].strip()
            if not line:
                continue
            if line == "{":
                node = ({}, [])
                stack[-1][1].append((pending, node))
                stack.append(node)
            elif line == "}":
                stack.pop()
            elif "=" in line:
                k, v = line.split("=", 1)
                stack[-1][0].setdefault(k.strip(), []).append(v.strip())
            else:
                pending = line
    return root


def load():
    root = parse(PREFABS)
    spheres, prefabs = {}, {}
    for kind, (values, children) in root[1]:
        if kind == "SPHERE":
            spheres[values["name"][0]] = ([tuple(f32(float(x)) for x in v.split(",")) for v in values["v"]],
                                          [tuple(int(x) for x in t.split(",")) for t in values["t"]])
        elif kind == "PREFAB":
            mods = []
            for ck, (mv, mc) in children:
                if ck != "MOD":
                    continue
                m = {"type": mv["type"][0], "enabled": mv["modEnabled"][0] != "False", "order": int(mv["order"][0])}
                for k in ("seed", "deformity", "cutoff", "octaves", "persistence", "frequency"):
                    m[k] = float(mv.get(k, ["0"])[0])
                m["seed"] = int(m["seed"])
                m["values"] = [(v["name"][0], v["type"][0], f32(float(v["minValue"][0])), f32(float(v["maxValue"][0])),
                                f32(float(v["radiusFactor"][0]))) for _, (v, _c) in mc]
                mods.append(m)
            p = {k: values[k][0] for k in values}
            p["radius"] = f32(float(p["radius"]))
            p["mods"] = mods
            prefabs[p["name"]] = p
    return spheres, prefabs


# ---- Vector3 ------------------------------------------------------------------------------------------------------------------

def add(a, b):
    return (f32(a[0] + b[0]), f32(a[1] + b[1]), f32(a[2] + b[2]))


def sub(a, b):
    return (f32(a[0] - b[0]), f32(a[1] - b[1]), f32(a[2] - b[2]))


def scale(a, d):
    return (f32(a[0] * d), f32(a[1] * d), f32(a[2] * d))


def div(a, d):
    return (f32(a[0] / d), f32(a[1] / d), f32(a[2] / d))


def neg(a):
    return (-a[0], -a[1], -a[2])


def dot(a, b):
    return f32(a[0] * b[0] + a[1] * b[1] + a[2] * b[2])


def cross(a, b):
    return (f32(a[1] * b[2] - a[2] * b[1]), f32(a[2] * b[0] - a[0] * b[2]), f32(a[0] * b[1] - a[1] * b[0]))


def sqr(a):
    return f32(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def normalized(a):
    m = f32(math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]))
    return div(a, m) if m > f32(1e-5) else (0.0, 0.0, 0.0)


# ---- the mods and the sphere --------------------------------------------------------------------------------------------------

def randomised(prefab, comet, seed, radius):
    rnd = UnityRandom(seed)
    mods = [dict(m) for m in prefab["mods"]]
    for m in mods:
        for name, kind, lo, hi, factor in m["values"]:
            v = rnd.range_float(lo, hi)
            if factor != 0.0:
                v = f32(v * (radius * factor))
            # (int)num2: int.MinValue out of range
            m[name] = (int(v) if -2147483649.0 < v < 2147483648.0 else -0x80000000) if kind == "int" else v
    if comet:
        mods.sort(key=lambda m: m["order"])
    return mods, rnd


def heights(mods, verts, radius, table):
    noise = []
    for m in mods:
        ported = m["type"] in ("PQSMod_VertexSimplexHeight", "PQSMod_VertexSimplexHeightFlatten")
        noise.append(Simplex(m["seed"], m["octaves"], m["persistence"], m["frequency"], table) if ported else None)
    out = []
    for x, y, z in verts:
        h = float(radius)
        for m, s in zip(mods, noise):
            if not m["enabled"] or s is None:
                continue
            if m["type"] == "PQSMod_VertexSimplexHeight":
                h += s.noise(x, y, z) * m["deformity"]
            else:
                val = (s.noise(x, y, z) + 1.0) * 0.5
                if val > m["cutoff"]:
                    h += m["deformity"] * ((val - m["cutoff"]) * (1.0 / m["cutoff"]))
        out.append(f32(h))
    return out


def volume_of(lengths, radius):
    volume, highest, num = f32(4.18879), radius, 0.0
    for h in lengths:
        num = f32(num + h)
        highest = max(highest, h)
    if num != 0.0:
        num = f32(num / len(lengths))
        volume = f32(f32(4.1887903) * num * num * num)
    return volume, highest


def create_mesh(sphere, lengths, create_uv):
    directions, tris = sphere
    verts = [scale(d, h) for d, h in zip(directions, lengths)]
    face = [normalized(cross(sub(verts[b], verts[a]), sub(verts[c], verts[a]))) for a, b, c in tris]
    normals = [(0.0, 0.0, 0.0)] * len(verts)
    for n in range(len(tris) - 1, -1, -1):
        for v in tris[n]:
            normals[v] = normalized(add(normals[v], face[n]))
    uv = []
    if create_uv:
        lo, hi = min(lengths), max(lengths)
        span = f32(hi - lo) or 1.0
        uv = [(f32(1.0 - dot(d, n)), f32((h - lo) / span)) for d, n, h in zip(directions, normals, lengths)]
    index = [c for t in range(len(tris) - 1, -1, -1) for c in tris[t]]
    return verts, normals, uv, index


# ---- SpaceObjectCollider ------------------------------------------------------------------------------------------------------

class Chunk:
    def __init__(self, idx, verts):
        self.i = idx
        p = [verts[k] for k in idx]
        self.center = div(add(add(p[0], p[1]), p[2]), 3.0)
        self.radial = normalized(self.center)
        self.normal = normalized(cross(sub(p[1], p[0]), sub(p[2], p[0])))
        self.n = [None, None, None]  # n01, n02, n12 (the order MarchNext visits them)
        self.solid = None
        self.step = None  # [solid, slopeScore, chunk]


def build_solids(verts, normals, index):
    chunks = [Chunk(index[t:t + 3], verts) for t in range(0, len(index), 3)]
    by_edge = {}
    for c in chunks:
        for a, b in ((0, 1), (0, 2), (1, 2)):
            by_edge.setdefault(frozenset((c.i[a], c.i[b])), []).append(c)
    for c in chunks:
        for slot, (a, b) in enumerate(((0, 1), (0, 2), (1, 2))):
            others = [o for o in by_edge[frozenset((c.i[a], c.i[b]))] if o is not c]
            c.n[slot] = others[-1] if others else None  # the last chunk that offers the edge stays

    solids = [[]]
    chunks[0].step = [solids[0], 0.0, chunks[0]]
    march = [chunks[0].step]

    def unlist(step):
        for k, s in enumerate(march):
            if s is step:
                del march[k]
                return

    def holds(solid, chunk):
        return any(x is chunk for x in solid)

    def wedge(chunk, solid):
        return chunk.step is not None and chunk.step[0] is solid

    while march:
        step = march[0]
        c = step[2]
        if c.solid is not None:
            for k, x in enumerate(c.solid):
                if x is c:
                    del c.solid[k]
                    break
        if not holds(step[0], c):
            step[0].append(c)
        c.solid = step[0]
        for n in c.n:
            solid = step[0]
            if n is None or n is c or holds(solid, n):
                continue
            score = -1.0
            for m in (n.n[0], n.n[1], n.n[2]):
                if wedge(m, solid):
                    score += 1.0
            slope = dot(cross(normalized(sub(n.center, c.center)), c.radial), cross(n.normal, c.normal))
            score = slope if slope > score else score
            if score > 0.0 and len(solid) < 200:
                if n.step is None:
                    n.step = [solid, score, n]
                    march.insert(0, n.step)
                elif score > step[1]:
                    n.step[1] = score
                    n.step[0] = solid
                    unlist(n.step)
                    march.insert(0, n.step)
            elif n.step is None:
                solids.append([])
                n.step = [solids[-1], 0.0, n]
                march.append(n.step)
        unlist(step)
    out = []
    for solid in solids:
        if solid:
            out.append((solid, composite(solid, verts, normals)))
    for solid, mesh in reversed(out):
        fix_shared(solid, mesh)
    return [mesh for _, mesh in out]


def average_radial(solid):
    total, num = (0.0, 0.0, 0.0), 0.0
    for c in reversed(solid):
        total = add(total, scale(c.radial, 1.0))
        num += 1.0
    return div(total, num)


def inner(radial, s):
    return scale(scale(radial, f32(math.sqrt(s))), f32(0.95))


def composite(solid, src, src_normals):
    used = []
    tris = [0] * (12 if len(solid) == 1 else len(solid) * 3 + 3)
    num = 0
    for c in solid:
        for k in range(3):
            if c.i[k] not in used:
                used.append(c.i[k])
            tris[num + k] = used.index(c.i[k])
        num += 3
    if len(solid) == 1:
        radial = solid[0].radial
        verts = [src[used[0]], src[used[1]], src[used[2]], radial]
        s = min(min(sqr(verts[0]), sqr(verts[1])), sqr(verts[2]))
        verts[3] = scale(verts[3], f32(f32(math.sqrt(s)) * f32(0.95)))
        tris[num:num + 9] = [3, 0, 1, 3, 1, 2, 3, 2, 0]
        return [verts, [src_normals[used[0]], src_normals[used[1]], src_normals[used[2]], neg(radial)], tris]
    verts = [src[u] for u in used] + [None]
    normals = [src_normals[u] for u in used] + [None]
    least = FLT_MAX
    for c in reversed(solid):
        if float(num) < least:
            least = sqr(c.center)
    radial = average_radial(solid)
    verts[-1] = inner(radial, least)
    normals[-1] = neg(radial)
    num = len(verts) - 1
    tris[num:num + 3] = [3, 0, 1]
    return [verts, normals, tris]


def fix_shared(solid, mesh):
    verts, normals, tris = mesh
    triples = [tuple(tris[j:j + 3]) for j in range(0, len(tris), 3)]
    if len(solid) > 2:
        flag = len(triples) < 5 and any(a == b == c for a, b, c in triples)
        flag2 = len(set(triples)) != len(triples)
    else:
        flag = flag2 = True
    if not (flag and flag2):
        return
    s = min(min(sqr(verts[0]), sqr(verts[1])), sqr(verts[2]))
    verts.append(inner(solid[0].radial, s))
    tris += [len(verts) - 1, 0, 1]
    normals.append(neg(average_radial(solid)))


def hsv_to_color(h, s, v, a):
    num = f32(h * 6.0)
    k = math.floor(num)
    n3 = f32(num - k)
    n4 = f32(v * (1.0 - s))
    n5 = f32(v * (1.0 - s * n3))
    n6 = f32(v * (1.0 - s * (1.0 - n3)))
    table = {-1: (v, n4, n5), 0: (v, n6, n4), 1: (n5, v, n4), 2: (n4, v, n6), 3: (n4, n5, v), 4: (n6, n4, v), 5: (v, n4, n5),
             6: (v, n6, n4)}
    return table[k] + (a,)


# ---- one object ---------------------------------------------------------------------------------------------------------------

def body(spheres, prefab, seed, comet, optimize, secondary, table):
    # ModuleAsteroid.cs:68: InitState(seed), then the radius (the multipliers of PotatoRoid's / PotatoComet's module: 0.75 .. 1.25)
    radius = f32(prefab["radius"] * UnityRandom(seed).range_float(0.75, 1.25))
    mods, _ = randomised(prefab, comet, seed, radius)
    visual_sphere = spheres[prefab["visualSphere"]]
    optimized = comet and optimize and "optimizedCollider" in prefab
    collider_name = prefab["optimizedCollider" if optimized else "convexSphere"]
    lengths = heights(mods, visual_sphere[0], radius, table)
    volume, highest = volume_of(lengths, radius)
    visual = create_mesh(visual_sphere, lengths, True)
    convex = visual
    if optimized or collider_name != prefab["visualSphere"]:
        sphere = spheres[collider_name]
        convex = create_mesh(sphere, heights(mods, sphere[0], radius, table), False)
    emissive = (0.0, 0.0, 0.0, 0.0)
    if secondary:
        # Simplex.cs:155: every Simplex seed setter is a Random.InitState and 255 draws, so the colour follows the last mod's
        last = [m for m in mods if m["type"].startswith("PQSMod_VertexSimplexHeight")][-1]
        rnd = UnityRandom(last["seed"])
        for _ in range(255):
            rnd.range_int(0, 255)
        hue = rnd.value()
        alpha = rnd.value()
        emissive = hsv_to_color(hue, f32(0.684), f32(0.992), alpha)
    solids = build_solids(convex[0], convex[1], convex[3])
    lo = tuple(min(v[i] for v in convex[0]) for i in range(3))
    hi = tuple(max(v[i] for v in convex[0]) for i in range(3))
    center = scale(add(lo, hi), 0.5)
    return radius, volume, highest, center, emissive, visual, solids


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return "%016x" % h


def floats(rows):
    return b"".join(struct.pack("<%df" % len(r), *r) for r in rows)


def ints(values):
    return struct.pack("<%di" % len(values), *values)


def num(x):
    """float32 as compare.py reads it"""
    if x == int(x) and abs(x) < 1e16:
        return "%d.0" % int(x) if not (x == 0.0 and math.copysign(1.0, x) < 0) else "-0.0"
    for digits in range(1, 10):
        text = "%.*g" % (digits, x)
        if f32(float(text)) == x:
            return text
    return "%.9g" % x


def table(name, key, columns, rows):
    head = ('{"name": "%s", "description": "%s", "key": [%s], "columns": [%s], "row_count": %d, "rows": [\n'
            % (name, name, ", ".join('"%s"' % k for k in key),
               ", ".join('{"name": "%s", "type": "%s"}' % c for c in columns), len(rows)))
    text = []
    for row in rows:
        cells = []
        for value, (_n, kind) in zip(row, columns):
            cells.append('"%s"' % value if kind == "str" else num(value) if kind == "f32" else str(int(value)))
        text.append("[" + ", ".join(cells) + "]")
    return head + ",\n".join(text) + "\n]}"


def make():
    spheres, prefabs = load()
    permutation = [0] * 255 + [P_LAST]
    body_rows, vertex_rows, solid_rows, solid_vertex_rows = [], [], [], []
    for case, name, seed, comet, optimize, secondary in CASES:
        radius, volume, highest, center, emissive, visual, solids = body(spheres, prefabs[name], seed, comet, optimize, secondary,
                                                                          permutation)
        verts, normals, uv, index = visual
        body_rows.append([case, name, seed, radius, volume, highest, *center, *emissive, len(verts), len(index) // 3, len(solids),
                          fnv(floats(verts)), fnv(floats(normals)), fnv(floats(uv)), fnv(ints(index)),
                          fnv(b"".join(floats(s[0]) for s in solids)), fnv(b"".join(floats(s[1]) for s in solids)),
                          fnv(b"".join(ints(s[2]) for s in solids))])
        if case == DETAIL:
            vertex_rows = [[i, *verts[i], *normals[i], *uv[i]] for i in range(len(verts))]
            for k, (sv, sn, st) in enumerate(solids):
                solid_rows.append([k, len(sv), len(st) // 3, " ".join(map(str, st))])
                solid_vertex_rows += [[k, i, *sv[i], *sn[i]] for i in range(len(sv))]
    f = lambda names: [(n, "f32") for n in names.split()]
    tables = [
        table("body", ["case"],
              [("case", "str"), ("prefab", "str"), ("seed", "i64")]
              + f("radius volume highest com_x com_y com_z glow_r glow_g glow_b glow_a")
              + [("vertices", "i64"), ("triangles", "i64"), ("solids", "i64")]
              + [(n, "str") for n in "positions normals uv index solid_positions solid_normals solid_index".split()], body_rows),
        table("vertices", ["i"], [("i", "i64")] + f("x y z nx ny nz u v"), vertex_rows),
        table("solids", ["solid"], [("solid", "i64"), ("vertices", "i64"), ("triangles", "i64"), ("index", "str")], solid_rows),
        table("solid_vertices", ["solid", "i"], [("solid", "i64"), ("i", "i64")] + f("x y z nx ny nz"), solid_vertex_rows),
    ]
    return ('{\n "schema": "ksp-golden/1",\n "dataset": "wp09b_space_object_mesh",\n "trust": "python reference (WP-09b)",\n'
            ' "description": "asteroid and comet meshes and colliders",\n "tables": [\n' + ",\n".join(tables) + "\n ]\n}\n")


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "--check"
    text = make()
    if mode == "--write":
        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        with open(OUT, "w", newline="\n") as f:
            f.write(text)
        print("wp09b reference: written")
        return 0
    with open(OUT, newline=None) as f:
        same = f.read() == text
    print("wp09b reference: %s" % ("the committed file matches" if same else "FAILED: the committed file differs"))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
