#!/usr/bin/env python
"""Extracts the kerbals outside their ship (WP-UE-32) from the user's own game copy: models, rigs, textures and animations.

    python -I ue5/Tools/extract_eva_models.py --game "<vanilla game>" --lib <repo>/harness/lib --out <repo>/ue5/GameAssets \\
        [--summary ue5/Tools/eva_models_summary.json]

The kerbals are Unity prefabs (PartLoader.parts, PartLoader.cs:481-510), not .mu files. Written below <out>/eva/, which is gitignored; the
file kerbals.json of core/tools/wp32b/extract_eva_kerbals.py in the same folder is neither read nor written.

  models.json               the parts found, the suit combinations of SuitCombos (their textures), counts, everything missing
  parts/<part>.json         object tree (Unity frame, metres), renderers with bones, tracked objects, lamp, jets, pack models, animation states
  clips.json, clips.bin     every AnimationClip of the prefabs: key frames as the game serializes them
  particles.json            the jetpack's particle systems, in the format of extract_fx_particles.py (one prefab per part)
  meshes/ materials/ textures/   in the formats of extract_game_assets.py; meshes/*.kskin: bone weights and bind poses
  models_manifest.json      sha256 and origin of every file, the source asset files

clips.bin, little endian, per clip: `curveCount` rows of uint32 (path index, kind 0 rotation / 1 position / 2 scale, first float, key count),
then the keys as float32: time, value, in slope, out slope (13 floats for a rotation x y z w, 10 for the others). Infinite slopes stay.
.kskin: 4 float32 weights per vertex, 4 uint32 bone numbers per vertex, then 16 float32 per bind pose, row after row.

Not taken over: the face's Mecanim controller (kerbalExpressionSystem), the portrait cameras, the objects a kerbal takes in the hand
(golf club, banana, wing nut, hammer, welding gun), disabled renderers.
"""
import argparse
import json
import math
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

# PartLoader.parts: PartLoader.cs:481-510 (the same table as core/tools/wp32b/extract_eva_kerbals.py)
PART_INDEX = {"kerbalEVA": 0, "kerbalEVAfemale": 1, "kerbalEVAVintage": 3, "kerbalEVAfemaleVintage": 4, "kerbalEVAFuture": 5,
              "kerbalEVAfemaleFuture": 6, "kerbalEVASlimSuit": 7, "kerbalEVASlimSuitFemale": 8}
CATEGORY = "eva"
# KerbalEVA fields that name an object the shell switches or places something at (KerbalEVA.cs)
ROLES = ("headLamp", "helmetTransform", "neckRingTransform", "JetpackTransform", "BackpackTransform", "BackpackStTransform",
         "StorageTransform", "StorageSlimTransform", "ChuteJetpackTransform", "ChuteStTransform", "ChuteContainerTransform", "footPivot",
         "ladderPivot", "referenceTransform", "VisorRenderer", "helmetMesh", "bodyMesh", "neckringMesh", "hammerAnchor", "weldToolAnchor")
FX_VALUES = ("linFXLatch", "rotFXLatch", "linFXMinPower", "linFXMaxPower", "rotFXMinPower", "rotFXMaxPower")
CURVES = (("m_RotationCurves", 0, "xyzw"), ("m_PositionCurves", 1, "xyz"), ("m_ScaleCurves", 2, "xyz"))
OTHER_CURVES = ("m_CompressedRotationCurves", "m_EulerCurves", "m_FloatCurves", "m_PPtrCurves")
FLAG_TAG = "FlagDecal"   # ModuleEvaChute.cs flagDecalsTagName


class Missing(Exception):
    pass


def need(tree, key):
    if key not in tree:
        raise Missing("field %s is not in the type tree" % key)
    return tree[key]


def vec(v, axes="xyz"):
    return [float(v[a]) for a in axes]


# ---- animation clips ----------------------------------------------------------------------------------------------------------------

def pack_clip(clip, paths):
    """One AnimationClip type tree -> (curve rows, key floats, length). `paths`: path -> index, filled here."""
    for name in OTHER_CURVES:
        if clip.get(name):
            raise Missing("%s with %d curves is not handled" % (name, len(clip[name])))
    rows, floats, last = [], [], 0.0
    for name, kind, axes in CURVES:
        for c in need(clip, name):
            keys = c["curve"]["m_Curve"]
            if not keys:
                continue
            rows.append((paths.setdefault(c["path"], len(paths)), kind, len(floats), len(keys)))
            for k in keys:
                if k.get("weightedMode", 0):
                    raise Missing("a weighted tangent in %s" % c["path"])
                floats.append(float(k["time"]))
                for part in ("value", "inSlope", "outSlope"):
                    floats.extend(vec(k[part], axes))
            last = max(last, float(keys[-1]["time"]))
    return rows, floats, last


class Clips:
    """clips.json + clips.bin: every clip once, in the order it is asked for."""

    def __init__(self, g):
        self.g = g
        self.index, self.paths, self.entries, self.blob = {}, {}, [], bytearray()

    def add(self, key):
        if key in self.index:
            return self.index[key]
        t = self.g.tt(key)
        rows, floats, length = pack_clip(t, self.paths)
        table = len(self.blob)
        for r in rows:
            self.blob += struct.pack("<4I", *r)
        keys = len(self.blob)
        self.blob += struct.pack("<%df" % len(floats), *floats)
        self.index[key] = len(self.entries)
        self.entries.append({"name": t["m_Name"], "origin": {"file": key[0], "pathID": key[1]}, "length": length,
                             "sampleRate": float(t["m_SampleRate"]), "wrapMode": int(t["m_WrapMode"]), "curveCount": len(rows),
                             "tableOffset": table, "keysOffset": keys, "keyFloats": len(floats)})
        return self.index[key]


# ---- one prefab ---------------------------------------------------------------------------------------------------------------------

class Kerbal:
    def __init__(self, g, ex, part_key, name, clips, skin):
        """g: ksp_unity.Game, ex: extract_game_assets.Exporter, skin: mesh key -> (.kskin file, vertices, bones)."""
        self.g, self.ex, self.name, self.clips, self.skin = g, ex, name, clips, skin
        self.missing = []
        self.part_key = part_key
        self.part = g.mb_fields(part_key, "Part")
        self.root = g.ptr(part_key[0], self.part["m_GameObject"])
        self.nodes, self.order, self.of_component = {}, [], {}
        self._walk(self.root, -1, "")
        evas = [k for n, k in g.components(self.root) if n == "MonoBehaviour" and g.mb_class(k) == "KerbalEVA"]
        if len(evas) != 1:
            raise Missing("%d KerbalEVA components on the prefab" % len(evas))
        self.eva_key = evas[0]
        self.eva = g.mb_fields(self.eva_key, "KerbalEVA")

    def _walk(self, go, parent, path):
        g = self.g
        t = g.tt(go)
        tk = g.transform_of(go)
        tr = g.tt(tk)
        index = len(self.order)
        self.nodes[go] = index
        self.of_component[tk] = index
        for _, k in g.components(go):
            self.of_component[k] = index
        self.order.append({"go": go, "path": path, "name": t["m_Name"], "parent": parent, "active": bool(t["m_IsActive"]),
                           "tag": g.tag_name(int(t["m_Tag"])), "position": vec(tr["m_LocalPosition"]), "rotation": vec(tr["m_LocalRotation"], "xyzw"),
                           "scale": vec(tr["m_LocalScale"])})
        for c in g.children(go):
            child = g.tt(c)["m_Name"]
            self._walk(c, index, path + "/" + child if path else child)

    def node(self, src, ptr, what):
        """Node number of a GameObject, Transform or component pointer; -1 (and a line in `missing` when it is set but elsewhere)."""
        k = self.g.ptr(src, ptr)
        if k is None:
            return -1
        found = self.nodes.get(k, self.of_component.get(k, -1))
        if found < 0:
            self.missing.append("%s: not in the prefab's object tree" % what)
        return found

    def renderers(self):
        g, ex, out = self.g, self.ex, []
        for index, node in enumerate(self.order):
            comps = g.components(node["go"])
            for n, ck in comps:
                if n not in ("SkinnedMeshRenderer", "MeshRenderer"):
                    continue
                t = g.tt(ck)
                if not t["m_Enabled"]:
                    continue
                where = "%s/%s" % (node["path"], n)
                if n == "MeshRenderer":
                    filters = [k for m, k in comps if m == "MeshFilter"]
                    mesh = g.ptr(filters[0][0], g.tt(filters[0])["m_Mesh"]) if filters else None
                else:
                    mesh = g.ptr(ck[0], t["m_Mesh"])
                item = {"node": index, "component": n, "castShadows": int(t["m_CastShadows"]), "mesh": None, "builtin": None, "materials": [],
                        "origin": {"file": ck[0], "pathID": ck[1]}}
                for m in t["m_Materials"]:
                    mk = g.ptr(ck[0], m)
                    item["materials"].append(ex.material(mk, CATEGORY) if mk is not None and mk in g.objs else None)
                if not item["materials"] or None in item["materials"]:
                    self.missing.append("%s: a material is not there" % where)
                if mesh is None:
                    self.missing.append("%s: no mesh" % where)
                    continue
                if mesh not in g.objs:
                    # Unity's built-in meshes have fixed numbers; the kerbals use the plane (10209), 10 x 10 metres in x and z
                    if mesh[1] != 10209:
                        self.missing.append("%s: mesh %s:%d is not in the asset files" % (where, mesh[0], mesh[1]))
                        continue
                    item["builtin"] = "Plane"
                    out.append(item)
                    continue
                item["mesh"] = ex.mesh(mesh, CATEGORY)
                if item["mesh"] is None:
                    self.missing.append("%s: its mesh was not written" % where)
                    continue
                if n == "SkinnedMeshRenderer":
                    bones = [self.node(ck[0], b, where + " bone") for b in t["m_Bones"]]
                    rel, vertices, poses = self.skin(mesh)
                    if len(bones) != poses or -1 in bones:
                        self.missing.append("%s: %d bones for %d bind poses" % (where, len(bones), poses))
                        continue
                    item.update(skin=rel, vertexCount=vertices, bones=bones)
                out.append(item)
        return out

    def tracks(self):
        out = []
        for index, node in enumerate(self.order):
            for n, k in self.g.components(node["go"]):
                if n == "MonoBehaviour" and self.g.mb_class(k) == "TrackRigObject":
                    f = self.g.mb_fields(k, "TrackRigObject")
                    if not f.get("m_Enabled", 1):
                        continue
                    target = self.node(k[0], f["target"], node["path"] + " target")
                    if target >= 0:
                        out.append({"node": index, "target": target, "keepInitialOffset": bool(f["keepInitialOffset"]), "mode": int(f["trackingMode"])})
        return out

    def lights(self):
        out = []
        for index, node in enumerate(self.order):
            for n, k in self.g.components(node["go"]):
                if n == "Light":
                    t = self.g.tt(k)
                    out.append({"node": index, "enabled": bool(t["m_Enabled"]), "type": int(t["m_Type"]), "color": vec(t["m_Color"], "rgba"),
                                "intensity": float(t["m_Intensity"]), "range": float(t["m_Range"]), "spotAngle": float(t["m_SpotAngle"]),
                                "innerSpotAngle": float(t["m_InnerSpotAngle"]), "shadows": int(t["m_Shadows"]["m_Type"]),
                                "origin": {"file": k[0], "pathID": k[1]}})
        return out

    def clip_list(self, go, where):
        """name -> clip number of an Animation component; a later clip of the same name wins, as in Animation.AddClip."""
        out = {}
        for n, k in self.g.components(go):
            if n != "Animation":
                continue
            for p in self.g.tt(k)["m_Animations"]:
                c = self.g.ptr(k[0], p)
                if c is None:
                    continue
                try:
                    out[self.g.tt(c)["m_Name"]] = self.clips.add(c)
                except Missing as e:
                    self.missing.append("%s clip %s: %s" % (where, self.g.tt(c)["m_Name"], e))
        return out

    def states(self, clips):
        """KerbalAnimationManager's fields in declaration order (its Start walks them: KerbalAnimationManager.cs:151-213)."""
        manager, out = need(self.eva, "Animations"), []
        src = self.eva_key[0]
        for field, a in manager.items():
            if not isinstance(a, dict) or "animationName" not in a:
                continue
            what = "Animations.%s" % field
            mixing = [{"node": self.node(src, p, what), "recursive": bool(a["addRecursive"])} for p in a["addMixingTransforms"]]
            mixing += [{"node": self.node(src, m["transform"], what), "recursive": bool(m["isRecursive"])} for m in a["specificMixingTransforms"]]
            out.append({"field": field, "animationName": a["animationName"], "hasJpVariant": bool(a["hasJpVariant"]), "layer": int(a["layer"]),
                        "wrapMode": int(a["wrapMode"]), "blendMode": int(a["blendMode"]), "weight": float(a["weight"]), "mixing": mixing,
                        "exclude": [self.node(src, p, what) for p in a["excludeMixingTransforms"]]})
            for name in [a["animationName"]] + (["jp_" + a["animationName"]] if a["hasJpVariant"] else []):
                if name not in clips:
                    self.missing.append("%s: no clip \"%s\" (KerbalAnimationManager.cs:184 logs it and goes on)" % (what, name))
        return out, [int(x) for x in need(manager, "syncLayers")]

    def fx_groups(self):
        """Part.fxGroups: name -> node numbers of the particle systems it switches (FXGroup.fxEmittersNewSystem)."""
        out = {}
        for group in self.part["fxGroups"]:
            out[group["name"]] = [self.node(self.part_key[0], p, "fxGroups %s" % group["name"]) for p in group["fxEmittersNewSystem"]]
        return out

    def chutes(self):
        """The parachutes' own Animation components: ModuleEvaChute.SetCanopy (ModuleEvaChute.cs:128)."""
        out = []
        for index, node in enumerate(self.order[1:], 1):
            clips = self.clip_list(node["go"], node["path"])
            if clips:
                out.append({"node": index, "clips": clips})
        return out

    def describe(self):
        clips = self.clip_list(self.root, "the kerbal's")
        states, sync = self.states(clips)
        roles = {r: self.node(self.eva_key[0], need(self.eva, r), r) for r in ROLES}
        for r in ("headLamp", "helmetTransform", "bodyMesh", "helmetMesh", "VisorRenderer", "JetpackTransform"):
            if roles[r] < 0:
                self.missing.append("KerbalEVA.%s is not set" % r)
        doc = {
            "schema": "ksp-ue5-eva-part/1", "part": self.name,
            "origin": {"file": self.part_key[0], "Part": self.part_key[1], "KerbalEVA": self.eva_key[1], "GameObject": self.root[1],
                       "name": self.g.tt(self.root)["m_Name"]},
            "nodes": [{k: n[k] for k in ("name", "parent", "active", "tag", "position", "rotation", "scale")} for n in self.order],
            "renderers": self.renderers(), "tracks": self.tracks(), "lights": self.lights(), "roles": roles,
            "clips": clips, "states": states, "syncLayers": sync, "chutes": self.chutes(),
            "fx": {"groups": self.fx_groups(), "values": {v: float(need(self.eva, v)) for v in FX_VALUES}},
        }
        return doc


def holder_of(kerbal):
    """The object all jets hang on: the parent of the jets' groups (FXGroupHolder), found through Part.fxGroups."""
    jets = {n for nodes in kerbal.fx_groups().values() for n in nodes if n >= 0}
    if not jets:
        raise Missing("Part.fxGroups has no particle systems")
    chains = []
    for n in jets:
        chain = []
        while n >= 0:
            chain.append(n)
            n = kerbal.order[n]["parent"]
        chains.append(chain)
    common = set(chains[0]).intersection(*chains[1:])
    return next(n for n in chains[0] if n in common)


def jet_paths(kerbal, holder):
    """The jets' paths below the holder as extract_fx_particles.walk names them: a further child of the same name gets "#1", "#2" ...
    (two of the kerbals have two groups that are both called "Y+")."""
    def step(n):
        node = kerbal.order[n]
        same = [i for i, o in enumerate(kerbal.order) if o["parent"] == node["parent"] and o["name"] == node["name"]]
        return node["name"] if same[0] == n else "%s#%d" % (node["name"], same.index(n))

    out = {}
    for n in sorted({n for nodes in kerbal.fx_groups().values() for n in nodes if n >= 0}):
        steps, up = [], n
        while up != holder:
            steps.insert(0, step(up))
            up = kerbal.order[up]["parent"]
        out[str(n)] = "/".join(steps)
    return out


# ---- all of it ----------------------------------------------------------------------------------------------------------------------

def suit_combos(g, ex, missing):
    """SuitCombos.StockCombos (KerbalEVA.SetDefaultTextures: a crew member's ComboId picks the textures of one by name)."""
    keys = [k for k in g.all("MonoBehaviour") if g.mb_class(k) == "SuitCombos"]
    if len(keys) != 1:
        missing.append("%d SuitCombos components" % len(keys))
        return []
    f, out = g.mb_fields(keys[0], "SuitCombos"), []
    for c in need(f, "stockCombos"):
        row = {"name": c["name"], "displayName": c["displayName"], "suitType": c["suitType"], "gender": c["gender"]}
        for field, key in (("defaultSuitTexture", "suit"), ("defaultNormalTexture", "normal")):
            k = g.ptr(keys[0][0], c[field])
            row[key] = ex.texture(k, CATEGORY) if k is not None and k in g.objs else None
            if row[key] is None:
                missing.append("suit combination %s: no %s" % (c["name"], field))
        out.append(row)
    return out


def extract(g, ex, loader_key, skin, jets):
    """-> (models, parts, clips, particles, missing). jets(kerbal, holder node) -> the prefab entry of particles.json."""
    missing, parts, particles = [], {}, {}
    clips = Clips(g)
    listed = need(g.mb_fields(loader_key, "PartLoader"), "parts")
    for name, i in PART_INDEX.items():
        key = g.ptr(loader_key[0], listed[i]["partPrefab"]) if i < len(listed) else None
        if key is None:
            missing.append("%s: PartLoader.parts[%d].partPrefab is not set" % (name, i))
            continue
        try:
            k = Kerbal(g, ex, key, name, clips, skin)
            doc = k.describe()
            holder = holder_of(k)
            doc["fx"]["prefab"], doc["fx"]["holder"] = name, holder
            doc["fx"]["objects"] = jet_paths(k, holder)
            particles[name] = jets(k, holder)
            systems = {o["path"] for o in particles[name]["objects"] if o["particleSystem"]}
            k.missing += ["the jet %s has no particle system" % p for p in doc["fx"]["objects"].values() if p not in systems]
            parts[name] = doc
        except Missing as e:
            missing.append("%s: %s" % (name, e))
            continue
        missing += ["%s: %s" % (name, m) for m in k.missing]
    combos = suit_combos(g, ex, missing)
    models = {"schema": "ksp-ue5-eva-models/1", "synthetic": False, "about": "ue5/Tools/extract_eva_models.py",
              "parts": {n: "parts/%s.json" % n for n in parts}, "combos": combos, "missing": missing}
    return models, parts, clips, particles, missing


def count(doc):
    multi = [r for r in doc["renderers"] if len(r.get("bones", ())) > 1]
    names = {s["animationName"] for s in doc["states"]} | {"jp_" + s["animationName"] for s in doc["states"] if s["hasJpVariant"]}
    return {"nodes": len(doc["nodes"]), "renderers": len(doc["renderers"]), "skinnedRenderers": sum("skin" in r for r in doc["renderers"]),
            "renderersWithSeveralBones": len(multi), "verticesWithSeveralBones": sum(r["vertexCount"] for r in multi),
            "clips": len(doc["clips"]), "states": len(doc["states"]), "stateNames": len(names), "additiveStates": sum(s["blendMode"] == 1 for s in doc["states"]),
            "statesWithMixingTransforms": sum(bool(s["mixing"]) for s in doc["states"]), "tracks": len(doc["tracks"]), "lights": len(doc["lights"]),
            "jets": len(doc["fx"]["objects"]), "chutes": len(doc["chutes"])}


def dump(doc):
    return (json.dumps(doc, indent=1, sort_keys=True, allow_nan=False) + "\n").encode("utf-8")


def export_skin(ex, mesh_key, cache):
    """Bone weights and bind poses of a Mesh as <mesh>.kskin -> (file, vertices, bind poses)."""
    from UnityPy.helpers.MeshHelper import MeshHandler
    if mesh_key in cache:
        return cache[mesh_key]
    import extract_game_assets as E
    mesh = ex.g.objs[mesh_key].read()
    h = MeshHandler(mesh)
    h.process()
    n = mesh.m_VertexData.m_VertexCount
    weights, numbers = h.m_BoneWeights, h.m_BoneIndices
    poses = mesh.m_BindPose
    # one bone per vertex: Unity stores its number and no weight; one bone in all: neither
    if not weights:
        weights = [(1.0, 0.0, 0.0, 0.0)] * n
        if not numbers and len(poses) == 1:
            numbers = [(0, 0, 0, 0)] * n
    if not weights or len(weights) != n or len(numbers) != n:
        raise Missing("mesh %s: %d weights for %d vertices" % (mesh.m_Name, len(weights or ()), n))
    blob = bytearray()
    for w in weights:
        w = tuple(float(x) for x in w)
        if len(w) > 4 or not math.isclose(sum(w), 1.0, abs_tol=0.01):
            raise Missing("mesh %s: weights %s" % (mesh.m_Name, (w,)))
        blob += struct.pack("<4f", *(w + (0.0,) * (4 - len(w))))
    for b in numbers:
        b = tuple(int(x) for x in (b if isinstance(b, (tuple, list)) else (b,)))
        if max(b) >= len(poses):
            raise Missing("mesh %s: bone number %d of %d" % (mesh.m_Name, max(b), len(poses)))
        blob += struct.pack("<4I", *(b + (0,) * (4 - len(b))))
    for p in poses:
        blob += struct.pack("<16f", *(float(getattr(p, "e%d%d" % (r, c))) for r in range(4) for c in range(4)))
    rel = ex.emit("meshes/%s_%d_%s.kskin" % (E.stem(mesh_key[0]), mesh_key[1], E.safe(mesh.m_Name)), bytes(blob), "mesh-skin", CATEGORY, mesh_key,
                  {"vertexCount": n, "bindPoses": len(poses)})
    cache[mesh_key] = (rel, n, len(poses))
    return cache[mesh_key]


def jets_source(game, exporter):
    """extract_fx_particles.UnitySource over the game that is already loaded."""
    import extract_fx_particles as P

    class Source(P.UnitySource):
        def __init__(self):   # noqa: D107  the base class loads the game again
            self.g, self.exporter, self.used = game, exporter, set()

    source = Source()

    def jets(kerbal, holder):
        import hashlib
        objects, gone = [], []
        go = kerbal.order[holder]["go"]
        P.walk(source, go, "", True, True, objects, gone, kerbal.name)
        kerbal.missing += ["%s: %s" % (m["what"], m["reason"]) for m in gone]
        return {"origin": dict(source.origin(go), route="PartLoader.parts", containerPath=kerbal.name), "requestedBy": ["Part.fxGroups of " + kerbal.name],
                "sha256": hashlib.sha256(json.dumps(objects, sort_keys=True).encode("utf-8")).hexdigest(), "objects": objects}

    return jets


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the unmodded game copy (read only)")
    ap.add_argument("--out", required=True, help="the extraction root (ue5/GameAssets); written below <out>/eva")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    ap.add_argument("--summary", help="write the small record with counts here (no game content)")
    a = ap.parse_args()
    from ksp_unity import Game, UNITY_VERSION, sha256_bytes, sha256_file
    from extract_game_assets import Exporter
    t0 = time.time()
    out = os.path.join(os.path.abspath(a.out), "eva")
    g = Game(a.game, a.lib)
    ex = Exporter(g, out)
    loaders = [k for k in g.all("MonoBehaviour") if g.mb_class(k) == "PartLoader"]
    if len(loaders) != 1:
        raise SystemExit("%d PartLoader components" % len(loaders))
    skins = {}
    models, parts, clips, particles, missing = extract(g, ex, loaders[0], lambda m: export_skin(ex, m, skins), jets_source(g, ex))
    for m in ex.missing:
        missing.append("%s: %s" % (m["what"], m["reason"]))
    blob = bytes(clips.blob)
    clip_key = next(iter(clips.index), loaders[0])
    ex.emit("clips.bin", blob, "animation-binary", CATEGORY, clip_key, {"clips": len(clips.entries)})
    paths = sorted(clips.paths, key=clips.paths.get)
    ex.emit("clips.json", dump({"schema": "ksp-ue5-eva-clips/1", "binary": "clips.bin", "binarySha256": sha256_bytes(blob), "paths": paths,
                                "clips": clips.entries}), "animation-description", CATEGORY, clip_key)
    for name, doc in parts.items():
        ex.emit("parts/%s.json" % name, dump(doc), "description", CATEGORY, (doc["origin"]["file"], doc["origin"]["GameObject"]))
    ex.emit("particles.json", dump({"schema": "ksp-ue5-fx/1", "tool": "ue5/Tools/extract_eva_models.py", "requested": sorted(particles),
                                    "prefabs": particles, "missing": []}), "description", CATEGORY, loaders[0])
    ex.emit("models.json", dump(models), "description", CATEGORY, loaders[0])
    sources = {f: sha256_file(os.path.join(g.data_dir, f)) for f in sorted(ex.used_sources) if os.path.isfile(os.path.join(g.data_dir, f))}
    entries = [ex.entries[k] for k in sorted(ex.entries)]
    manifest = dump({"schema": "ksp-ue5-eva-models-manifest/1", "tool": "ue5/Tools/extract_eva_models.py", "unityVersion": UNITY_VERSION,
                     "sourceFiles": sources, "files": entries, "missing": sorted(missing), "warnings": sorted(set(ex.warnings))})
    with open(os.path.join(out, "models_manifest.json"), "wb") as f:
        f.write(manifest)
    total = sum(e["bytes"] for e in entries)
    kinds = {}
    for e in entries:
        kinds[e["kind"]] = kinds.get(e["kind"], 0) + 1
    print("%s: %d files, %.1f MB, %d clips, %d suit combinations, %d missing, %.1f s" % (
        out, len(entries), total / 1e6, len(clips.entries), len(models["combos"]), len(missing), time.time() - t0))
    counts = {n: count(d) for n, d in parts.items()}
    for n, c in counts.items():
        print("  %-24s %s" % (n, c))
    for m in sorted(missing):
        print("MISSING " + m)
    if a.summary:
        record = {"schema": "ksp-ue5-eva-models-summary/1", "tool": "ue5/Tools/extract_eva_models.py", "unityVersion": UNITY_VERSION,
                  "files": len(entries), "bytes": total, "kinds": kinds, "clips": len(clips.entries),
                  "curves": sum(c["curveCount"] for c in clips.entries), "keyFloats": sum(c["keyFloats"] for c in clips.entries),
                  "suitCombinations": len(models["combos"]), "parts": counts, "missing": sorted(missing), "manifestSha256": sha256_bytes(manifest),
                  "sourceFiles": sources}
        with open(a.summary, "wb") as f:
            f.write(dump(record))
    return 0


if __name__ == "__main__":
    sys.exit(main())
