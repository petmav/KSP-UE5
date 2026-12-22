#!/usr/bin/env python3
"""WP-UE-11c: the serialized settings of the ocean PQS spheres (KerbinOcean, EveOcean, LaytheOcean; sharedassets9.assets).

Writes <out>/pqs/ocean_spheres.json, which core reads at run time (core/include/ksp/terrain/pqs_ocean.hpp). The game folder is only read.
The output is game data: it belongs into ue5/GameAssets (gitignored), not into the repository.

    harness/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_ocean_pqs.py --game <game copy> --out ue5/GameAssets
(in a worktree add --lib <main checkout>/harness/lib)"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ksp_unity import Game, find_lib_dir  # noqa: E402

FILE = "sharedassets9.assets"
OCEANS = {"KerbinOcean": "Kerbin", "EveOcean": "Eve", "LaytheOcean": "Laythe"}


def plain(fields):
    return {k: v for k, v in fields.items() if not isinstance(v, (dict, list)) and k not in ("m_Enabled", "m_Name")}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--out", required=True, help="extraction root (ue5/GameAssets)")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    g = Game(a.game, find_lib_dir(a.game, a.lib))
    oceans = {}
    for k in sorted(g.all("MonoBehaviour", file=FILE)):
        if g.mb_class(k) != "PQS":
            continue
        f = g.mb_fields(k, "PQS")
        go = g.ptr(k[0], f["m_GameObject"])
        name = g.tt(go)["m_Name"]
        if name not in OCEANS:
            continue
        mods = []
        stack = [(go, name)]
        while stack:
            o, path = stack.pop()
            for t, c in g.components(o):
                if t == "MonoBehaviour" and c != k:
                    cls = g.mb_class(c)
                    mods.append({"class": cls, "gameObject": path, "pathID": c[1], "fields": plain(g.mb_fields(c, cls))})
            stack += [(ch, path + "/" + g.tt(ch)["m_Name"]) for ch in g.children(o)]
        oceans[OCEANS[name]] = {"gameObject": name, "origin": {"file": FILE, "pathID": k[1]}, "pqs": plain(f), "mods": mods}
    missing = sorted(set(OCEANS.values()) - set(oceans))
    path = os.path.join(a.out, "pqs", "ocean_spheres.json")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)  # the file may be a hard link shared with another checkout
    with open(path, "w", encoding="utf-8", newline="\n") as out:
        json.dump({"schema": "ksp-ue5-ocean/1", "tool": "ue5/Tools/extract_ocean_pqs.py", "oceans": oceans}, out, indent=1, sort_keys=True)
        out.write("\n")
    print("%s: %d oceans%s" % (path, len(oceans), ", missing " + ", ".join(missing) if missing else ""))
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
