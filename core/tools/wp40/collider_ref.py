"""WP-40c: independent reference for Part.GetPartColliders() / Collider.bounds in the editor and for
EditorGeometryUtil.GetPartBoundsSeparation (EditorGeometryUtil.cs:17-70).

The .mu files are parsed by tools/mucollider/mu_colliders_reference.py (written from PartReader.cs, shares no code with kspcore);
models and their CompileModel instances come from core/data/aero_models and core/data/wheel_models (MANIFEST.json holds origin and
sha256). Bounds: box / sphere / capsule exact world AABB, a convex mesh as its local AABB placed by the transform (PhysX default,
UNVERIFIED against the game); no inflation.
"""
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "mucollider"))
import mu_colliders_reference as M  # noqa: E402

F = np.float32
DATA = os.path.join(HERE, "..", "..", "data")
w17 = M.w17
_ZERO = (F(0), F(0), F(0))


def _manifest():
    out = {}
    for d in ("aero_models", "wheel_models"):   # first library that knows the part wins (EditorModelColliders::AddRepositoryLibraries)
        m = json.load(open(os.path.join(DATA, d, "MANIFEST.json"), encoding="utf-8"))
        for name, e in m["parts"].items():
            out.setdefault(name, (d, e))
    return out


MANIFEST = _manifest()
_CACHE = {}


def knows(name):
    return name in MANIFEST


def part_shapes(name, rescale):
    """(shapes in part space, has a wheel collider); every file is parsed afresh because the chain builder renames the roots"""
    key = (name, float(rescale))
    if key in _CACHE:
        return _CACHE[key]
    d, e = MANIFEST[name]
    roots, models = [], []
    for inst in e["instances"]:
        _, root = M.read_mu(open(os.path.join(DATA, d, inst["file"]), "rb").read())
        roots.append(root)
        if inst["fromModelNode"]:
            m = {k: inst[k] for k in ("scale", "position", "name") if k in inst}
            if inst.get("parent"):
                m["parent"] = inst["parent"]
            assert "rotation" not in inst
            models.append(m)
    chain_root = M.build_chain_general(roots, F(rescale), models)
    shapes, wheel = [], [False]

    def walk(node, chain):
        chain = chain + [node]
        for c in getattr(node, "colliders", []):
            if c.entry == w17.WheelCollider:
                wheel[0] = True
                continue
            s = M.part_space(c, chain)
            v = {k: tuple(M.b2f(int(x, 16)) for x in s[k]) for k in ("nodePosition", "nodeRotation", "nodeScale")}
            if "center" in s:
                v["center"] = tuple(M.b2f(int(x, 16)) for x in s["center"])
            if "halfExtents" in s:
                v["half"] = tuple(M.b2f(int(x, 16)) for x in s["halfExtents"])
            if "radius" in s:
                v["radius"] = M.b2f(int(s["radius"], 16))
            if "halfCylinder" in s:
                v["halfCylinder"] = M.b2f(int(s["halfCylinder"], 16))
                v["axis"] = s["axis"]
            if c.mesh is not None:
                vs = np.frombuffer(c.mesh["verts"], dtype="<f4").reshape(-1, 3)
                if not len(vs):
                    continue
                scaled = vs * np.array(v["nodeScale"], dtype=np.float32)
                lo, hi = scaled.min(axis=0), scaled.max(axis=0)
                v["localCenter"] = tuple(F(F(lo[i] + hi[i]) * F(0.5)) for i in range(3))
                v["localHalf"] = tuple(F(F(hi[i] - lo[i]) * F(0.5)) for i in range(3))
            v["tag"], v["layer"] = getattr(node, "tag", None) or "Untagged", getattr(node, "layer", None) or 0
            shapes.append(v)
        for ch in node.children:
            walk(ch, chain)

    walk(chain_root, [])
    _CACHE[key] = (shapes, wheel[0])
    return _CACHE[key]


def _add(a, b):
    return tuple(F(x + y) for x, y in zip(a, b))


def _extents(q, h):
    cols = [M.qrot(q, (F(1), F(0), F(0))), M.qrot(q, (F(0), F(1), F(0))), M.qrot(q, (F(0), F(0), F(1)))]
    return tuple(F(F(F(abs(cols[0][i]) * h[0]) + F(abs(cols[1][i]) * h[1])) + F(abs(cols[2][i]) * h[2])) for i in range(3))


def world_colliders(name, rescale, pos, rot, surface_attach_node=None):
    """[(center, extents, valid, boundsKnown)] of GetPartColliders() for a part at (pos, rot); surface_attach_node: the position of
    srfAttachNode while the Surface Attach Collider is active (Part.cs:1760), else None"""
    shapes, wheel = part_shapes(name, rescale)
    placed = lambda p: _add(pos, M.qrot(rot, p))
    out = []
    for s in shapes:
        if s["layer"] == 21:
            continue
        q = M.qmul(rot, s["nodeRotation"])
        if "half" in s:
            c, e = placed(s["center"]), _extents(q, s["half"])
        elif "halfCylinder" in s:
            unit = [F(0), F(0), F(0)]
            unit[s["axis"] if s["axis"] in (0, 2) else 1] = F(1)
            a = M.qrot(q, tuple(unit))
            c = placed(s["center"])
            e = tuple(F(F(abs(a[i]) * s["halfCylinder"]) + s["radius"]) for i in range(3))
        elif "radius" in s:
            c, e = placed(s["center"]), (s["radius"],) * 3
        else:
            c = placed(_add(s["nodePosition"], M.qrot(s["nodeRotation"], s["localCenter"])))
            e = _extents(q, s["localHalf"])
        out.append((c, e, s["tag"] not in ("Airlock", "Ladder") and s["layer"] == 0, True))
    if wheel:
        out.append((_ZERO, _ZERO, False, False))
    if surface_attach_node is not None:
        r = F(F(0.05) * abs(F(rescale)))
        out.append((placed(surface_attach_node), (r, r, r), True, True))
    return out


def closest_point(center, extents, p):
    lo = [F(center[i] - extents[i]) for i in range(3)]
    hi = [F(center[i] + extents[i]) for i in range(3)]
    return tuple(lo[i] if p[i] < lo[i] else hi[i] if p[i] > hi[i] else p[i] for i in range(3))


def separation(c1, c2, ref_pos, same_part, sqr_mag):
    """GetPartBoundsSeparation over two collider lists; sqr_mag: the managed Vector3.sqrMagnitude of the caller"""
    best, a, b = F(3.40282347e38), _ZERO, _ZERO
    for i in range(len(c1) - 1, -1, -1):
        if not c1[i][2]:
            continue
        for j in range(len(c2) - 1, -1, -1):
            if not (same_part and i == j) or c2[j][2]:
                if not c2[j][3]:
                    return _ZERO
                v3 = closest_point(c2[j][0], c2[j][1], ref_pos)
                v4 = closest_point(c1[i][0], c1[i][1], v3)
                d = sqr_mag(tuple(F(float(v4[k]) - float(v3[k])) for k in range(3)))
                if d < best:
                    best, a, b = d, v4, v3
    return tuple(F(float(a[k]) - float(b[k])) for k in range(3))
