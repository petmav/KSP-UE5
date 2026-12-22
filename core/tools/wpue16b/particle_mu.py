#!/usr/bin/env python3
"""Writes tests/data/wpue16b/syn_particles.mu, a SYNTHETIC test fixture (not game data): one node with one ParticleEmitter chunk
whose k-th value in file order is k (floats and ints), written from PartReader.ReadParticles (PartReader.cs:985). Booleans alternate.

    python -I tools/wpue16b/particle_mu.py
"""
import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("mu5", os.path.join(HERE, "..", "wpue05", "mu_render_reference.py"))
mu5 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mu5)


def main():
    w = mu5.W(1)
    mu5.w_header(w, 5, "synthetic WP-UE-16b particle fixture")
    w.s("root")
    for x in (0, 0, 0, 0, 0, 0, 1, 1, 1, 1):  # position, rotation, scale
        w.fl(float(x))
    w.e("ParticleEmitter")
    k = [0]

    def f(n=1):
        for _ in range(n):
            k[0] += 1
            w.fl(float(k[0]))

    def i(v=None):
        k[0] += 1
        w.i32(k[0] if v is None else v)

    w.bool(True)          # emit
    i()                   # shape = 1
    f(3 + 2 + 1)          # shape3D 2..4, shape2D 5..6, shape1D 7
    f(4)                  # color 8..11
    w.bool(False)         # useWorldSpace
    f(4)                  # minSize 12, maxSize 13, minEnergy 14, maxEnergy 15
    i()                   # minEmission 16
    i()                   # maxEmission 17
    f(9)                  # worldVelocity 18..20, localVelocity 21..23, rndVelocity 24..26
    f(3)                  # emitterVelocityScale 27, angularVelocity 28, rndAngularVelocity 29
    w.bool(True)          # rndRotation
    w.bool(False)         # doesAnimateColor
    f(20)                 # colorAnimation 30..49
    f(6)                  # worldRotationAxis 50..52, localRotationAxis 53..55
    f(1 + 3 + 3 + 1)      # sizeGrow 56, rndForce 57..59, force 60..62, damping 63
    w.bool(False)         # castShadows
    w.bool(True)          # recieveShadows
    f(3)                  # lengthScale 64, velocityScale 65, maxParticleSize 66
    i(3)                  # particleRenderMode: Stretch
    k[0] = 67
    i()                   # uvAnimationXTile 68
    i()                   # uvAnimationYTile 69
    i()                   # uvAnimationCycles 70
    w.i32(0)              # material slot
    w.e("ChildTransformEnd")
    out = os.path.join(HERE, "..", "..", "tests", "data", "wpue16b", "syn_particles.mu")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as h:
        h.write(bytes(w.b))
    print(out, len(w.b))


if __name__ == "__main__":
    main()
