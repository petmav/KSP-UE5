#!/usr/bin/env python
"""WP-32b: extracts what KerbalEVA reads from the kerbal prefabs into <out>/eva/kerbals.json (core/src/host/eva_host.cpp loads it).

    <harness>/tools-cache/venv/Scripts/python.exe -I core/tools/wp32b/extract_eva_kerbals.py --game <repo>/decompiled/KSP-dev --out ue5/GameAssets

The prefabs are PartLoader.parts[i].partPrefab (PartLoader.cs:31, :171); which index belongs to which PART config is PartLoader.cs:481-510.
Read from each: KerbalEVA's serialized fields (KerbalEVA.cs:153-171, :236-244, :698, :888-896), the colliders of its object tree,
Part.CrewCapacity (Part.cs:223), the Animation component's clips and their lengths; from the project: the layer collision matrix. Poses are those
of the prefab, relative to the part's own transform: the rig's rest pose. Whether an object is active is told as it is in the game once the
kerbal stands there: the prefab's root is active then, a ragdoll node only in the ragdoll ("underNode"). Nothing is invented: what is not found or has an unexpected shape is listed in "missing", printed, and makes the
exit status 1. The output is game content: it stays in a gitignored folder. UnityPy 1.25 (the harness venv).

The logic works on a small source interface (ue5/Tools/ksp_unity.py's Game has it), so test_extract_eva_kerbals.py runs it on synthetic
type trees.
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.normpath(os.path.join(HERE, "..", ".."))

SCHEMA = "ksp-ue5-eva/2"
# PartLoader.cs:481-510 (2 is the flag)
PART_INDEX = {"kerbalEVA": 0, "kerbalEVAfemale": 1, "kerbalEVAVintage": 3, "kerbalEVAfemaleVintage": 4, "kerbalEVAFuture": 5,
              "kerbalEVAfemaleFuture": 6, "kerbalEVASlimSuit": 7, "kerbalEVASlimSuitFemale": 8}
KINDS = {"CapsuleCollider": "Capsule", "SphereCollider": "Sphere", "BoxCollider": "Box"}
WRAP_DEFAULT, WRAP_LOOP = 0, 2


class Missing(Exception):
    pass


def need(tree, key):
    if key not in tree:
        raise Missing("field %s not in the type tree" % key)
    return tree[key]


def vec(d, axes="xyz"):
    return [float(d[a]) for a in axes]


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz]


def rotate(q, v):
    p = qmul(qmul(q, [v[0], v[1], v[2], 0.0]), [-q[0], -q[1], -q[2], q[3]])
    return p[:3]


class Tree:
    """The prefab's objects with their pose in the root's frame (the root's own scale counts, its position and rotation do not)."""

    def __init__(self, g, root, switched):
        """`switched`: ragdoll node GameObject -> its index (KerbalEVA.SetRagdoll sets them active and inactive)."""
        self.g, self.nodes, self.order, self.warnings, self.switched = g, {}, [], [], switched
        self._walk(root, None)

    def _walk(self, go, parent):
        g = self.g
        tree = g.tt(go)
        tkey = next(k for n, k in g.components(go) if n in ("Transform", "RectTransform"))
        t = g.tt(tkey)
        scale = vec(need(t, "m_LocalScale"))
        if parent is None:
            node = {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0, 1.0], "scale": scale}
        else:
            p = self.nodes[parent]
            local = vec(need(t, "m_LocalPosition"))
            step = rotate(p["rotation"], [a * b for a, b in zip(p["scale"], local)])
            q = vec(need(t, "m_LocalRotation"), "xyzw")
            node = {"position": [a + b for a, b in zip(p["position"], step)], "rotation": qmul(p["rotation"], q),
                    "scale": [a * b for a, b in zip(p["scale"], scale)]}
            if max(p["scale"]) - min(p["scale"]) > 1e-4 * max(map(abs, p["scale"])) and abs(q[3]) < 0.99999:
                self.warnings.append("%s: turned below a non-uniform scale (Unity's lossyScale is approximate there too)" % tree["m_Name"])
        above = self.nodes[parent] if parent is not None else {"active": True, "underNode": -1}
        node.update(name=tree["m_Name"], layer=int(tree["m_Layer"]), tag=g.tag_name(int(tree["m_Tag"])), underNode=self.switched.get(go, above["underNode"]),
                    active=above["active"] and (bool(tree["m_IsActive"]) or parent is None or go in self.switched))
        self.nodes[go] = node
        self.nodes[tkey] = node
        self.order.append(go)
        for c in g.children(go):
            self._walk(c, go)


def unpack_ints(p):
    """PackedIntVector: m_NumItems values of m_BitSize bits, least significant bit first."""
    data, bits, n = bytes(p["m_Data"]), int(p["m_BitSize"]), int(p["m_NumItems"])
    whole = int.from_bytes(data, "little")
    return [(whole >> (i * bits)) & ((1 << bits) - 1) for i in range(n)]


def clip_range(clip):
    """First and last key time over every curve of a legacy AnimationClip."""
    times = []
    for field in ("m_RotationCurves", "m_EulerCurves", "m_PositionCurves", "m_ScaleCurves", "m_FloatCurves"):
        for c in clip.get(field, []):
            times += [float(k["time"]) for k in c["curve"]["m_Curve"]]
    for c in clip.get("m_CompressedRotationCurves", []):
        ticks = unpack_ints(c["m_Times"])  # steps of 0.01 s from key to key
        times += [0.01 * sum(ticks[:i + 1]) for i in range(len(ticks))]
    for c in clip.get("m_PPtrCurves", []):
        times += [float(k["time"]) for k in c["curve"]]
    if not times:
        raise Missing("no curve keys")
    return min(times), max(times)


def colliders(g, tree, eva, eva_key, missing):
    """Every collider of the prefab with the KerbalEVA fields that name it."""
    f = eva_key[0]
    roles, nodes = {}, {}

    def role(p, name, where):
        k = g.ptr(f, p)
        if k is None:
            missing.append("%s is not set" % where)
        else:
            roles.setdefault(k, []).append(name)

    for field, name in (("characterColliders", "character"), ("bodyColliders", "body"), ("otherRagdollColliders", "otherRagdoll"),
                        ("otherPhysicColliders", "otherPhysic")):
        for i, p in enumerate(need(eva, field)):
            role(p, name, "%s[%d]" % (field, i))
    role(need(eva, "helmetCollider"), "helmet", "helmetCollider")
    role(need(eva, "ladderCollider"), "ladder", "ladderCollider")
    ends = {}
    for field, name in (("topLadderEnd", "ladderTop"), ("bottomLadderEnd", "ladderBottom")):
        k = g.ptr(f, need(eva, field))
        if k is None:
            missing.append("%s is not set" % field)
        else:
            ends[g.ptr(k[0], g.mb_fields(k, "LadderEndCheck")["m_GameObject"])] = name
    for i, n in enumerate(need(eva, "ragdollNodes")):
        k = g.ptr(f, n["collider"])
        if k is not None:
            nodes[k] = i

    out, seen = [], set()
    for go in tree.order:
        node = tree.nodes[go]
        for kind, k in g.components(go):
            if not kind.endswith("Collider"):
                continue
            seen.add(k)
            if kind not in KINDS:
                missing.append("%s: %s (the loader knows %s)" % (node["name"], kind, ", ".join(sorted(KINDS))))
                continue
            t = g.tt(k)
            c = {"name": node["name"], "roles": roles.get(k, []) + ([ends[go]] if go in ends else []), "ragdollNode": nodes.get(k, -1),
                 "underNode": node["underNode"],
                 "tag": node["tag"], "layer": node["layer"], "isTrigger": bool(need(t, "m_IsTrigger")),
                 "enabled": bool(need(t, "m_Enabled")) and node["active"], "position": node["position"], "rotation": node["rotation"],
                 "scale": node["scale"], "kind": KINDS[kind], "center": vec(need(t, "m_Center")), "origin": {"file": k[0], "pathID": k[1]}}
            if kind == "BoxCollider":
                c["size"] = vec(need(t, "m_Size"))
            else:
                c["radius"] = float(need(t, "m_Radius"))
            if kind == "CapsuleCollider":
                c["height"] = float(need(t, "m_Height"))
                c["direction"] = int(need(t, "m_Direction"))
            out.append(c)
    for k, r in roles.items():
        if k not in seen:
            missing.append("%s %s: not in the prefab's object tree" % ("/".join(r), k))
    for go, name in ends.items():
        if not any(name in c["roles"] for c in out):
            missing.append("%s: no collider on its object" % name)
    return out


def animations(g, go, eva, fields, missing, notes):
    """KerbalAnimationManager's states and the Animation component's clips (their names are the state names)."""
    manager = need(eva, "Animations")
    comp = [k for n, k in g.components(go) if n == "Animation"]
    if len(comp) != 1:
        raise Missing("%d Animation components on the KerbalEVA object" % len(comp))
    clips, played = {}, set()
    for p in need(g.tt(comp[0]), "m_Animations"):
        k = g.ptr(comp[0][0], p)
        if k is None:
            continue
        clip = g.tt(k)
        name = clip["m_Name"]
        try:
            first, last = clip_range(clip)
        except Missing as e:
            missing.append("clip %s: %s" % (name, e))
            continue
        if first != 0.0:  # AnimationClip.length counts from 0
            notes.append("clip %s: its first key is at %g s; its length is the last key's time all the same" % (name, first))
        clips[name] = {"length": last, "wrapMode": int(clip.get("m_WrapMode", WRAP_DEFAULT)), "origin": {"file": k[0], "pathID": k[1]}}
    states = {}
    for field in fields:
        if field not in manager:
            missing.append("Animations.%s: not serialized" % field)
            continue
        a = manager[field]
        states[field] = {"animationName": a["animationName"], "hasJpVariant": bool(a["hasJpVariant"]), "scaleWithGravity": bool(a["scaleWithGravity"]),
                         "speedAt1Gee": a["speedAt1Gee"], "start": a["start"], "end": a["end"], "layer": a["layer"], "weight": a["weight"],
                         "CutAnimationTime": a["CutAnimationTime"], "startExpressionTime": a["startExpressionTime"]}
        for name in [a["animationName"]] + (["jp_" + a["animationName"]] if a["hasJpVariant"] else []):
            if name in clips:
                # setupAnimation (KerbalAnimationManager.cs:189), in declaration order. Default is written to the state as it is: such a state
                # plays once (the kerbal's one-shots, stand up / plant the flag / clamber, are like that)
                clips[name]["wrapMode"] = int(a["wrapMode"])
                played.add(name)
            else:
                missing.append("Animations.%s: no clip \"%s\" (KerbalAnimationManager.cs:184 logs it and goes on)" % (field, name))
    for name in set(clips) - played:  # a state nothing sets up: Default is the component's mode, which :154 sets to Loop
        clips[name]["wrapMode"] = clips[name]["wrapMode"] or WRAP_LOOP
    return clips, states, [int(x) for x in need(manager, "syncLayers")]


def kerbal(g, part_key, fields, missing, notes):
    part = g.mb_fields(part_key, "Part")
    go = g.ptr(part_key[0], part["m_GameObject"])
    evas = [k for n, k in g.components(go) if n == "MonoBehaviour" and g.mb_class(k) == "KerbalEVA"]
    if len(evas) != 1:
        raise Missing("%d KerbalEVA components on the prefab" % len(evas))
    key = evas[0]
    eva = g.mb_fields(key, "KerbalEVA")
    tree = Tree(g, go, {g.ptr(key[0], n["go"]): i for i, n in enumerate(need(eva, "ragdollNodes"))})
    notes += tree.warnings

    def place(field):
        k = g.ptr(key[0], need(eva, field))
        if k not in tree.nodes:
            missing.append("%s: not in the prefab's object tree" % field)
            return [0.0, 0.0, 0.0]
        return tree.nodes[k]["position"]

    ragdoll = []
    body = [k for n, k in g.components(go) if n == "Rigidbody"]
    for i, n in enumerate(need(eva, "ragdollNodes")):
        k = g.ptr(key[0], n["go"])
        if k not in tree.nodes:
            missing.append("ragdollNodes[%d].go: not in the prefab's object tree" % i)
            continue
        ragdoll.append({"name": tree.nodes[k]["name"], "position": tree.nodes[k]["position"], "root": g.ptr(key[0], n["rb"]) in body})
    helmet = need(eva, "helmetColliderSetup")
    clips, states, sync = animations(g, go, eva, fields, missing, notes)
    return {
        "origin": {"file": key[0], "KerbalEVA": key[1], "Part": part_key[1], "GameObject": go[1], "name": g.tt(go)["m_Name"]},
        "footPivot": place("footPivot"), "ladderPivot": place("ladderPivot"), "halfHeight": float(need(eva, "halfHeight")),
        "crewCapacity": int(need(part, "CrewCapacity")), "transforms": [tree.nodes[o]["name"] for o in tree.order],
        "helmetColliderSetup": {"helmetOnRadius": helmet["helmetOnRadius"], "helmetOnCenter": vec(helmet["helmetOnCenter"]),
                                "helmetOffRadius": helmet["helmetOffRadius"], "helmetOffCenter": vec(helmet["helmetOffCenter"])},
        "colliders": colliders(g, tree, eva, key, missing), "ragdollNodes": ragdoll, "syncLayers": sync, "clips": clips, "animations": states}


def animation_fields():
    import re
    with open(os.path.join(CORE, "include", "ksp", "eva", "kerbal_animations.inc"), encoding="utf-8") as f:
        return re.findall(r"^KSP_KERBAL_ANIM\((\w+)\)", f.read(), re.M)


def layer_matrix(g):
    """PhysicsManager.m_LayerCollisionMatrix: 32 masks (Physics.GetIgnoreLayerCollision; the game's code never changes it)."""
    keys = g.all("PhysicsManager")
    if len(keys) != 1:
        raise Missing("%d PhysicsManager objects" % len(keys))
    m = [int(x) for x in need(g.tt(keys[0]), "m_LayerCollisionMatrix")]
    if len(m) == 128:  # the same 32 masks as single bytes
        m = [int.from_bytes(bytes(m[i:i + 4]), "little") for i in range(0, 128, 4)]
    if len(m) != 32 or any((m[i] >> j & 1) != (m[j] >> i & 1) for i in range(32) for j in range(i)):
        raise Missing("m_LayerCollisionMatrix is no symmetric 32 x 32 matrix")
    return m


def extract(g, loader_key, fields):
    """-> (parts, missing, notes). `loader_key`: the PartLoader component."""
    parts, missing, notes = {}, [], []
    listed = need(g.mb_fields(loader_key, "PartLoader"), "parts")
    for name, i in PART_INDEX.items():
        gone, said = [], []
        key = g.ptr(loader_key[0], listed[i]["partPrefab"]) if i < len(listed) else None
        if key is None:
            gone.append("PartLoader.parts[%d].partPrefab is not set" % i)
        else:
            try:
                parts[name] = kerbal(g, key, fields, gone, said)
            except Missing as e:
                gone.append(str(e))
        missing += ["%s: %s" % (name, m) for m in gone]
        notes += ["%s: %s" % (name, m) for m in said]
    return parts, missing, notes


def write(path, parts, matrix, missing, notes, files):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    doc = {"schema": SCHEMA, "synthetic": False, "about": "core/tools/wp32b/extract_eva_kerbals.py", "files": files, "missing": missing, "notes": notes,
           "layerCollisionMatrix": matrix, "parts": parts}
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")


def report(parts, missing, notes):
    for n, p in parts.items():
        print("%-24s %d colliders, %d ragdoll nodes, %d clips" % (n, len(p["colliders"]), len(p["ragdollNodes"]), len(p["clips"])))
    for m in notes:
        print("note: " + m)
    for m in missing:
        print("MISSING " + m)
    return 1 if missing else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the game copy (read only)")
    ap.add_argument("--out", required=True, help="the extraction root (gitignored)")
    ap.add_argument("--lib", help="harness/lib (the assemblies for the type trees)")
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(CORE, "..", "ue5", "Tools"))
    import ksp_unity
    g = ksp_unity.Game(a.game, a.lib)
    loaders = [k for k in g.all("MonoBehaviour") if g.mb_class(k) == "PartLoader"]
    if len(loaders) != 1:
        raise SystemExit("%d PartLoader components" % len(loaders))
    parts, missing, notes = extract(g, loaders[0], animation_fields())
    try:
        matrix = layer_matrix(g)
    except Missing as e:
        matrix = []
        missing.append(str(e))
    used = {loaders[0][0]} | {k[0] for k in g.all("PhysicsManager")} | {o["file"] for p in parts.values() for o in [p["origin"]] + [c["origin"] for c in p["colliders"]] +
                              [c["origin"] for c in p["clips"].values()]}
    files = {f: ksp_unity.sha256_file(os.path.join(g.data_dir, f)) for f in sorted(used)}
    path = os.path.join(a.out, "eva", "kerbals.json")
    write(path, parts, matrix, missing, notes, files)
    print("%s  sha256 %s" % (path, ksp_unity.sha256_file(path)))
    return report(parts, missing, notes)


if __name__ == "__main__":
    sys.exit(main())
