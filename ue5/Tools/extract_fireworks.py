#!/usr/bin/env python
"""WP-UE-72: the particle prefabs of the fireworks (KSP.FX.Fireworks) and the shell they leave the launcher as, from the game's Unity data.

    <harness>/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_fireworks.py --game "<clean KSP 1.12.5>" --lib <harness/lib> --out ue5/GameAssets

Written below <out>/fx:
    fireworks.json            every "Effects/Fireworks/<name>" prefab a FIREWORKFX_DEFINITION names, in the schema of particles.json, and
                              under "fireworks" what FireworkFXComponent holds of it (its lists, as object paths), the sub-emitters and
                              the noise (modules the particle schema does not carry); under "shell" the prefab "FireworkShell": its
                              mesh, material, dopplerIntensity and AudioSource
with their materials and textures as extract_fx_particles.py writes them. Nothing is invented: what is missing is listed and printed.
The output is game content (gitignored).
"""
import argparse
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

from extract_fx_particles import SCHEMA, Missing, UnitySource, jsonable, walk  # noqa: E402

DEFINITIONS = os.path.join("GameData", "Squad", "Resources", "FireworkFXDefinitions.cfg")
LISTS = ("trailMainColorParticles", "burstMainColorParticles", "burstColor3Particles", "burstSpreadParticles", "burstDurationParticles",
         "burstFlareSizeParticles")
AUDIO = ("m_Volume", "MinDistance", "MaxDistance", "DopplerLevel", "rolloffMode", "rolloffCustomCurve")


def audio_of(source, go_key):
    for kind, key in source.components(go_key):
        if kind == "AudioSource":
            data = source.tt(key)
            return dict({"origin": source.origin(key)}, **{k: jsonable(data[k]) for k in AUDIO if k in data})
    return None


def component_of(source, key):
    """The walked object's ParticleSystem path id -> what FireworkFXComponent and the particle system hold besides the schema."""
    g = source.g

    def system_id(ptr_value):
        target = g.ptr(key[0], ptr_value)
        return target[1] if target else None

    for kind, comp in source.components(key):
        if kind == "MonoBehaviour" and g.mb_class(comp).endswith("FireworkFXComponent"):
            f = g.mb_fields(comp)
            return {"lists": {n: [system_id(p) for p in f.get(n, [])] for n in LISTS},
                    "initialRotation": [float(f["initialRotation"][a]) for a in "xyzw"],
                    "maxAmountOfCrackleInstances": int(f["maxAmountOfCrackleInstances"])}
    return None


def extras(source, key, objects):
    paths = {o["particleSystem"]["origin"]["pathID"]: o["path"] for o in objects if o["particleSystem"]}
    component = component_of(source, key)
    if component is None:
        raise Missing("no FireworkFXComponent")
    component["lists"] = {n: [paths[i] for i in ids if i in paths] for n, ids in component["lists"].items()}
    subs, noise = {}, {}
    for o in objects:
        if not o["particleSystem"]:
            continue
        data = o["particleSystem"]["data"]
        if data["SubModule"]["enabled"]:
            entries = [{"path": paths[e["emitter"]["m_PathID"]], "type": int(e["type"]), "probability": float(e["emitProbability"])}
                       for e in data["SubModule"]["subEmitters"] if e["emitter"]["m_PathID"] in paths]
            if entries:
                subs[o["path"]] = entries
        n = data["NoiseModule"]
        if n["enabled"]:
            noise[o["path"]] = {"strength": float(n["strength"]["scalar"]), "frequency": float(n["frequency"])}
    component.update({"subEmitters": subs, "noise": noise, "audio": audio_of(source, key)})
    return component


def shell_of(source, missing):
    g = source.g
    for key in g.all("MonoBehaviour"):
        if not g.mb_class(key).endswith("Fireworks.FireworkFX"):
            continue
        f = g.mb_fields(key)
        go = g.ptr(key[0], f["m_GameObject"])
        out = {"origin": source.origin(go), "dopplerIntensity": float(f["dopplerIntensity"]), "audio": audio_of(source, go),
               "mesh": None, "material": None}
        for child in source.children(go):
            components = dict(source.components(child))
            mesh_filter, renderer = components.get("MeshFilter"), components.get("MeshRenderer")
            if mesh_filter is None or renderer is None:
                continue
            t = source.tt(components["Transform"])
            out["position"] = [float(t["m_LocalPosition"][a]) for a in "xyz"]
            out["rotation"] = [float(t["m_LocalRotation"][a]) for a in "xyzw"]
            out["scale"] = [float(t["m_LocalScale"][a]) for a in "xyz"]
            try:
                mesh = g.ptr(mesh_filter[0], source.tt(mesh_filter)["m_Mesh"])
                material = g.ptr(renderer[0], source.tt(renderer)["m_Materials"][0])
                out["mesh"] = source.exporter.mesh(mesh, "fx")
                out["material"] = source.exporter.material(material, "fx")
            except Exception as e:  # noqa: BLE001
                missing.append({"prefab": "FireworkShell", "what": "mesh or material", "reason": "%s: %s" % (type(e).__name__, e)})
        return out
    missing.append({"prefab": "FireworkShell", "what": "the prefab", "reason": "no FireworkFX object"})
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--lib")
    args = ap.parse_args(argv)
    out_dir = os.path.join(args.out, "fx")
    os.makedirs(out_dir, exist_ok=True)
    source = UnitySource(args.game, out_dir, args.lib)
    definitions = os.path.join(args.game, DEFINITIONS)
    with open(definitions, encoding="utf-8-sig") as h:
        names = sorted(set(re.findall(r"^\s*prefabName\s*=\s*(\S+)", h.read(), re.MULTILINE)))
    index = source.prefab_index()
    missing, prefabs, fireworks = [], {}, {}
    for name in names:
        hit = index.get("fireworks/" + name.lower())
        if hit is None:
            missing.append({"prefab": name, "what": "the prefab", "reason": "not under Resources Effects/Fireworks/"})
            continue
        key, route, container = hit
        objects = []
        try:
            walk(source, key, "", True, True, objects, missing, name)
            fireworks[name] = extras(source, key, objects)
        except Missing as e:
            missing.append({"prefab": name, "what": "the object tree", "reason": str(e)})
            continue
        canonical = json.dumps(objects, sort_keys=True).encode("utf-8")
        prefabs[name] = {"origin": dict(source.origin(key), route=route, containerPath=container), "sha256": hashlib.sha256(canonical).hexdigest(),
                         "requestedBy": ["GameData/Squad/Resources/FireworkFXDefinitions.cfg"], "objects": objects}
    shell = shell_of(source, missing)
    doc = {"schema": SCHEMA, "tool": "ue5/Tools/extract_fireworks.py", "requested": names, "prefabs": prefabs, "fireworks": fireworks,
           "shell": shell, "definitionsSha256": source.sha256_file(definitions), "missing": missing, "unityVersion": source.unity_version,
           "files": [source.exporter.entries[k] for k in sorted(source.exporter.entries)], "sourceFiles": source.provenance()}
    with open(os.path.join(out_dir, "fireworks.json"), "w", encoding="utf-8", newline="\n") as h:
        json.dump(doc, h, indent=1, sort_keys=True, allow_nan=False)
        h.write("\n")
    print("prefabs", len(prefabs), "of", len(names), "shell mesh", shell and shell["mesh"], "missing", len(missing))
    for m in missing[:8]:
        print("  missing:", m)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
