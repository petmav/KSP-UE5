#!/usr/bin/env python3
"""WP-UE-14f: prints which of the game's interface layers lies over which: the canvases of KSP.UI.UIMasterController.

The class only names them (UIMasterController.cs:29-47: main, app, action, screenMessage, dialog, tooltip, tweening, dragDrop, debug); what covers
what is in the prefab. The place of a canvas's sorting layer in the project's list decides, then its order: a later one covers an earlier one.

The game folder is only read, nothing is written.

    harness/tools-cache/venv/Scripts/python.exe -I ue5/Tools/print_canvas_order.py --game <unmodded game folder>
(in a worktree add --lib <main checkout>/harness/lib)"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ksp_unity import Game, find_lib_dir, sha256_file  # noqa: E402

FIELDS = ["mainCanvas", "appCanvas", "actionCanvas", "screenMessageCanvas", "dialogCanvas", "tooltipCanvas", "tweeningCanvas", "dragDropCanvas", "debugCanvas"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game folder")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    g = Game(a.game, find_lib_dir(a.game, a.lib))
    layers = {}
    for i, layer in enumerate(g.tt(g.first("TagManager"))["m_SortingLayers"]):
        layers[layer["uniqueID"] & 0xffffffff] = (i, layer["name"])
    found = [k for k in g.all("MonoBehaviour") if g.mb_class(k).endswith("UIMasterController")]
    for k in found:
        print("UIMasterController in %s, path id %d, sha256 %s" % (k[0], k[1], sha256_file(os.path.join(g.data_dir, k[0]))))
        f = g.mb_fields(k)
        for name in FIELDS:
            c = g.ptr(k[0], f.get(name))
            if c is None:
                print("  %-20s none" % name)
                continue
            t = g.tt(c)
            index, layer = layers.get(t["m_SortingLayerID"] & 0xffffffff, (-1, "?"))
            print("  %-20s sorting layer %2d %-16s order %d, render mode %d, plane distance %g" % (
                name, index, layer, t["m_SortingOrder"], t["m_RenderMode"], t["m_PlaneDistance"]))
    return 0 if found else 1


if __name__ == "__main__":
    sys.exit(main())
