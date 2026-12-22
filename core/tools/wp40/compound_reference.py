"""WP-40c: independent reference for CompoundPart's editor flow (CompoundPart.cs) and CModuleLinkedMesh (CompoundParts/CModuleLinkedMesh.cs)
-> tests/data/wp40c_compound_reference.json. Written from the decompiled C#; no kspcore code.

The scene is scripted: poses, the hits of the two physics queries, the mouse button and the Delete key are inputs of each step. The strut / fuel line
models are not in the repository, so the named transforms of the model are a SYNTHETIC RIG (RIG below, not game data); the flow and the transform
arithmetic are what is compared, not stock geometry.

Usage: python -I core/tools/wp40/compound_reference.py > core/tests/data/wp40c_compound_reference.json
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import editor_reference as E  # noqa: E402
import session_ref_lib as L  # noqa: E402

F = np.float32
v3, vadd, vsub, vmul, vdiv = E.v3, E.vadd, E.vsub, E.vmul, E.vdiv
qmul, qrot, conj = E.qmul, E.qmul_vec, E.conj
ZERO, QID = v3(0.0, 0.0, 0.0), E.QID
MAX_LENGTH, SCALE_FACTOR, LINE_MIN = F(10.0), F(1.25), F(0.01)
RADIAL, MIRROR = 0, 1
RIGHT, FORWARD = v3(1.0, 0.0, 0.0), v3(0.0, 0.0, 1.0)


def hexf(x):
    return L.hexf(x)


def quat(x, y, z, w):
    return E.normalize_safe((F(x), F(y), F(z), F(w)))


# the synthetic rig: name -> (position, rotation) in part space; endCap in the space of the target anchor; anchorParent: obj_targetAnchor's parent
RIG = {"line": (v3(0.0, 0.0, 0.1), quat(0.0, 0.1, 0.0, 1.0)), "targetAnchor": (v3(0.0, 0.0, 0.5), QID), "startCap": (v3(0.0, 0.0, 0.0), QID),
       "endCap": (v3(0.0, 0.0, -0.05), QID), "targetCollider": (v3(0.0, 0.0, 0.5), QID), "anchorParent": (ZERO, quat(0.2, 0.0, 0.1, 1.0))}


def vmag(a):
    return E.mag(a)


class Body:
    """a part: pose plus the identifiers CompoundPart reads"""

    def __init__(self, i, pos, rot):
        self.i, self.pos, self.rot = i, pos, rot
        self.craftID, self.persistentId = 100 + i, 9000 + i

    def tp(self, p):
        return vadd(qrot(self.rot, p), self.pos)

    def itp(self, p):
        return qrot(conj(self.rot), vsub(p, self.pos))

    def itd(self, d):
        return qrot(conj(self.rot), d)


class Strut(Body):
    def __init__(self, scene, i, pos, rot, endcap):
        super().__init__(i, pos, rot)
        self.scene, self.endcap = scene, endcap
        self.direction, self.targetPosition, self.targetRotation = ZERO, ZERO, (F(0), F(0), F(0), F(0))   # field defaults (:23-27)
        self.wTgtPos, self.wTgtRot = ZERO, (F(0), F(0), F(0), F(0))       # private fields, no initialiser
        self.target, self.hooked, self.tgtId, self.tpersID = None, None, 0, 0
        self.attachState = 0        # Detached, Attaching, Attached
        self.symMethod, self.counterparts = RADIAL, []
        self.tweakStarted, self.tweakEnded = False, True
        self.hit = None             # (part, point, normal, distance); None = the zeroed RaycastHit
        # CModuleLinkedMesh
        self.tweaking = False
        self.anchorPos = self.tp(RIG["targetAnchor"][0])
        self.anchorRot = qmul(self.rot, RIG["targetAnchor"][1])
        self.lineLocal = RIG["line"][1]
        self.lineRot = qmul(self.rot, self.lineLocal)
        self.lineScaleZ = F(1.0)
        self.startCapLocal, self.endCapLocal = RIG["startCap"][1], RIG["endCap"][1]
        # OnStart
        self.active = {"line": False, "targetAnchor": False, "startCap": True, "endCap": True, "targetCollider": False}

    # ---- CModuleLinkedMesh ----
    def on_target_set(self):                                             # :137
        for n in ("endCap", "startCap", "targetCollider", "line", "targetAnchor"):
            if n != "endCap" or self.endcap:
                self.active[n] = True
        self.track(True, self.direction, self.targetPosition, self.targetRotation)

    def on_target_lost(self):                                            # :187 (editor: the start cap stays)
        self.active["targetAnchor"] = False
        self.active["line"] = False
        if self.endcap:
            self.active["endCap"] = False
        self.active["targetCollider"] = False
        self.scene.log.append("clearGrab")

    def on_preview(self, rDir, rPos, rRot):                              # :214
        on = rDir != ZERO and float(E.sqr_mag(rPos)) <= float(MAX_LENGTH) * float(MAX_LENGTH)
        self.active["line"] = on
        self.active["targetAnchor"] = on
        if self.endcap:
            self.active["endCap"] = on
        self.track(True, rDir, rPos, rRot)

    def set_line(self, world):
        self.lineLocal = qmul(conj(self.rot), world)
        self.lineRot = qmul(self.rot, self.lineLocal)

    def track(self, set_anchor, rDir, rPos, rRot):                       # :243
        if not self.tweaking:
            if set_anchor:
                self.anchorPos = self.tp(rPos)
                self.anchorRot = qmul(self.rot, rRot)
        else:
            self.targetPosition = self.itp(self.anchorPos)
            self.targetRotation = qmul(conj(qmul(self.rot, RIG["anchorParent"][1])), self.anchorRot)
            self.update_world_values()
        line_pos = self.tp(RIG["line"][0])
        if self.endcap:
            end_pos = vadd(qrot(self.anchorRot, RIG["endCap"][0]), self.anchorPos)
            v = vsub(line_pos, end_pos)
        else:
            v = vsub(self.pos, self.anchorPos)
        if v != ZERO:
            m = vmag(v)
            if float(m) < float(LINE_MIN):
                self.active["line"] = False
            else:
                self.active["line"] = True
                self.set_line(L.look_rotation(vdiv(v, m), qrot(self.rot, FORWARD)))
                self.lineScaleZ = F(float(m) * float(SCALE_FACTOR))
                if self.endcap:
                    self.endCapLocal = qmul(conj(self.anchorRot), self.lineRot)
        self.startCapLocal = qmul(conj(self.rot), self.lineRot)

    def select_tweak_target(self, mouse):                                # :93
        screen = lambda p: (E.f(float(p[0]) * 100.0), E.f(float(p[1]) * 100.0), p[2])
        a = vmag(vsub(mouse, screen(self.pos)))
        b = vmag(vsub(mouse, screen(self.anchorPos)))
        self.tweaking = float(b) < float(a)

    # ---- CompoundPart ----
    def lock(self, on):
        self.scene.locked = on

    def set_target(self, tgt):                                           # :639
        if self.target is not None:
            self.dump_target()
        self.target = tgt
        if tgt.i in self.scene.frozen:
            self.target = None
            return False
        self.hooked = tgt
        self.tgtId, self.tpersID = tgt.craftID, tgt.persistentId
        self.update_world_values()
        self.on_target_set()
        self.attachState = 2
        return True

    def update_world_values(self):                                       # :677
        t = self.target
        self.wTgtPos = t.itp(self.tp(self.targetPosition))
        self.wTgtRot = qmul(qmul(conj(t.rot), self.rot), self.targetRotation)

    def dump_target(self):                                               # :683
        self.hooked = None
        self.end_tweak()
        self.wTgtPos, self.wTgtRot = ZERO, QID
        self.on_target_lost()
        self.target, self.tgtId, self.tpersID = None, 0, 0
        self.attachState = 0

    def start_tweak(self, mouse):                                        # :290
        if not self.tweakStarted:
            self.select_tweak_target(mouse)
            self.tweakStarted = True
        if self.tweakEnded:
            self.tweakEnded = False
            for c in self.counterparts:
                c.tweaking = self.tweaking

    def end_tweak(self):                                                 # :311
        self.tweaking = False
        for c in self.counterparts:
            c.tweaking = False
        self.tweakEnded, self.tweakStarted = True, False

    def raycast(self, direction_local):
        self.scene.log.append("ray:%d:%s:%s" % (self.i, " ".join(hexf(x) for x in self.pos),
                                                 " ".join(hexf(x) for x in qrot(self.rot, direction_local))))
        assert self.scene.rays, "script: too few raycast results"
        self.hit = self.scene.rays.pop(0)
        return self.hit

    def hit_point(self):
        return self.hit[1] if self.hit else ZERO

    def hit_normal(self):
        return self.hit[2] if self.hit else ZERO

    def raycast_target(self, direction):                                 # :605
        self.direction = direction
        h = self.raycast(direction)
        if h and h[0] is not None and h[0].i not in self.scene.frozen:
            self.targetPosition = self.itp(self.hit_point())
            self.targetRotation = L.from_to_rotation(RIGHT, self.itd(self.hit_normal()))
            self.set_target(h[0])
            return True
        return False

    def anchor_rot(self, direction, default):                            # :778
        h = self.raycast(direction)
        if h and h[0] is not None and h[0].i not in self.scene.frozen:
            return L.from_to_rotation(RIGHT, self.itd(self.hit_normal()))
        return default

    def preview(self, rDir, rPos, rRot):                                 # :728
        self.on_preview(rDir, rPos, rRot)
        if self.symMethod == RADIAL:
            for c in self.counterparts:
                c.on_preview(rDir, rPos, rRot)
            return
        w = qrot(self.rot, self.direction)
        w = (F(-w[0]), w[1], w[2])
        for c in self.counterparts:
            d = c.itd(w)
            p = vmul(d, vmag(rPos))
            r = c.anchor_rot(d, c.targetRotation)
            c.on_preview(d, p, r)

    def update(self, mouse_up, delete):                                  # :410 / :442
        if self.attachState != 1:
            return
        if self.direction != ZERO:
            self.targetPosition = self.itp(self.hit_point())
            self.targetRotation = L.from_to_rotation(RIGHT, self.itd(self.hit_normal()))
            self.preview(self.direction, self.targetPosition, self.targetRotation)
            if mouse_up and float(vmag(vsub(self.pos, self.hit_point()))) <= float(MAX_LENGTH):
                self.on_target_lost()                                    # EndPreview
                for c in self.counterparts:
                    c.on_target_lost()
                self.raycast_target(self.direction)
                if self.symMethod == RADIAL:
                    for c in self.counterparts:
                        c.raycast_target(self.direction)
                else:
                    w = qrot(self.rot, self.direction)
                    w = (F(-w[0]), w[1], w[2])
                    for c in self.counterparts:
                        c.raycast_target(c.itd(w))
                if self.target is not None:
                    self.scene.log.append("linked:%d" % self.i)
                    self.scene.delayed.append(("unlock", self))
                    return
        if delete:
            self.dump_target()
            for c in self.counterparts:
                c.dump_target()
            self.lock(False)
        self.direction = self.find_direction()                           # :533

    def find_direction(self):
        for h in sorted(self.scene.mouse_hits, key=lambda h: float(h[3])):
            self.hit = h
            if h[0] is not None and h[0].persistentId != self.persistentId:
                return E.vnormalized(self.itp(h[1]))
        return ZERO

    def on_attach(self, selected):                                       # :234
        if selected:
            self.lock(True)
            self.attachState = 1
            return
        self.attachState = 0
        if self.direction != ZERO:
            self.scene.delayed.append(("raycast", self))

    def on_detach(self, selected):                                       # :265
        if selected or self.target is not None:
            self.dump_target()
            self.attachState = 0
            if selected:
                self.direction = ZERO

    def on_target_reattach(self):                                        # :393
        self.scene.delayed.append(("raycast", self))
        if self.scene.mirrorEditor:
            w = qrot(self.rot, self.direction)
            w = (F(-w[0]), w[1], w[2])
            for c in self.counterparts:
                c.direction = c.itd(w)
                self.scene.delayed.append(("raycast", c))
        else:
            for c in self.counterparts:
                c.direction = self.direction
                self.scene.delayed.append(("raycast", c))

    def update_target_coords(self):                                      # :808
        t = self.target
        if t is None:
            return
        self.targetPosition = self.itp(t.tp(self.wTgtPos))
        self.targetRotation = qmul(qmul(conj(self.rot), t.rot), self.wTgtRot)
        self.direction = E.vnormalized(self.targetPosition)
        if self.attachState == 2:
            self.track(True, self.direction, self.targetPosition, self.targetRotation)


class Scene:
    def __init__(self, name, parts, struts, endcap=True, mirror=False, sym=None):
        self.name, self.log, self.delayed, self.rays, self.mouse_hits, self.frozen = name, [], [], [], [], set()
        self.locked, self.mirrorEditor = False, mirror
        self.targets = [Body(i, p, r) for i, (p, r) in enumerate(parts)]
        self.struts = [Strut(self, len(parts) + i, p, r, endcap) for i, (p, r) in enumerate(struts)]
        for s in self.struts:
            s.symMethod = MIRROR if mirror else RADIAL
            s.counterparts = [c for c in self.struts if c is not s] if sym else []
        self.setup = {"name": name, "targets": [[hv(p), hv(r)] for p, r in parts], "struts": [[hv(p), hv(r)] for p, r in struts],
                      "endcap": endcap, "mirror": mirror, "symmetric": bool(sym)}
        self.steps = []

    def body(self, i):
        return self.targets[i] if i < len(self.targets) else self.struts[i - len(self.targets)]

    def hit(self, part, point, normal, distance=1.0):
        return (None if part is None else self.body(part), point, E.vnormalized(normal), F(distance))

    def step(self, op, strut=0, **kw):
        s = self.struts[strut]
        self.log = []
        rec = {"op": op, "strut": strut}
        self.rays = list(kw.get("rays", []))
        self.mouse_hits = list(kw.get("hits", []))
        rec["rays"] = [hit_json(h) for h in self.rays]
        rec["hits"] = [hit_json(h) for h in self.mouse_hits]
        for k in ("up", "delete", "selected"):
            rec[k] = bool(kw.get(k, False))
        for k in ("pos", "mouse"):
            if k in kw:
                rec[k] = hv(kw[k])
        if "rot" in kw:
            rec["rot"] = hv(kw["rot"])
        if "target" in kw:
            rec["target"] = kw["target"]
        if op == "attach":
            s.on_attach(rec["selected"])
        elif op == "update":
            s.update(rec["up"], rec["delete"])
        elif op == "detach":
            s.on_detach(rec["selected"])
        elif op == "startTweak":
            s.start_tweak(kw["mouse"])
        elif op == "endTweak":
            s.end_tweak()
        elif op == "symmetryValues":
            if s.tweaking:
                s.anchorPos, s.anchorRot = kw["pos"], kw["rot"]
            else:
                s.pos, s.rot = kw["pos"], kw["rot"]
        elif op == "move":
            b = self.body(kw["target"])
            b.pos, b.rot = kw["pos"], kw["rot"]
        elif op == "updateTargetCoords":
            s.update_target_coords()
        elif op in ("targetAttach", "targetDetach", "targetDestroy"):
            t = self.body(kw["target"])
            for c in self.struts:
                if c.hooked is not t:
                    continue
                if op == "targetAttach":
                    c.on_target_reattach()
                else:                                                    # :375 / :384
                    c.on_target_lost()
                    c.attachState = 0
        elif op == "runDelayed":
            queue, self.delayed = self.delayed, []
            for kind, c in queue:
                if kind == "unlock":
                    c.lock(False)
                else:
                    c.raycast_target(c.direction)
        elif op == "destroy":
            s.dump_target()
            s.lock(False)
        elif op == "freeze":
            self.frozen.add(kw["target"])
        else:
            raise ValueError(op)
        assert not self.rays, (self.name, len(self.steps), op, "unused raycast results")
        rec["log"] = self.log
        rec["locked"] = self.locked
        rec["delayed"] = len(self.delayed)
        rec["state"] = [self.state(c) for c in self.struts]
        self.steps.append(rec)

    def state(self, c):
        # GetReferenceTransform (:66): the target anchor while tweaking the far end, else the part
        ref = (c.anchorPos, c.anchorRot) if c.tweaking else (c.pos, c.rot)
        return {"attach": c.attachState, "target": -1 if c.target is None else c.target.i, "ids": [c.tgtId, c.tpersID], "tweaking": c.tweaking,
                "tweakStarted": c.tweakStarted, "active": [c.active[n] for n in ("line", "targetAnchor", "startCap", "endCap", "targetCollider")],
                "v": [hv(x) for x in (c.direction, c.targetPosition, c.targetRotation, c.wTgtPos, c.wTgtRot, c.anchorPos, c.anchorRot, c.lineRot,
                                      c.startCapLocal, c.endCapLocal, ref[0], ref[1], c.pos, c.rot)] + [hexf(c.lineScaleZ)]}

    def done(self):
        self.setup["steps"] = self.steps
        return self.setup


def hv(v):
    return [hexf(x) for x in v]


def hit_json(h):
    return None if h is None else {"part": -1 if h[0] is None else h[0].i, "point": hv(h[1]), "normal": hv(h[2]), "distance": hexf(h[3])}


# ---------------------------------------------------------------------------------------------------------------------------------------
# scripts
# ---------------------------------------------------------------------------------------------------------------------------------------
TANKS = [(v3(0.0, 2.0, 0.0), QID), (v3(3.0, 2.5, 0.5), quat(0.0, 0.3, 0.1, 1.0)), (v3(-3.0, 2.5, 0.5), quat(0.0, -0.3, -0.1, 1.0))]
A = (v3(0.7, 2.0, 0.0), quat(0.0, 0.7, 0.0, 0.7))
B = (v3(-0.7, 2.0, 0.0), quat(0.0, -0.7, 0.0, 0.7))


def single(endcap):
    sc = Scene("single_endcap" if endcap else "single_nocap", TANKS, [A], endcap=endcap)
    h = sc.hit
    tip = h(1, v3(2.4, 2.4, 0.4), v3(-1.0, 0.1, 0.0), 1.7)
    sc.step("attach", selected=True)
    sc.step("update", hits=[])                                           # nothing under the mouse
    own = h(3, v3(0.8, 2.0, 0.0), v3(1.0, 0.0, 0.0), 0.5)                # the strut's own collider is skipped
    sc.step("update", hits=[tip, own])
    sc.step("update", hits=[h(None, v3(1.0, 1.0, 1.0), v3(0.0, 1.0, 0.0), 0.2), tip])
    sc.step("update", hits=[h(1, v3(2.3, 2.2, 0.1), v3(-1.0, 0.0, 0.2), 1.6)])
    sc.step("update", hits=[tip])
    far = h(1, v3(20.0, 2.0, 0.0), v3(-1.0, 0.0, 0.0), 19.0)
    sc.step("update", hits=[far])
    sc.step("update", hits=[far], up=True)                               # beyond maxLength: the preview hides, nothing links
    sc.step("update", hits=[tip])
    sc.step("update", hits=[tip])
    sc.step("update", hits=[tip], up=True, rays=[tip])                   # linked
    sc.step("runDelayed")
    mouse_far = v3(*[float(x) * 100.0 for x in (2.4, 2.4, 0.4)])
    mouse_near = v3(70.0, 200.0, 0.0)
    sc.step("startTweak", mouse=mouse_near)                              # nearer the strut's root: not the far end
    sc.step("endTweak")
    sc.step("startTweak", mouse=mouse_far)                               # the far end
    sc.step("startTweak", mouse=mouse_near)                              # already started: no new selection
    sc.step("symmetryValues", pos=v3(2.6, 3.0, 0.2), rot=quat(0.1, 0.2, 0.3, 0.9))
    sc.step("updateTargetCoords")                                        # tweaking: the part takes the anchor's pose
    sc.step("endTweak")
    sc.step("symmetryValues", pos=v3(0.8, 2.1, 0.0), rot=A[1])           # not tweaking: the part moves
    sc.step("updateTargetCoords")
    sc.step("move", target=1, pos=v3(3.5, 2.0, 0.5), rot=quat(0.0, 0.5, 0.0, 1.0))
    sc.step("updateTargetCoords")
    sc.step("targetAttach", target=1)
    sc.step("runDelayed", rays=[h(1, v3(2.9, 2.0, 0.3), v3(-1.0, 0.0, 0.0), 2.0)])
    sc.step("targetDetach", target=1)
    sc.step("targetAttach", target=1)
    sc.step("runDelayed", rays=[None])                                   # the ray misses: stays detached
    sc.step("targetAttach", target=1)
    sc.step("runDelayed", rays=[h(2, v3(-2.6, 2.4, 0.4), v3(1.0, 0.0, 0.0), 3.0)])   # another part: unhooked from the old target
    sc.step("targetAttach", target=1)                                    # no longer hooked
    sc.step("targetDestroy", target=2)
    sc.step("detach", selected=False)
    sc.step("attach", selected=False)
    sc.step("runDelayed", rays=[tip])
    sc.step("freeze", target=2)
    sc.step("targetAttach", target=1)
    sc.step("runDelayed", rays=[h(2, v3(-2.6, 2.4, 0.4), v3(1.0, 0.0, 0.0), 3.0)])   # a frozen part is no target
    sc.step("detach", selected=True)
    sc.step("attach", selected=True)
    sc.step("update", hits=[tip])
    sc.step("update", hits=[tip], up=True, rays=[None])                  # released, the ray misses: keeps aiming
    sc.step("update", hits=[tip], delete=True)
    sc.step("update", hits=[tip])                                        # detached: no more aiming
    sc.step("attach", selected=True)
    sc.step("update", hits=[tip])
    sc.step("update", hits=[tip])
    sc.step("update", hits=[tip], up=True, rays=[tip])
    sc.step("destroy")
    return sc.done()


def symmetric(mirror):
    sc = Scene("mirror" if mirror else "radial", TANKS, [A, B], mirror=mirror, sym=True)
    h = sc.hit
    right = h(1, v3(2.4, 2.4, 0.4), v3(-1.0, 0.1, 0.0), 1.7)
    left = h(2, v3(-2.4, 2.4, 0.4), v3(1.0, 0.1, 0.0), 1.7)
    extra = lambda n: ([left] * n if mirror else [])                    # mirror: the preview casts a ray per counterpart
    sc.step("attach", strut=1, selected=False)
    sc.step("attach", selected=True)
    sc.step("update", hits=[right])
    sc.step("update", hits=[right], rays=extra(1))
    sc.step("update", hits=[right], rays=extra(1))
    sc.step("update", hits=[right], up=True, rays=extra(1) + [right, left])
    sc.step("runDelayed")
    sc.step("startTweak", mouse=v3(240.0, 240.0, 0.4))
    sc.step("endTweak")
    sc.step("targetAttach", target=1)
    sc.step("runDelayed", rays=[right, left])
    sc.step("detach", selected=True)
    sc.step("detach", strut=1, selected=False)
    sc.step("attach", selected=True)
    sc.step("update", hits=[right])
    sc.step("update", hits=[right], rays=extra(1))
    sc.step("update", hits=[right], delete=True, rays=extra(1))
    return sc.done()


def main():
    out = [single(True), single(False), symmetric(False), symmetric(True)]
    rig = {k: [hv(p), hv(r)] for k, (p, r) in RIG.items()}
    json.dump({"maxLength": hexf(MAX_LENGTH), "scaleFactor": hexf(SCALE_FACTOR), "rig": rig, "scenes": out}, sys.stdout, separators=(",", ":"))
    for s in out:
        print("%-16s %3d steps, %d state changes" % (s["name"], len(s["steps"]), len(set(json.dumps(x["state"]) for x in s["steps"]))), file=sys.stderr)


if __name__ == "__main__":
    main()
