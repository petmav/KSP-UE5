#!/usr/bin/env python
"""Extracts the tutorials' instructors (WP-UE-57) from the user's own game copy: models, textures, animations, camera and lights.

    python -I ue5/Tools/extract_instructor_models.py --game "<vanilla game>" --lib <repo>/harness/lib --out <repo>/ue5/GameAssets

The instructors are prefabs with a KerbalInstructor component (Instructor_Gene, Instructor_Wernher; KerbalInstructor.cs,
TutorialScenario.cs: instructorPrefabName). Each has its own camera (a portrait studio: backdrop, two directional lights) that draws into a
texture the window shows. Written below <out>/instructors/, which is gitignored, in the formats of extract_eva_models.py so that the
kerbals' reader loads them:

  models.json              the prefabs
  parts/<prefab>.json      object tree, renderers with bones, clips of the Animation component; "studio": camera and lights
  clips.json, clips.bin    every AnimationClip of the prefabs
  meshes/ materials/ textures/
  manifest.json            sha256 and origin of every file

and below <out>/training the lists' banners and the lessons' pictures (with a manifest.json of their own).
"""
import argparse
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

from extract_eva_models import Clips, Kerbal, Missing, dump, export_skin, vec  # noqa: E402

CATEGORY = "instructors"
# the pictures of the lists and the lessons that are files or textures of the game (read at run time from the game folder where it has them;
# these copies serve a folder that has empty stand-ins, as the repository's mirror)
PICTURE_FOLDERS = ("saves/training/banners", "saves/scenarios/banners", "GameData/Squad/Tutorials")
PICTURE_TEXTURES = ("ManeuverNode_vectors",)
NAMES = ("Instructor_Gene", "Instructor_Wernher")
ZERO_FX = {v: 0.0 for v in ("linFXMinPower", "linFXMaxPower", "rotFXMinPower", "rotFXMaxPower")}


class Instructor(Kerbal):
    def __init__(self, g, ex, key, mb, clips, skin):
        self.g, self.ex, self.clips, self.skin = g, ex, clips, skin
        self.mb_key, self.mb = key, mb
        self.root = g.ptr(key[0], mb["m_GameObject"])
        self.name = g.tt(self.root)["m_Name"]
        self.missing = []
        self.nodes, self.order, self.of_component = {}, [], {}
        self._walk(self.root, -1, "")

    def studio(self):
        """The camera the portrait is drawn with and the lights of the prefab."""
        camera, lights = None, []
        cam_key = self.g.ptr(self.mb_key[0], self.mb["instructorCamera"])
        for index, node in enumerate(self.order):
            for n, k in self.g.components(node["go"]):
                if n == "Camera" and k == cam_key:
                    t = self.g.tt(k)
                    camera = {"node": index, "verticalFov": float(t["field of view"]), "near": float(t["near clip plane"]),
                              "far": float(t["far clip plane"]), "background": [float(t["m_BackGroundColor"][c]) for c in "rgba"],
                              "origin": {"file": k[0], "pathID": k[1]}}
                elif n == "Light":
                    t = self.g.tt(k)
                    lights.append({"node": index, "name": node["name"], "type": int(t["m_Type"]), "color": vec(t["m_Color"], "rgba"),
                                   "intensity": float(t["m_Intensity"]), "enabled": bool(t["m_Enabled"]), "origin": {"file": k[0], "pathID": k[1]}})
        if camera is None:
            raise Missing("%s: the instructor camera is not in the object tree" % self.name)
        return {"camera": camera, "lights": lights}

    def describe_instructor(self):
        # the clips are those of KerbalInstructor's anim_* fields, which Start adds to the Animation component (CharacterAnimationUtil); the
        # prefab's own list has the idle clip alone
        clips = {}
        for field in sorted(f for f in self.mb if f.startswith("anim_")):
            c = self.g.ptr(self.mb_key[0], self.mb[field]["clip"])
            if c is None:
                continue
            try:
                clips[self.g.tt(c)["m_Name"]] = self.clips.add(c)
            except Missing as e:
                self.missing.append("clip %s: %s" % (field, e))
        # the clips' paths count from the object that carries the Animation component
        roots = [i for i, node in enumerate(self.order) if any(n == "Animation" for n, _ in self.g.components(node["go"]))]
        if len(roots) != 1:
            raise Missing("%s: %d Animation components" % (self.name, len(roots)))
        states = [{"animationName": name, "hasJpVariant": False, "layer": 0, "blendMode": 0, "mixing": [],
                   "wrapMode": self.clips.entries[number]["wrapMode"]} for name, number in sorted(clips.items())]
        return {
            "schema": "ksp-ue5-eva-part/1", "part": self.name, "origin": {"file": self.mb_key[0], "pathID": self.mb_key[1], "name": self.name},
            "nodes": [{k: n[k] for k in ("name", "parent", "active", "tag", "position", "rotation", "scale")} for n in self.order],
            "renderers": self.renderers(), "tracks": [], "lights": [], "roles": {}, "clips": clips, "states": states, "syncLayers": [],
            "chutes": [], "fx": {"groups": {}, "values": ZERO_FX, "objects": {}, "prefab": self.name},
            "animationRoot": roots[0], "studio": self.studio(),
        }


def pictures(g, game_root, out):
    """Copies and textures below <out>/training, with their origin and sha256; -> (entries, missing)."""
    from ksp_unity import sha256_bytes
    entries, missing = [], []

    def put(rel, data, origin):
        path = os.path.join(out, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        entries.append({"path": rel, "origin": origin, "bytes": len(data), "sha256": sha256_bytes(data)})

    for folder in PICTURE_FOLDERS:
        source = os.path.join(game_root, folder)
        for name in sorted(os.listdir(source)):
            if name.lower().endswith(".png"):
                with open(os.path.join(source, name), "rb") as f:
                    put(folder + "/" + name, f.read(), folder + "/" + name)
    for wanted in PICTURE_TEXTURES:
        keys = [k for k in g.all("Texture2D") if g.name_of(k) == wanted]
        if not keys:
            missing.append("texture %s: not in the game" % wanted)
            continue
        import io
        buffer = io.BytesIO()
        g.objs[keys[0]].read().image.save(buffer, "PNG")
        put("images/%s.png" % wanted, buffer.getvalue(), "%s:%d" % keys[0])
    return entries, missing


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the unmodded game copy (read only)")
    ap.add_argument("--out", required=True, help="the extraction root (ue5/GameAssets); written below <out>/instructors")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    from ksp_unity import Game, UNITY_VERSION, sha256_bytes, sha256_file
    from extract_game_assets import Exporter
    t0 = time.time()
    out = os.path.join(os.path.abspath(a.out), "instructors")
    g = Game(a.game, a.lib)
    ex = Exporter(g, out)
    found = {}
    for key in g.all("MonoBehaviour"):
        try:
            t = g.tt(key)
        except Exception:  # classes whose type tree cannot be generated are not KerbalInstructor
            continue
        if "CharacterName" not in t or "anim_idle" not in t:
            continue
        go = g.ptr(key[0], t["m_GameObject"])
        name = g.tt(go)["m_Name"]
        if name in NAMES:
            found.setdefault(name, (key, t))
    skins, clips, parts, missing = {}, Clips(g), {}, []
    for name in NAMES:
        if name not in found:
            missing.append("%s: no such prefab" % name)
            continue
        try:
            one = Instructor(g, ex, found[name][0], found[name][1], clips, lambda m: export_skin(ex, m, skins))
            doc = one.describe_instructor()
            parts[name] = doc
            missing += ["%s: %s" % (name, m) for m in one.missing]
        except Missing as e:
            missing.append("%s: %s" % (name, e))
    for m in ex.missing:
        missing.append("%s: %s" % (m["what"], m["reason"]))
    source = next(iter(found.values()))[0]
    blob = bytes(clips.blob)
    clip_key = next(iter(clips.index), source)
    ex.emit("clips.bin", blob, "animation-binary", CATEGORY, clip_key, {"clips": len(clips.entries)})
    paths = sorted(clips.paths, key=clips.paths.get)
    ex.emit("clips.json", dump({"schema": "ksp-ue5-eva-clips/1", "binary": "clips.bin", "binarySha256": sha256_bytes(blob), "paths": paths,
                                "clips": clips.entries}), "animation-description", CATEGORY, clip_key)
    for name, doc in parts.items():
        ex.emit("parts/%s.json" % name, dump(doc), "description", CATEGORY, source)
    ex.emit("models.json", dump({"schema": "ksp-ue5-eva-models/1", "about": "ue5/Tools/extract_instructor_models.py",
                                 "parts": {n: "parts/%s.json" % n for n in parts}, "combos": [], "missing": missing}), "description", CATEGORY, source)
    ex.emit("particles.json", dump({"schema": "ksp-ue5-fx/1", "tool": "ue5/Tools/extract_instructor_models.py", "requested": [], "prefabs": {},
                                    "missing": []}), "description", CATEGORY, source)
    training = os.path.join(os.path.abspath(a.out), "training")
    picture_files, gone = pictures(g, a.game, training)
    missing += gone
    with open(os.path.join(training, "manifest.json"), "wb") as f:
        f.write(dump({"schema": "ksp-ue5-training-pictures/1", "tool": "ue5/Tools/extract_instructor_models.py", "files": picture_files}))
    sources = {f: sha256_file(os.path.join(g.data_dir, f)) for f in sorted(ex.used_sources) if os.path.isfile(os.path.join(g.data_dir, f))}
    with open(os.path.join(out, "manifest.json"), "wb") as f:
        f.write(dump({"schema": "ksp-ue5-instructors-manifest/1", "tool": "ue5/Tools/extract_instructor_models.py", "unityVersion": UNITY_VERSION,
                      "sourceFiles": sources, "files": [ex.entries[k] for k in sorted(ex.entries)], "missing": sorted(missing)}))
    print("%s: %d files, %d clips, %d missing, %.1f s" % (out, len(ex.entries), len(clips.entries), len(missing), time.time() - t0))
    for m in missing:
        print("MISSING " + m)
    return 0


if __name__ == "__main__":
    sys.exit(main())
