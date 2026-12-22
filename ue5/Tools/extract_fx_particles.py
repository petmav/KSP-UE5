#!/usr/bin/env python
"""WP-UE-16c: extracts the particle prefabs of the stock engines' effects from the game's Unity data into <out>/fx/.

    <harness>/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_fx_particles.py --game <repo>/decompiled/KSP-dev --out ue5/GameAssets

Legacy `fx_*` part lines, ModuleRCS `fxPrefabName` and PREFAB_(MULTI_)PARTICLE `prefabName` all name a prefab KSP loads with
Resources.Load("Effects/<name>") (PartLoader.cs:826, ModuleRCS.cs:845, PrefabParticleFX.cs:77). The names are read from the part cfgs
under <game>/GameData; each prefab is looked up in the player's ResourceManager and, failing that, in the squadcorefx.ksp bundle.
Written: fx/particles.json (object tree, local transforms, the whole serialized ParticleSystem / renderer / Light, the base values core
reads: core/include/ksp/fx/fx_prefab_data.hpp), fx/materials/*.json and fx/textures/* (shader name, colours, textures), each with its
origin file, pathID and sha256. Nothing is invented: what is not found or has an unexpected shape is listed in "missing", printed, and
makes the exit status 1. UnityPy 1.25 (the harness venv). The output is game content (gitignored).

The logic works on a small "source" interface (UnitySource below), so test_extract_fx_particles.py runs it on synthetic type trees.
"""
import argparse
import hashlib
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

SCHEMA = "ksp-ue5-fx/1"
RCS_DEFAULT_PREFAB = "fx_gasJet_white"   # ModuleRCS.cs:29
BUNDLE = "squadcorefx.ksp"


class Missing(Exception):
    pass


# ---- the names the part cfgs ask for --------------------------------------------------------------------------------------------

def parse_cfg_names(text, names, where):
    """Adds prefab name -> {cfg files} for the fx_* lines, fxPrefabName values, PREFAB_* prefabName values and ModuleRCS defaults."""
    stack = []          # [node name, {key: value}]
    pending = ""
    for raw in text.split("\n"):
        line = raw.split("//", 1)[0].strip()
        while line:
            m = re.match(r"^([{}])", line)
            if m:
                if m.group(1) == "{":
                    stack.append([pending, {}])
                    pending = ""
                elif stack:
                    node, values = stack.pop()
                    if node == "MODULE" and values.get("name") == "ModuleRCS" and "fxPrefabName" not in values:
                        names.setdefault(RCS_DEFAULT_PREFAB, set()).add(where)
                line = line[1:].strip()
                continue
            if "=" in line:
                key, value = (s.strip() for s in line.split("=", 1))
                if stack:
                    stack[-1][1][key] = value
                if re.match(r"^fx_\w+$", key):
                    names.setdefault(key, set()).add(where)
                elif key == "fxPrefabName" and value:
                    names.setdefault(value, set()).add(where)
                elif key == "prefabName" and value and stack and stack[-1][0].startswith("PREFAB_"):
                    names.setdefault(value, set()).add(where)
                line = ""
                continue
            head = re.split(r"[{}]", line, maxsplit=1)[0]
            pending = head.strip()
            line = line[len(head):].strip()
    return names


def needed_names(cfg_root):
    names = {}
    for d, _, files in sorted(os.walk(cfg_root)):
        for f in sorted(files):
            if f.lower().endswith(".cfg"):
                path = os.path.join(d, f)
                with open(path, encoding="utf-8-sig", errors="replace") as h:
                    parse_cfg_names(h.read(), names, os.path.relpath(path, cfg_root).replace("\\", "/"))
    return names


# ---- values ---------------------------------------------------------------------------------------------------------------------

def jsonable(v):
    """JSON-safe copy of a type-tree value; NaN / Inf become strings (curve tangents)."""
    if isinstance(v, float):
        if math.isnan(v):
            return "NaN"
        if math.isinf(v):
            return "Infinity" if v > 0 else "-Infinity"
        return v
    if isinstance(v, dict):
        return {k: jsonable(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)):
        return [jsonable(x) for x in v]
    if isinstance(v, (bytes, bytearray)):
        return {"bytes": len(v)}
    return v


def need(tree, *path):
    for p in path:
        if not isinstance(tree, dict) or p not in tree:
            raise Missing("field %s not in the type tree" % ".".join(path))
        tree = tree[p]
    return tree


def curve(tree, *path):
    """(constantMin, constantMax) of a serialized ParticleSystem.MinMaxCurve: minScalar, scalar."""
    c = need(tree, *path)
    return float(need(c, "minScalar")), float(need(c, "scalar"))


def base_values(ps):
    """The values FXGroup.begin (FXGroup.cs:98) and PrefabParticleFX.OnInitialize (PrefabParticleFX.cs:100) read."""
    size = curve(ps, "InitialModule", "startSize")
    life = curve(ps, "InitialModule", "startLifetime")
    return {
        "startSizeMin": size[0], "startSizeMax": size[1],
        "startLifetimeMin": life[0], "startLifetimeMax": life[1],
        "rateOverTime": curve(ps, "EmissionModule", "rateOverTime")[1],
        "burstCount": int(need(ps, "EmissionModule", "m_BurstCount")),
        "velocityOverLifetime": [curve(ps, "VelocityModule", a)[1] for a in ("x", "y", "z")],
    }


def vec(d, keys):
    return [float(need(d, k)) for k in keys]


# ---- the object tree ------------------------------------------------------------------------------------------------------------

def walk(source, go_key, path, active, is_root, out, missing, name):
    go = source.tt(go_key)
    self_active = bool(go.get("m_IsActive", True))
    # PrefabParticleFX activates the root; below it activeInHierarchy is the product of the children's flags
    active = True if is_root else active and self_active
    components = source.components(go_key)
    tk = next((k for t, k in components if t in ("Transform", "RectTransform")), None)
    if tk is None:
        raise Missing("GameObject without a Transform")
    t = source.tt(tk)
    obj = {"path": path, "name": go.get("m_Name", ""), "activeSelf": self_active, "active": active,
           "position": vec(need(t, "m_LocalPosition"), "xyz"), "rotation": vec(need(t, "m_LocalRotation"), "xyzw"),
           "scale": vec(need(t, "m_LocalScale"), "xyz"), "components": [c for c, _ in components],
           "particleSystem": None, "renderer": None, "light": None, "scripts": []}
    for kind, key in components:
        if kind == "ParticleSystem":
            data = source.tt(key)
            entry = {"origin": source.origin(key), "data": jsonable(data)}
            try:
                entry["base"] = base_values(data)
            except Missing as e:
                missing.append({"prefab": name, "what": "ParticleSystem base values of '%s'" % path, "reason": str(e)})
                entry = None
            obj["particleSystem"] = entry
        elif kind == "ParticleSystemRenderer":
            obj["renderer"] = source.renderer(key, name, missing)
        elif kind == "Light":
            data = source.tt(key)
            try:
                obj["light"] = {"origin": source.origin(key), "intensity": float(need(data, "m_Intensity")), "data": jsonable(data)}
            except Missing as e:
                missing.append({"prefab": name, "what": "Light of '%s'" % path, "reason": str(e)})
        elif kind == "MonoBehaviour":
            obj["scripts"].append(source.script(key, name, missing))
    out.append(obj)
    seen = {}
    for child in source.children(go_key):
        child_name = source.tt(child).get("m_Name", "")
        n = seen.get(child_name, 0)
        seen[child_name] = n + 1
        step = child_name if n == 0 else "%s#%d" % (child_name, n)
        walk(source, child, path + "/" + step if path else step, active, False, out, missing, name)


def extract(source, names):
    """The particles.json document for `names` (name -> the cfg files that ask for it)."""
    missing, prefabs = [], {}
    index = source.prefab_index()     # lower-case leaf name -> (GameObject key, route, container path)
    for name in sorted(names):
        hit = index.get(name.lower())
        if hit is None:
            missing.append({"prefab": name, "what": "the prefab", "reason": "not in the ResourceManager's effects/ and not in " + BUNDLE})
            continue
        key, route, container = hit
        objects = []
        try:
            walk(source, key, "", True, True, objects, missing, name)
        except Missing as e:
            missing.append({"prefab": name, "what": "the object tree", "reason": str(e)})
            continue
        if not any(o["particleSystem"] or o["light"] for o in objects):
            missing.append({"prefab": name, "what": "a ParticleSystem or a Light", "reason": "none in the prefab's object tree"})
        canonical = json.dumps(objects, sort_keys=True).encode("utf-8")
        origin = dict(source.origin(key), route=route, containerPath=container)
        prefabs[name] = {"origin": origin, "sha256": hashlib.sha256(canonical).hexdigest(), "requestedBy": sorted(names[name]),
                         "objects": objects}
    return {"schema": SCHEMA, "tool": "ue5/Tools/extract_fx_particles.py", "requested": sorted(names), "prefabs": prefabs,
            "missing": missing}


def write(doc, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, "particles.json")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1, sort_keys=True, allow_nan=False)
        f.write("\n")
    return path


# ---- the game copy --------------------------------------------------------------------------------------------------------------

class UnitySource:
    """The source interface over UnityPy (ksp_unity.Game); materials and textures through extract_game_assets.Exporter."""

    def __init__(self, game_root, out_dir, lib_dir=None):
        from ksp_unity import Game, UNITY_VERSION, sha256_file
        from extract_game_assets import Exporter
        self.sha256_file, self.unity_version = sha256_file, UNITY_VERSION
        self.game_root = os.path.abspath(game_root)
        self.g = Game(self.game_root, lib_dir)
        self.bundles = []
        loaded = {o.assets_file.name for o in self.g.env.objects}
        for d, _, files in os.walk(self.game_root):
            for f in files:
                if f.lower() == BUNDLE:
                    self.bundles.append(os.path.join(d, f))
        for path in self.bundles:
            self.g.env.load_file(path)
        for o in self.g.env.objects:
            self.g.objs[(o.assets_file.name, o.path_id)] = o
            self.g.files.setdefault(o.assets_file.name, o.assets_file)
        self.bundle_files = {o.assets_file.name for o in self.g.env.objects} - loaded
        self.exporter = Exporter(self.g, out_dir)
        self.used = set()

    def tt(self, key):
        return self.g.tt(key)

    def components(self, go_key):
        self.used.add(go_key[0])
        return self.g.components(go_key)

    def children(self, go_key):
        return self.g.children(go_key)

    def origin(self, key):
        return {"file": key[0], "pathID": key[1], "type": self.g.type_of(key),
                "rawSha256": hashlib.sha256(self.g.objs[key].get_raw_data()).hexdigest()}

    def prefab_index(self):
        index = {}
        # 1. what Resources.Load sees: the ResourceManager's path -> object table
        for rm in self.g.all("ResourceManager"):
            for path, ptr in self.tt(rm)["m_Container"]:
                low = path.lower()
                key = self.g.ptr(rm[0], ptr)
                if low.startswith("effects/") and key in self.g.objs and self.g.type_of(key) == "GameObject":
                    index.setdefault(low[len("effects/"):], (key, "Resources", path))
        # 2. the squadcorefx.ksp AssetBundle's own table, for names Resources does not hold
        for ab in self.g.all("AssetBundle"):
            if ab[0] not in self.bundle_files:
                continue
            for path, info in self.tt(ab)["m_Container"]:
                key = self.g.ptr(ab[0], info["asset"])
                if key in self.g.objs and self.g.type_of(key) == "GameObject":
                    leaf = os.path.splitext(path.lower().rsplit("/", 1)[-1])[0]
                    index.setdefault(leaf, (key, BUNDLE, path))
        return index

    def renderer(self, key, name, missing):
        data = self.tt(key)
        materials = []
        for ptr in data.get("m_Materials", []):
            mk = self.g.ptr(key[0], ptr)
            if mk is None:
                materials.append(None)
                continue
            try:
                before = len(self.exporter.missing)
                rel = self.exporter.material(mk, "fx")
                for m in self.exporter.missing[before:]:
                    missing.append({"prefab": name, "what": m["what"], "reason": m["reason"]})
                materials.append(rel)
            except Exception as e:  # noqa: BLE001
                materials.append(None)
                missing.append({"prefab": name, "what": "material %s:%d" % mk, "reason": "%s: %s" % (type(e).__name__, e)})
            if materials[-1] is None:
                missing.append({"prefab": name, "what": "material %s:%d" % mk, "reason": "not exported"})
        out = {"origin": self.origin(key), "materials": materials, "data": jsonable(data)}
        mesh = self.g.ptr(key[0], data["m_Mesh"]) if data.get("m_Mesh") else None
        if mesh is not None and int(data.get("m_RenderMode", 0)) == 4:   # ParticleSystemRenderMode.Mesh
            try:
                out["mesh"] = self.exporter.mesh(mesh, "fx")
            except Exception as e:  # noqa: BLE001
                out["mesh"] = None
                missing.append({"prefab": name, "what": "mesh %s:%d" % mesh, "reason": "%s: %s" % (type(e).__name__, e)})
        return out

    def script(self, key, name, missing):
        cls = self.g.mb_class(key)
        try:
            return {"class": cls, "origin": self.origin(key), "data": jsonable(self.g.mb_fields(key, cls))}
        except Exception as e:  # noqa: BLE001
            missing.append({"prefab": name, "what": "script " + cls, "reason": "%s: %s" % (type(e).__name__, e)})
            return {"class": cls, "origin": self.origin(key), "data": None}

    def provenance(self):
        """sha256 of the asset files the output came from."""
        used = set(self.used) | set(self.exporter.used_sources)
        out = {}
        for d, _, files in os.walk(self.game_root):
            for f in files:
                if f in used or f.lower() == BUNDLE:
                    path = os.path.join(d, f)
                    out[os.path.relpath(path, self.game_root).replace("\\", "/")] = self.sha256_file(path)
        return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root (decompiled/KSP-dev)")
    ap.add_argument("--out", required=True, help="extraction root (ue5/GameAssets); written under <out>/fx")
    ap.add_argument("--cfg", help="part cfg root (default <game>/GameData)")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    args = ap.parse_args(argv)
    if not os.path.isdir(os.path.join(args.game, "KSP_x64_Data")):
        sys.exit("no KSP_x64_Data under " + args.game)
    names = needed_names(args.cfg or os.path.join(args.game, "GameData"))
    if not names:
        sys.exit("no fx_* lines or PREFAB_* effects found in the part cfgs")
    out_dir = os.path.join(args.out, "fx")
    os.makedirs(out_dir, exist_ok=True)
    source = UnitySource(args.game, out_dir, args.lib)
    doc = extract(source, names)
    doc["unityVersion"] = source.unity_version
    doc["files"] = [source.exporter.entries[k] for k in sorted(source.exporter.entries)]
    doc["sourceFiles"] = source.provenance()
    path = write(doc, out_dir)
    print("%s: %d of %d prefabs, %d material / texture / mesh files" % (path, len(doc["prefabs"]), len(names), len(doc["files"])))
    if doc["missing"]:
        print("NOT FOUND OR NOT READ (%d):" % len(doc["missing"]))
        for m in doc["missing"]:
            print("  %s: %s: %s" % (m["prefab"], m["what"], m["reason"]))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
