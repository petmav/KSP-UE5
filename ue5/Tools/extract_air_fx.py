#!/usr/bin/env python
"""WP-UE-65: the particle objects of the engines' ground effect, the flame texture and the airspeed noise, from the game's Unity data.

    <harness>/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_air_fx.py --game "<clean KSP 1.12.5>" --lib <harness/lib> --out ue5/GameAssets

Written below <out>/fx:
    air.json                  the prefabs "SurfaceFX" and "WaterFX" (SurfaceFX.cs; the objects of the SurfaceFX MonoBehaviours) and
                              "PadFX_<pathID>" for every PadFXReceiver (LaunchPadFX.cs), in the schema of particles.json
    air/flame.png             FXCamera.texture ("standard"), bottom row first like the other extracted textures
    air/reentry_burn.wav|ogg  the clip of the AudioSource airspeedNoise
with their materials and textures as extract_fx_particles.py writes them. Nothing is invented: what is missing is listed and printed.
The output is game content (gitignored).
"""
import argparse
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

from extract_fx_particles import SCHEMA, Missing, UnitySource, walk  # noqa: E402


def prefab(source, go_key, name, missing):
    objects = []
    try:
        walk(source, go_key, "", True, True, objects, missing, name)
    except Missing as e:
        missing.append({"prefab": name, "what": "the object tree", "reason": str(e)})
    canonical = json.dumps(objects, sort_keys=True).encode("utf-8")
    return {"origin": dict(source.origin(go_key), route="component"), "sha256": hashlib.sha256(canonical).hexdigest(),
            "requestedBy": ["ue5/Tools/extract_air_fx.py"], "objects": objects}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--lib")
    args = ap.parse_args(argv)
    out_dir = os.path.join(args.out, "fx")
    os.makedirs(os.path.join(out_dir, "air"), exist_ok=True)
    source = UnitySource(args.game, out_dir, args.lib)
    g = source.g
    missing, prefabs, pads, surfaces = [], {}, [], {}
    flame, noise = None, None
    for key in g.all("MonoBehaviour"):
        cls = g.mb_class(key)
        if cls not in ("SurfaceFX", "LaunchPadFX", "FXCamera", "AerodynamicsFX"):
            continue
        f = g.mb_fields(key)
        go = g.ptr(key[0], f["m_GameObject"])
        if cls == "SurfaceFX":
            name = g.name_of(go)
            prefabs[name] = prefab(source, go, name, missing)

            def object_of(field, key=key, f=f):
                system = g.ptr(key[0], f[field])
                return g.name_of(g.ptr(system[0], g.tt(system)["m_GameObject"]))

            surfaces[name] = {"cloud": object_of("srfCloud"), "dust": object_of("srfDust"), "wake": object_of("srfWake")}
        elif cls == "LaunchPadFX":
            name = "PadFX_%d" % go[1]
            prefabs[name] = prefab(source, go, name, missing)
            # LaunchPadFX.cs:56-59: LateUpdate switches the emission on whenever the pad is hit (the prefab has it off); the sha256
            # stays that of the extracted values
            for o in prefabs[name]["objects"]:
                if o.get("particleSystem"):
                    o["particleSystem"]["data"]["EmissionModule"]["enabled"] = True
            systems = [g.ptr(key[0], p) for p in f["ps"]]
            pads.append({"receiver": go[1], "prefab": name,
                         "systems": [g.name_of(g.ptr(s[0], g.tt(s)["m_GameObject"])) for s in systems if s]})
        elif cls == "FXCamera":
            tk = g.ptr(key[0], f["texture"])
            tex = g.objs[tk].read()
            path = os.path.join(out_dir, "air", "flame.png")
            tex.image.transpose(1).save(path)   # FLIP_TOP_BOTTOM: the bottom row first, as the other textures
            flame = {"file": "air/flame.png", "name": tex.m_Name, "origin": source.origin(tk)}
            source.used.add(tk[0])
        else:
            src = g.ptr(key[0], g.tt(("level7", f["airspeedNoise"]["m_PathID"]))["m_audioClip"])
            clip = g.objs[src].read()
            (_, data), = list(clip.samples.items())[:1]
            ext = "ogg" if data[:4] == b"OggS" else "wav"
            path = os.path.join(out_dir, "air", clip.m_Name + "." + ext)
            with open(path, "wb") as h:
                h.write(data)
            noise = {"file": "air/%s.%s" % (clip.m_Name, ext), "name": clip.m_Name, "origin": source.origin(src)}
            source.used.add(src[0])
    doc = {"schema": SCHEMA, "tool": "ue5/Tools/extract_air_fx.py", "requested": sorted(prefabs), "prefabs": prefabs, "surfaces": surfaces, "pads": pads,
           "flameTexture": flame, "airspeedNoise": noise, "missing": missing, "unityVersion": source.unity_version,
           "files": [source.exporter.entries[k] for k in sorted(source.exporter.entries)], "sourceFiles": source.provenance()}
    with open(os.path.join(out_dir, "air.json"), "w", encoding="utf-8", newline="\n") as h:
        json.dump(doc, h, indent=1, sort_keys=True, allow_nan=False)
        h.write("\n")
    for p, v in sorted(prefabs.items()):
        print(p, [(o["name"], bool(o["particleSystem"])) for o in v["objects"]][:8])
    print("pads", [(p["receiver"], p["systems"]) for p in pads])
    print("flame", flame and flame["name"], "noise", noise and noise["file"], "missing", len(missing))
    for m in missing[:8]:
        print("  missing:", m)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
