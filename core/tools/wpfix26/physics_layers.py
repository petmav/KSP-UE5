"""WP-FIX-26: which layers collide in KSP, and PhysX' limits, from the game's PhysicsManager and TagManager (KSP_x64_Data/globalgamemanagers).

  python -I physics_layers.py <KSP install> [<layer name> ...]     (needs UnityPy; read only)

Prints the PhysicsManager's numbers and, for each named layer, the layers it collides with (m_LayerCollisionMatrix, one 32-bit word per layer).
"""
import hashlib
import os
import sys

import UnityPy


def main():
    path = os.path.join(sys.argv[1], "KSP_x64_Data", "globalgamemanagers")
    data = open(path, "rb").read()
    print("origin: KSP_x64_Data/globalgamemanagers, sha256 " + hashlib.sha256(data).hexdigest())
    found = {}
    for o in UnityPy.load(path).objects:
        if o.type.name in ("PhysicsManager", "TagManager"):
            found[o.type.name] = o.read_typetree()
            print("%s: pathID %d" % (o.type.name, o.path_id))
    physics, layers = dict(found["PhysicsManager"]), list(found["TagManager"]["layers"])
    matrix = physics.pop("m_LayerCollisionMatrix")
    for k, v in sorted(physics.items()):
        print("  %s = %s" % (k, v))
    words = [int.from_bytes(bytes.fromhex(matrix)[4 * i:4 * i + 4], "little") for i in range(32)] if isinstance(matrix, str) else list(matrix)
    for name in sys.argv[2:]:
        i = layers.index(name)
        print("%d %s collides with: %s" % (i, name, ", ".join("%d %s" % (k, layers[k] or "-") for k in range(32) if words[i] >> k & 1)))
        print("%d %s ignores: %s" % (i, name, ", ".join("%d %s" % (k, layers[k]) for k in range(32) if not words[i] >> k & 1 and layers[k])))


main()
