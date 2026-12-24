#!/usr/bin/env python3
"""WP-FIX-18: the joint loads of a vessel at rest, solved densely from a dump of the spawn probe (WPFIX18_DUMP), sharing no code with kspcore.

Every part with a Rigidbody is a node with six unknowns, every ConfigurableJoint of a PartJoint an element: a linear spring kl at its anchor and
an angular spring ka (PartJoint.cs:371-383). The demands are weight and the forces of the step, in balance over the vessel (the remainder is
shared by mass). Usage: loads_statics.py <dump> [name filter ...]   or   loads_statics.py <dump> --against <probe log>
"""
import sys

import numpy as np


INVERSE = []  # inverse inertia tensors, one per body, axes of the dump
STEP = 0.02


def skew(r):
    return np.array([[0, -r[2], r[1]], [r[2], 0, -r[0]], [-r[1], r[0], 0]])


def read(path):
    g, bodies, joints = None, [], []
    INVERSE.clear()
    for line in open(path, encoding="utf-8"):
        t = line.split()
        if t[0] == "G":
            g = np.array(t[1:4], float)
        elif t[0] == "B":
            bodies.append((t[2], float(t[3]), np.array(t[4:7], float), np.array(t[7:10], float), np.array(t[10:13], float)))
        elif t[0] == "I":
            INVERSE.append(np.array(t[2:11], float).reshape(3, 3))
        elif t[0] == "J":
            joints.append((int(t[1]), t[2], int(t[3]), int(t[4]), np.array(t[5:8], float), float(t[8]), float(t[9]), float(t[10]), float(t[11]), float(t[12])))
    return g, bodies, joints


def swept(bodies, j, sweeps):
    """The stiffness that a projected Gauss-Seidel solver with `sweeps` sweeps from zero gives a slowly converging mode: 2 N / (h^2 J M^-1 J^T)
    per row (mean over the three axes), linear and angular; the angular drive ka in series with it."""
    a, b, x = j[2], j[3], j[4]
    ra, rb = skew(x - bodies[a][2]), skew(x - bodies[b][2])
    lin = np.eye(3) * (1 / bodies[a][1] + 1 / bodies[b][1]) - ra @ INVERSE[a] @ ra - rb @ INVERSE[b] @ rb
    ang = INVERSE[a] + INVERSE[b]
    c = 2.0 * sweeps / STEP**2
    kl, kr = c * np.mean(1 / np.diag(lin)), c * np.mean(1 / np.diag(ang))
    return kl, (kr if j[5] <= 0 else 1 / (1 / j[5] + 1 / kr))


def solve(g, bodies, joints, kl, ka_scale=1.0, struts=True, only=None, sweeps=0):
    n = len(bodies)
    com = np.array([b[2] for b in bodies])
    mass = np.array([b[1] for b in bodies])
    F = np.array([b[3] for b in bodies]) + mass[:, None] * g
    M = np.array([b[4] for b in bodies])
    total, center = F.sum(0), (mass[:, None] * com).sum(0) / mass.sum()
    F = F - mass[:, None] * total / mass.sum()  # what is left over accelerates the vessel
    moment = (M + np.cross(com - center, F)).sum(0)
    M = M - moment * (mass / mass.sum())[:, None]
    K = np.zeros((6 * n, 6 * n))
    rows = []
    for j in joints:
        if (not struts and j[1] == "strut") or (only is not None and not only(j)):
            continue
        a, b, x = j[2], j[3], j[4]
        ka = kl if j[5] <= 0 else j[5] * ka_scale
        if sweeps:
            kl, ka = swept(bodies, j, sweeps)
        A = np.zeros((6, 6 * n))
        A[:3, 6 * a:6 * a + 3], A[:3, 6 * a + 3:6 * a + 6] = np.eye(3), -skew(x - com[a])
        A[:3, 6 * b:6 * b + 3], A[:3, 6 * b + 3:6 * b + 6] = -np.eye(3), skew(x - com[b])
        A[3:, 6 * a + 3:6 * a + 6], A[3:, 6 * b + 3:6 * b + 6] = np.eye(3), -np.eye(3)
        D = np.diag([kl] * 3 + [ka] * 3)
        K += A.T @ D @ A
        rows.append((j, A, D))
    rhs = np.zeros(6 * n)
    rhs.reshape(n, 6)[:, :3], rhs.reshape(n, 6)[:, 3:] = F, M
    heavy = int(np.argmax(mass))
    free = [i for i in range(6 * n) if i // 6 != heavy]
    u = np.zeros(6 * n)
    u[free] = np.linalg.solve(K[np.ix_(free, free)], rhs[free])
    out = []
    for j, A, D in rows:
        load = D @ (A @ u)
        out.append((j, np.linalg.norm(load[:3]), np.linalg.norm(load[3:])))
    return out, u.reshape(n, 6), total, moment


def iterated(path, tag):
    """joint loads of the single-body solver out of a probe log (WPFIX18_LONG): {joint: (force, torque)}"""
    out = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        if line.startswith(tag + " "):
            t = line.split()
            out[int(t[1])] = (float(t[5]), float(t[t.index("kNm") + 1]))
    return out


def compare(path, log):
    """Against the single-body solver: over the attach joints, the error of the load over the break limit, for a rigid model and the swept one."""
    g, bodies, joints = read(path)
    for tag, n in (("J10.0", 10), ("J10.1", 10), ("J50.0", 50), ("J50.1", 50), ("J200.0", 200), ("J200.1", 200), ("J1000.0", 1000), ("J5000.0", 5000)):
        ref = iterated(log, tag)
        if not ref:
            continue
        line = f"{tag:8s} largest {max(max(ref[j[0]][0] / j[6], ref[j[0]][1] / j[7]) for j in joints if j[1] == 'attach'):.3f}"
        for label, kw in (("rigid 1e8", dict(kl=1e8)), ("swept", dict(kl=1e8, sweeps=n))):
            out, *_ = solve(g, bodies, joints, **kw)
            load = {}
            for j, f, t in out:
                load[j[0]] = np.maximum(load.get(j[0], (0, 0)), (f, t))
            e = [(max(load[j[0]][0] / j[6], load[j[0]][1] / j[7]), max(ref[j[0]][0] / j[6], ref[j[0]][1] / j[7])) for j in joints if j[1] == "attach"]
            ef = [(load[j[0]][0] / j[6], ref[j[0]][0] / j[6]) for j in joints if j[1] == "attach"]
            e, ef = np.array(e), np.array(ef)
            line += f" | {label}: largest {e[:, 0].max():.3f} mean error {np.abs(e[:, 0] - e[:, 1]).mean():.4f} worst {np.abs(e[:, 0] - e[:, 1]).max():.3f} (force alone {np.abs(ef[:, 0] - ef[:, 1]).max():.3f})"
        print(line)


def main():
    if len(sys.argv) == 4 and sys.argv[2] == "--against":
        compare(sys.argv[1], sys.argv[3])
        return
    g, bodies, joints = read(sys.argv[1])
    names = sys.argv[2:]
    cases = [("kl 1e8", dict(kl=1e8)), ("kl 1e7", dict(kl=1e7)), ("kl 1e6", dict(kl=1e6)), ("kl 1e5", dict(kl=1e5)), ("ka x100", dict(kl=1e8, ka_scale=100.0)),
             ("no struts", dict(kl=1e8, struts=False))]
    results = []
    for label, kw in cases:
        out, u, total, moment = solve(g, bodies, joints, **kw)
        results.append({id(j): (f, t) for j, f, t in out})
        bend = np.abs(u[:, 3:] - np.average(u[:, 3:], axis=0)).max()
        worst = max((max(f / j[6], t / j[7]), k) for k, (j, f, t) in enumerate(out) if j[1] == "attach")
        print(f"{label:10s} worst attach ratio {worst[0]:.3f}, largest rotation {bend:.4f} rad")
    print("left over force", np.round(total, 2), "moment", np.round(moment, 2))
    print("columns: kspcore |", " | ".join(c[0] for c in cases))
    order = sorted(joints, key=lambda j: -j[8] / (j[6] if np.isfinite(j[6]) else 1e9))
    for j in order[: 14 if not names else None]:
        a, b = bodies[j[2]][0], bodies[j[3]][0]
        if names and not any(n in a or n in b for n in names):
            continue
        cols = " | ".join(f"{r[id(j)][0]:7.1f} {r[id(j)][1]:6.1f}" if id(j) in r else "      -      -" for r in results)
        print(f"{j[1]:6s} {a:26s}->{b:26s} ka {j[5]:9.0f} kspcore {j[8]:7.1f} {j[9]:6.1f} | {cols}")


main()
