#!/usr/bin/env python3
"""WP-UE-71: the waypoint icons of GameData/Squad/Contracts/Icons (FinePrint/WaypointManager.cs:56-72 loads them by name) into
<out>/ui/waypoints/, with waypoints.json naming each file's origin and sha256. The game copy is only read.

  python -I ue5/Tools/extract_waypoint_icons.py --game-root <KSP install> --out ue5/GameAssets
"""
import argparse
import hashlib
import json
import pathlib

ICONS = "GameData/Squad/Contracts/Icons"


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--game-root", required=True)
    args.add_argument("--out", required=True)
    a = args.parse_args()
    source, out = pathlib.Path(a.game_root) / ICONS, pathlib.Path(a.out) / "ui" / "waypoints"
    out.mkdir(parents=True, exist_ok=True)
    files = []
    for path in sorted(source.iterdir()):
        if path.suffix.lower() not in (".dds", ".png"):
            continue
        data = path.read_bytes()
        target = out / path.name
        if not target.exists() or target.read_bytes() != data:
            target.unlink(missing_ok=True)  # never write through a link another worktree shares
            target.write_bytes(data)
        files.append({"file": f"ui/waypoints/{path.name}", "origin": f"{ICONS}/{path.name}", "sha256": hashlib.sha256(data).hexdigest()})
    (out / "waypoints.json").write_text(json.dumps({"files": files}, indent=1) + "\n", encoding="utf-8")
    print(f"{len(files)} waypoint icons into {out}")


if __name__ == "__main__":
    main()
