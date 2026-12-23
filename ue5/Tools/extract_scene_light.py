"""WP-UE-11e: the light values the game keeps in its scene files, into <out>/scene_light.json (ue5/GameAssets, gitignored).

Read from (build index = GameScenes, BuildSettings.scenes):
  level<n>  RenderSettings.m_AmbientSkyColor    what RenderSettings.ambientLight is when scene n has loaded
  level9 (PSystemSpawn.unity, kept across scenes):
    "FX"       DynamicAmbientLight  vacuumAmbientColor, defaultAmbientColor, disableDynamicAmbient
    "SunLight" Sun                  fadeStart, fadeEnd, useLocalSpaceSunLight
    "SunLight" Light                m_Color, m_Intensity, m_Shadows.m_Strength
Gamma-space values, as the game's shaders use them. Core takes them through kspcore_light.h; no copy of them is committed.

    harness\\tools-cache\\venv\\Scripts\\python.exe -I ue5\\Tools\\extract_scene_light.py --game <game copy> --out ue5\\GameAssets
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ksp_unity import Game, sha256_file  # noqa: E402

SCENES = 9  # GameScenes 0..8


def rgb(c):
    return [c["r"], c["g"], c["b"]]


def one_component(game, level, class_name):
    hits = []
    for key in game.all("MonoBehaviour", file=level):
        if game.mb_class(key) == class_name:
            hits.append(key)
    if len(hits) != 1:
        raise SystemExit("%s: %d %s" % (level, len(hits), class_name))
    return hits[0]


def extract(game):
    out = {"version": 1, "files": {}, "scenes": {}}

    def file_of(name):
        out["files"].setdefault(name, sha256_file(os.path.join(game.data_dir, name)))
        return name

    for index in range(SCENES):
        level = file_of("level%d" % index)
        key = game.first("RenderSettings", file=level)
        d = game.tt(key)
        out["scenes"][str(index)] = {"ambient": rgb(d["m_AmbientSkyColor"]), "ambientMode": d["m_AmbientMode"],
                                     "origin": "%s RenderSettings %d m_AmbientSkyColor" % (level, key[1])}

    level = file_of("level9")
    key = one_component(game, level, "DynamicAmbientLight")
    d = game.mb_fields(key)
    out["dynamicAmbientLight"] = {"vacuumAmbientColor": rgb(d["vacuumAmbientColor"]),
                                  "defaultAmbientColor": rgb(d["defaultAmbientColor"]),
                                  "disableDynamicAmbient": bool(d["disableDynamicAmbient"]),
                                  "origin": "%s MonoBehaviour %d DynamicAmbientLight" % (level, key[1])}

    key = one_component(game, level, "Sun")
    d = game.mb_fields(key)
    game_object = game.ptr(level, d["m_GameObject"])
    lights = [k for n, k in game.components(game_object) if n == "Light"]
    if len(lights) != 1:
        raise SystemExit("the Sun has %d lights" % len(lights))
    light = game.tt(lights[0])
    out["sun"] = {"colour": rgb(light["m_Color"]), "intensity": light["m_Intensity"],
                  "shadowStrength": light["m_Shadows"]["m_Strength"], "fadeStart": d["fadeStart"], "fadeEnd": d["fadeEnd"],
                  "useLocalSpaceSunLight": bool(d["useLocalSpaceSunLight"]),
                  "origin": "%s MonoBehaviour %d Sun, Light %d on the same GameObject" % (level, key[1], lights[0][1])}
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="game copy root (read only)")
    ap.add_argument("--out", required=True, help="output directory (ue5/GameAssets); only scene_light.json is written")
    ap.add_argument("--lib", help="harness/lib (default: found beside the game copy)")
    args = ap.parse_args()
    data = extract(Game(args.game, args.lib))
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(args.out, "scene_light.json")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=1)
        f.write("\n")
    print("wrote", path)


if __name__ == "__main__":
    main()
