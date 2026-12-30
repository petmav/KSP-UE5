#!/usr/bin/env python3
"""WP-FIX-27: the Rigidbody and colliders of the firework shell prefab (ModulePartFirework.cs:220 AssetBase.GetPrefab(shellName)),
read from a vanilla install (READ ONLY). Usage: python -I shell_prefab.py <game_root> <ksp_unity.py dir> <harness/lib> [name]"""
import sys

sys.path.insert(0, sys.argv[2])
import ksp_unity  # noqa: E402

game = ksp_unity.Game(sys.argv[1], sys.argv[3])
name = sys.argv[4] if len(sys.argv) > 4 else "FireworkShell"
for go in game.all("GameObject", name):
    stack = [go]
    while stack:
        g = stack.pop()
        print("object", g, game.tt(g)["m_Name"], "layer", game.tt(g)["m_Layer"])
        for kind, key in game.components(g):
            if kind.endswith("Collider") or kind == "Rigidbody":
                t = game.tt(key)
                print("  ", kind, key, {k: v for k, v in t.items() if k != "m_GameObject"})
            elif kind == "Transform":
                t = game.tt(key)
                print("   Transform", t["m_LocalPosition"], t["m_LocalScale"])
            else:
                print("  ", kind)
        stack.extend(game.children(g))
    f = game.data_dir + "/" + go[0]
    print("file", go[0], "sha256", ksp_unity.sha256_file(f))
