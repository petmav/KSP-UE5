#!/usr/bin/env python
"""Extracts the kerbals that sit inside (WP-UE-66) from the user's own game copy: models, textures, animations and InternalCamera's values.

    python -I ue5/Tools/extract_iva_kerbals.py --game "<vanilla game>" --lib <repo>/harness/lib --out <repo>/ue5/GameAssets

The IVA kerbals are the prefabs with a Kerbal component (kerbalMale, kerbalFemale, slimSuitIVAMale, slimSuitIVAFemale). Their Animator holds
Mecanim clips; the ones the cockpit view plays are turned into the key curves of extract_eva_models.py's format, so that the kerbals' reader
loads them. Which clips: the controller KerbalIVAExpression - "Base Layer" state "Idle HelmetLess" / "Idle Helmet" (a blend tree over
IdleFloat, kerbalExpressionSystem.cs) and "HeadLayer" at Expression 0 (head_rotation_idleSwing); the face's expressions are not taken.
Written below <out>/iva, which is gitignored:

  models.json              the prefabs
  parts/<prefab>.json      object tree, renderers with bones, clips; <prefab>_veteran: the same with the veterans' suit texture
  clips.json, clips.bin, meshes/ materials/ textures/
  iva.json                 InternalCamera's serialized values, each prefab's eye transform, the idle clips in the blend tree's order
  manifest.json            sha256 and origin of every file
"""
import argparse
import json
import os
import struct
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

from extract_eva_models import CATEGORY, Clips, Kerbal, Missing, dump, export_skin, vec  # noqa: E402,F401

PREFABS = ("kerbalMale", "kerbalFemale", "slimSuitIVAMale", "slimSuitIVAFemale")
HEAD_CLIP = "head_rotation_idleSwing"
ZERO_FX = {v: 0.0 for v in ("linFXMinPower", "linFXMaxPower", "rotFXMinPower", "rotFXMaxPower")}
# the transform bindings of a generic clip: attribute -> (curve kind of clips.bin, numbers per key); extract_eva_models.CURVES
ATTRIBUTES = {1: ("m_PositionCurves", 3), 2: ("m_RotationCurves", 4), 3: ("m_ScaleCurves", 3)}
STATES = {"idle": (0, 3), "idleHelmet": (0, 1)}   # (state machine, state) of the controller


def as_float(word):
    return struct.unpack("<f", struct.pack("<I", word))[0]


def streamed_keys(words):
    """StreamedClip: frames of (time, count, count x (curve, c0, c1, c2, c3)); -> curve -> [(time, c)]."""
    out, at = {}, 0
    while at < len(words):
        time_, count = as_float(words[at]), words[at + 1]
        at += 2
        for _ in range(count):
            out.setdefault(words[at], []).append((time_, [as_float(w) for w in words[at + 1:at + 5]]))
            at += 5
    return out


def muscle_curves(t):
    """The clip's curves as float tracks in binding order: each a list of (time, value, inSlope, outSlope)."""
    muscle = t["m_MuscleClip"]
    data = muscle["m_Clip"]["data"]
    start, stop = float(muscle["m_StartTime"]), float(muscle["m_StopTime"])
    length = max(stop - start, 0.0)
    streamed = data["m_StreamedClip"]
    tracks = []
    frames = streamed_keys(streamed["data"])
    for curve in range(int(streamed["curveCount"])):
        keys, slope_in = [], 0.0
        steps = [k for k in frames.get(curve, ()) if k[0] < 1e30]
        for i, (when, c) in enumerate(steps):
            when_ = 0.0 if when < -1e30 else when - start
            if i + 1 < len(steps):
                dt = steps[i + 1][0] - (start if when < -1e30 else when)
                slope_next = (3.0 * c[0] * dt + 2.0 * c[1]) * dt + c[2]
            else:
                slope_next = 0.0
            # the first frame (time -inf) holds the value before the clip; the frame at its start replaces it
            if keys and abs(keys[-1][0] - when_) < 1e-6:
                keys.pop()
            keys.append((when_, c[3], slope_in, c[2]))
            slope_in = slope_next
        tracks.append(keys)
    dense = data["m_DenseClip"]
    count, frame_count = int(dense["m_CurveCount"]), int(dense["m_FrameCount"])
    rate, begin = float(dense["m_SampleRate"]), float(dense["m_BeginTime"])
    samples = dense["m_SampleArray"]
    for curve in range(count):
        values = [samples[f * count + curve] for f in range(frame_count)]
        keys = []
        for f, v in enumerate(values):
            before = (v - values[f - 1]) * rate if f > 0 else 0.0
            after = (values[f + 1] - v) * rate if f + 1 < frame_count else 0.0
            keys.append((begin + f / rate - start, v, before, after))
        tracks.append(keys)
    for v in data["m_ConstantClip"]["data"]:
        tracks.append([(0.0, v, 0.0, 0.0), (length, v, 0.0, 0.0)])
    return tracks, length, bool(muscle.get("m_LoopTime", False))


class IvaClips(Clips):
    """Clips of extract_eva_models.py, filled from Mecanim muscle clips; `paths`: CRC32 -> path below the animator's object."""

    def add_muscle(self, key, paths):
        if key in self.index:
            return self.index[key]
        t = self.g.tt(key)
        tracks, length, loop = muscle_curves(t)
        rows, floats, at, unknown = [], [], 0, 0
        for b in t["m_ClipBindingConstant"]["genericBindings"]:
            attribute, type_id = int(b["attribute"]), int(b["typeID"])
            transform = type_id == 4 and attribute in ATTRIBUTES
            width = ATTRIBUTES[attribute][1] if transform else (4 if type_id == 4 and attribute == 2 else 1 if type_id != 4 else 3)
            part = tracks[at:at + width]
            at += width
            if not transform or len(part) != width:
                continue
            path = paths.get(int(b["path"]))
            if path is None:
                unknown += 1
                continue
            times = sorted({k[0] for track in part for k in track})
            if not times:
                continue
            kind = 0 if attribute == 2 else 1 if attribute == 1 else 2
            rows.append((self.paths.setdefault(path, len(self.paths)), kind, len(floats), len(times)))
            for when in times:
                keys = [sample(track, when) for track in part]
                floats.append(when)
                for value_slope in range(3):
                    floats.extend(k[value_slope] for k in keys)
        if at != len(tracks):
            raise Missing("clip %s: %d bindings take %d of %d curves" % (t["m_Name"], len(t["m_ClipBindingConstant"]["genericBindings"]), at, len(tracks)))
        table = len(self.blob)
        for r in rows:
            self.blob += struct.pack("<4I", *r)
        keys_at = len(self.blob)
        self.blob += struct.pack("<%df" % len(floats), *floats)
        self.index[key] = len(self.entries)
        self.entries.append({"name": t["m_Name"], "origin": {"file": key[0], "pathID": key[1]}, "length": length,
                             "sampleRate": float(t["m_SampleRate"]), "wrapMode": 2 if loop else 8, "curveCount": len(rows),
                             "tableOffset": table, "keysOffset": keys_at, "keyFloats": len(floats), "unknownPaths": unknown})
        return self.index[key]


def sample(track, when):
    """(value, inSlope, outSlope) of a key track at a time: its key, or the Hermite curve between two."""
    previous = None
    for key in track:
        if abs(key[0] - when) < 1e-6:
            return key[1], key[2], key[3]
        if key[0] > when:
            break
        previous = key
    else:
        key = None
    if previous is None:
        return track[0][1], 0.0, 0.0
    if key is None:
        return previous[1], 0.0, 0.0
    dt = key[0] - previous[0]
    s = (when - previous[0]) / dt
    m0, m1 = previous[3] * dt, key[2] * dt
    p0, p1 = previous[1], key[1]
    value = (2 * s ** 3 - 3 * s ** 2 + 1) * p0 + (s ** 3 - 2 * s ** 2 + s) * m0 + (-2 * s ** 3 + 3 * s ** 2) * p1 + (s ** 3 - s ** 2) * m1
    slope = ((6 * s ** 2 - 6 * s) * (p0 - p1) + (3 * s ** 2 - 4 * s + 1) * m0 + (3 * s ** 2 - 2 * s) * m1) / dt
    return value, slope, slope


class IvaKerbal(Kerbal):
    def __init__(self, g, ex, key, mb, clips, skin):
        self.g, self.ex, self.clips, self.skin = g, ex, clips, skin
        self.mb_key, self.mb = key, mb
        self.root = g.ptr(key[0], mb["m_GameObject"])
        self.name = g.tt(self.root)["m_Name"]
        self.missing = []
        self.nodes, self.order, self.of_component = {}, [], {}
        self._walk(self.root, -1, "")

    def controller(self):
        animators = [k for n, k in self.g.components(self.root) if n == "Animator"]
        if len(animators) != 1:
            raise Missing("%s: %d Animator components" % (self.name, len(animators)))
        found = self.g.ptr(animators[0][0], self.g.tt(animators[0])["m_Controller"])
        if found is None:
            raise Missing("%s: no animator controller" % self.name)
        return found

    def state_clips(self, controller, machine, state):
        """The clips of a state's blend tree, in the order of its thresholds."""
        c = self.g.tt(controller)
        tree = c["m_Controller"]["m_StateMachineArray"][machine]["data"]["m_StateConstantArray"][state]["data"]
        out = []
        for node in tree["m_BlendTreeConstantArray"][0]["data"]["m_NodeArray"]:
            number = node["data"]["m_ClipID"]
            if number != 0xffffffff:
                out.append(self.g.ptr(controller[0], c["m_AnimationClips"][number]))
        return out

    def describe_iva(self):
        controller = self.controller()
        paths = {zlib.crc32(n["path"].encode("utf-8")): n["path"] for n in self.order[1:]}
        paths[0] = ""
        clips, lists = {}, {}
        for name, (machine, state) in STATES.items():
            lists[name] = []
            for key in self.state_clips(controller, machine, state):
                number = self.clips.add_muscle(key, paths)
                clip = self.clips.entries[number]["name"]
                clips[clip] = number
                lists[name].append(clip)
        head = [self.g.ptr(controller[0], p) for p in self.g.tt(controller)["m_AnimationClips"]]
        head = [k for k in head if k is not None and self.g.tt(k)["m_Name"] == HEAD_CLIP]
        if not head:
            raise Missing("%s: no clip %s" % (self.name, HEAD_CLIP))
        clips[HEAD_CLIP] = self.clips.add_muscle(head[0], paths)
        states = [{"animationName": name, "hasJpVariant": False, "layer": 1 if name == HEAD_CLIP else 0, "blendMode": 0, "mixing": [],
                   "wrapMode": 2 if name == HEAD_CLIP or i == 0 else 8}
                  for name, i in [(n, lists["idle"].index(n) if n in lists["idle"] else
                                   lists["idleHelmet"].index(n) if n in lists["idleHelmet"] else 0) for n in sorted(clips)]]
        roles = {}
        for role in ("headTransform", "helmetTransform"):
            roles[role] = self.node(self.mb_key[0], self.mb[role], role)
        doc = {
            "schema": "ksp-ue5-eva-part/1", "part": self.name, "origin": {"file": self.mb_key[0], "pathID": self.mb_key[1], "name": self.name},
            "nodes": [{k: n[k] for k in ("name", "parent", "active", "tag", "position", "rotation", "scale")} for n in self.order],
            "renderers": self.renderers(), "tracks": [], "lights": [], "roles": roles, "clips": clips, "states": states, "syncLayers": [],
            "chutes": [], "fx": {"groups": {}, "values": ZERO_FX, "objects": {}, "prefab": self.name},
        }
        eye = self.node(self.mb_key[0], self.mb["eyeTransform"], "eyeTransform")
        info = {"eye": self.order[eye]["position"] if eye >= 0 else None, "idle": lists["idle"], "idleHelmet": lists["idleHelmet"],
                "head": HEAD_CLIP, "eyeParent": self.order[eye]["parent"] if eye >= 0 else None}
        return doc, info

    def veteran(self, doc):
        """The same prefab with Kerbal.textureVeteran on its textureTargets (Kerbal.cs:191); None when it has no texture of its own."""
        g = self.g
        wanted = g.ptr(self.mb_key[0], self.mb["textureVeteran"])
        standard = g.ptr(self.mb_key[0], self.mb["textureStandard"])
        if wanted is None or wanted == standard:
            return None
        texture = self.ex.texture(wanted, CATEGORY)
        targets = {g.ptr(self.mb_key[0], p) for p in self.mb["textureTargets"]}
        if texture is None or not targets:
            return None
        out = json.loads(json.dumps(doc))
        changed = 0
        for r in out["renderers"]:
            key = (r["origin"]["file"], r["origin"]["pathID"])
            if key not in targets or not r["materials"] or r["materials"][0] is None:
                continue
            with open(os.path.join(self.ex.out, r["materials"][0]), "rb") as f:
                material = json.loads(f.read().decode("utf-8"))
            material["textures"].setdefault("_MainTex", {"scale": [1.0, 1.0], "offset": [0.0, 0.0]})["texture"] = texture
            rel = r["materials"][0][:-5] + "_veteran.json"
            self.ex.emit(rel, dump(material), "material", CATEGORY, key)
            r["materials"][0] = rel
            changed += 1
        out["part"] = self.name + "_veteran"
        return out if changed else None


def camera_values(game_root, lib):
    """InternalCamera of the flight scene (level7): the serialized limits (the C# initializers are not what the game runs with)."""
    from ksp_unity import Game
    g = Game(game_root, lib)
    for key in g.all("MonoBehaviour"):
        if key[0] != "level7" or g.mb_class(key) != "InternalCamera":
            continue
        t = g.mb_fields(key, "InternalCamera")
        return {"origin": {"file": key[0], "pathID": key[1]},
                **{n: float(t[n]) for n in ("minZoom", "baseZoom", "maxZoom", "modZoom", "minPitch", "maxPitch", "maxRot", "initialZoom")
                   if n in t}}
    raise SystemExit("level7 has no InternalCamera")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the unmodded game copy (read only)")
    ap.add_argument("--out", required=True, help="the extraction root (ue5/GameAssets); written below <out>/iva")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    from ksp_unity import Game, UNITY_VERSION, sha256_bytes, sha256_file
    from extract_game_assets import Exporter
    t0 = time.time()
    out = os.path.join(os.path.abspath(a.out), "iva")
    g = Game(a.game, a.lib)
    ex = Exporter(g, out)
    found = {}
    for key in g.all("MonoBehaviour"):
        if key[0] != "sharedassets0.assets" or g.mb_class(key) != "Kerbal":
            continue
        t = g.mb_fields(key, "Kerbal")
        name = g.tt(g.ptr(key[0], t["m_GameObject"]))["m_Name"]
        if name in PREFABS:
            found[name] = (key, t)
    skins, clips, parts, info, missing = {}, IvaClips(g), {}, {}, []
    for name in PREFABS:
        if name not in found:
            missing.append("%s: no such prefab" % name)
            continue
        try:
            one = IvaKerbal(g, ex, found[name][0], found[name][1], clips, lambda m: export_skin(ex, m, skins))
            doc, info[name] = one.describe_iva()
            parts[name] = doc
            veteran = one.veteran(doc)
            if veteran is not None:
                parts[name + "_veteran"] = veteran
            missing += ["%s: %s" % (name, m) for m in one.missing]
        except Missing as e:
            missing.append("%s: %s" % (name, e))
    for m in ex.missing:
        missing.append("%s: %s" % (m["what"], m["reason"]))
    if not parts:
        raise SystemExit("no kerbal was read: " + "; ".join(missing))
    source = next(iter(found.values()))[0]
    blob = bytes(clips.blob)
    ex.emit("clips.bin", blob, "animation-binary", CATEGORY, source, {"clips": len(clips.entries)})
    paths = sorted(clips.paths, key=clips.paths.get)
    ex.emit("clips.json", dump({"schema": "ksp-ue5-eva-clips/1", "binary": "clips.bin", "binarySha256": sha256_bytes(blob), "paths": paths,
                                "clips": clips.entries}), "animation-description", CATEGORY, source)
    for name, doc in parts.items():
        ex.emit("parts/%s.json" % name, dump(doc), "description", CATEGORY, source)
    ex.emit("models.json", dump({"schema": "ksp-ue5-eva-models/1", "about": "ue5/Tools/extract_iva_kerbals.py",
                                 "parts": {n: "parts/%s.json" % n for n in parts}, "combos": [], "missing": missing}), "description", CATEGORY, source)
    ex.emit("particles.json", dump({"schema": "ksp-ue5-fx/1", "tool": "ue5/Tools/extract_iva_kerbals.py", "requested": [], "prefabs": {},
                                    "missing": []}), "description", CATEGORY, source)
    ex.emit("iva.json", dump({"schema": "ksp-ue5-iva/1", "camera": camera_values(a.game, a.lib), "kerbals": info}), "description", CATEGORY, source)
    sources = {f: sha256_file(os.path.join(g.data_dir, f)) for f in sorted(ex.used_sources) if os.path.isfile(os.path.join(g.data_dir, f))}
    with open(os.path.join(out, "manifest.json"), "wb") as f:
        f.write(dump({"schema": "ksp-ue5-iva-manifest/1", "tool": "ue5/Tools/extract_iva_kerbals.py", "unityVersion": UNITY_VERSION,
                      "sourceFiles": sources, "files": [ex.entries[k] for k in sorted(ex.entries)], "missing": sorted(missing)}))
    total = sum(e["bytes"] for e in ex.entries.values())
    print("%s: %d files, %.1f MB, %d clips, %d missing, %.1f s" % (out, len(ex.entries), total / 1e6, len(clips.entries), len(missing),
                                                                   time.time() - t0))
    for name, i in info.items():
        print("  %-18s eye %s clips idle %d helmet %d" % (name, i["eye"], len(i["idle"]), len(i["idleHelmet"])))
    for m in missing:
        print("MISSING " + m)
    return 0


if __name__ == "__main__":
    sys.exit(main())
