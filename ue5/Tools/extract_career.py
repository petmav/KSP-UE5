#!/usr/bin/env python
"""WP-46b: the career values that only the game's Unity-serialized data holds, as the text kspcore_sc_set_prefab_data takes
(core/include/kspcore/kspcore_space_center.h): FACILITY levels (Upgradeables.UpgradeableFacility), REPUTATION_CURVES (GameVariables),
CREW_NAMES and SITE_GENERATOR (TextAssets). The output is game data: it goes to ue5/GameAssets/ (gitignored) and is never committed.

    <harness>/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_career.py --game <repo>/decompiled/KSP-dev ^
        --out ue5/GameAssets/career

Read-only on the game copy. career_prefab.cfg holds the values, career_prefab.sources.json the origin of each block (asset file,
pathID) and the sha256 of the output. A block the game copy does not yield is an error: nothing is made up in its place.
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # python -I drops the script directory from sys.path

# CrewGenerator.cs:126 reads TextAssets/CrewGenerator/<language>/<name> (:132), StringUtilities.cs:105 the site generator info
NAME_TABLES = ("KerbalNamesMale", "KerbalNamesFemale", "KerbalSpecialNamesMale", "KerbalSpecialNamesFemale")
SITE_ASSET = "SiteGeneratorInfo"
LANGUAGE = "en-us"
# The space center itself is the object "KSC" that the scene PSystemSpawn hangs on Kerbin. The scenes VABscenery and SPHscenery hold
# further facilities with the same ids and other costs: the buildings seen through the editors' windows, which nobody upgrades.
KSC_ROOT = "KSC"
FACILITIES = ("Administration", "AstronautComplex", "LaunchPad", "MissionControl", "ResearchAndDevelopment", "Runway", "SpaceplaneHangar",
              "TrackingStation", "VehicleAssemblyBuilding")   # SpaceCenterFacility.cs


def num(v):
    """the shortest text that reads back as the same float32"""
    import struct
    want = struct.pack("<f", v)
    for digits in range(1, 10):
        s = "%.*g" % (digits, v)
        if struct.pack("<f", float(s)) == want:
            return s
    return repr(float(v))


def block(name, lines):
    return [name, "{"] + ["\t" + x for x in lines] + ["}"]


def curve_lines(curve):
    """an AnimationCurve's keys as GameVariables' curves are read back: time value inTangent outTangent"""
    return ["key = %s %s %s %s" % (num(k["time"]), num(k["value"]), num(k["inSlope"]), num(k["outSlope"])) for k in curve["m_Curve"]]


def facility_block(fid, levels):
    """levels: (levelCost, linePrefix, textBase). ConfigNode values hold no line break: textBase keeps the \\n escape ConfigNode decodes."""
    lines = ["id = " + fid]
    for cost, prefix, text in levels:
        level = ["cost = " + num(cost)]
        if text:
            level += ["linePrefix = " + prefix, "textBase = " + text.replace("\r", "").replace("\n", "\\n")]
        lines += block("LEVEL", level)
    return block("FACILITY", lines)


def resources(game):
    """ResourceManager's table: resource path (lower case) -> object key, what Resources.Load resolves"""
    key = game.first("ResourceManager")
    out = {}
    for path, p in game.tt(key)["m_Container"]:
        target = game.ptr(key[0], p)
        if target is not None:
            out.setdefault(path.lower(), []).append(target)
    return out


def text_asset(game, table, path):
    hits = [k for k in table.get(path.lower(), []) if game.type_of(k) == "TextAsset"]
    if len(hits) != 1:
        raise SystemExit("TextAsset %s: %d hits" % (path, len(hits)))
    t = game.tt(hits[0])["m_Script"]
    if isinstance(t, (bytes, bytearray)):
        t = t.decode("utf-8")
    return hits[0], t.lstrip("﻿").replace("\r\n", "\n")


def go_path(game, go_key, root):
    """HierarchyUtil.CompileID (HierarchyUtil.cs:119): the names from `root` down to the object, spaces removed"""
    names = []
    while go_key is not None:
        name = game.tt(go_key)["m_Name"]
        names.append(name)
        if name == root:
            break
        tk = game.transform_of(go_key)
        parent = game.ptr(tk[0], game.tt(tk)["m_Father"])
        go_key = game.ptr(parent[0], game.tt(parent)["m_GameObject"]) if parent is not None else None
    return "/".join(reversed(names)).replace(" ", "")


def behaviours(game, class_name):
    return [k for k, o in sorted(game.objs.items()) if o.type.name == "MonoBehaviour" and game.mb_class(k) == class_name]


def extract(game):
    lines, sources = [], {}
    table = resources(game)

    facilities = {}
    for key in behaviours(game, "Upgradeables.UpgradeableFacility"):
        f = game.mb_fields(key)
        path = go_path(game, game.ptr(key[0], f["m_GameObject"]), "SpaceCenter")
        fid = f.get("id") or path
        if not fid.startswith("SpaceCenter/") or path.split("/")[0] != KSC_ROOT:
            continue
        levels = []
        for level in f["upgradeLevels"]:
            stats = level.get("levelStats") or {}
            levels.append((level["levelCost"], stats.get("linePrefix", "*"), stats.get("textBase", "")))
        if fid in facilities and facilities[fid][0] != levels:
            raise SystemExit("two different facilities with the id " + fid)
        facilities[fid] = (levels, key)
    if sorted(facilities) != ["SpaceCenter/" + n for n in FACILITIES]:
        raise SystemExit("facilities of the space center: " + ", ".join(sorted(facilities)))
    for fid, (levels, key) in sorted(facilities.items()):
        lines += facility_block(fid, levels)
        sources[fid] = list(key)

    variables = [(k, game.mb_fields(k)) for k in behaviours(game, "GameVariables")]
    curves = {(json.dumps(v["reputationAddition"]["m_Curve"]), json.dumps(v["reputationSubtraction"]["m_Curve"])) for _, v in variables}
    if len(curves) != 1:
        raise SystemExit("GameVariables: %d different reputation curve pairs" % len(curves))
    key, v = variables[0]
    lines += block("REPUTATION_CURVES", block("addition", curve_lines(v["reputationAddition"])) +
                   block("subtraction", curve_lines(v["reputationSubtraction"])))
    sources["REPUTATION_CURVES"] = list(key)

    names = []
    for t in NAME_TABLES:
        key, text = text_asset(game, table, "TextAssets/CrewGenerator/%s/%s" % (LANGUAGE, t))
        sources[t] = list(key)
        names += text.rstrip("\n").split("\n")
    lines += block("CREW_NAMES", ["lastName = Kerman"] + names)   # CrewGenerator.cs:138: the default of #autoLoc_6003018

    key, text = text_asset(game, table, "TextAssets/SiteGenerator/%s/%s" % (LANGUAGE, SITE_ASSET))
    sources["SITE_GENERATOR"] = list(key)
    lines += block("SITE_GENERATOR", text.rstrip("\n").split("\n"))
    return "\n".join(lines) + "\n", sources


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="the game copy (decompiled/KSP-dev)")
    ap.add_argument("--out", required=True, help="output directory (below ue5/GameAssets)")
    ap.add_argument("--lib", help="harness/lib")
    args = ap.parse_args()
    from ksp_unity import Game, sha256_bytes   # UnityPy: only the tools venv has it
    text, sources = extract(Game(args.game, args.lib))
    os.makedirs(args.out, exist_ok=True)
    data = text.encode("utf-8")
    with open(os.path.join(args.out, "career_prefab.cfg"), "wb") as f:
        f.write(data)
    with open(os.path.join(args.out, "career_prefab.sources.json"), "w", encoding="utf-8") as f:
        json.dump({"game": os.path.abspath(args.game), "sha256": sha256_bytes(data), "objects": sources}, f, indent=1)
    print("career_prefab.cfg: %d bytes, %d blocks" % (len(data), len(sources)))


if __name__ == "__main__":
    main()
