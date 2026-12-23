#!/usr/bin/env python
"""WP-39c: the serialized fields of the game's CommNetHome components (the ground stations), which only the Unity scene data holds,
as the text kspcore_commnet_set_stations takes (core/include/kspcore/kspcore_commnet.h). The output is game data: write it to a
gitignored directory (ue5/GameAssets/commnet) and never commit it.

    <harness>/tools-cache/venv/Scripts/python.exe -I core/tools/wp39c/extract_commnet_homes.py --game <game copy> --lib <harness/lib>
        --out ue5/GameAssets/commnet

Read-only on the game copy. commnet_stations.cfg holds one STATION block per component, commnet_stations.sources.json the origin of
each (asset file, pathID) and the sha256 of the output. No station found is an error: nothing is made up in its place.
"""
import argparse
import json
import os
import sys

REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
sys.path.insert(0, os.path.join(REPO, "ue5", "Tools"))   # python -I drops the script directory from sys.path


def num(v):
    return repr(float(v))


def owner_path(game, key, fields):
    """the object names from the component's GameObject up to the scene root"""
    go = game.ptr(key[0], fields["m_GameObject"])
    names = []
    while go is not None:
        names.append(game.tt(go)["m_Name"])
        tk = game.transform_of(go)
        parent = game.ptr(tk[0], game.tt(tk)["m_Father"])
        go = game.ptr(parent[0], game.tt(parent)["m_GameObject"]) if parent is not None else None
    return list(reversed(names))


def extract(game):
    blocks, sources = [], []
    for key, o in sorted(game.objs.items()):
        if o.type.name != "MonoBehaviour" or game.mb_class(key) != "CommNet.CommNetHome":
            continue
        f = game.mb_fields(key)
        path = owner_path(game, key, f)
        go = game.ptr(key[0], f["m_GameObject"])
        tk = game.transform_of(go)
        own = game.tt(tk)
        node = game.ptr(key[0], f["nodeTransform"]) if f.get("nodeTransform", {}).get("m_PathID") else None
        lines = ["STATION", "{",
                 "\tobject = " + "/".join(path),
                 "\tnodeName = " + str(f["nodeName"]),
                 "\tdisplaynodeName = " + str(f["displaynodeName"]),
                 "\tisKSC = " + str(bool(f["isKSC"])),
                 "\tisPermanent = " + str(bool(f["isPermanent"])),
                 "\tantennaPower = " + num(f["antennaPower"])]
        if node is not None and node != tk:
            n = game.tt(node)
            lines.append("\tnodeLocalPosition = %s,%s,%s" % tuple(num(n["m_LocalPosition"][a]) for a in "xyz"))
        for type_name, k in game.components(go):
            if type_name == "MonoBehaviour" and game.mb_class(k) == "PQSCity2":
                city = game.mb_fields(k)
                lines += ["\tcityLat = " + num(city["lat"]), "\tcityLon = " + num(city["lon"])]
        lines.append("\tlocalPosition = %s,%s,%s" % tuple(num(own["m_LocalPosition"][a]) for a in "xyz"))
        lines.append("}")
        blocks.append("\n".join(lines))
        sources.append({"object": "/".join(path), "file": key[0], "pathID": key[1]})
    if not blocks:
        raise SystemExit("no CommNetHome component found")
    return "\n".join(blocks) + "\n", sources


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the game copy")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "ue5", "GameAssets", "commnet"),
                    help="output directory, gitignored (the default is where the shell loads the file from)")
    ap.add_argument("--lib", help="harness/lib")
    args = ap.parse_args()
    from ksp_unity import Game, sha256_bytes   # UnityPy: only the tools venv has it
    text, sources = extract(Game(args.game, args.lib))
    os.makedirs(args.out, exist_ok=True)
    data = text.encode("utf-8")
    with open(os.path.join(args.out, "commnet_stations.cfg"), "wb") as f:
        f.write(data)
    with open(os.path.join(args.out, "commnet_stations.sources.json"), "w", encoding="utf-8") as f:
        json.dump({"game": os.path.abspath(args.game), "sha256": sha256_bytes(data), "objects": sources}, f, indent=1)
    print("commnet_stations.cfg: %d bytes, %d stations" % (len(data), len(sources)))


if __name__ == "__main__":
    main()
