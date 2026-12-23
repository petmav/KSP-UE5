#!/usr/bin/env python3
"""WP-UE-11d: the meshes, materials and textures of the terrain scatters (PQSLandControl.scatters: trees, grass, cacti, rocks), all bodies.

Which asset belongs to which scatter comes from core/data/terrain/pqs_prefab.json, the serialized table core places the scatters with. Writes
<out>/pqs/scatter.json (body -> scatter name -> mesh and material file) and the files it names below meshes/, materials/ and textures/, in the
layout of extract_game_assets.py. The game folder is only read; the output is game data and belongs into ue5/GameAssets (gitignored).

    harness/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_scatter.py --game <game copy> --out ue5/GameAssets
(in a worktree add --lib <main checkout>/harness/lib)"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from extract_game_assets import Exporter  # noqa: E402
from ksp_unity import Game, find_lib_dir, sha256_bytes, sha256_file  # noqa: E402

TABLE = os.path.join(HERE, "..", "..", "core", "data", "terrain", "pqs_prefab.json")


class Adding(Exporter):
    """Adds to an extraction: a file that is there with the same bytes stays, any other is replaced, never written into (it may be a hard
    link shared with another checkout)."""

    def emit(self, rel, data, kind, category, key, meta=None):
        path = os.path.join(self.out, rel)
        if rel not in self.entries and os.path.exists(path):
            if sha256_file(path) == sha256_bytes(data):
                self.entries[rel] = {"path": rel, "kind": kind, "categories": [category], "bytes": len(data), "sha256": sha256_bytes(data),
                                     "origin": self.origin(key), "meta": meta or {}}
                return rel
            os.remove(path)
        return super().emit(rel, data, kind, category, key, meta)


def scatter_table(path):
    """[(body, [scatter, ...])] of the serialized PQSLandControl mods, in the table's order."""
    with open(path, encoding="utf-8") as f:
        doc = json.load(f)
    out = []
    for body in doc["bodies"]:
        for mod in body.get("mods", []):
            scatters = mod.get("fields", {}).get("scatters")
            if scatters:
                out.append((body["bodyName"], scatters))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--out", required=True, help="extraction root (ue5/GameAssets)")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    ap.add_argument("--table", default=TABLE, help="the serialized scatter table (default: the repository's)")
    a = ap.parse_args()
    ex = Adding(Game(a.game, find_lib_dir(a.game, a.lib)), a.out)

    def key_of(ref, kind):
        """The object a reference of the table names, checked against the game: type and name must agree."""
        if ref is None:
            return None
        key = (os.path.basename(ref["file"]), ref["pathID"])
        if key not in ex.g.objs or ex.g.type_of(key) != kind or ex.g.name_of(key) != ref["name"]:
            raise SystemExit("%s %s: not in this game copy as the table has it" % (kind, ref))
        return key

    bodies = {}
    for body, scatters in scatter_table(a.table):
        rows = bodies.setdefault(body, {})
        for s in scatters:
            mesh, material = key_of(s["baseMesh"], "Mesh"), key_of(s["material"], "Material")
            rows[s["scatterName"]] = {"mesh": ex.mesh(mesh, "scatter") if mesh else None,   # null: the unit quad of BuildCacheQuad
                                      "material": ex.material(material, "scatter") if material else None}
    doc = {"schema": "ksp-ue5-scatter/1", "tool": "ue5/Tools/extract_scatter.py", "bodies": bodies,
           "files": sorted(ex.entries.values(), key=lambda e: e["path"]), "missing": ex.missing}
    path = os.path.join(a.out, "pqs", "scatter.json")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path):
        os.remove(path)
    with open(path, "w", encoding="utf-8", newline="\n") as out:
        json.dump(doc, out, indent=1, sort_keys=True)
        out.write("\n")
    print("%s: %d bodies, %d scatters, %d files, %.1f MB, %d missing" % (
        path, len(bodies), sum(len(r) for r in bodies.values()), len(ex.entries), sum(e["bytes"] for e in ex.entries.values()) / 1e6, len(ex.missing)))
    for m in ex.missing:
        print("missing: %s" % m)
    return 1 if ex.missing else 0


if __name__ == "__main__":
    sys.exit(main())
