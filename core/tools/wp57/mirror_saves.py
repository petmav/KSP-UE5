#!/usr/bin/env python3
"""WP-57a: the stock training and scenario saves the tests need, copied into the GameData mirror's saves/ folder.

Reads the game copy only (<game root>/saves/training and saves/scenarios, nothing else under saves/). Writes
core/testdata/GameData-mirror/saves/{training,scenarios}/ and saves/PROVENANCE.txt (origin path and sha256 of every file).
The banners are zero-byte placeholders, as the mirror's other images are.

  python -I core/tools/wp57/mirror_saves.py <game root>
"""
import hashlib
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MIRROR = os.path.abspath(os.path.join(HERE, "..", "..", "testdata", "GameData-mirror"))
SCENARIOS = ["EVA in Kerbin Orbit.sfs", "Impending Impact.sfs"]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    game = os.path.abspath(sys.argv[1])
    lines = ["Stock saves of KSP 1.12.5 (build 03190), copied by core/tools/wp57/mirror_saves.py. sha256, origin path (from the game root)."]
    for kind in ("training", "scenarios"):
        src = os.path.join(game, "saves", kind)
        dst = os.path.join(MIRROR, "saves", kind)
        os.makedirs(os.path.join(dst, "banners"), exist_ok=True)
        names = sorted(n for n in os.listdir(src) if n.endswith(".sfs") and (kind == "training" or n in SCENARIOS))
        for name in names:
            shutil.copyfile(os.path.join(src, name), os.path.join(dst, name))
            digest = hashlib.sha256(open(os.path.join(src, name), "rb").read()).hexdigest()
            lines.append("%s  saves/%s/%s" % (digest, kind, name))
            banner = name[:-4] + ".png"
            if os.path.isfile(os.path.join(src, "banners", banner)):
                open(os.path.join(dst, "banners", banner), "wb").close()
        open(os.path.join(dst, "banners", "default.png"), "wb").close()
    with open(os.path.join(MIRROR, "saves", "PROVENANCE.txt"), "wb") as f:
        f.write(("\n".join(lines) + "\n").encode("utf-8"))
    print("\n".join(lines[1:]))


if __name__ == "__main__":
    main()
