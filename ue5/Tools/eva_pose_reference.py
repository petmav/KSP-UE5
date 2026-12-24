#!/usr/bin/env python
"""Poses of the kerbals (WP-UE-32), computed from the game's own type trees without the code or the files they are to check: the reference of
ctest ue5.eva_pose (core/tests/ue5/eva_pose_check.cpp) and of the Unreal test KspUe5.Eva.Pose for ue5/Source/KspShell/KspEvaPose.cpp.

    python -I ue5/Tools/eva_pose_reference.py --game "<vanilla game>" --lib <repo>/harness/lib --out <repo>/ue5/GameAssets
    python -I ue5/Tools/eva_pose_reference.py --synthetic <dir>      made-up kerbals: <dir>/eva with the files of extract_eva_models.py as well

Writes <out>/eva/pose_reference.json and .bin (gitignored like everything there). Every clip at four times, sixty blends of several states,
the parachutes' clips. Per pose the matrices of all bones and followed objects, in Unreal's axes (z, x, y) and centimetres, relative to the
kerbal's root; for some poses also skinned vertices.

The rules are those Unity documents for its legacy animation: layers from the top down take their weights out of what is left, several
states of a layer share when they add up to more than 1, an object moved with less than 1 in all is moved fully, additive states add their
difference to the clip's start. Whether the engine rounds or orders anything differently is not shown by this.
"""
import argparse
import bisect
import json
import math
import os
import random
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extract_eva_models as E  # noqa: E402  only the table of the parts, and for --synthetic the tool under test

ONCE, LOOP, PINGPONG, CLAMP = 1, 2, 4, 8


# ---- 4 x 4 matrices and quaternions, in double precision ----------------------------------------------------------------------------------

def matmul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def turn_matrix(q):
    """Columns are the turned axes: q * axis * q^-1."""
    cols = [qmul(qmul(q, tuple(float(i == j) for j in range(3)) + (0.0,)), (-q[0], -q[1], -q[2], q[3])) for i in range(3)]
    return [[cols[c][r] for c in range(3)] for r in range(3)]


def matrix(p, q, s):
    m = turn_matrix(q)
    return [[m[r][c] * s[c] for c in range(3)] + [p[r]] for r in range(3)] + [[0.0, 0.0, 0.0, 1.0]]


def inverse(m):
    a = [list(m[r]) + [float(r == c) for c in range(4)] for r in range(4)]
    for c in range(4):
        p = max(range(c, 4), key=lambda r: abs(a[r][c]))
        a[c], a[p] = a[p], a[c]
        a[c] = [x / a[c][c] for x in a[c]]
        for r in range(4):
            if r != c:
                a[r] = [x - a[r][c] * y for x, y in zip(a[r], a[c])]
    return [row[4:] for row in a]


def qmul(a, b):
    (ax, ay, az, aw), (bx, by, bz, bw) = a, b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by + ay * bw + az * bx - ax * bz,
            aw * bz + az * bw + ax * by - ay * bx, aw * bw - ax * bx - ay * by - az * bz)


def unit(q):
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def conj(q):
    return (-q[0], -q[1], -q[2], q[3])


def part_turn(q, w):
    """`w` of the turn q, the short way round."""
    if q[3] < 0:
        q = tuple(-x for x in q)
    axis = math.sqrt(q[0] ** 2 + q[1] ** 2 + q[2] ** 2)
    if axis < 1e-12:
        return (0.0, 0.0, 0.0, 1.0)
    angle = math.atan2(axis, q[3]) * w
    return tuple(x / axis * math.sin(angle) for x in q[:3]) + (math.cos(angle),)


# ---- the prefab, read from the type trees ---------------------------------------------------------------------------------------------------

class Curve:
    """Key frames as Bezier pieces: a cubic with the slopes m0, m1 over dt has the control points v0 + m0 dt / 3 and v1 - m1 dt / 3."""

    def __init__(self, keys, axes):
        self.t = [k["time"] for k in keys]
        self.v = [[k["value"][a] for a in axes] for k in keys]
        self.i = [[k["inSlope"][a] for a in axes] for k in keys]
        self.o = [[k["outSlope"][a] for a in axes] for k in keys]
        self.n = len(axes)

    def at(self, time):
        i = bisect.bisect_right(self.t, time) - 1
        if i < 0:
            v = self.v[0]
        elif i + 1 >= len(self.t):
            v = self.v[-1]
        else:
            dt = self.t[i + 1] - self.t[i]
            u = (time - self.t[i]) / dt
            v = []
            for a in range(self.n):
                p0, p3, m0, m1 = self.v[i][a], self.v[i + 1][a], self.o[i][a], self.i[i + 1][a]
                if math.isinf(m0) or math.isinf(m1):
                    v.append(p0)
                    continue
                p = [p0, p0 + m0 * dt / 3, p3 - m1 * dt / 3, p3]
                while len(p) > 1:
                    p = [x + (y - x) * u for x, y in zip(p, p[1:])]
                v.append(p[0])
        return unit(v) if self.n == 4 else tuple(v)


class Clip:
    def __init__(self, tree):
        self.name, self.curves, self.length = tree["m_Name"], [], 0.0
        for field, kind, axes in (("m_RotationCurves", "q", "xyzw"), ("m_PositionCurves", "p", "xyz"), ("m_ScaleCurves", "s", "xyz")):
            for c in tree[field]:
                keys = c["curve"]["m_Curve"]
                if keys:
                    self.curves.append((c["path"], kind, Curve(keys, axes)))
                    self.length = max(self.length, keys[-1]["time"])


def on_clip(time, length, wrap):
    if length <= 0:
        return 0.0
    if wrap == LOOP:
        return time % length
    if wrap == PINGPONG:
        t = time % (2 * length)
        return t if t <= length else 2 * length - t
    return min(max(time, 0.0), length)


class Prefab:
    def __init__(self, g, part_key, skins):
        """skins: mesh key -> (positions, weights, bone numbers, bind poses)."""
        self.g = g
        self.nodes, self.index, self.kids = [], {}, []
        root = g.ptr(part_key[0], g.mb_fields(part_key, "Part")["m_GameObject"])
        self._add(root, -1)
        eva_key = next(k for n, k in g.components(root) if n == "MonoBehaviour" and g.mb_class(k) == "KerbalEVA")
        manager = g.mb_fields(eva_key, "KerbalEVA")["Animations"]
        self.players = {0: self._clips(root)}
        self.tracks, self.skins, wanted = [], [], set()
        for i, (go, *_rest) in enumerate(self.nodes):
            for n, k in g.components(go):
                if n == "Animation" and i:
                    self.players[i] = self._clips(go)
                elif n == "MonoBehaviour" and g.mb_class(k) == "TrackRigObject":
                    f = g.mb_fields(k, "TrackRigObject")
                    if g.ptr(k[0], f["target"]) in self.index:
                        self.tracks.append((i, self.index[g.ptr(k[0], f["target"])], bool(f["keepInitialOffset"])))
                        wanted.add(i)
                elif n == "SkinnedMeshRenderer":
                    t = g.tt(k)
                    if not t["m_Enabled"]:
                        continue
                    bones = [self.index[g.ptr(k[0], b)] for b in t["m_Bones"]]
                    wanted.update(bones)
                    if len(bones) > 1:
                        self.skins.append((i, bones, skins(g.ptr(k[0], t["m_Mesh"]))))
                elif n in ("MeshRenderer", "Light"):
                    wanted.add(i)
        self.wanted = sorted(wanted)
        # KerbalAnimationManager.setupAnimation
        self.states = {}
        for a in manager.values():
            if not isinstance(a, dict) or "animationName" not in a:
                continue
            for name in [a["animationName"]] + (["jp_" + a["animationName"]] if a["hasJpVariant"] else []):
                old = self.states.get(name, {"mask": set()})
                mask = old["mask"]
                for p in a["addMixingTransforms"]:
                    mask |= self._below(self.index[g.ptr(eva_key[0], p)], a["addRecursive"])
                for m in a["specificMixingTransforms"]:
                    mask |= self._below(self.index[g.ptr(eva_key[0], m["transform"])], m["isRecursive"])
                self.states[name] = {"layer": a["layer"], "wrap": a["wrapMode"], "additive": a["blendMode"] == 1, "mask": mask}
        self.rest_world, self.rest_turn = self._place([n[2] for n in self.nodes])
        # TrackRigObject.Initialize with the prefab's root unturned
        self.offsets, self.under = [], {node: sorted(self._below(node, True)) for node, *_ in self.tracks}
        for node, target, _ in self.tracks:
            d = [self.rest_world[node][r][3] - self.rest_world[target][r][3] for r in range(3)]
            self.offsets.append((d, qmul(conj(self.rest_turn[target]), self.rest_turn[node])))

    def _add(self, go, parent):
        g = self.g
        t = next(g.tt(k) for n, k in g.components(go) if n == "Transform")
        i = len(self.nodes)
        trs = (tuple(t["m_LocalPosition"][a] for a in "xyz"), tuple(t["m_LocalRotation"][a] for a in "xyzw"), tuple(t["m_LocalScale"][a] for a in "xyz"))
        self.nodes.append((go, parent, trs, g.tt(go)["m_Name"]))
        self.kids.append([])
        self.index[go] = i
        for _, k in g.components(go):
            self.index[k] = i
        if parent >= 0:
            self.kids[parent].append(i)
        for c in g.children(go):
            self._add(c, i)

    def _clips(self, go):
        g, out = self.g, {}
        for n, k in g.components(go):
            if n == "Animation":
                for p in g.tt(k)["m_Animations"]:
                    c = g.ptr(k[0], p)
                    if c is not None:
                        clip = Clip(g.tt(c))
                        out[clip.name] = clip
        return out

    def _below(self, i, recursive):
        out = {i}
        if recursive:
            for c in self.kids[i]:
                out |= self._below(c, True)
        return out

    def _resolve(self, root, path):
        for name in path.split("/") if path else []:
            root = next((c for c in self.kids[root] if self.nodes[c][3] == name), None)
            if root is None:
                return None
        return root

    def _place(self, local, world=None, turn=None, only=None):
        """World matrices and turns; with `only`, those objects anew in the given lists."""
        if only is None:
            world, turn, only = [None] * len(local), [None] * len(local), range(len(local))
        for i in only:
            parent, (p, q, s) = self.nodes[i][1], local[i]
            m = matrix(p, q, s)
            world[i] = m if parent < 0 else matmul(world[parent], m)
            turn[i] = q if parent < 0 else unit(qmul(turn[parent], q))
        return world, turn

    def pose(self, plays):
        """plays: (node of the Animation component, clip name, time, weight) -> world matrices below the kerbal's root."""
        found = {}
        for on, name, time, weight in plays:
            clip = self.players[on][name]
            state = self.states.get(name) if on == 0 else None
            state = state or {"layer": 0, "wrap": LOOP, "additive": False, "mask": set()}
            t = on_clip(time, clip.length, state["wrap"])
            for path, kind, curve in clip.curves:
                node = self._resolve(on, path)
                if node is not None and (not state["mask"] or node in state["mask"]):
                    found.setdefault((node, kind), []).append((state["layer"], weight, curve, t, state["additive"]))
        local = [dict(zip("pqs", n[2])) for n in self.nodes]
        for (node, kind), entries in found.items():
            left, total = 1.0, None
            for layer in sorted({e[0] for e in entries if not e[4]}, reverse=True):
                rows = [e for e in entries if e[0] == layer and not e[4]]
                share = left / max(1.0, sum(e[1] for e in rows))
                for _, w, curve, t, _ in rows:
                    v = curve.at(t)
                    if total is None:
                        total = [0.0] * len(v)
                    sign = -1.0 if kind == "q" and sum(a * b for a, b in zip(total, v)) < 0 else 1.0
                    total = [a + b * w * share * sign for a, b in zip(total, v)]
                left -= share * sum(e[1] for e in rows)
            if total is not None and left < 1.0:
                local[node][kind] = unit(total) if kind == "q" else tuple(x / (1.0 - left) for x in total)
            for _, w, curve, t, additive in entries:
                if additive and kind == "q":
                    local[node]["q"] = unit(qmul(local[node]["q"], part_turn(qmul(conj(curve.at(0.0)), curve.at(t)), w)))
                elif additive and kind == "p":
                    local[node]["p"] = tuple(a + (b - c) * w for a, b, c in zip(local[node]["p"], curve.at(t), curve.at(0.0)))
        local = [(n["p"], n["q"], n["s"]) for n in local]
        world, turn = self._place(local)
        # TrackRigObject.Track, one after the other; what hangs on a moved object moves with it
        for (node, target, keep), (offset, offset_turn) in zip(self.tracks, self.offsets):
            q, p = turn[target], [world[target][r][3] for r in range(3)]
            if keep:
                q = qmul(q, offset_turn)
                m = turn_matrix(q)
                p = [p[r] + sum(m[r][c] * offset[c] for c in range(3)) for r in range(3)]
            up = self.nodes[node][1]
            at = [sum(inv * x for inv, x in zip(row, p + [1.0])) for row in inverse(world[up])[:3]] if up >= 0 else p
            local[node] = (tuple(at), qmul(conj(turn[up]), q) if up >= 0 else q, local[node][2])
            self._place(local, world, turn, self.under[node])
        return world


def unreal(m):
    """Rows of the 3 x 4 matrix between points in Unreal's axes: basis change B m B^-1 with B (x, y, z) = 100 (z, x, y)."""
    b = [[0, 0, 100.0, 0], [100.0, 0, 0, 0], [0, 100.0, 0, 0], [0, 0, 0, 1.0]]
    return matmul(matmul(b, m), inverse(b))[:3]


# ---- cases and output -----------------------------------------------------------------------------------------------------------------------

def cases(prefab, name, blends):
    rnd = random.Random(name)
    out = []
    for clip in prefab.players[0].values():
        for f in (0.0, 0.31, 0.77, 1.63):
            out.append([(0, clip.name, clip.length * f, 1.0)])
    for on, clips in prefab.players.items():
        for clip in clips.values() if on else ():
            for f in (0.0, 0.45, 1.0):
                out.append([(on, clip.name, clip.length * f, 1.0)])
    names = sorted(prefab.states)
    additive = [n for n in names if prefab.states[n]["additive"] and n in prefab.players[0]]
    masked = [n for n in names if prefab.states[n]["mask"] and n in prefab.players[0]]
    known = [n for n in names if n in prefab.players[0]]
    for i in range(blends):
        chosen = rnd.sample(known, min(len(known), rnd.randint(1, 3)))
        for pool, turn in ((additive, 2), (masked, 3)):
            if pool and i % turn == 0:
                chosen.append(rnd.choice(pool))
        out.append([(0, n, rnd.uniform(-1.0, 2.5) * prefab.players[0][n].length, round(rnd.uniform(0.05, 1.0), 3)) for n in dict.fromkeys(chosen)])
    return out


def write(out, prefabs, blends, skinned_cases=12, synthetic=False):
    blob, parts = bytearray(), {}

    def put(values):
        at = len(blob) // 4
        blob.extend(struct.pack("<%df" % len(values), *values))
        return at

    for name, prefab in prefabs.items():
        rows, listed = [], cases(prefab, name, blends)
        step = max(1, len(listed) // skinned_cases)
        for i, plays in enumerate(listed):
            world = prefab.pose(plays)
            row = {"plays": [{"on": o, "clip": c, "time": t, "weight": w} for o, c, t, w in plays],
                   "matrices": put([x for n in prefab.wanted for r in unreal(world[n]) for x in r])}
            if i % step == 0:
                row["skins"] = []
                for node, bones, (positions, weights, numbers, bind) in prefab.skins:
                    chosen = list(range(0, len(positions), max(1, len(positions) // 150)))
                    pal = [matmul(world[b], p) for b, p in zip(bones, bind)]
                    values = []
                    for v in chosen:
                        at = [0.0, 0.0, 0.0]
                        for w, n in zip(weights[v], numbers[v]):
                            for r in range(3):
                                at[r] += w * sum(a * b for a, b in zip(pal[n][r], tuple(positions[v]) + (1.0,)))
                        values += [at[2] * 100.0, at[0] * 100.0, at[1] * 100.0]
                    row["skins"].append({"node": node, "vertices": chosen, "values": put(values)})
            rows.append(row)
        parts[name] = {"nodes": prefab.wanted, "names": [prefab.nodes[n][3] for n in prefab.wanted], "nodeCount": len(prefab.nodes), "cases": rows}
        print("%-24s %4d poses, %3d objects each" % (name, len(rows), len(prefab.wanted)))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "pose_reference.bin"), "wb") as f:
        f.write(blob)
    with open(os.path.join(out, "pose_reference.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"schema": "ksp-ue5-eva-pose-reference/1", "synthetic": synthetic, "about": "ue5/Tools/eva_pose_reference.py", "parts": parts}, f)
        f.write("\n")


def unity_skins(g):
    """Vertices, weights and bind poses of a Mesh, through UnityPy."""
    from UnityPy.helpers.MeshHelper import MeshHandler

    def read(key):
        mesh = g.objs[key].read()
        h = MeshHandler(mesh)
        h.process()
        bind = [[[getattr(p, "e%d%d" % (r, c)) for c in range(4)] for r in range(4)] for p in mesh.m_BindPose]
        numbers = [n if isinstance(n, (tuple, list)) else (n,) for n in h.m_BoneIndices]
        weights = h.m_BoneWeights or [(1.0,)] * len(h.m_Vertices)
        return h.m_Vertices, weights, numbers, bind

    return read


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", help="the unmodded game copy (read only)")
    ap.add_argument("--lib", help="harness/lib (type trees of the game's scripts)")
    ap.add_argument("--out", help="the extraction root (ue5/GameAssets)")
    ap.add_argument("--synthetic", metavar="DIR", help="made-up kerbals instead of the game's")
    a = ap.parse_args()
    if a.synthetic:
        import test_extract_eva_models as T
        g, loader, skins = T.game()
        T.write_models(g, loader, skins, os.path.join(a.synthetic, "eva"))
        out, blends = os.path.join(a.synthetic, "eva"), 200
    else:
        if not a.game or not a.out:
            ap.error("--game and --out, or --synthetic")
        from ksp_unity import Game
        g = Game(a.game, a.lib)
        loader = next(k for k in g.all("MonoBehaviour") if g.mb_class(k) == "PartLoader")
        skins, out, blends = unity_skins(g), os.path.join(a.out, "eva"), 60
    listed = g.mb_fields(loader, "PartLoader")["parts"]
    prefabs = {}
    for name, i in E.PART_INDEX.items():
        key = g.ptr(loader[0], listed[i]["partPrefab"]) if i < len(listed) else None
        if key is not None:
            prefabs[name] = Prefab(g, key, skins)
    write(out, prefabs, blends, synthetic=bool(a.synthetic))
    return 0


if __name__ == "__main__":
    sys.exit(main())
