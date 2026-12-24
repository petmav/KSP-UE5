#!/usr/bin/env python
"""WP-FIX-19: how high the colliders and the named transforms of a part's model stand, in part space, in the pose the .mu was saved in.

Run:  python -I core/tools/wpfix19/collider_heights.py --install "<an unmodded install>" <path below GameData>.mu[=<rescaleFactor>] ... [--nodes name,name]

It explains the table of contacts_by_hand.c: where a claw's cap or a port's node stands against the surface that takes the load. It reads the install
and prints; it writes nothing. By hand only, it needs numpy. The reader is core/tools/mucollider/mu_colliders_reference.py (written from PartReader.cs, shares no code with core/src).
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "mucollider"), os.path.join(HERE, "..", "wp17")]
import numpy as np  # noqa: E402
import mu_colliders_reference as M  # noqa: E402


def points(col, chain):
    """the corners of the collider in part space"""
    pos, rot, scl = M.world_trs(chain)
    prm = {k: [M.b2f(b) for b in v] for k, v in col.params.items() if k not in ("direction", "convexFlag")}
    if col.mesh is not None:
        local = np.frombuffer(col.mesh["verts"], dtype="<f4").reshape(-1, 3).tolist()
    elif "size" in prm:
        c, s = prm["center"], prm["size"]
        local = [[c[i] + sg[i] * s[i] / 2 for i in range(3)] for sg in np.ndindex(2, 2, 2) for sg in [[2 * k - 1 for k in sg]]]
    else:
        c, r = prm.get("center", [0, 0, 0]), max(prm["radius"][0], prm.get("height", [0])[0] / 2)
        local = [[c[i] + (r if i == j else -r if i + 3 == j else 0) for i in range(3)] for j in range(6)]
    out = []
    for v in local:
        q = M.qrot(rot, tuple(M.F(scl[i] * v[i]) for i in range(3)))
        out.append([float(pos[i] + q[i]) for i in range(3)])
    return np.array(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--install", required=True)
    ap.add_argument("--nodes", default="ArticulatedCap,dockingNode")
    ap.add_argument("models", nargs="+")
    a = ap.parse_args()
    for m in a.models:
        path, _, scale = m.partition("=")
        with open(os.path.join(a.install, "GameData", path), "rb") as f:
            root = M.build_chain_general([M.read_mu(f.read())[1]], float(scale or 1.0), None)
        print(path)

        def walk(node, chain):
            chain = chain + [node]
            where = "/".join(n.name for n in chain[1:])
            for c in node.colliders:
                p = points(c, chain)
                print("  collider  y %7.3f .. %7.3f, x %6.3f .. %6.3f, z %6.3f .. %6.3f%s  %s" % (
                    p[:, 1].min(), p[:, 1].max(), p[:, 0].min(), p[:, 0].max(), p[:, 2].min(), p[:, 2].max(), " trigger" if c.trigger else "", where))
            if node.name in a.nodes.split(","):
                pos, rot, _ = M.world_trs(chain)
                fwd = M.qrot(rot, (M.F(0), M.F(0), M.F(1)))
                print("  transform y %7.3f, forward (%.3f, %.3f, %.3f)  %s" % (pos[1], fwd[0], fwd[1], fwd[2], where))
            for ch in node.children:
                walk(ch, chain)

        walk(root, [])


if __name__ == "__main__":
    main()
