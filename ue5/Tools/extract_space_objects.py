#!/usr/bin/env python3
"""WP-UE-61: what the shell needs to draw asteroids and comets, from the player's own game into the extraction root:
space_objects/prefabs.cfg (core's tools/wp38e/extract_space_object_prefabs.py, run as it is) and space_objects/textures.json with the
textures that file's materials name. Origin: <game>/KSP_x64_Data/resources.assets. Nothing of it is committed.

  python -I extract_space_objects.py --game <game copy> --out <ue5/GameAssets> --lib <harness/lib>
"""
import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from extract_scatter import Adding  # noqa: E402
from ksp_unity import Game, find_lib_dir  # noqa: E402

PREFABS = os.path.join(HERE, "..", "..", "core", "tools", "wp38e", "extract_space_object_prefabs.py")


def material_textures(cfg_path):
    """The names after "texture = <property>," in the MATERIAL nodes of prefabs.cfg."""
    names = set()
    with open(cfg_path, encoding="utf-8") as f:
        for line in f:
            key, _, value = line.strip().partition("=")
            if key.strip() == "texture":
                names.add(value.split(",")[1].strip())
    return sorted(names)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--out", required=True, help="extraction root (ue5/GameAssets)")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    lib = find_lib_dir(a.game, a.lib)
    subprocess.run([sys.executable, "-I", PREFABS, a.game, lib, a.out], check=True)
    out = os.path.join(a.out, "space_objects")
    ex = Adding(Game(a.game, lib), out)
    textures = {}
    for name in material_textures(os.path.join(out, "prefabs.cfg")):
        hits = ex.g.all("Texture2D", name)
        if not hits:
            raise SystemExit("texture %s: not in this game copy" % name)
        # several copies of one name hold the same picture: the first by file and path id
        textures[name] = ex.texture(sorted(hits)[0], "space_objects")
    with open(os.path.join(out, "textures.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"textures": textures, "missing": ex.missing}, f, indent=1, sort_keys=True)
        f.write("\n")
    print("%d textures, %d missing" % (len(textures), len(ex.missing)))


if __name__ == "__main__":
    main()
