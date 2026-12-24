#!/usr/bin/env python
"""WP-UE-32: tests extract_eva_models.py on SYNTHETIC type trees (ctest tools.ue5_eva_extract), and makes the made-up kerbals of ctest
ue5.eva_pose (eva_pose_reference.py --synthetic). No game data, no UnityPy: what this shows is the tool's logic (object tree, bones, mixing
transforms, key frames, what it reports as missing), not that the real prefabs have these shapes.

    python -I ue5/Tools/test_extract_eva_models.py
"""
import json
import math
import os
import random
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "core", "tools", "wp32b"))
import extract_eva_models as E  # noqa: E402
import extract_fx_particles as P  # noqa: E402
from test_extract_fx_particles import particle_system  # noqa: E402
from test_extract_eva_kerbals import Fake, NULL, xyz  # noqa: E402

PARTS = {"kerbalEVA": 0, "kerbalEVAFuture": 5}   # the others are not set: reported


def turn(rnd):
    q = [rnd.gauss(0, 1) for _ in range(4)]
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def near(rnd, base):
    """A turn that is some 60 degrees from `base` at most: of two opposite ones a blend is all rounding."""
    q = tuple(b + rnd.uniform(-0.25, 0.25) for b in base)
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def single(x):
    """A type tree holds 32 bit floats."""
    return struct.unpack("<f", struct.pack("<f", x))[0]


def key(time, value, slope_in, slope_out, axes):
    row = lambda v: dict(zip(axes, map(single, v)))  # noqa: E731
    return {"time": single(time), "value": row(value), "inSlope": row(slope_in), "outSlope": row(slope_out), "weightedMode": 0}


def curve(rnd, path, axes, times, value):
    keys = []
    for t in times:
        v = value()
        if axes == "xyzw" and keys and sum(v[i] * keys[-1]["value"][a] for i, a in enumerate(axes)) < 0:
            v = tuple(-x for x in v)   # as the animation's exporter does
        slope = [rnd.uniform(-0.5, 0.5) for _ in axes]
        keys.append(key(t, v, slope, [math.inf] * len(axes) if rnd.random() < 0.05 else slope, axes))
    return {"path": path, "curve": {"m_Curve": keys}}


def prefab(g, name, rnd, bent):
    """A trunk with two limbs, a pack that follows a bone, an own Animation component on a chute, a mesh on several bones."""
    root = g.go(name, active=False)
    move = g.go("move", root, pos=(0, -0.25, 0))
    bones = {"move": move}
    parent, path = move, "move"
    for i in range(8):
        place = lambda: (rnd.uniform(-0.2, 0.2), rnd.uniform(0, 0.2), rnd.uniform(-0.1, 0.1))  # noqa: E731
        limb = g.go("limb%d" % i, parent, pos=place(), rot=turn(rnd))
        bones["%s/limb%d" % (path, i)] = limb
        tip = g.go("tip%d" % i, limb, pos=place(), rot=turn(rnd))
        bones["%s/limb%d/tip%d" % (path, i, i)] = tip
        if i % 3 != 2:
            parent, path = limb, "%s/limb%d" % (path, i)
    paths = list(bones)
    base = {p: turn(rnd) for p in paths + ["canopy", "move/not there"]}
    model = g.go("model", root, scale=(0.99, 0.99, 0.99))
    body = g.go("body", model)
    pack = g.go("pack", model, pos=(0, 0.1, -0.2), rot=turn(rnd))
    lamp = g.go("lamp", pack, pos=(0.1, 0, 0), rot=turn(rnd), scale=(0.5, 0.5, 0.5))
    chute = g.go("chute", model, pos=(0, 0.2, -0.1))
    canopy = g.go("canopy", chute, active=False)
    holder = g.go("holder", pack)
    jets = []
    for i in range(2):
        jet = g.go("jet%d" % i, g.go("Y+", holder), rot=turn(rnd))   # two groups of one name, as in kerbalEVAfemaleVintage
        jets.append(g.add(jet, "ParticleSystem", particle_system(name) if i == 0 or name == "kerbalEVA" else {}))
    gone = g.go("elsewhere")
    ref = lambda go: g.pptr(g.transform(go))  # noqa: E731

    mesh = g.new("Mesh", {"m_Name": "body"})
    material = g.new("Material", {"m_Name": "suit"})
    small = g.new("Mesh", {"m_Name": "flat"})
    renderer = {"m_Enabled": True, "m_CastShadows": 1, "m_Materials": [g.pptr(material)]}
    g.add(body, "SkinnedMeshRenderer", dict(renderer, m_Mesh=g.pptr(mesh), m_Bones=[ref(b) for b in bones.values()]))
    g.add(lamp, "SkinnedMeshRenderer", dict(renderer, m_Enabled=False))
    g.add(canopy, "MeshFilter", {"m_Mesh": g.pptr(small)})
    g.add(canopy, "MeshRenderer", dict(renderer))
    g.add(lamp, "Light", {"m_Enabled": True, "m_Type": 0, "m_Color": dict(zip("rgba", (1, 0.5, 0.25, 1))), "m_Intensity": 2.0, "m_Range": 15.0,
                          "m_SpotAngle": 110.0, "m_InnerSpotAngle": 90.0, "m_Shadows": {"m_Type": 0}})
    for node, target, keep in ((pack, bones[paths[-1]], True), (chute, bones[paths[3]], False), (lamp, pack, True)):
        g.add(node, "MonoBehaviour", {"m_Enabled": 1, "target": ref(target), "keepInitialOffset": keep, "trackingMode": 2}, "TrackRigObject")

    def clip(clip_name, moved, length, other=None):
        times = sorted({0.0, length} | {round(rnd.uniform(0, length), 3) for _ in range(3)})
        tree = {"m_Name": clip_name, "m_SampleRate": 30.0, "m_WrapMode": 0, "m_CompressedRotationCurves": [], "m_EulerCurves": [], "m_FloatCurves": [], "m_PPtrCurves": [],
                "m_RotationCurves": [curve(rnd, p, "xyzw", times, lambda b=base[p]: near(rnd, b)) for p in moved],
                "m_PositionCurves": [curve(rnd, p, "xyz", times[::2] or times, lambda: tuple(rnd.uniform(-0.2, 0.2) for _ in range(3))) for p in moved[::2]],
                "m_ScaleCurves": [curve(rnd, p, "xyz", times, lambda: (1.0, 1.0, 1.0)) for p in moved[1::2]]}
        tree.update(other or {})
        return g.new("AnimationClip", tree)

    clips = [clip("walk", paths, 1.25), clip("jp_walk", paths, 1.25), clip("run", paths[2:], 0.75), clip("wave", paths, 2.0), clip("lean", paths, 0.5),
             clip("alone", paths[:5] + ["move/not there"], 1.0)]
    if bent:
        clips.append(clip("bent", paths[:1], 1.0, {"m_FloatCurves": [{}]}))
    g.add(root, "Animation", {"m_Animations": [g.pptr(c) for c in clips] + [NULL]})
    g.add(chute, "Animation", {"m_Animations": [g.pptr(clip("deploy", ["canopy"], 1.0))]})

    def state(animation, layer=0, wrap=2, blend=0, jp=False, add=(), recursive=False, specific=()):
        return {"animationName": animation, "hasJpVariant": jp, "layer": layer, "wrapMode": wrap, "blendMode": blend, "weight": 0.0,
                "addMixingTransforms": [ref(a) for a in add], "addRecursive": recursive, "excludeMixingTransforms": [],
                "specificMixingTransforms": [{"transform": ref(t), "isRecursive": r} for t, r in specific]}

    manager = {"walkFwd": state("walk", jp=True), "runFwd": state("run"), "wave": state("wave", 1, 1, add=[bones[paths[3]]], recursive=True, specific=[(bones[paths[1]], False)]),
               "lean": state("lean", 2, 8, 1), "gone": state("not there", 2), "syncLayers": [0]}
    eva = dict({r: NULL for r in E.ROLES}, Animations=manager, **{v: 0.5 for v in E.FX_VALUES})
    eva.update(headLamp=g.pptr(lamp), helmetTransform=ref(pack), bodyMesh=g.pptr(g.trees[body]["comps"][1][1]), JetpackTransform=ref(gone if name == "kerbalEVAFuture" else pack))
    g.add(root, "MonoBehaviour", eva, "KerbalEVA")
    fx = [{"name": n, "fxEmittersNewSystem": [g.pptr(j) for j in js]} for n, js in (("X+", jets[:1]), ("X-", jets))]
    return g.add(root, "MonoBehaviour", {"fxGroups": fx}, "Part")


class Game(Fake):
    """The rest of ksp_unity.Game's interface that the tool uses."""

    @property
    def objs(self):
        return self.trees

    def transform_of(self, go):
        return self.transform(go)


def game(bent=False):
    """`bent`: with a clip of a kind the tool does not write. -> (game, key of its PartLoader, mesh reader for eva_pose_reference.Prefab)."""
    g, rnd = Game(), random.Random(32)
    listed = [{"partPrefab": NULL} for _ in range(9)]
    for name, i in PARTS.items():
        listed[i] = {"partPrefab": g.pptr(prefab(g, name, rnd, bent))}
    loader = g.new("MonoBehaviour", {"parts": listed}, "PartLoader")
    texture = g.new("Texture2D", {"m_Name": "white"})
    combos = [{"name": "default_male_0", "displayName": "#x", "suitType": 0, "gender": 0, "defaultSuitTexture": g.pptr(texture), "defaultNormalTexture": NULL}]
    g.new("MonoBehaviour", {"stockCombos": combos}, "SuitCombos")
    made = {}

    def skins(mesh):
        """The same made-up mesh for whoever asks: vertices, weights, bone numbers, bind poses."""
        if mesh not in made:
            r = random.Random(mesh[1])
            bones = 17
            vertices = [tuple(single(r.uniform(-0.3, 0.3)) for _ in range(3)) for _ in range(60)]
            weights, numbers = [], []
            for _ in vertices:
                w = [r.random() for _ in range(4)]
                weights.append(tuple(single(x / sum(w)) for x in w))
                numbers.append(tuple(r.randrange(bones) for _ in range(4)))
            bind = [[[single(r.uniform(-1, 1)) for _ in range(4)] for _ in range(3)] + [[0.0, 0.0, 0.0, 1.0]] for _ in range(bones)]
            made[mesh] = (vertices, weights, numbers, bind)
        return made[mesh]

    return g, loader, skins


class Files:
    """extract_game_assets.Exporter without UnityPy."""

    def __init__(self, g, skins, out):
        self.g, self.skins, self.out = g, skins, out

    def emit(self, rel, data):
        path = os.path.join(self.out, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        return rel

    def material(self, key, _category):
        return "materials/%d.json" % key[1]

    def texture(self, key, _category):
        return "textures/%d.dds" % key[1]

    def mesh(self, key, _category):
        vertices = self.skins(key)[0]
        self.emit("meshes/%d.kmesh" % key[1], struct.pack("<%df" % (3 * len(vertices)), *[x for v in vertices for x in v]))
        return self.emit("meshes/%d.json" % key[1], json.dumps({"binary": "%d.kmesh" % key[1], "arrays": {"position": {"offset": 0}}}).encode())

    def skin(self, key):
        vertices, weights, numbers, bind = self.skins(key)
        data = b"".join(struct.pack("<4f", *w) for w in weights) + b"".join(struct.pack("<4I", *n) for n in numbers)
        data += b"".join(struct.pack("<16f", *[x for row in m for x in row]) for m in bind)
        return self.emit("meshes/%d.kskin" % key[1], data), len(vertices), len(bind)


class Particles:
    """What extract_fx_particles.walk asks its source for."""

    def __init__(self, g):
        self.tt, self.components, self.children, self.origin = g.tt, g.components, g.children, list


def jets(kerbal, holder):
    objects = []
    P.walk(Particles(kerbal.g), kerbal.order[holder]["go"], "", True, True, objects, [], kerbal.name)
    return {"objects": objects}


def write_models(g, loader, skins, out):
    files = Files(g, skins, out)
    models, parts, clips, particles, missing = E.extract(g, files, loader, files.skin, jets)
    files.emit("clips.bin", bytes(clips.blob))
    files.emit("clips.json", E.dump({"paths": sorted(clips.paths, key=clips.paths.get), "clips": clips.entries}))
    files.emit("models.json", E.dump(models))
    for name, doc in parts.items():
        files.emit("parts/%s.json" % name, E.dump(doc))
    return models, parts, clips, particles, missing


failures = 0


def check(cond, what):
    global failures
    if not cond:
        failures += 1
        print("FAILED: " + what)


def test():
    g, loader, skins = game(bent=True)
    with tempfile.TemporaryDirectory() as tmp:
        models, parts, clips, particles, missing = write_models(g, loader, skins, tmp)
        blob = bytes(clips.blob)
    check(sorted(parts) == sorted(PARTS), "the parts that are set: %s" % sorted(parts))
    check(any("kerbalEVAVintage: PartLoader.parts[3]" in m for m in missing), "a part that is not set is reported")
    check(any(m.startswith("kerbalEVAFuture: JetpackTransform: not in") for m in missing), "an object outside the prefab is reported")
    check(any('clip bent: m_FloatCurves' in m for m in missing), "a kind of curve the tool does not write is reported")
    check(any('no clip "not there"' in m for m in missing), "a state without its clip is reported")
    check(any("default_male_0: no defaultNormalTexture" in m for m in missing), "a suit without a texture is reported")
    check(particles["kerbalEVA"]["objects"][0]["name"] == "holder", "the jets hang on their common parent")
    check([m for m in missing if "no particle system" in m] == ["kerbalEVAFuture: the jet Y+#1/jet1 has no particle system"], "a jet that the particle file does not have")
    doc = parts["kerbalEVA"]
    names = [n["name"] for n in doc["nodes"]]
    check(names[0] == "kerbalEVA" and doc["nodes"][0]["parent"] == -1 and all(n["parent"] < i for i, n in enumerate(doc["nodes"])), "parents come first")
    check(doc["fx"]["objects"] == {str(names.index("jet0")): "Y+/jet0", str(names.index("jet1")): "Y+#1/jet1"}, "paths of the jets: %s" % doc["fx"]["objects"])
    check([len(r.get("bones", ())) for r in doc["renderers"]] == [17, 0], "a disabled renderer is left out; bones: %s" % doc["renderers"])
    check(len(doc["tracks"]) == 3 and names[doc["tracks"][0]["node"]] == "pack", "followed objects")
    check(len(doc["lights"]) == 1 and doc["lights"][0]["spotAngle"] == 110.0, "the lamp")
    check(set(doc["clips"]) == {"walk", "jp_walk", "run", "wave", "lean", "alone"} and set(doc["chutes"][0]["clips"]) == {"deploy"}, "clips")
    wave = next(s for s in doc["states"] if s["field"] == "wave")
    check([m["recursive"] for m in wave["mixing"]] == [True, False] and wave["layer"] == 1, "mixing transforms")
    entry = clips.entries[doc["clips"]["walk"]]
    path, kind, first, n = struct.unpack_from("<4I", blob, entry["tableOffset"])
    time, x, *_ = struct.unpack_from("<13f", blob, entry["keysOffset"] + 4 * first + 4 * 13 * (n - 1))
    source = next(g.tt(k) for k in g.all("AnimationClip") if g.tt(k)["m_Name"] == "walk")["m_RotationCurves"][0]
    last = source["curve"]["m_Curve"][-1]
    check((kind, n, time) == (0, len(source["curve"]["m_Curve"]), 1.25) and abs(x - last["value"]["x"]) < 1e-7, "key frames in clips.bin")
    check(sorted(clips.paths, key=clips.paths.get)[path] == source["path"] and entry["length"] == 1.25, "path and length")
    print("test_extract_eva_models: %d failures (synthetic type trees only)" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(test())
