#!/usr/bin/env python
"""WP-FIX-19: which stock parts have a shroud (ModuleJettison) with solid colliders in its model. In flight KSP destroys or disables them (ModuleJettison.cs:366-420).

Run:  python -I core/tools/wpfix19/shroud_colliders.py --install "<an unmodded install>"

It reads the part cfgs and their .mu files and prints one line per part; it writes nothing. By hand only, it needs numpy (the reader is
core/tools/mucollider/mu_colliders_reference.py, written from PartReader.cs).
"""
import argparse
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "mucollider"), os.path.join(HERE, "..", "wp17")]
import mu_colliders_reference as M  # noqa: E402


def models(cfg, text, game_data):
    out = [os.path.join(game_data, m.strip() + ".mu") for m in re.findall(r"^\s*model\s*=\s*([^\s/][^\s]*)", text, re.M)]
    if not out:
        m = re.search(r"^\s*mesh\s*=\s*(\S+)", text, re.M)
        here = os.path.dirname(cfg)
        named = os.path.join(here, m.group(1)) if m else ""
        out = [named] if os.path.isfile(named) else sorted(glob.glob(os.path.join(here, "*.mu")))[:1]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--install", required=True)
    game_data = os.path.join(ap.parse_args().install, "GameData")
    for cfg in sorted(glob.glob(os.path.join(game_data, "Squad*", "**", "*.cfg"), recursive=True)):
        with open(cfg, encoding="utf-8-sig", errors="replace") as f:
            text = re.sub(r"//[^\n]*", "", f.read())
        if "ModuleJettison" not in text or not re.match(r"\s*PART\b", text):
            continue
        name = re.search(r"^\s*name\s*=\s*(\S+)", text, re.M).group(1)
        shrouds = {s.strip() for v in re.findall(r"jettisonName\s*=\s*([^\n]+)", text) for s in v.split(",")}
        falls = "thrown off" if re.search(r"isFairing\s*=\s*false", text, re.I) else "fairing"
        inside, all_solid, missing = [], 0, []
        for path in models(cfg, text, game_data):
            if not os.path.isfile(path):
                missing.append(os.path.basename(path))
                continue
            with open(path, "rb") as f:
                root = M.read_mu(f.read())[1]
            stack = [(root, root.name in shrouds, root.name)]
            while stack:
                node, under, where = stack.pop()
                solid = [c for c in node.colliders if not c.trigger]
                all_solid += len(solid)
                if under:
                    inside += [where] * len(solid)
                stack += [(c, under or c.name in shrouds, where + "/" + c.name) for c in node.children]
        print("%-28s %-10s %d of %d solid colliders in the shroud %s%s" % (name, falls, len(inside), all_solid, inside or "", " missing: %s" % missing if missing else ""))


if __name__ == "__main__":
    main()
