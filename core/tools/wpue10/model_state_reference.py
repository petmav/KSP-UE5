#!/usr/bin/env python3
"""WP-UE-10: independent reference of the model state of loaded parts -> core/tests/data/wpue10_model_state_reference.json.

Which transforms of a part's model are hidden, moved or re-parented by its modules, for the stock parts whose .mu files the repository holds in reduced form
(core/data/wheel_models, core/data/aero_models, core/tests/data/mucollider; origins and sha256 in their manifests). Computed from the part cfgs, the .mu files
and the decompiled C# only; no output of the C++ code is read. The .mu reader and the Transform hierarchy are the WP-29d ones (mu_wheel_reader.py,
wheel_model_reference.py), the module rules below are written from decompiled/KSP-Decompiled/Assembly-CSharp:

  variants    PartVariant.UpdateModel (PartVariant.cs:471-500): for every GAMEOBJECTS entry in cfg order the first transform with that name (pre-order, inactive
              ones included) is set active / inactive. `hidden` = the nodes that are not active in the hierarchy.
  jettison    ModuleJettison.SetupJettisonState (ModuleJettison.cs:344-432) after the variant: FetchActiveMeshTransform (:261) takes the first name whose
              object is active; no part on the bottom node (or already jettisoned) hides it, a part below shows it and a fairing goes to that part's
              transform with its world pose (:366-384). Jettison() (:136-231) detaches a shroud that is not a fairing.
  gimbals     ModuleGimbal.cs:176-191: initRot * AngleAxis(x, xMult * right) * AngleAxis(y, yMult * (flipYZ ? forward : up)); x, y = the actuation times the
              range of its sign times limiter times 0.01f (:226-227); the managed Quaternion product rounds once per component (Mono float rule).
  surfaces    ModuleControlSurface.AssumeDragCubePosition (:896-921): AngleAxis(ctrlSurfaceRange * action, right) * neutral, action = +-150f * 0.01f
              (maxAuthority, :83).
  animations  every clip with Transform curves: the local transforms after Animation.Sample at fixed fractions of the length.
  generic     ModuleAnimateGeneric: OnStart at animTime 0 (:250-283), Toggle (:197-232: speed +1, Play), then N frames of the animation update.
  ladder      RetractableLadder: the retracted pose and the first frames of Extend.
  damage      ModuleWheelDamage.OnStart (:176) shows the undamaged wheel, SetDamaged(true) (:372-379) the damaged one.
  constraints FXModuleLookAtConstraint.Track (:111-128) and FXModuleConstrainPosition.Track (:80-103), the modules in part order and the pairs in cfg order
              (a pair can move the target of an earlier one), after the part's clips were sampled at 0.4 of their length: the movers' poses in part space in
              float64. Compared with a tolerance: Quaternion.LookRotation is not capture-verified.

Native Unity maths: float32, one rounding per operation. The CRT's sinf / cosf are the correctly rounded double functions here; on Windows the script checks that
ucrtbase.dll gives the same bits for every angle it uses.

Run:  python -I core/tools/wpue10/model_state_reference.py > core/tests/data/wpue10_model_state_reference.json   (byte-reproducible, seed 1010)
      python -I core/tools/wpue10/model_state_reference.py --craft > core/tests/data/wpue10_kerbal_x_model_state.txt  (Kerbal X on the pad, for the C test)
"""
import ctypes
import hashlib
import json
import math
import os
import random
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "wp29d"))
import mu_wheel_reader as R  # noqa: E402
import wheel_model_reference as W  # noqa: E402

F = np.float32
CORE = os.path.normpath(os.path.join(HERE, "..", ".."))
MIRROR = os.path.join(CORE, "testdata", "GameData-mirror")
SEED = 1010
FRACTIONS = [0.0, 0.3, 0.71, 1.0]
D2R = 3.14159265358979323846


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


# ---- ConfigNode text ------------------------------------------------------------------------------------------------------------------------------------
class Cfg:
    def __init__(self, name):
        self.name, self.values, self.nodes = name, [], []

    def get(self, key, default=None):
        return next((v for k, v in self.values if k == key), default)

    def all(self, name):
        return [n for n in self.nodes if n.name == name]


def parse_cfg(text):
    tokens = []
    for line in text.replace("\r", "").split("\n"):
        line = line.split("//")[0]
        for piece in re.split(r"([{}])", line):
            if piece.strip():
                tokens.append(piece.strip())
    root = Cfg("")
    stack, pending = [root], None
    for t in tokens:
        if t == "{":
            n = Cfg(pending or "")
            stack[-1].nodes.append(n)
            stack.append(n)
            pending = None
        elif t == "}":
            stack.pop()
        elif "=" in t:
            k, v = t.split("=", 1)
            stack[-1].values.append((k.strip(), v.strip()))
        else:
            pending = t
    return root


def boolean(s, default=False):
    return default if s is None else s.strip().lower() == "true"


# ---- the models -----------------------------------------------------------------------------------------------------------------------------------------
def model_files():
    """GameData path of every .mu the repository has a reduced copy of -> (file, origin sha256, reduced sha256), in the order the core looks them up."""
    out = {}
    for d in ("wheel_models", "aero_models"):
        for rec in json.load(open(os.path.join(CORE, "data", d, "MANIFEST.json")))["parts"].values():
            for m in rec["models"]:
                out.setdefault(m["origin"], ("data/%s/%s" % (d, m["file"]), m["originalSha256"], m["sha256"]))
    for rec in json.load(open(os.path.join(CORE, "tests", "data", "mucollider_reference.json")))["parts"].values():
        out.setdefault(rec["mu"]["origin"], ("tests/data/" + rec["reduced"]["file"], rec["mu"]["sha256"], None))
    return out


def part_cfgs():
    out = set()
    for d in ("wheel_models", "aero_models"):
        out |= {rec["cfg"] for rec in json.load(open(os.path.join(CORE, "data", d, "MANIFEST.json")))["parts"].values()}
    out |= {rec["cfg"]["origin"] for rec in json.load(open(os.path.join(CORE, "tests", "data", "mucollider_reference.json")))["parts"].values()}
    return sorted(out)


class PartRig:
    """PartLoader.CompileModel's hierarchy (PartLoader.cs:1765, :1914-1927)"""

    def __init__(self, part, cfg_path, files):
        self.models, roots = [], []
        self.origins = []
        blocks = part.all("MODEL")
        if blocks:
            for b in blocks:
                origin = "GameData/" + b.get("model") + ".mu"
                m = {"parent": b.get("parent", "")}
                for k in ("scale", "position", "rotation"):
                    if b.get(k) is not None:
                        m[k] = [float(x) for x in b.get(k).replace(" ", "").split(",")]
                if m.pop("rotation", [0.0, 0.0, 0.0]) != [0.0, 0.0, 0.0]:
                    raise ValueError("a MODEL rotation is not covered")
                self.models.append(m)
                self.origins.append(origin)
        else:  # the first model of the cfg's directory
            d = os.path.dirname(cfg_path)
            mus = sorted((f for f in os.listdir(os.path.join(MIRROR, d)) if f.lower().endswith(".mu")), key=str.lower)
            self.origins.append(d + "/" + mus[0])
        missing = [o for o in self.origins if o not in files]
        if missing:
            raise KeyError(missing[0])
        self.files = [files[o] for o in self.origins]
        for f in self.files:
            roots.append(R.read_wheel_mu(open(os.path.join(CORE, f[0]), "rb").read())[1])
        rescale = F(part.get("rescaleFactor", "1.25"))
        self.model = W.build(roots, rescale, self.models)[0]
        self.nodes = W.preorder(self.model)
        self.index = {id(n): i for i, n in enumerate(self.nodes)}
        drop_empty(self)
        self.reset()

    def reset(self):
        for n in self.nodes:
            n.active = True
            n.lp, n.lr, n.ls = list(n.prefab[0]), list(n.prefab[1]), list(n.prefab[2])

    def find(self, name):
        return W.find(self.model, name) if name else None

    def find_all(self, name):
        return [n for n in self.nodes if n.name == name]

    def hidden(self, gone=()):
        out = []
        for i, n in enumerate(self.nodes):
            m = n
            while m is not None:
                if not m.active or m in gone:
                    out.append(i)
                    break
                m = m.parent
        return out

    def pose(self, n):
        return [W.hx(x) for x in list(n.lp) + list(n.lr) + list(n.ls)]

    def changed(self):
        out = {}
        for i, n in enumerate(self.nodes):
            if any(W.fbits(a) != W.fbits(b) for a, b in zip(list(n.lp) + list(n.lr) + list(n.ls), list(n.prefab[0]) + list(n.prefab[1]) + list(n.prefab[2]))):
                # -0 and 0 are the same pose
                if any(float(a) != float(b) for a, b in zip(list(n.lp) + list(n.lr) + list(n.ls), list(n.prefab[0]) + list(n.prefab[1]) + list(n.prefab[2]))):
                    out[str(i)] = self.pose(n)
        return out


# ---- native and managed quaternion maths ----------------------------------------------------------------------------------------------------------------
ANGLES = set()


def angle_axis(deg, axis):
    """Quaternion.AngleAxis (native; the capture-verified formulation: rad = deg / 360 * 2 * pi)."""
    rad = F(F(F(F(deg) / F(360)) * F(2)) * F(D2R))
    mag = F(math.sqrt(float(F(F(F(axis[0] * axis[0]) + F(axis[1] * axis[1])) + F(axis[2] * axis[2])))))
    if not mag > F(0.000001):
        return (F(0), F(0), F(0), F(1))
    half = F(rad * F(0.5))
    ANGLES.add(float(half))
    s = F(F(math.sin(float(half))) / mag)
    return (F(s * axis[0]), F(s * axis[1]), F(s * axis[2]), F(math.cos(float(half))))


def managed_mul(a, b):
    """UnityEngine.Quaternion.operator* (Quaternion.cs): the whole expression in float64, one rounding at the store (Mono float rule)."""
    ax, ay, az, aw = (float(x) for x in a)
    bx, by, bz, bw = (float(x) for x in b)
    return (F(aw * bx + ax * bw + ay * bz - az * by), F(aw * by + ay * bw + az * bx - ax * bz), F(aw * bz + az * bw + ax * by - ay * bx),
            F(aw * bw - ax * bx - ay * by - az * bz))


def conj(q):
    return (F(-q[0]), F(-q[1]), F(-q[2]), q[3])


def reparent(node, own, other):
    """Transform.SetParent(other, worldPositionStays: true): own / other = the part transforms (position 3, rotation 4)."""
    ps = W.part_space(node)
    off = W.qrot(own[3:7], ps[:3])
    world = [F(own[i] + off[i]) for i in range(3)]
    inv = conj(other[3:7])
    pos = W.qrot(inv, [F(world[i] - other[i]) for i in range(3)])
    rot = W.qmul(inv, W.qmul(own[3:7], ps[3:7]))
    return [W.hx(x) for x in list(pos) + list(rot) + list(ps[7:10])]


def rand_pose(rng, spread):
    while True:
        q = [rng.uniform(-1, 1) for _ in range(4)]
        n = math.sqrt(sum(x * x for x in q))
        if 0.1 < n <= 1.0:
            break
    return [F(rng.uniform(-spread, spread)) for _ in range(3)] + [F(x / n) for x in q]


# ---- the modules ----------------------------------------------------------------------------------------------------------------------------------------
def apply_variant(rig, variant):
    for go in variant.all("GAMEOBJECTS"):
        for name, value in go.values:
            n = rig.find(name)
            if n is not None:
                n.active = boolean(value)


def variants_of(part):
    for m in part.all("MODULE"):
        if m.get("name") == "ModulePartVariants":
            return m.all("VARIANT")
    return []


def jettison_cases(rig, module, variants, rng):
    """ModuleJettison in a flight scene, for every variant (None: a part without variants)."""
    out = []
    names = module.get("jettisonName", "Fairing").split(",")
    ignore, fairing = boolean(module.get("ignoreNodes")), boolean(module.get("isFairing"), True)
    decouple, check = boolean(module.get("decoupleEnabled"), True), boolean(module.get("checkBottomNode"))
    for vi, v in variants:
        for below in (False, True):
            rig.reset()
            if v is not None:
                apply_variant(rig, v)
            t = next((n for n in (rig.find(x) for x in names) if n is not None and n.active), None)
            if not ignore and t is not None:
                t.active = below
            case = {"variant": vi, "below": below, "transform": -1 if t is None else rig.index[id(t)], "reparented": None}
            gone = []
            if fairing and below and t is not None and decouple:
                own, other = rand_pose(rng, 40.0), rand_pose(rng, 40.0)
                case["own"], case["other"] = [W.hx(x) for x in own], [W.hx(x) for x in other]
                case["reparented"] = reparent(t, own, other)
            case["hidden"] = rig.hidden()
            # Jettison(): a shroud that is no fairing becomes an object of its own; the bottom node check refuses it with a part below
            if t is not None and not (check and below) and not fairing:
                gone = [t]
            case["hiddenAfterJettison"] = rig.hidden(gone)
            out.append(case)
    rig.reset()
    return out


def gimbal_cases(rig, module):
    f = lambda k, d: F(module.get(k, d))
    rng_ = f("gimbalRange", "10")
    xp, yp, xn, yn = f("gimbalRangeXP", "-1"), f("gimbalRangeYP", "-1"), f("gimbalRangeXN", "-1"), f("gimbalRangeYN", "-1")
    xp = rng_ if xp < 0 else xp  # OnLoad (:296)
    yp = rng_ if yp < 0 else yp
    xn = xp if xn < 0 else xn
    yn = yp if yn < 0 else yn
    limiter = f("gimbalLimiter", "100")
    respond, speed = boolean(module.get("useGimbalResponseSpeed")), f("gimbalResponseSpeed", "10")
    xm, ym = f("xMult", "1"), f("yMult", "1")
    flip = boolean(module.get("flipYZ"))
    nodes = rig.find_all(module.get("gimbalTransformName", "gimbal"))
    cases = []
    for px, py in ((1.0, 0.0), (-0.35, 0.0), (0.0, 0.62), (0.8, -1.0)):
        x = F(float(F(px)) * float(xp if px > 0 else xn) * float(limiter) * float(F(0.01)))
        y = F(float(F(py)) * float(yp if py > 0 else yn) * float(limiter) * float(F(0.01)))
        if respond:  # Mathf.Lerp(0, x, speed * 0.02f)
            t = min(1.0, max(0.0, float(F(float(speed) * float(F(0.02))))))
            x, y = F(0.0 + (float(x) - 0.0) * t), F(0.0 + (float(y) - 0.0) * t)
        qx = angle_axis(x, (F(xm * F(1)), F(xm * F(0)), F(xm * F(0))))
        ay = (F(0), F(0), F(1)) if flip else (F(0), F(1), F(0))
        qy = angle_axis(y, tuple(F(a * ym) for a in ay))
        cases.append({"pitch": px, "local_y": py,
                      "rotations": [[W.hx(c) for c in managed_mul(managed_mul(n.prefab[1], qx), qy)] for n in nodes]})
    return {"name": module.get("gimbalTransformName", "gimbal"), "nodes": [rig.index[id(n)] for n in nodes], "init": [[W.hx(c) for c in n.prefab[1]] for n in nodes],
            "enabled": [boolean(module.get(k), True) for k in ("enablePitch", "enableYaw", "enableRoll")], "cases": cases}


def surface_cases(rig, module):
    n = rig.find(module.get("transformName", "obj_ctrlSrf"))
    if n is None:
        return None
    rng_ = F(module.get("ctrlSurfaceRange", "15"))
    out = {"node": rig.index[id(n)], "cases": {}}
    full = float(F(150.0 * float(F(0.01))))
    for name, action in (("neutral", 0.0), ("fullDeflectionPos", full), ("fullDeflectionNeg", -full)):
        q = angle_axis(F(float(rng_) * action), (F(1), F(0), F(0)))
        out["cases"][name] = [W.hx(c) for c in managed_mul(q, n.prefab[1])]
    return out


def clips_of(rig):
    """(component index, owner, component, clip) in pre-order"""
    out, k = [], 0
    for n in rig.nodes:
        if n.src is None:
            continue
        for a in n.src.anims:
            for c in a["clips"]:
                out.append((k, n, a, c))
            k += 1
    return out


def clip_length(c):
    return max([F(k[0]) for cu in c["curves"] for k in cu["keys"]] or [F(0)])


def drop_empty(rig):
    """A curve without keys (turboJet.mu, the rotation of NozzleInner) leaves its property alone. UNVERIFIED (native AnimationClip.SetCurve)."""
    for _, _, _, c in clips_of(rig):
        c["curves"] = [cu for cu in c["curves"] if cu["keys"]]


def has_transform_curves(owner, c):
    return any(cu["type"] == 0 and cu["prop"] in W.PROPS and (cu["path"] == "" or W.find_path(owner, cu["path"]) is not None) for cu in c["curves"])


def animation_cases(rig):
    out = []
    for comp, owner, a, c in clips_of(rig):
        if not has_transform_curves(owner, c):
            continue
        length = clip_length(c)
        rec = {"component": comp, "owner": rig.index[id(owner)], "clip": c["name"], "length": W.hx(length), "auto": bool(a["playAutomatically"] and a["default"]), "samples": []}  # no default clip name, no Animation.clip (PartReader.cs:869)
        for fr in FRACTIONS:
            t = F(F(fr) * length)
            rig.reset()
            W.sample(rig.nodes, owner, c, t)
            rec["samples"].append({"t": W.hx(t), "nodes": rig.changed()})
        out.append(rec)
    rig.reset()
    return out


def generic_cases(rig, part):
    out = []
    for mi, m in enumerate(part.all("MODULE")):
        if m.get("name") != "ModuleAnimateGeneric":
            continue
        name = m.get("animationName", "")
        hit = next(((k, o, a, c) for k, o, a, c in clips_of(rig) if c["name"] == name), None)
        if hit is None or not has_transform_curves(hit[1], hit[3]):
            continue
        _, owner, _, clip = hit
        length = clip_length(clip)
        rig.reset()
        W.sample(rig.nodes, owner, clip, F(0))
        rec = {"module": mi, "clip": name, "length": W.hx(length), "start": rig.changed(), "frames": [], "allowDeployLimit": boolean(m.get("allowDeployLimit"))}
        # Toggle: animSwitch false, speed 1, Play; the update adds speed * deltaTime (0.02) per frame; a Once state that passes its end stops there
        t, frame = F(0), 0
        wrap_once = clip["wrap"] in (0, 1)
        total = int(math.ceil(float(length) / 0.02)) + 3
        want = {1, 7, total // 2, total}
        while frame < total:
            frame += 1
            if t is not None:
                t = F(t + F(F(1) * F(0.02)))
                if t >= length and wrap_once:
                    t = None
            if frame in want:
                rig.reset()
                W.sample(rig.nodes, owner, clip, length if t is None else t)
                rec["frames"].append({"frame": frame, "nodes": rig.changed()})
        out.append(rec)
    rig.reset()
    return out


def ladder_cases(rig, part):
    """RetractableLadder: Retracted = normalizedTime 1, speed 0 (:178-182); Extend (flight) = speed -1, Play (:203-204); ClampForever (:174)."""
    for m in part.all("MODULE"):
        if m.get("name") != "RetractableLadder":
            continue
        name = m.get("ladderRetractAnimationName", "Retract")
        _, owner, _, clip = next(x for x in clips_of(rig) if x[3]["name"] == name)
        length = clip_length(clip)
        rig.reset()
        W.sample(rig.nodes, owner, clip, length)
        rec = {"clip": name, "length": W.hx(length), "retracted": rig.changed(), "frames": []}
        t = length
        for frame in range(1, 26):
            t = max(F(t + F(F(-1) * F(0.02))), F(0))
            if frame in (1, 10, 25):
                rig.reset()
                W.sample(rig.nodes, owner, clip, t)
                rec["frames"].append({"frame": frame, "nodes": rig.changed()})
        rig.reset()
        return rec
    return None


def damage_cases(rig, part):
    for m in part.all("MODULE"):
        if m.get("name") == "ModuleWheelDamage":
            dmg, und = rig.find(m.get("damagedTransformName", "")), rig.find(m.get("undamagedTransformName", ""))
            if dmg is None and und is None:
                return None
            out = {}
            for state in (False, True):
                rig.reset()
                if dmg is not None:
                    dmg.active = state
                if und is not None:
                    und.active = not state
                out["damaged" if state else "whole"] = rig.hidden()
            rig.reset()
            return out
    return None


class Frame64:
    """the hierarchy in float64: local transforms as numpy arrays"""

    def __init__(self, rig):
        self.lp = {id(n): np.array([float(x) for x in n.lp]) for n in rig.nodes}
        self.lr = {id(n): np.array([float(x) for x in n.lr]) for n in rig.nodes}
        self.ls = {id(n): np.array([float(x) for x in n.ls]) for n in rig.nodes}

    @staticmethod
    def mul(a, b):
        v = a[3] * b[:3] + b[3] * a[:3] + np.cross(a[:3], b[:3])
        return np.append(v, a[3] * b[3] - np.dot(a[:3], b[:3]))

    @staticmethod
    def conj(q):
        return np.array([-q[0], -q[1], -q[2], q[3]]) / np.dot(q, q)

    @classmethod
    def rot(cls, q, v):
        return cls.mul(cls.mul(q, np.append(v, 0.0)), cls.conj(q))[:3]

    def pose(self, n):
        p, r = self.lp[id(n)], self.lr[id(n)]
        m = n.parent
        while m is not None:
            p = self.lp[id(m)] + self.rot(self.lr[id(m)], self.ls[id(m)] * p)
            r = self.mul(self.lr[id(m)], r)
            m = m.parent
        return p, r

    def set_rotation(self, n, r):
        self.lr[id(n)] = r if n.parent is None else self.mul(self.conj(self.pose(n.parent)[1]), r)

    def set_position(self, n, p):
        if n.parent is not None:
            pp, pr = self.pose(n.parent)
            p, m = self.rot(self.conj(pr), p - pp), n.parent
            scale = np.array([1.0, 1.0, 1.0])
            while m is not None:
                scale, m = scale * self.ls[id(m)], m.parent
            if np.ptp(scale) > 1e-6 * abs(scale[0]):
                raise ValueError("a non-uniform scale above a constrained transform is not covered")
            p = p / scale
        self.lp[id(n)] = p

    @classmethod
    def look(cls, forward, up):
        """z axis along forward, y axis in the half plane of up: a rotation about y (heading) then x (elevation), up = (0, 1, 0)"""
        assert tuple(up) == (0.0, 1.0, 0.0)
        heading, elevation = math.atan2(forward[0], forward[2]), -math.atan2(forward[1], math.hypot(forward[0], forward[2]))
        return cls.mul(np.array([0.0, math.sin(heading / 2), 0.0, math.cos(heading / 2)]), np.array([math.sin(elevation / 2), 0.0, 0.0, math.cos(elevation / 2)]))


def constraint_cases(rig, part):
    out = []
    rig.reset()
    for _, owner, _, c in clips_of(rig):
        W.sample(rig.nodes, owner, c, F(clip_length(c) * F(0.4)))
    frame = Frame64(rig)
    rig.reset()
    for mi, m in enumerate(part.all("MODULE")):
        kind = {"FXModuleLookAtConstraint": "CONSTRAINLOOKFX", "FXModuleConstrainPosition": "CONSTRAINFX"}.get(m.get("name"))
        if kind is None:
            continue
        rec = {"module": mi, "kind": m.get("name"), "position": boolean(m.get("matchPosition")), "rotation": boolean(m.get("matchRotation")), "pairs": []}
        for c in m.all(kind):
            target, movers = rig.find(c.get("targetName", "")), rig.find_all(c.get("rotatorsName" if kind == "CONSTRAINLOOKFX" else "moversName", ""))
            if target is None or not movers:
                continue
            for mv in movers:
                rec["pairs"].append({"mover": rig.index[id(mv)], "target": rig.index[id(target)]})
                mp, tp = frame.pose(mv), frame.pose(target)
                if kind == "CONSTRAINLOOKFX":
                    if np.linalg.norm(tp[0] - mp[0]) < 1e-4:
                        raise ValueError("a look-at target on its mover is not covered")
                    frame.set_rotation(mv, frame.look(tp[0] - mp[0], (0.0, 1.0, 0.0)))
                else:
                    if rec["position"]:
                        frame.set_position(mv, tp[0])
                    if rec["rotation"]:
                        frame.set_rotation(mv, tp[1])
        out.append(rec)
    if not out:
        return None
    movers = sorted({p["mover"] for r in out for p in r["pairs"]})
    poses = {str(i): [float("%.12g" % x) for x in np.concatenate(frame.pose(rig.nodes[i]))] for i in movers}
    return {"modules": out, "movers": poses}


# ---- a craft on the launch pad (ctest capi.model_state) -------------------------------------------------------------------------------------------------
CRAFT = "harness/inputs/Ships/VAB/Kerbal X.craft"
UPGRADE = {"liquidEngine1-2": "liquidEngineMainsail.v2"}  # SaveUpgradePipeline/v1120_liquidEngine1_2.cs:20-21


def craft_expectations(files):
    """What the snapshot's node list must say about the craft's parts, as text for a C program (one block per part type):

      part <name> <parts of that type> <rig nodes>
      hidden <count> <node>...            every node that is not drawn, all the time (variant switches, shrouds)
      free <node>                         moved by the wheel physics: not checked
      pose <start|gear> <node> <10 hex>   local position, rotation, scale: at rest, and after the gear action group ran its course; every node without a line is
                                          at the rig's default
      look <node> <7 numbers>             pose in part space, float64 (look-at / constrain pistons at rest)
      ride <node> <part name> <10 numbers>  re-parented: pose relative to that part, float64, from the craft's part positions
      swing <node> <degrees> <0|1>        a gimbal or control surface: at the default without input; within that angle with it; 1: moves in the first stage
      end
    """
    root = parse_cfg(open(os.path.join(CORE, "..", CRAFT), encoding="utf-8-sig").read())
    cfgs = {}
    for cfg in part_cfgs():
        p = parse_cfg(open(os.path.join(MIRROR, cfg), encoding="utf-8-sig").read()).all("PART")[0]
        cfgs[p.get("name").replace("_", ".")] = (p, cfg)
    kinds, by_id = {}, {}
    for p in root.all("PART"):
        craft_name, uid = p.get("part").rsplit("_", 1)
        by_id[uid] = p
        kinds.setdefault(UPGRADE.get(craft_name, craft_name), []).append(p)
    vec = lambda s: np.array([float(x) for x in s.split(",")])
    first_stage = max(int(p.get("istg")) for p in root.all("PART"))
    lines, gear_frames = ["craft %s %s" % (sha(os.path.join(CORE, "..", CRAFT)), CRAFT)], 0
    for name in sorted(k for k in kinds if k in cfgs):
        part, cfg = cfgs[name]
        try:
            rig, posed = PartRig(part, cfg, files), PartRig(part, cfg, files)  # `rig`: the active flags; `posed`: the poses
        except KeyError:
            continue
        parts = kinds[name]
        saved = lambda p, module: next((m for m in p.all("MODULE") if m.get("name") == module), Cfg(""))
        lines.append("part %s %d %d" % (name, len(parts), len(rig.nodes)))
        poses, free, extra = {}, set(), []
        variants = variants_of(part)
        if any(v.all("GAMEOBJECTS") for v in variants):  # ModulePartVariants.cs:217 GetVariantIndex: 0 for a name it does not know; :440 baseVariant, :452 selectedVariant
            module = next(m for m in part.all("MODULE") if m.get("name") == "ModulePartVariants")
            chosen = {saved(p, "ModulePartVariants").get("selectedVariant", module.get("baseVariant")) for p in parts}
            assert len(chosen) == 1 and module.get("baseVariant") is not None
            apply_variant(rig, next((v for v in variants if v.get("name") in chosen), variants[0]))
        for m in part.all("MODULE"):
            kind = m.get("name")
            if kind == "ModuleJettison":
                node_name = m.get("bottomNodeName", "bottom")
                attached = {next((v.split(",")[1].split("_")[1] for k, v in p.values if k == "attN" and v.split(",")[0] == node_name), None) for p in parts}
                gone = {boolean(saved(p, "ModuleJettison").get("isJettisoned")) for p in parts}
                assert len(attached) == 1 and len(gone) == 1
                below, gone = attached.pop(), gone.pop()
                t = next(n for n in (rig.find(x) for x in m.get("jettisonName", "Fairing").split(",")) if n is not None and n.active)
                t.active = below is not None and not gone
                if t.active and boolean(m.get("isFairing"), True):
                    own, other = parts[0], by_id[below]
                    frame = Frame64(rig)
                    pos, rot = frame.pose(t)
                    q, inv = vec(own.get("rot")), Frame64.conj(vec(other.get("rot")))
                    pos = Frame64.rot(inv, vec(own.get("pos")) + Frame64.rot(q, pos) - vec(other.get("pos")))
                    rot = Frame64.mul(inv, Frame64.mul(q, rot))
                    scale = [float(x) for x in W.part_space(t)[7:10]]
                    extra.append("ride %d %s %s" % (rig.index[id(t)], other.get("part").rsplit("_", 1)[0], " ".join("%.9g" % x for x in list(pos) + list(rot) + scale)))
            elif kind in ("ModuleGimbal", "ModuleControlSurface"):
                active = all(int(p.get("istg")) == first_stage for p in parts) if kind == "ModuleGimbal" else True
                angle = float(m.get("gimbalRange", "10") if kind == "ModuleGimbal" else m.get("ctrlSurfaceRange", "15"))
                nodes = rig.find_all(m.get("gimbalTransformName", "gimbal")) if kind == "ModuleGimbal" else [rig.find(m.get("transformName", "obj_ctrlSrf"))]
                extra += ["swing %d %.9g %d" % (rig.index[id(n)], angle, active) for n in nodes]
            elif kind in ("ModuleWheelSuspension", "ModuleWheelBogey", "ModuleWheelBase"):
                n = rig.find(m.get({"ModuleWheelSuspension": "suspensionTransformName", "ModuleWheelBogey": "bogeyTransformName",
                                    "ModuleWheelBase": "wheelColliderTransformName"}[kind], ""))
                if n is not None:
                    free.add(rig.index[id(n)])
            elif kind == "ModuleWheelDeployment":  # ModuleWheelDeployment.cs:244-277: normalizedTime = position; deployed: deployedPosition
                assert {(saved(p, kind).get("stateString"), saved(p, kind).get("position")) for p in parts} == {("Retracted", "0")}
                owner, clip = next((o, c) for _, o, _, c in clips_of(posed) if c["name"] == m.get("animationStateName"))
                length = clip_length(clip)
                for phase, at in (("start", 0.0), ("gear", float(m.get("deployedPosition", "1")))):
                    posed.reset()
                    W.sample(posed.nodes, owner, clip, F(F(at) * length))
                    poses[phase] = posed.changed()
                gear_frames = max(gear_frames, int(math.ceil(float(length) / float(m.get("extendDurationFactor", "1")) / 0.02)))
            elif kind == "RetractableLadder":  # RetractableLadder.cs:178-182
                assert {saved(p, kind).get("StateName") for p in parts} == {"Retracted"}
                poses["start"] = poses["gear"] = ladder_cases(posed, part)["retracted"]
                toggles = {saved(p, kind).all("ACTIONS")[0].all("ToggleAction")[0].get("actionGroup") for p in parts}
                if toggles == {"Gear"}:  # the player bound it to the gear group: Extend, speed -1 (:203) down to the clip's start
                    owner, clip = next((o, c) for _, o, _, c in clips_of(posed) if c["name"] == m.get("ladderRetractAnimationName", "Retract"))
                    posed.reset()
                    W.sample(posed.nodes, owner, clip, F(0))
                    poses["gear"] = posed.changed()
                    gear_frames = max(gear_frames, int(math.ceil(float(clip_length(clip)) / 0.02)))
        constraints = constraint_cases(posed, part) if not clips_of(posed) else None  # at rest: nothing else moves the pistons of the engines
        if constraints:
            extra += ["look %s %s" % (i, " ".join("%.9g" % x for x in v)) for i, v in sorted(constraints["movers"].items(), key=lambda kv: int(kv[0]))]
        hidden = rig.hidden()
        lines.append(" ".join(["hidden", str(len(hidden))] + [str(i) for i in hidden]))
        lines += ["free %d" % i for i in sorted(free)]
        for phase, nodes in sorted(poses.items()):
            lines += ["pose %s %s %s" % (phase, i, " ".join(v)) for i, v in sorted(nodes.items(), key=lambda kv: int(kv[0])) if int(i) not in free]
        lines += extra + ["end"]
    lines.insert(1, "gear_frames %d" % gear_frames)
    return "\n".join(lines) + "\n"


def main():
    sys.stdout.reconfigure(newline="\n")  # the same bytes on every platform
    if sys.argv[1:] == ["--craft"]:
        sys.stdout.write(craft_expectations(model_files()))
        return
    rng = random.Random(SEED)
    files = model_files()
    out = {"format": "kspcore-wpue10-model-state/1",
           "note": "independent python reference of the model state the part modules set (hidden nodes, local poses, re-parented shrouds); "
                   "tools/wpue10/model_state_reference.py, seed %d; float32 bit patterns as hex, node numbers = pre-order of PartLoader.CompileModel's hierarchy" % SEED,
           "parts": {}}
    skipped = {}
    for cfg in part_cfgs():
        path = os.path.join(MIRROR, cfg)
        part = parse_cfg(open(path, encoding="utf-8-sig").read()).all("PART")[0]
        name = part.get("name").replace("_", ".")
        try:
            rig = PartRig(part, cfg, files)
        except KeyError as e:
            skipped[name] = str(e.args[0])
            continue
        rec = {"cfg": cfg, "cfgSha256": sha(path), "mu": [{"file": f[0], "origin": o, "originalSha256": f[1], "sha256": sha(os.path.join(CORE, f[0]))}
                                                          for o, f in zip(rig.origins, rig.files)],
               "nodes": len(rig.nodes)}
        for f in rig.files:
            if f[2] is not None and f[2] != sha(os.path.join(CORE, f[0])):
                raise SystemExit("%s differs from its manifest" % f[0])
        variants = variants_of(part)
        switched = [(i, v) for i, v in enumerate(variants) if v.all("GAMEOBJECTS")]
        if switched:
            rec["variants"] = []
            for i, v in switched:
                rig.reset()
                apply_variant(rig, v)
                rec["variants"].append({"index": i, "name": v.get("name"), "hidden": rig.hidden()})
            rig.reset()
        for m in part.all("MODULE"):
            if m.get("name") == "ModuleJettison":
                rec["jettison"] = {"isFairing": boolean(m.get("isFairing"), True), "bottomNodeName": m.get("bottomNodeName", "bottom"),
                                   "cases": jettison_cases(rig, m, switched or [(-1, None)], rng)}
            elif m.get("name") == "ModuleGimbal":
                rec["gimbal"] = gimbal_cases(rig, m)
            elif m.get("name") == "ModuleControlSurface":
                rec["surface"] = surface_cases(rig, m)
        for key, value in (("animations", animation_cases(rig)), ("generic", generic_cases(rig, part)), ("ladder", ladder_cases(rig, part)), ("damage", damage_cases(rig, part)),
                           ("constraints", constraint_cases(rig, part))):
            if value:
                rec[key] = value
        out["parts"][name] = rec
    out["skipped"] = skipped  # parts one of whose .mu files is not in the repository
    if sys.platform == "win32":
        crt = ctypes.CDLL("ucrtbase")
        crt.sinf.restype = crt.cosf.restype = ctypes.c_float
        crt.sinf.argtypes = crt.cosf.argtypes = [ctypes.c_float]
        bad = [a for a in ANGLES if F(crt.sinf(a)) != F(math.sin(a)) or F(crt.cosf(a)) != F(math.cos(a))]
        print("%d half angles, ucrtbase differs from the rounded double function on %d: %s" % (len(ANGLES), len(bad), bad), file=sys.stderr)
    json.dump(out, sys.stdout, indent=None, separators=(",", ":"), sort_keys=True)
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()
