#!/usr/bin/env python3
"""WP-47b independent reference: VABCamera, SPHCamera, SpaceCenterCamera2, CameraFXModules (CameraFXCollection, Wobble, Fade,
FlightCameraFX), AerodynamicsFX's camera wobbles.

Written from the decompiled C# (decompiled/KSP-Decompiled/Assembly-CSharp/{VABCamera, SPHCamera, EditorBounds, KSPCameraUtil,
SpaceCenterCamera2, AerodynamicsFX}.cs and CameraFXModules/*.cs), NOT from the C++ port. The float, vector, quaternion, native and
input primitives are those of the WP-UE-03 reference (core/tools/wpue03/camera_reference.py, itself independent of the C++). The
serialized values come from core/tests/data/wp47b_prefabs.json (extracted from the game's files), the aeroFX constants from the
mirrored Physics.cfg. It generates seeded sessions, replays them and writes inputs and expected values to
core/tests/data/wp47b_reference.json; tests/test_cameras_wp47b.cpp replays the inputs through the C++ port and compares bit for bit.

Mathf.PerlinNoise and Quaternion.Euler / AngleAxis / Lerp are natives: for them agreement is a consistency check.

Usage: python -I core/tools/wp47b/camera_reference.py [--out PATH] [--check]
"""
import argparse
import json
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(CORE, "tools", "wpue03"))
import camera_reference as R  # noqa: E402
from camera_reference import F, bits, clamp, clamp01, mlerp, inverse_lerp, mmax, angle_axis, qmul, qrot, vadd, vmul  # noqa: E402

OUT = os.path.join(CORE, "tests", "data", "wp47b_reference.json")
PREFABS = os.path.join(CORE, "tests", "data", "wp47b_prefabs.json")
PHYSICS = os.path.join(CORE, "testdata", "GameData-mirror", "Physics.cfg")

KEY = dict(Backslash=92, KeypadMinus=269, KeypadPlus=270, UpArrow=273, DownArrow=274, RightArrow=275, LeftArrow=276, PageUp=280,
           PageDown=281, RightShift=303, LeftShift=304, LeftControl=306, W=119, S=115, A=97, D=100, C=99, Z=122, X=120,
           Alpha0=48, Alpha1=49, Alpha2=50, Alpha3=51, Escape=27)
# GameSettings.cs:1245-1256, :1333
BINDS = dict(ZOOM_IN=["KeypadPlus"], ZOOM_OUT=["KeypadMinus"], SCROLL_VIEW_UP=["PageUp"], SCROLL_VIEW_DOWN=["PageDown"],
             CAMERA_ORBIT_UP=["UpArrow"], CAMERA_ORBIT_DOWN=["DownArrow"], CAMERA_ORBIT_LEFT=["LeftArrow"],
             CAMERA_ORBIT_RIGHT=["RightArrow"], CAMERA_MOUSE_TOGGLE=["Backslash"], Editor_zoomScrollModifier=["LeftShift", "RightShift"])
VAB_CAMERA_ORBIT_SENS = F(0.04)   # GameSettings.cs:970-971
VAB_CAMERA_ZOOM_SENS = F(0.1)
GUI_LOCK = 0x8000000000000
RAD2DEG = F(57.29578)
UP, RIGHT, FORWARD, BACK, ZERO, QID = R.UP, R.RIGHT, R.FORWARD, R.BACK, R.ZERO, R.QID


def fb(*vals):
    return [bits(v) for v in vals]


# ---------------------------------------------------------------------------------------------------------------------------------
# Mathf.PerlinNoise (native): improved noise at (x, y, 0), (n + 0.69) / (0.793 + 0.69), per-operation float32
# ---------------------------------------------------------------------------------------------------------------------------------
PERM = [151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37, 240, 21, 10, 23,
        190, 6, 148, 247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177, 33, 88, 237, 149, 56, 87, 174,
        20, 125, 136, 171, 168, 68, 175, 74, 165, 71, 134, 139, 48, 27, 166, 77, 146, 158, 231, 83, 111, 229, 122, 60, 211, 133,
        230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54, 65, 25, 63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18,
        169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100, 109, 198, 173, 186, 3, 64, 52, 217, 226, 250, 124, 123, 5, 202, 38,
        147, 118, 126, 255, 82, 85, 212, 207, 206, 59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213, 119, 248, 152, 2,
        44, 154, 163, 70, 221, 153, 101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185,
        112, 104, 218, 246, 97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107,
        49, 192, 214, 31, 181, 199, 106, 157, 184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114,
        67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180]


def perlin(x, y):
    at = lambda i: PERM[i & 255]  # noqa: E731
    fade = lambda t: F(F(F(t * t) * t) * F(F(t * F(F(t * F(6.0)) - F(15.0))) + F(10.0)))  # noqa: E731
    lerp = lambda t, a, b: F(a + F(t * F(b - a)))  # noqa: E731

    def grad(h, gx, gy):
        h &= 15
        u = gx if h < 8 else gy
        v = gy if h < 4 else (gx if h in (12, 14) else 0.0)
        return F((u if not h & 1 else -u) + (v if not h & 2 else -v))

    x, y = abs(x), abs(y)
    fx0, fy0 = math.floor(x), math.floor(y)
    cx, cy = int(fx0) & 255, int(fy0) & 255
    x, y = F(x - fx0), F(y - fy0)
    u, v = fade(x), fade(y)
    a, b = at(cx) + cy, at(cx + 1) + cy
    aa, ab, ba, bb = at(at(a)), at(at(a + 1)), at(at(b)), at(at(b + 1))
    n = lerp(v, lerp(u, grad(aa, x, y), grad(ba, F(x - 1.0), y)), lerp(u, grad(ab, x, F(y - 1.0)), grad(bb, F(x - 1.0), F(y - 1.0))))
    return F(F(n + F(0.69)) / F(F(0.793) + F(0.69)))


def mpow(f, p):
    return F(math.pow(f, p))


def atan2(y, x):
    return F(math.atan2(y, x))


def normalized(v):
    return R.vnormalized(v)


# ---------------------------------------------------------------------------------------------------------------------------------
# input of one frame
# ---------------------------------------------------------------------------------------------------------------------------------
class Inp(R.Input):
    def key(self, name):
        return any(KEY[k] in self.held for k in BINDS[name])

    def key_down(self, name):
        return any(KEY[k] in self.down for k in BINDS[name])

    def raw(self, name):
        return KEY[name] in self.held

    def raw_down(self, name):
        return KEY[name] in self.down

    def set_frame(self, f):
        self.held, self.down = set(f["keys"]), set(f["down"])
        self.mb_held, self.mb_down = f["mb"], f["mbd"]
        self.axes = {"Mouse X": R.unbits(f["ax"][0]), "Mouse Y": R.unbits(f["ax"][1]), "Mouse ScrollWheel": R.unbits(f["ax"][2])}
        self.locks.pop("script", None)
        if f["lock"]:
            self.locks["script"] = f["lock"]


class Look(R.MouseLook):   # CameraMouseLook.cs with the toggle key of this file's bindings
    def get(self, arbitrary=False):
        i = self.inp
        if not i.key_down("CAMERA_MOUSE_TOGGLE"):
            if self.locked:
                if i.mouse_down(1) or i.double_click(0) or i.double_click(2) or KEY["Escape"] in i.down:
                    self.set(False)
                    if i.mouse(1):
                        return True
                return self.locked
            return i.mouse(1)
        self.set(not self.locked)
        return self.locked


def random_frame(rng, keys, hold):
    """held keys persist over a few frames"""
    for k in list(hold):
        hold[k] -= 1
        if hold[k] <= 0:
            del hold[k]
    down = []
    if rng.random() < 0.35:
        k = KEY[rng.choice(keys)]
        if k not in hold:
            down.append(k)
        hold[k] = rng.randint(1, 8)
    if rng.random() < 0.02:
        down.append(KEY["Backslash"])
    mb = 0
    if rng.random() < 0.2:
        mb |= 2
    if rng.random() < 0.15:
        mb |= 4
    mbd = 2 if rng.random() < 0.04 else 0
    wheel = F(rng.choice([0.1, -0.1, 0.5, -1.0, 2.5])) if rng.random() < 0.2 else 0.0
    return {"dt": bits(F(rng.choice([0.0166, 0.02, 0.033, 0.0083]))), "keys": sorted(hold), "down": down, "mb": mb, "mbd": mbd,
            "ax": fb(F(rng.uniform(-3, 3)), F(rng.uniform(-3, 3)), wheel), "ui": rng.random() < 0.07,
            "lock": rng.choice([0x400, GUI_LOCK]) if rng.random() < 0.05 else 0}


# ---------------------------------------------------------------------------------------------------------------------------------
# a camera under its pivot (the Unity transforms: managed values, native rotation products)
# ---------------------------------------------------------------------------------------------------------------------------------
def world_of(ppos, prot, lpos, lrot):
    r = R.n_rotate(prot, lpos)
    return (F(ppos[0] + r[0]), F(ppos[1] + r[1]), F(ppos[2] + r[2])), R.n_qmul(prot, lrot)


class EditorCam:
    def __init__(self, sph, prefabs, inp, look):
        p = prefabs["SPHCamera" if sph else "VABCamera"]
        self.sph, self.inp, self.look = sph, inp, look
        for k, v in p.items():
            if k != "origin":
                setattr(self, k, F(v))
        self.ppos, self.prot = ZERO, QID
        self.lpos, self.lrot = ZERO, QID
        self.distance = F(0.0)
        self.clamped = F(0.0)
        self.end_pos = ZERO
        self.end_rot = QID
        self.offset = ZERO
        self.frames = 0
        self.pending = True
        self.bounds = None

    # EditorBounds.cs:59
    def clamp_bounds(self, pos, fwd, clamp_height):
        b = self.bounds
        ex = [F(v) for v in b["cameraOffsetExtent"]]
        c = [F(v) for v in b["cameraOffsetCenter"]]
        maxd = F(b["cameraMaxDistance"])
        x = clamp(pos[0], F(0.0 - ex[0]), ex[0])
        z = clamp(pos[2], F(0.0 - ex[2]), ex[2])
        num = F(maxd * clamp01(F(1.0 - R.vdot(fwd, UP))))
        num2 = F(maxd * clamp01(F(1.0 - R.vdot(fwd, (0.0, -1.0, 0.0)))))
        lo = c[1] - ex[1] - num
        hi = c[1] + ex[1] + num2
        y = pos[1]
        if y < lo:
            clamp_height = F(clamp_height - (y - lo))
        if y > hi:
            clamp_height = F(clamp_height - (y - hi))
        y = clamp(y, F(lo), F(hi))
        return (x, y, z), clamp_height

    def clamp_distance(self, d):
        return clamp(d, F(self.bounds["cameraMinDistance"]), F(self.bounds["cameraMaxDistance"]))

    def start(self):
        self.lrot = R.n_normalize_safe(QID)
        self.orbitSensitivity = VAB_CAMERA_ORBIT_SENS
        self.mouseZoomSensitivity = VAB_CAMERA_ZOOM_SENS
        self.distance = self.startDistance
        if not self.sph:
            self.reset()
            self.update_camera(False, F(0.0))

    def reset(self):
        if self.sph:                       # SPHCamera.cs:253
            self.distance = self.startDistance
            self.end_pos = ZERO
        self.scrollHeight = self.initialHeight
        self.camPitch = self.initialPitch
        self.camHdg = self.initialHeading

    def restart(self):                     # OnEditorRestart
        self.reset()

    def place(self, focus, dist):
        self.scrollHeight = focus[1]
        if self.sph:
            self.end_pos = (focus[0], 0.0, focus[2])
        self.distance = dist

    # SetInitialCameraPosition
    def initial_position(self, ship):
        if ship["parts"] > 0:
            center = tuple(R.unbits(v) for v in ship["center"])
            size = tuple(R.unbits(v) for v in ship["size"])
            fov = F(F(60.0) * F(0.4))
            tan = F(math.tan(F(fov * R.DEG2RAD * 0.5)))
            dist = F(mmax(size[0], mmax(size[1], size[2])) * 0.5 * (1.0 / tan))
            if not self.sph:
                dist = mmax(dist, self.camInitialMinDistance)
            self.place(vmul(UP, center[1]), dist)
        elif not self.sph and ship["scenario"]:
            self.place((0.0, 15.0, 0.0), self.startDistance)
        else:
            self.place(tuple(F(v) for v in self.bounds["rootPartSpawnPoint"]), self.startDistance)

    def angles(self):
        self.camPitch = clamp(self.camPitch, mmax(self.minPitch, atan2(F(self.minHeight - self.scrollHeight), self.distance)),
                              self.maxPitch)
        self.end_rot = angle_axis(F(self.camHdg * RAD2DEG), UP)
        self.end_rot = qmul(self.end_rot, angle_axis(F(self.camPitch * RAD2DEG), RIGHT))

    def move(self, smooth, dt):
        back = vmul(BACK, self.distance)
        if smooth:
            t = F(self.sharpness * dt)
            self.prot = R.n_normalize_safe(R.n_qlerp(self.prot, self.end_rot, t))
            self.ppos = R.vlerp(self.ppos, self.end_pos, t)
            self.lpos = R.vlerp(self.lpos, back, t)
        else:
            self.prot = R.n_normalize_safe(self.end_rot)
            self.ppos = self.end_pos
            self.lpos = back

    def update_camera(self, smooth, dt):   # VABCamera.UpdateCamera
        self.angles()
        self.clamped = self.scrollHeight
        self.end_pos, self.clamped = self.clamp_bounds(vmul(UP, self.scrollHeight), qrot(self.end_rot, FORWARD), self.clamped)
        self.distance = self.clamp_distance(self.distance)
        self.move(smooth, dt)

    def scroll_keys(self):
        if self.inp.key("SCROLL_VIEW_UP"):
            self.scrollHeight = clamp(F(self.clamped + F(0.1)), self.minHeight, self.maxHeight)
        if self.inp.key("SCROLL_VIEW_DOWN"):
            self.scrollHeight = clamp(F(self.clamped - F(0.1)), self.minHeight, self.maxHeight)

    def zoom_keys(self):
        if self.inp.key("ZOOM_IN"):
            self.distance = clamp(F(self.distance - self.mouseZoomSensitivity), self.minDistance, self.maxDistance)
        if self.inp.key("ZOOM_OUT"):
            self.distance = clamp(F(self.distance + self.mouseZoomSensitivity), self.minDistance, self.maxDistance)

    def update(self, dt, ui):
        i = self.inp
        mx, my = i.axis("Mouse X"), i.axis("Mouse Y")
        if i.unlocked(R.CAMERACONTROLS) and not ui:
            wheel = i.wheel()
            shift = i.raw("LeftShift")
            if wheel != 0.0:
                zoom = i.key("Editor_zoomScrollModifier")
                if self.sph:
                    zoom = not zoom
                if zoom:
                    self.distance = clamp(F(self.distance - wheel * F(5.0)), self.minDistance, self.maxDistance)
                else:
                    self.scrollHeight = clamp(F(self.clamped + wheel * F(5.0)), self.minHeight, self.maxHeight)
            if self.sph:
                self.zoom_keys()
                self.scroll_keys()
            else:
                self.scroll_keys()
                if i.mouse(2):
                    self.distance = clamp(F(self.distance - my * self.mouseZoomSensitivity), self.minDistance, self.maxDistance)
                self.zoom_keys()
            look = self.look.get()
            if look and not (self.sph and shift):
                self.camHdg = F(self.camHdg + mx * self.orbitSensitivity)
                self.camPitch = F(self.camPitch - my * self.orbitSensitivity)
            # AXIS_CAMERA_HDG / PITCH are unbound by default: 0
            self.camHdg = F(self.camHdg - F(0.0) * self.orbitSensitivity)
            self.camPitch = F(self.camPitch - F(0.0) * self.orbitSensitivity)
            if i.unlocked(GUI_LOCK):
                blocked = self.sph and shift
                if i.key("CAMERA_ORBIT_UP") and not blocked:
                    self.camPitch = F(self.camPitch + F(1.0) * dt)
                if i.key("CAMERA_ORBIT_DOWN") and not blocked:
                    self.camPitch = F(self.camPitch - F(1.0) * dt)
                if i.key("CAMERA_ORBIT_LEFT") and not blocked:
                    self.camHdg = F(self.camHdg + F(1.0) * dt)
                if i.key("CAMERA_ORBIT_RIGHT") and not blocked:
                    self.camHdg = F(self.camHdg - F(1.0) * dt)
            if self.sph:
                sens = mlerp(self.offsetSensitivityAtMinDist, self.offsetSensitivityAtMaxDist,
                             inverse_lerp(self.minDistance, self.maxDistance, self.distance))
                self.offsetSensitivity = sens
                if not i.mouse(2) and (not look or not shift):
                    self.offset = ZERO
                else:
                    self.offset = vmul((mx, 0.0, my), sens)
                if i.unlocked(R.CAMERACONTROLS):
                    step = F(sens * F(30.0) * dt)
                    ox, oy, oz = self.offset
                    if i.key("CAMERA_ORBIT_UP") and shift:
                        oz = F(oz + step)
                    if i.key("CAMERA_ORBIT_DOWN") and shift:
                        oz = F(oz - step)
                    if i.key("CAMERA_ORBIT_LEFT") and shift:
                        ox = F(ox - step)
                    if i.key("CAMERA_ORBIT_RIGHT") and shift:
                        ox = F(ox + step)
                    self.offset = (ox, oy, oz)
        if not self.sph:
            self.update_camera(True, dt)
        else:
            self.angles()
            d = R.vsqrmag(self.offset)   # Vector3 != : squared distance to zero >= 9.9999994e-11
            if not d < F(9.9999994e-11):
                self.offset = ZERO if ui else qrot(angle_axis(F(self.camHdg * RAD2DEG), UP), self.offset)
            self.end_pos = vadd(self.end_pos, self.offset)
            self.end_pos = (clamp(self.end_pos[0], F(0.0 - self.maxDisplaceX), self.maxDisplaceX), self.scrollHeight,
                            clamp(self.end_pos[2], F(0.0 - self.maxDisplaceZ), self.maxDisplaceZ))
            self.clamped = self.scrollHeight
            self.end_pos, self.clamped = self.clamp_bounds(self.end_pos, qrot(self.end_rot, FORWARD), self.clamped)
            self.distance = self.clamp_distance(self.distance)
            self.move(True, dt)
        self.lrot = R.n_normalize_safe(QID)

    def frame(self, dt, ui, ship):
        self.update(dt, ui)
        if self.pending and self.frames >= 1:
            self.pending = False
            self.initial_position(ship)
            if not self.sph:
                self.initialHeight = self.scrollHeight
        self.frames += 1

    def state(self):
        pos, rot = world_of(self.ppos, self.prot, self.lpos, self.lrot)
        return fb(*pos, *rot, *self.ppos, *self.prot, self.camPitch, self.camHdg, self.scrollHeight, self.clamped, self.distance,
                  *self.end_pos)


def editor_session(rng, prefabs, sph, k):
    level = prefabs["EditorBounds"][(3 if sph else 0) + k % 3]
    inp = Inp()
    cam = EditorCam(sph, prefabs, inp, Look(inp))
    cam.bounds = level

    def ship():
        n = rng.choice([0, 0, 3, 40])
        return {"parts": n, "center": fb(F(rng.uniform(-2, 2)), F(rng.uniform(1, 25)), F(rng.uniform(-2, 2))),
                "size": fb(F(rng.uniform(0.5, 20)), F(rng.uniform(0.5, 30)), F(rng.uniform(0.5, 20))), "scenario": rng.random() < 0.2}

    cur = ship()
    s = {"sph": sph, "bounds": level["level"], "ship": cur, "frames": []}
    cam.start()
    s["start"] = cam.state()
    keys = ["ZOOM_IN", "ZOOM_OUT", "SCROLL_VIEW_UP", "SCROLL_VIEW_DOWN", "CAMERA_ORBIT_UP", "CAMERA_ORBIT_DOWN",
            "CAMERA_ORBIT_LEFT", "CAMERA_ORBIT_RIGHT", "Editor_zoomScrollModifier", "Editor_zoomScrollModifier"]
    hold = {}
    for n in range(120):
        f = random_frame(rng, [BINDS[x][0] for x in keys], hold)
        if rng.random() < 0.02:
            f["event"] = "restart"
        elif rng.random() < 0.02:
            f["event"] = "load"
            cur = ship()
            f["ship"] = cur
        inp.set_frame(f)
        if f.get("event") == "restart":
            if not (cam.pending and not sph):   # VABCamera listens once its Start has finished
                cam.restart()
        elif f.get("event") == "load":
            if not (cam.pending and not sph):
                cam.initial_position(cur)
        cam.frame(R.unbits(f["dt"]), f["ui"], cur)
        f["state"] = cam.state()
        s["frames"].append(f)
    return s


# ---------------------------------------------------------------------------------------------------------------------------------
# SpaceCenterCamera2.cs
# ---------------------------------------------------------------------------------------------------------------------------------
def surface_height(pos):
    """the scripted ground of the gate (double arithmetic on the float position, as the C++ test computes it)"""
    return 64.0 + 0.001 * pos[0] - 0.002 * pos[2]


class KscCam:
    def __init__(self, p, inp, look, rover, alpha):
        for k, v in p.items():
            if k not in ("origin", "mode", "keyModeSwitch", "keyReset", "useAlphaNumKeysFactor"):
                setattr(self, k, F(v))
        self.inp, self.look = inp, look
        self.rover, self.alpha = rover, alpha
        self.alt_min = self.alt_max = F(10.0)
        self.speed = F(1.0)
        self.mouse_pitch = 0.0
        self.pos = ZERO
        self.tpos, self.trot = ZERO, QID
        self.cpos, self.crot = ZERO, QID
        self.altitude = self.altitudeInitial
        self.elev = self.elevationInitial
        self.zoom = self.zoomInitial
        self.rot = self.rotationInitial

    def get_speed(self):
        return F(self.speed * F(10.0 if self.inp.raw("LeftShift") else 1.0) * (F(0.1) if self.inp.raw("LeftControl") else 1.0))

    def translate(self, m):
        v = vadd(self.pos, qrot(angle_axis(self.rot, UP), m))
        if R.vsqrmag(v) < self.movementRadius * self.movementRadius:
            self.pos = v
        else:
            self.pos = vmul(normalized(v), self.movementRadius)

    def update(self, dt, ui):
        i = self.inp
        if not i.unlocked(R.CAMERACONTROLS):
            return
        if self.alpha:
            for key, val in (("Alpha0", 0.1), ("Alpha1", 1.0), ("Alpha2", 10.0), ("Alpha3", 100.0)):
                if i.raw_down(key):
                    self.speed = F(val)
        any_of = lambda a, b: i.raw(a) or i.raw(b)  # noqa: E731
        if any_of("UpArrow", "W"):
            self.translate((0.0, 0.0, self.get_speed()))
        if any_of("DownArrow", "S"):
            self.translate((0.0, 0.0, F(0.0 - self.get_speed())))
        if any_of("LeftArrow", "A"):
            self.translate((F(0.0 - self.get_speed()), 0.0, 0.0))
        if any_of("RightArrow", "D"):
            self.translate((self.get_speed(), 0.0, 0.0))
        for a, b, sign in (("PageUp", "C", 1.0), ("PageDown", "Z", -1.0)):
            if any_of(a, b):
                sp = self.get_speed() if sign > 0 else F(0.0 - self.get_speed())
                amount = F(sp / F(1000.0))
                self.altitude = clamp(F(self.altitude + amount * dt), self.alt_min, self.alt_max)
        if i.raw("X"):
            self.altitude = F(10.0)
        if not ui:
            look = self.look.get()
            if look or i.mouse(2):
                mx, my = i.axis("Mouse X"), i.axis("Mouse Y")
                if look:
                    self.rot = F(self.rot + F(mx * self.rotateSpeed) * dt)
                    amount = F((0.0 - my) * self.elevationSpeed)
                    if not self.rover:
                        self.elev = clamp(F(self.elev + amount * dt), self.elevationMin, self.elevationMax)
                    else:
                        self.mouse_pitch = clamp(F(self.mouse_pitch + amount * dt), F(-85.0), F(85.0))
                else:
                    x = F(mx * self.get_speed() * F(10.0))
                    z = F(my * self.get_speed() * F(10.0))
                    self.translate((x, 0.0, z))
            wheel = i.wheel()
            if wheel != 0.0:
                amount = F(wheel * (0.0 - self.zoomSpeed / dt))
                z = F(self.zoom + amount * dt)
                z = z if z < self.zoomMax else self.zoomMax
                self.zoom = z if z > self.zoomMin else self.zoomMin
        self.trot = R.n_normalize_safe(qmul(angle_axis(self.rot, UP), angle_axis(self.mouse_pitch, RIGHT)))
        height = F(self.altitude + F(surface_height(self.pos)))
        self.tpos = vadd(self.pos, (0.0, height, 0.0))
        if self.rover:
            self.cpos, self.crot = ZERO, R.n_normalize_safe(QID)
        else:
            q = angle_axis(self.elev, RIGHT)
            self.cpos = qrot(q, (0.0, 0.0, F(0.0 - self.zoom)))
            self.crot = R.n_normalize_safe(q)

    def state(self):
        pos, rot = world_of(self.tpos, self.trot, self.cpos, self.crot)
        return fb(*pos, *rot, self.zoom, self.rot, self.elev, self.altitude, self.mouse_pitch, self.speed, *self.pos)


def ksc_session(rng, prefabs, k):
    inp = Inp()
    rover, alpha = k % 5 == 4, k % 3 == 2
    cam = KscCam(prefabs["SpaceCenterCamera2"], inp, Look(inp), rover, alpha)
    s = {"rover": rover, "alpha": alpha, "frames": []}
    keys = ["W", "S", "A", "D", "UpArrow", "DownArrow", "LeftArrow", "RightArrow", "PageUp", "PageDown", "C", "Z", "X",
            "LeftShift", "LeftShift", "LeftControl", "Alpha0", "Alpha1", "Alpha2", "Alpha3"]
    hold = {}
    for n in range(120):
        f = random_frame(rng, keys, hold)
        inp.set_frame(f)
        cam.update(R.unbits(f["dt"]), f["ui"])
        f["state"] = cam.state()
        s["frames"].append(f)
    return s


# ---------------------------------------------------------------------------------------------------------------------------------
# CameraFXModules, FlightCameraFX, AerodynamicsFX
# ---------------------------------------------------------------------------------------------------------------------------------
EXT, INT = 1, 2
X_, Y_, Z_, PITCH, YAW, ROLL = 1, 2, 4, 8, 0x10, 0x20


class Clock:
    now = 0.0
    dt = 0.0


class Wob:
    def __init__(self, amp, freq, modes, views, seed, rot, lin):
        self.amplitude, self.frequency, self.modes, self.views, self.seed = F(amp), F(freq), modes, views, seed
        self.rot, self.lin = F(rot), F(lin)
        self.t = 0.0

    def noise(self, n):
        return perlin(self.t, F(self.seed * n))

    def position(self, cur, m, mask):
        if not self.modes & 7 or not self.views & mask or self.amplitude == 0.0 or self.frequency == 0.0 or m == 0.0:
            return cur
        self.t = F(self.t + Clock.dt * self.frequency)
        d = [F((self.noise(n) * 2.0 - 1.0) * self.amplitude * m * self.lin) if self.modes & bit else 0.0
             for bit, n in ((X_, 1.0), (Y_, 2.0), (Z_, 3.0))]
        return vadd(cur, tuple(d))

    def rotation(self, cur, m, mask):
        if not self.modes & 0x38 or not self.views & mask or self.amplitude == 0.0 or self.frequency == 0.0 or m == 0.0:
            return cur
        self.t = F(self.t + Clock.dt * self.frequency)
        d = [F((self.noise(n) * 2.0 - 1.0) * self.amplitude * F(10.0) * m * self.rot) if self.modes & bit else 0.0
             for bit, n in ((PITCH, 1.0), (YAW, 2.0), (ROLL, 3.0))]
        return qmul(R.euler(tuple(d)), cur)


class Fd:
    def __init__(self, inner, duration, falloff):
        self.inner = inner
        self.duration = mmax(F(duration), F(0.01))
        self.falloff = F(falloff)
        self.scale = 1.0
        self.t0 = Clock.now
        self.will_remove = False

    def update(self, stack):
        x = clamp01(F((Clock.now - self.t0) / self.duration))
        self.scale = mpow(F(1.0 - x), self.falloff)
        if self.scale == 0.0 and not self.will_remove:
            self.will_remove = True
            stack.pending.append(self)

    def position(self, cur, m, mask, stack):
        self.update(stack)
        return self.inner.position(cur, F(m * self.scale), mask)

    def rotation(self, cur, m, mask, stack):
        self.update(stack)
        return self.inner.rotation(cur, F(m * self.scale), mask)


class Stack:
    def __init__(self):
        self.mods, self.pending = [], []

    def position(self, p, m, mask):
        for x in self.mods:
            p = x.position(p, m, mask, self) if isinstance(x, Fd) else x.position(p, m, mask)
        return p

    def rotation(self, r, m, mask):
        for x in self.mods:
            r = x.rotation(r, m, mask, self) if isinstance(x, Fd) else x.rotation(r, m, mask)
        return r

    def end_of_frame(self):
        for x in self.pending:
            self.mods.remove(x)
        self.pending = []


def mm_lerp(r, t):
    return mlerp(F(r["min"]), F(r["max"]), t)


def mm_inverse(r, v):
    return inverse_lerp(F(r["min"]), F(r["max"]), v)


class FlightFx:
    def __init__(self, p, stack, rand):
        self.p, self.stack, self.rand = p, stack, rand
        views = EXT | INT
        iid = F(7.0)

        def mk(name, amp, freq, modes):
            seed = F(iid * self.rand())
            w = Wob(amp, freq, modes, views, seed, p[name]["fxPars"]["rotFactor"], p[name]["fxPars"]["linFactor"])
            stack.mods.append(w)
            return w

        self.g = mk("fxGforce", 0.0, 5.0, -1)
        self.roll = mk("fxGroundRoll", 0.0, 2.0, Y_ | PITCH | ROLL)
        self.atmo = mk("fxAtmoFlight", 0.0, 0.0, X_ | Y_ | ROLL)
        self.engine = mk("fxEngineVibration", F(0.1), 15.0, -1)

    def drive(self, w, name, t):
        w.amplitude = mm_lerp(self.p[name]["amplitude"], t)
        w.frequency = mm_lerp(self.p[name]["frequency"], t)

    def late_update(self, v, mapped):
        p = self.p
        if mapped or v["dead"]:
            for w in (self.g, self.roll, self.atmo, self.engine):
                w.amplitude = 0.0
            return
        g = mpow(mm_inverse(p["rangeGForceMagnitude"], F(R.unbits(v["g"]))), F(p["fxGforce"]["slope"]))
        self.drive(self.g, "fxGforce", clamp01(F(g + R.unbits(v["gThresh"]))))
        gr = mpow(mm_inverse(p["rangeGroundRollSpeed"], R.unbits(v["hspeed"])), F(p["fxGroundRoll"]["slope"])) if v["landed"] else 0.0
        self.drive(self.roll, "fxGroundRoll", gr)
        atmo = mpow(mm_inverse(p["rangeAtmosFlightIAS"], R.unbits(v["ias"])), F(p["fxAtmoFlight"]["slope"])) if v["flying"] \
            else F(0.0 + R.unbits(v["presThresh"]))
        self.drive(self.atmo, "fxAtmoFlight", clamp01(atmo))
        if not v["thrusters"]:
            self.engine.amplitude = 0.0
            return
        total = 0.0
        names = ["Generic", "SolidBooster", "LiquidFuel", "Piston", "Turbine", "ScramJet", "Electric", "Nuclear", "MonoProp"]
        for thrust, kind in reversed(v["thrusters"]):
            total = F(total + R.unbits(thrust) * F(p["engineVibrations"][names[kind]]))
        self.drive(self.engine, "fxEngineVibration",
                   mpow(mm_inverse(p["rangeEngineVibrationThrust"], total), F(p["fxEngineVibration"]["slope"])))

    def thump(self, name, amp, duration):
        wp = self.p[name]["wobblePars"]
        seed = F(Clock.now * self.rand())
        w = Wob(amp, wp["frequency"]["max"], -1, -1, seed, wp["fxPars"]["rotFactor"], wp["fxPars"]["linFactor"])
        fade = Fd(w, duration, self.p[name]["falloff"])
        self.stack.mods.append(fade)

    def event(self, e):
        p = self.p
        kind = e["type"]
        amp_max = lambda n: F(p[n]["wobblePars"]["amplitude"]["max"])  # noqa: E731
        if kind == "collision":
            num = clamp01(mm_inverse(p["rangeCollisionRspd"], R.unbits(e["param"])))
            self.thump("fxCollision", F(amp_max("fxCollision") * num), F(F(p["fxCollision"]["duration"]) * num))
        elif kind in ("overheat", "overpressure", "overg"):
            self.thump("fxOverHeat", amp_max("fxOverHeat"), F(p["fxOverHeat"]["duration"]))
        elif kind in ("separation", "undock"):
            self.thump("fxSeparate", amp_max("fxSeparate"), F(p["fxSeparate"]["duration"]))
        elif kind == "jointbreak":
            self.thump("fxJointBreak", amp_max("fxJointBreak"), F(p["fxJointBreak"]["duration"]))
        elif kind == "splashdown":
            num = clamp01(mm_inverse(p["rangeSplashdownSpeed"], F(abs(R.unbits(e["vspeed"])))))
            self.thump("fxSplashdown", F(amp_max("fxSplashdown") * num), F(p["fxSplashdown"]["duration"]))
        elif kind == "explosion":
            dist = R.unbits(e["distance"])
            if dist < F(p["rangeExplosionDistance"]["max"]):
                num = clamp01(mm_inverse(p["rangeExplosionDistance"], dist))
                self.thump("fxExplosion", F(amp_max("fxExplosion") * R.unbits(e["magnitude"]) * num), F(p["fxExplosion"]["duration"]))


class Aero:
    def __init__(self, prefab, phys, stack):
        self.p, self.phys, self.stack = prefab, phys, stack
        m, r = prefab["cameraFXmach"], prefab["cameraFXreentry"]
        self.mach = Wob(0.0, 30.0, -1, EXT | INT, F(7.0), m["fxPars"]["rotFactor"], m["fxPars"]["linFactor"])
        self.reentry = Wob(0.0, 30.0, -1, EXT | INT, F(7.0), r["fxPars"]["rotFactor"], r["fxPars"]["linFactor"])
        stack.mods.append(self.mach)
        self.cutoff = math.ceil(1.0 / phys["aeroFXDensityFadeStart"])
        self.density = self.speed = self.air = 0.0
        self.state = self.scalar = 0.0
        self.dead = False

    def update(self, v):
        ph = self.phys
        self.dead = v["dead"]
        atm = R.unbits2(v["atm"])
        if not v["dead"] and atm > 0.0 and not v["packed"]:
            self.air = atm
            d = atm
            if d < ph["aeroFXDensityFadeStart"]:
                t = d * self.cutoff
                t = 0.0 if t < 0.0 else (1.0 if t > 1.0 else t)
                d = 0.0 + (d - 0.0) * t
            d = math.pow(d, ph["aeroFXDensityExponent1"]) * ph["aeroFXDensityScalar1"] + \
                math.pow(d, ph["aeroFXDensityExponent2"]) * ph["aeroFXDensityScalar2"]
            self.density = d
            self.speed = R.unbits2(v["speed"])
            self.state = inverse_lerp(F(ph["aeroFXStartThermalFX"]), F(ph["aeroFXFullThermalFX"]), F(R.unbits2(v["mach"])))
        else:
            self.density = self.speed = 0.0
            self.state = 0.0

    def late_update(self, mapped):
        ph = self.phys
        if self.density * self.speed > 0.0:
            heat = 0.5 * self.density * math.pow(self.speed, ph["aeroFXVelocityExponent"])
            self.scalar = F(min(1.0, (heat - 8000000.0) / (5.0 * 8000000.0)))
            self.state = clamp01(self.state)
            if self.state < 1.0:
                num = F(self.air)
                start, end = F(ph["aeroFXMachFXFadeStart"]), F(ph["aeroFXMachFXFadeEnd"])
                if num < start:
                    a = 0.0
                    if num > end:
                        a = F((end - num) / (end - start))
                    self.scalar = F(self.scalar * mlerp(a, 1.0, self.state))
        else:
            self.scalar = 0.0
        active = self.scalar > 0.0 and not mapped and not self.dead
        m, r = self.p["cameraFXmach"], self.p["cameraFXreentry"]
        if active:
            x = F(self.scalar * self.state)
            self.mach.amplitude = mlerp(F(m["amplitude"]["min"]), F(m["amplitude"]["max"]), mpow(x, F(r["slope"])))
            self.mach.frequency = mlerp(F(m["frequency"]["min"]), F(m["frequency"]["max"]), mpow(x, F(m["slope"])))
            y = F(self.scalar * F(1.0 - self.state))
            self.reentry.amplitude = mlerp(F(r["amplitude"]["min"]), F(r["amplitude"]["max"]), mpow(y, F(r["slope"])))
            self.reentry.frequency = mlerp(F(r["frequency"]["min"]), F(r["frequency"]["max"]), mpow(y, F(r["slope"])))
        else:
            self.mach.amplitude = 0.0
            self.reentry.amplitude = 0.0


def dbits(x):
    return R.struct.unpack("<Q", R.struct.pack("<d", x))[0]


R.unbits2 = lambda u: R.struct.unpack("<d", R.struct.pack("<Q", u))[0]


def launch_session(rng, prefabs, phys, k):
    """a scripted launch: clamps, lift-off, ascent through max Q and Mach, stagings, map view, events, fall back, splash"""
    Clock.now = F(100.0)
    stack = Stack()
    draws = [F(rng.random()) for _ in range(400)]
    it = iter(draws)
    fx = FlightFx(prefabs["FlightCameraFX"], stack, lambda: next(it))
    aero = Aero(prefabs["AerodynamicsFX"], phys, stack)
    s = {"draws": [bits(d) for d in draws], "cameraFxExternal": bits(F([1.0, 1.0, 0.5, 2.0, 0.0][k % 5])),
         "cameraFxInternal": bits(F([1.0, 0.3, 1.0, 1.0, 1.0][k % 5])), "frames": []}
    ext, inner = R.unbits(s["cameraFxExternal"]), R.unbits(s["cameraFxInternal"])
    base_pos = (0.0, 0.0, F(-22.0 - k))
    base_rot = R.n_normalize_safe((F(0.05), F(-0.1), F(0.02), F(0.99)))
    iva_pos = (F(0.1), F(0.4), F(-0.3))
    events_at = {60: "separation", 75: "jointbreak", 90: "overg", 105: "explosion", 130: "collision", 150: "overheat",
                 170: "undock", 185: "overpressure", 200: "explosion", 215: "splashdown"}
    for n in range(330):
        dt = F(rng.choice([0.02, 0.0166, 0.033]))
        Clock.dt = dt
        Clock.now = F(Clock.now + dt)
        phase = n / 330.0
        thrust = []
        if 10 <= n < 120:
            thrust = [(bits(F(rng.uniform(200, 1500))), 1), (bits(F(rng.uniform(100, 600))), 2), (bits(F(rng.uniform(0, 80))), 1)]
        elif 120 <= n < 180:
            thrust = [(bits(F(rng.uniform(0, 240))), k % 9)]
        elif n < 10:
            thrust = [(bits(0.0), 1), (bits(0.0), 2)]
        flying = 25 <= n < 214
        speed = max(0.0, (n - 20) * 12.0) if n < 200 else max(5.0, (330 - n) * 2.0)
        # an input; F: exp's last digit depends on the platform's maths library
        atm = F(max(0.0, 1.2 * math.exp(-max(0, n - 20) / 70.0)) if n < 180 else (0.0 if n % 37 == 0 else 0.6))
        v = {"g": bits(F(1.0 + 7.0 * abs(math.sin(phase * 9.0)))), "gThresh": bits(F(0.2 if 90 <= n < 95 else 0.0)),
             "presThresh": bits(F(0.15 if 150 <= n < 155 else 0.0)), "landed": n < 25 or n >= 214,
             "hspeed": bits(F(0.0 if n < 25 else rng.uniform(0, 40))), "flying": flying, "ias": bits(F(min(speed * 0.6, 500.0))),
             "dead": n >= 320, "thrusters": thrust}
        a = {"dead": n >= 320, "atm": dbits(atm), "packed": n % 101 == 55, "speed": dbits(speed * 3.0 if 140 <= n < 175 else speed),
             "mach": dbits((speed * 3.0 if 140 <= n < 175 else speed) / 320.0)}
        f = {"dt": bits(dt), "now": bits(Clock.now), "map": 240 <= n < 250, "vessel": v, "aero": a, "events": []}
        if n in events_at:
            e = {"type": events_at[n]}
            if e["type"] == "collision":
                e["param"] = bits(F(rng.uniform(50, 1500)))
            if e["type"] == "explosion":
                e["distance"] = bits(F(rng.uniform(0, 300) if n == 105 else 900.0))
                e["magnitude"] = bits(F(rng.uniform(0.2, 1.0)))
            if e["type"] == "splashdown":
                e["vspeed"] = bits(F(-rng.uniform(0.3, 6.0)))
            f["events"].append(e)
        # the order of one frame: the event, the Updates, the LateUpdates (FX, aero), the flight camera, the IVA camera
        for e in f["events"]:
            fx.event(e)
        aero.update(a)
        fx.late_update(v, f["map"])
        aero.late_update(f["map"])
        cam_pos = stack.position(base_pos, F(F(1.0) * ext), EXT)
        cam_rot = stack.rotation(base_rot, F(F(0.06) * ext), EXT)
        in_pos = stack.position(iva_pos, F(F(0.01) * inner), INT)
        in_rot = stack.rotation(base_rot, F(F(0.1) * inner), INT)
        stack.end_of_frame()
        f["out"] = fb(*cam_pos, *cam_rot, *in_pos, *in_rot, fx.g.amplitude, fx.g.frequency, fx.roll.amplitude, fx.roll.frequency,
                      fx.atmo.amplitude, fx.atmo.frequency, fx.engine.amplitude, fx.engine.frequency, aero.mach.amplitude,
                      aero.mach.frequency, aero.reentry.amplitude, aero.scalar)
        f["count"] = len(stack.mods)
        s["frames"].append(f)
    s["basePos"] = fb(*base_pos)
    s["baseRot"] = fb(*base_rot)
    s["ivaPos"] = fb(*iva_pos)
    return s


def physics_values():
    out = {}
    with open(PHYSICS, "r", encoding="utf-8-sig") as f:
        for line in f:
            line = line.split("//")[0].strip()
            if line.startswith("aeroFX") and "=" in line:
                k, v = [x.strip() for x in line.split("=", 1)]
                out[k] = float(v)
    return out


def build():
    with open(PREFABS, "r", encoding="utf-8") as f:
        prefabs = json.load(f)
    phys = physics_values()
    rng = random.Random(20261231)
    return {"tool": "core/tools/wp47b/camera_reference.py", "physics": phys,
            "editor": [editor_session(rng, prefabs, k % 2 == 1, k // 2) for k in range(24)],
            "ksc": [ksc_session(rng, prefabs, k) for k in range(15)],
            "launch": [launch_session(rng, prefabs, phys, k) for k in range(5)]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    text = json.dumps(build(), separators=(",", ":")) + "\n"
    if args.check:
        with open(args.out, "r", encoding="utf-8") as f:
            if f.read() != text:
                raise SystemExit("%s differs" % args.out)
        print("check ok")
        return
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("written", len(text))


if __name__ == "__main__":
    main()
