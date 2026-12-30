#!/usr/bin/env python3
"""WP-UE-64: the ground materials (high terrain quality) and the water materials of all planet spheres, with their textures.

extract_game_assets.py has them for Kerbin only (its category pqs). This adds the other 14 bodies with a PQS in the same layout: <out>/pqs/
<Body>.json (the roles KspSurfaceMaterials.cpp looks up) and the files below materials/ and textures/. The game folder is only read; the
output is game data and belongs into ue5/GameAssets (gitignored).

    harness/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_ground_pqs.py --game <game copy> --out <new empty folder> [--into ue5/GameAssets]
(in a worktree add --lib <main checkout>/harness/lib)

--into copies what is new into an extraction and adds it to its manifest.json. Files that are there are never written to (they may be hard
links shared with another checkout); one with other contents stops the tool before it has changed anything."""
import argparse
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from extract_game_assets import Exporter  # noqa: E402
from ksp_unity import Game, find_lib_dir, sha256_file  # noqa: E402

FILE = "sharedassets9.assets"
LEFT_OUT = ("Kerbin",)  # extract_game_assets.py --only pqs


def spheres(g):
    """[(body, PQS GameObject)] of the PSystem prefab."""
    out = []
    for k in sorted(g.all("MonoBehaviour", file=FILE)):
        if g.mb_class(k) == "PSystemBody":
            f = g.tt(k)
            pqs = g.ptr(k[0], f["pqsVersion"])
            if pqs is not None:
                out.append((g.tt(g.ptr(k[0], f["celestialBody"]))["bodyName"], g.ptr(pqs[0], g.tt(pqs)["m_GameObject"])))
    return out


def pqs_of(g, game_object):
    return next((c for n, c in g.components(game_object) if n == "MonoBehaviour" and g.mb_class(c) == "PQS"), None)


def roles(ex, body, root):
    """The ground's high-quality material and, where the sphere has an ocean child, the water's."""
    g, out = ex.g, []
    rows = [(root, body, "highQualitySurfaceMaterial")]
    rows += [(c, "%s/%s" % (body, g.tt(c)["m_Name"]), "surfaceMaterial") for c in g.children(root) if g.tt(c)["m_Name"] == body + "Ocean"]
    for game_object, name, field in rows:
        pqs = pqs_of(g, game_object)
        key = g.ptr(pqs[0], g.mb_fields(pqs, "PQS")[field])
        out.append({"gameObject": name, "class": "PQS", "field": field, "type": "Material", "origin": {"file": key[0], "pathID": key[1]},
                    "name": g.name_of(key), "file": ex.material(key, "pqs_" + body.lower())})
    return out


def merge(out, entries, into):
    fresh = []
    for e in entries:
        there = os.path.join(into, e["path"])
        if not os.path.exists(there):
            fresh.append(e)
        elif sha256_file(there) != e["sha256"]:
            raise SystemExit("%s is there with other contents: nothing was copied" % there)
    path = os.path.join(into, "manifest.json")
    with open(path, encoding="utf-8") as f:
        manifest = json.load(f)
    known = {e["path"]: e for e in manifest["files"]}
    for e in entries:
        old = known.get(e["path"])
        if old is None:
            manifest["files"].append(e)
        else:
            old["categories"] = sorted(set(old["categories"]) | set(e["categories"]))
    manifest["files"].sort(key=lambda e: e["path"])
    for c in sorted({c for e in entries for c in e["categories"]}):
        mine = [e for e in manifest["files"] if c in e["categories"]]
        manifest["categories"][c] = {"files": len(mine), "bytes": sum(e["bytes"] for e in mine)}
    for e in fresh:
        there = os.path.join(into, e["path"])
        os.makedirs(os.path.dirname(there), exist_ok=True)
        shutil.copyfile(os.path.join(out, e["path"]), there)
    with open(path + ".new", "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, indent=1, sort_keys=True)
        f.write("\n")
    os.replace(path + ".new", path)  # a new file: another checkout's link keeps the old one
    print("%s: %d new files, %d were there" % (into, len(fresh), len(entries) - len(fresh)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--out", required=True, help="folder for the extraction; must be empty or not exist")
    ap.add_argument("--into", help="an extraction (ue5/GameAssets) to add the new files to")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    if os.path.isdir(a.out) and os.listdir(a.out):
        raise SystemExit("%s is not empty" % a.out)
    ex = Exporter(Game(a.game, find_lib_dir(a.game, a.lib)), a.out)
    for body, root in spheres(ex.g):
        if body in LEFT_OUT:
            continue
        rows = roles(ex, body, root)
        ex.emit_json("pqs/%s.json" % body, {"schema": "ksp-ue5-pqs-materials/1", "tool": "ue5/Tools/extract_ground_pqs.py", "body": body,
                                            "pqsGameObject": {"file": root[0], "pathID": root[1]}, "roles": rows,
                                            "leftOut": "the materials of the lower terrain qualities, scatter (scatter.json), monuments"},
                     "pqs_" + body.lower(), root)
        print("%-8s %s" % (body, ", ".join(r["name"] for r in rows)))
    entries = sorted(ex.entries.values(), key=lambda e: e["path"])
    print("%s: %d files, %.1f MB, %d missing" % (a.out, len(entries), sum(e["bytes"] for e in entries) / 1e6, len(ex.missing)))
    for m in ex.missing:
        print("missing: %s" % m)
    if a.into and not ex.missing:
        merge(a.out, entries, a.into)
    return 1 if ex.missing else 0


if __name__ == "__main__":
    sys.exit(main())
