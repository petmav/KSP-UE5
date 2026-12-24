"""Stage the models and .cfg files of the stock parts that push: every part with a ModuleEngines(FX) or a ModuleRCS(FX).

Copies, for each part, the part .cfg and the .mu model(s) it references from a game install into <out>/<partName>/ and writes
<out>/MANIFEST.json with the origin path and sha256 of every file (CLAUDE.md: record each asset's origin next to where it is used).
The copies are game files: keep <out> outside the repository (or in the gitignored core/data/mu_staging) and delete it afterwards.
mu_transforms.py reads it and writes the tables of core/data.

    python -I core/tools/wp17/stage_engine_models.py --game-root <install> --kind engines --out <staging dir>
    python -I core/tools/wp17/stage_engine_models.py --game-root <install> --kind rcs     --out <staging dir>

<install> is an UNMODDED KSP 1.12.5 (the folder with GameData in it); only GameData/Squad* is read. WP-17b staged 19 engines (those of the
captured delta-v crafts), WP-FIX-21 all 39 that KSP loads and the 6 parts with RCS thrusters. KSP does not enter a folder called zDeprecated (UrlDir.cs:627):
the old versions in there are no parts of the game.
"""
import argparse
import hashlib
import json
import pathlib
import re
import shutil
import sys

# module name prefix, the key of its transform name, the field's default in the C# (ModuleEngines.cs:225, ModuleRCS.cs:17)
KINDS = {
    "engines": ("ModuleEngines", "thrustVectorTransformName", "thrustTransform"),
    "rcs": ("ModuleRCS", "thrusterTransformName", "RCSthruster"),
}


def parse(text):
    """ConfigNode text as nested {"name", "values": [(key, value)], "nodes": [...]}."""
    root = {"name": "", "values": [], "nodes": []}
    stack, last = [root], ""
    for raw in text.splitlines():
        for tok in re.split(r"([{}])", raw.split("//")[0]):
            tok = tok.strip()
            if not tok:
                continue
            if tok == "{":
                node = {"name": last, "values": [], "nodes": []}
                stack[-1]["nodes"].append(node)
                stack.append(node)
                last = ""
            elif tok == "}":
                if len(stack) > 1:
                    stack.pop()
            elif "=" in tok:
                k, v = tok.split("=", 1)
                stack[-1]["values"].append((k.strip(), v.strip()))
            else:
                last = tok
    return root


def value(node, key, default=None):
    return next((v for k, v in node["values"] if k == key), default)


def in_database(path):
    """UrlDir.cs:627 (Create): the folders that the game database leaves out"""
    return not {".svn", "PluginData", "zDeprecated"} & set(path.parts)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-root", required=True, type=pathlib.Path)
    ap.add_argument("--kind", required=True, choices=sorted(KINDS))
    ap.add_argument("--out", required=True, type=pathlib.Path)
    args = ap.parse_args()
    gamedata = args.game_root / "GameData"
    if not gamedata.is_dir():
        print(f"missing {gamedata}", file=sys.stderr)
        return 1
    prefix, key, default = KINDS[args.kind]
    args.out.mkdir(parents=True, exist_ok=True)
    manifest = {}
    for cfg in sorted(c for d in gamedata.glob("Squad*") for c in d.rglob("*.cfg") if in_database(c.relative_to(gamedata))):
        # utf-8-sig: most Squad cfgs start with a BOM
        for part in parse(cfg.read_text(encoding="utf-8-sig", errors="replace"))["nodes"]:
            if part["name"] != "PART":
                continue
            modules = [m for m in part["nodes"] if m["name"] == "MODULE" and (value(m, "name") or "").startswith(prefix)]
            if not modules:
                continue
            name = value(part, "name").replace("_", ".")  # PartLoader.cs:664 CompilePart
            models = [value(m, "model") for m in part["nodes"] if m["name"] == "MODEL"]
            if models:  # PartLoader.cs:1768 CompileModel: GameDatabase.GetModelPrefab(url)
                files = [cfg] + [gamedata / (m + ".mu") for m in models]
            else:  # :1889 GetModelPrefabIn: the first model of the cfg's folder; the part's `mesh` value is not read
                files = [cfg] + sorted(cfg.parent.glob("*.mu"), key=lambda f: f.name.lower())[:1]
                mesh = value(part, "mesh")
                if mesh and len(files) == 2 and files[1].stem.lower() != pathlib.Path(mesh).stem.lower():
                    print(f"{name}: KSP takes {files[1].name}, the cfg names {mesh}")
            absent = [f for f in files if not f.exists()]
            if absent or len(files) < 2:  # "Cannot clone model ... as model does not exist": KSP does not load the part
                print(f"{name} ({cfg.relative_to(args.game_root).as_posix()}): not loaded, its model does not exist")
                continue
            if name in manifest:  # PartLoader.getPartInfoByName: the first one
                print(f"{name} ({cfg.relative_to(args.game_root).as_posix()}): a second part of that name, not used")
                continue
            dest = args.out / name
            dest.mkdir(exist_ok=True)
            records = []
            for f in files:
                shutil.copy2(f, dest / f.name)
                records.append({"file": f.name, "origin": f.relative_to(args.game_root).as_posix(), "sha256": hashlib.sha256(f.read_bytes()).hexdigest()})
            manifest[name] = {key: [value(m, key, default) for m in modules], "files": records}
            gimbals = [value(m, "gimbalTransformName", "thrustTransform") for m in part["nodes"] if m["name"] == "MODULE" and value(m, "name") == "ModuleGimbal"]
            if gimbals:
                manifest[name]["gimbalTransformName"] = gimbals
    (args.out / "MANIFEST.json").write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
    print("wrote", args.out / "MANIFEST.json", len(manifest), "parts")
    return 0


if __name__ == "__main__":
    sys.exit(main())
