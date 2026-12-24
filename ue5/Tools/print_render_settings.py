#!/usr/bin/env python3
"""WP-UE-16e: prints the render settings of the game that decide how its particles look and that the decompile does not show.

  - soft particles (QualitySettings, per level): particles fade where they cut into something solid
  - fog of every scene (RenderSettings): thins particles with distance; the game's own particle shaders do not take it
  - HDR and rendering path of every camera: with HDR the additive layers would not clamp at white one by one
  - colour space (PlayerSettings): 0 is gamma, the assumption of ue5/Source/KspFxRender

The game folder is only read, nothing is written.

    harness/tools-cache/venv/Scripts/python.exe -I ue5/Tools/print_render_settings.py --game <game copy>
(in a worktree add --lib <main checkout>/harness/lib)"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ksp_unity import Game, find_lib_dir  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="game copy root")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    a = ap.parse_args()
    g = Game(a.game, find_lib_dir(a.game, a.lib))
    for k in g.all("PlayerSettings"):
        print("PlayerSettings %s: m_ActiveColorSpace %s (0 gamma, 1 linear)" % (k[0], g.tt(k).get("m_ActiveColorSpace")))
    for k in g.all("QualitySettings"):
        s = g.tt(k)
        print("QualitySettings %s: current level %s" % (k[0], s.get("m_CurrentQuality")))
        for i, q in enumerate(s["m_QualitySettings"]):
            print("  %d %-12s softParticles %s, pixelLightCount %s, antiAliasing %s" % (i, q.get("name"), q.get("softParticles"), q.get("pixelLightCount"), q.get("antiAliasing")))
    for k in g.all("RenderSettings"):
        s = g.tt(k)
        print("RenderSettings %s: fog %s, mode %s, density %s, from %s to %s" % (k[0], s.get("m_Fog"), s.get("m_FogMode"), s.get("m_FogDensity"),
              s.get("m_LinearFogStart"), s.get("m_LinearFogEnd")))
    for k in g.all("Camera"):
        s = g.tt(k)
        owner = g.ptr(k[0], s["m_GameObject"])
        print("Camera %s %-32s HDR %s, rendering path %s, depth %s" % (k[0], g.tt(owner)["m_Name"] if owner else "?", s.get("m_HDR"), s.get("m_RenderingPath"), s.get("m_Depth")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
