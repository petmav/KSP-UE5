#!/usr/bin/env python
"""WP-32b: tests extract_eva_kerbals.py on SYNTHETIC type trees (ctest tools.eva_extract). No game data, no UnityPy: what this shows is the
tool's logic (prefab index, poses, collider roles, clip lengths, what it reports as missing, its exit status, and that its output has the
form the core's loader reads), not that the real prefabs have these shapes.

    python -I core/tools/wp32b/test_extract_eva_kerbals.py
"""
import io
import json
import math
import os
import sys
import tempfile
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extract_eva_kerbals as E  # noqa: E402

FILE = "synthetic.assets"
NULL = {"m_FileID": 0, "m_PathID": 0}
S = math.sqrt(0.5)


def xyz(v):
    return dict(zip("xyz", v))


class Fake:
    """ksp_unity.Game's interface over dictionaries."""

    def __init__(self):
        self.trees, self.types, self.classes, self.kids, self.n = {}, {}, {}, {}, 0

    def new(self, kind, tree, cls=None):
        self.n += 1
        k = (FILE, self.n)
        self.trees[k], self.types[k] = tree, kind
        if cls:
            self.classes[k] = cls
        return k

    def pptr(self, k):
        return {"m_FileID": 0, "m_PathID": k[1]} if k else NULL

    def go(self, name, parent=None, pos=(0, 0, 0), rot=(0, 0, 0, 1), scale=(1, 1, 1), tag=0, active=True):
        k = self.new("GameObject", {"m_Name": name, "m_Layer": 17, "m_Tag": tag, "m_IsActive": active, "comps": []})
        self.kids[k] = []
        self.add(k, "Transform", {"m_LocalPosition": xyz(pos), "m_LocalRotation": dict(zip("xyzw", rot)), "m_LocalScale": xyz(scale)})
        if parent:
            self.kids[parent].append(k)
        return k

    def add(self, go, kind, tree, cls=None):
        k = self.new(kind, dict(tree, m_GameObject=self.pptr(go)), cls)
        self.trees[go]["comps"].append((kind, k))
        return k

    def transform(self, go):
        return self.trees[go]["comps"][0][1]

    def tt(self, k):
        return self.trees[k]

    def components(self, go):
        return self.trees[go]["comps"]

    def children(self, go):
        return self.kids[go]

    def mb_class(self, k):
        return self.classes[k]

    def mb_fields(self, k, cls=None):
        assert cls is None or self.classes[k] == cls
        return self.trees[k]

    def all(self, kind):
        return [k for k, t in self.types.items() if t == kind]

    def ptr(self, _file, p):
        return (FILE, p["m_PathID"]) if p["m_PathID"] else None

    def tag_name(self, t):
        return {0: "Untagged"}.get(t, "#%d" % t)


def curve(*times):
    return {"curve": {"m_Curve": [{"time": t} for t in times]}}


def pack(ints, bits):
    whole = sum(v << (i * bits) for i, v in enumerate(ints))
    return {"m_NumItems": len(ints), "m_BitSize": bits, "m_Data": whole.to_bytes((len(ints) * bits + 7) // 8, "little")}


def prefab(g, name, fields, broken=False):
    root = g.go(name, scale=(2, 2, 2), active=False)  # a prefab lies there inactive
    hip = g.go("hip", root, pos=(0, 0.5, 0), rot=(0, 0, S, S))  # 90 degrees about z: its x is the root's y
    foot = g.go("foot", hip, pos=(-0.75, 0, 0))
    lad = g.go("ladderPivot", root, pos=(0, 0, 0.25))
    off = g.go("off", root, active=False)
    limb = g.go("limb", root, active=False)  # a ragdoll node: SetRagdoll switches it
    pad = g.go("limbPad", limb)
    capsule = g.add(root, "CapsuleCollider", {"m_IsTrigger": False, "m_Enabled": True, "m_Center": xyz((0, 0, 0)), "m_Radius": 0.25, "m_Height": 1.0, "m_Direction": 1})
    ball = {"m_IsTrigger": False, "m_Enabled": True, "m_Center": xyz((0, 0.125, 0)), "m_Radius": 0.5}
    helmet = g.add(hip, "SphereCollider", ball)
    ladder = g.add(lad, "BoxCollider", {"m_IsTrigger": True, "m_Enabled": True, "m_Center": xyz((0, 0, 0)), "m_Size": xyz((1, 2, 3))})
    top = g.go("top", lad)
    g.add(top, "SphereCollider", dict(ball, m_IsTrigger=True))
    bottom = g.go("bottom", lad)
    if not broken:
        g.add(bottom, "SphereCollider", dict(ball, m_IsTrigger=True))
    hidden = g.add(off, "SphereCollider", ball)
    limb_ball, pad_ball = g.add(limb, "SphereCollider", ball), g.add(pad, "SphereCollider", ball)
    rb, limb_rb = g.add(root, "Rigidbody", {}), g.add(limb, "Rigidbody", {})
    clips = [g.new("AnimationClip", dict({"m_Name": n}, **c)) for n, c in (
        ("walk", {"m_RotationCurves": [curve(0.0, 0.5, 1.25)], "m_PositionCurves": [curve(0.0, 1.0)]}),
        ("jp_walk", {"m_CompressedRotationCurves": [{"m_Times": pack([0, 50, 100], 7)}], "m_WrapMode": 1}),
        ("once", {"m_FloatCurves": [curve(0.0, 0.75)], "m_WrapMode": 1}), ("plain", {"m_ScaleCurves": [curve(0.25, 2.0)]}))]
    g.add(root, "Animation", {"m_Animations": [g.pptr(c) for c in clips] + [NULL]})
    states = {f: {"animationName": "walk", "hasJpVariant": True, "scaleWithGravity": False, "speedAt1Gee": 1.5, "start": 0.0, "end": 1.0, "layer": 3,
                  "weight": 1.0, "wrapMode": 2, "CutAnimationTime": 0.0, "startExpressionTime": 0.0} for f in fields}
    states[fields[0]].update(animationName="once", hasJpVariant=False, wrapMode=0)
    states[fields[1]].update(animationName="absent" if broken else "plain", hasJpVariant=False, wrapMode=0)
    ends = [g.add(o, "MonoBehaviour", {}, "LadderEndCheck") for o in (top, bottom)]
    part = g.add(root, "MonoBehaviour", {"CrewCapacity": 1}, "Part")
    P = g.pptr
    g.add(root, "MonoBehaviour", {
        "Animations": dict(states, syncLayers=[3]), "characterColliders": [P(capsule), P(helmet)], "bodyColliders": [P(capsule)],
        "otherRagdollColliders": [P(hidden)], "otherPhysicColliders": [P(limb_ball), P(pad_ball)], "helmetCollider": P(helmet), "ladderCollider": P(ladder),
        "helmetColliderSetup": {"helmetOnRadius": 0.27, "helmetOnCenter": xyz((0, 0, 0)), "helmetOffRadius": 0.19, "helmetOffCenter": xyz((0.03, 0.03, 0))},
        "topLadderEnd": P(ends[0]), "bottomLadderEnd": P(ends[1]), "footPivot": P(g.transform(foot)), "ladderPivot": P(g.transform(lad)), "halfHeight": 0.3,
        "ragdollNodes": [{"go": P(root), "rb": P(rb), "collider": NULL}, {"go": P(limb), "rb": P(limb_rb), "collider": P(limb_ball)}]}, "KerbalEVA")
    return part


def near(a, b):
    assert len(a) == len(b) and all(abs(x - y) < 1e-12 for x, y in zip(a, b)), (a, b)


def world(broken=None):
    g = Fake()
    fields = E.animation_fields()
    parts = [{"partPrefab": g.pptr(prefab(g, "prefab%d" % i, fields, i == broken))} for i in range(9)]
    if broken is not None:
        parts[8] = {"partPrefab": NULL}
    return g, g.new("MonoBehaviour", {"parts": parts}, "PartLoader"), fields


def main():
    g, loader, fields = world()
    assert len(fields) > 60 and fields[0] == "idle"
    parts, missing, notes = E.extract(g, loader, fields)
    assert missing == [], missing
    assert notes == ["%s: clip plain: its first key is at 0.25 s; its length is the last key's time all the same" % n for n in E.PART_INDEX], notes
    assert set(parts) == set(E.PART_INDEX)
    assert parts["kerbalEVAVintage"]["origin"]["name"] == "prefab3"  # PartLoader.cs:504
    k = parts["kerbalEVA"]
    near(k["footPivot"], [0.0, 2 * (0.5 - 0.75), 0.0])  # up the hip's turned x axis, in the root's scale
    near(k["ladderPivot"], [0.0, 0.0, 0.5])
    assert k["crewCapacity"] == 1 and k["halfHeight"] == 0.3 and k["syncLayers"] == [3]
    c = {tuple(x["roles"]): x for x in k["colliders"] if x["roles"] != ["otherPhysic"]}
    assert set(c) == {("character", "body"), ("character", "helmet"), ("ladder",), ("ladderTop",), ("ladderBottom",), ("otherRagdoll",)}
    assert all(x["enabled"] and x["underNode"] == 0 for r, x in c.items() if r != ("otherRagdoll",))  # the root is a node of this rig, and active
    near(c[("character", "helmet")]["position"], [0.0, 1.0, 0.0])
    near(c[("character", "helmet")]["rotation"], [0.0, 0.0, S, S])
    near(c[("character", "helmet")]["scale"], [2.0, 2.0, 2.0])
    assert c[("otherRagdoll",)]["enabled"] is False  # an inactive object that nothing switches
    limb = {x["name"]: x for x in k["colliders"] if x["roles"] == ["otherPhysic"]}
    assert {n: (x["ragdollNode"], x["underNode"], x["enabled"]) for n, x in limb.items()} == {"limb": (1, 1, True), "limbPad": (-1, 1, True)}
    assert c[("ladder",)]["size"] == [1.0, 2.0, 3.0] and c[("ladder",)]["isTrigger"]
    assert [(n["name"], n["root"]) for n in k["ragdollNodes"]] == [("prefab0", True), ("limb", False)]
    length = {n: round(x["length"], 9) for n, x in k["clips"].items()}
    assert length == {"walk": 1.25, "jp_walk": 1.5, "once": 0.75, "plain": 2.0}, length
    # the state's wrap mode; Default: the clip's, then the component's Loop (KerbalAnimationManager.cs:154)
    assert {n: x["wrapMode"] for n, x in k["clips"].items()} == {"walk": 2, "jp_walk": 2, "once": 0, "plain": 0}

    # the same keys as the file the core's tests load
    with open(os.path.join(E.CORE, "tests", "data", "wp32b", "eva", "kerbals.json"), encoding="utf-8") as f:
        doc = json.load(f)
    assert doc["schema"] == E.SCHEMA and len(doc["layerCollisionMatrix"]) == 32
    loaded = doc["parts"]["kerbalEVA"]
    assert set(loaded) == set(k) - {"origin"}, set(loaded) ^ set(k)
    for kind in ("Capsule", "Sphere"):
        a, b = (next(x for x in p["colliders"] if x["kind"] == kind) for p in (loaded, k))
        assert set(a) == set(b) - {"origin"}, set(a) ^ set(b)
    assert set(loaded["animations"]) == set(k["animations"])
    assert set(loaded["animations"]["idle"]) == set(k["animations"]["idle"])
    assert set(loaded["ragdollNodes"][0]) == set(k["ragdollNodes"][0]) and set(loaded["helmetColliderSetup"]) == set(k["helmetColliderSetup"])

    matrix = [0xffffffff] * 32
    key = g.new("PhysicsManager", {"m_LayerCollisionMatrix": matrix})
    assert E.layer_matrix(g) == matrix
    g.trees[key] = {"m_LayerCollisionMatrix": matrix[:21] + [1 << 17] + matrix[22:]}
    try:
        E.layer_matrix(g)
        raise AssertionError("an unsymmetric matrix was taken")
    except E.Missing:
        pass

    # what is not there is named, and the exit status says so
    g, loader, fields = world(broken=1)
    parts, missing, notes = E.extract(g, loader, fields)
    assert missing == ["kerbalEVAfemale: Animations.%s: no clip \"absent\" (KerbalAnimationManager.cs:184 logs it and goes on)" % fields[1],
                       "kerbalEVAfemale: ladderBottom: no collider on its object",
                       "kerbalEVASlimSuitFemale: PartLoader.parts[8].partPrefab is not set"], missing
    with redirect_stdout(io.StringIO()) as text:
        assert E.report(parts, missing, notes) == 1
        assert E.report(parts, [], notes) == 0
    assert text.getvalue().count("MISSING") == 3
    with tempfile.TemporaryDirectory() as d:
        E.write(os.path.join(d, "eva", "kerbals.json"), parts, matrix, missing, notes, {})
        with open(os.path.join(d, "eva", "kerbals.json"), encoding="utf-8") as f:
            doc = json.load(f)
    assert doc["schema"] == E.SCHEMA and doc["synthetic"] is False and doc["missing"] == missing and doc["notes"] == notes
    assert doc["layerCollisionMatrix"] == matrix
    print("extract_eva_kerbals: ok")


if __name__ == "__main__":
    main()
