#!/usr/bin/env python3
"""WP-34a golden: what KSP's interior classes give for the INTERNAL / PROP configs of a GameData tree and the scenario of
scenario.py, computed from the cfg files and the decompiled C# (InternalModel.cs, InternalProp.cs, InternalSeat.cs, the Internal*
modules, InternalCamera.cs, CameraManager.cs, Part.cs), not from kspcore.  `python -I interior_reference.py <GameData> <out.json>`.

Premise on both sides (the mirror's .mu files are empty): every transform a module names exists under its prop at the identity pose.
Unity's quaternion natives are computed here in double precision; core's are float32, hence the q* tolerances."""
import json
import math
import os
import struct
import sys
from decimal import ROUND_HALF_UP, Decimal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scenario  # noqa: E402


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


# ---- ConfigNode ------------------------------------------------------------------------------------------------------------------
class Node:
    def __init__(self, name):
        self.name, self.values, self.nodes = name, [], []

    def get(self, key, default=None):
        for k, v in self.values:
            if k == key:
                return v
        return default

    def all(self, name):
        return [n for n in self.nodes if n.name == name]


def parse(text):
    root = Node("root")
    stack, last = [root], None
    for line in text.lstrip("\ufeff").splitlines():
        line = line.split("//")[0].strip()
        if not line:
            continue
        line = line.replace("{", "\n{\n").replace("}", "\n}\n") if "=" not in line else line
        for part in (p.strip() for p in line.split("\n")):
            if not part:
                continue
            if part == "{":
                node = Node(last if last is not None else "")
                stack[-1].nodes.append(node)
                stack.append(node)
                last = None
            elif part == "}":
                if len(stack) > 1:
                    stack.pop()
                last = None
            elif "=" in part:
                k, v = part.split("=", 1)
                stack[-1].values.append((k.strip(), v.strip()))
                last = None
            else:
                last = part
    return root


def configs(gamedata):
    for base, dirs, files in os.walk(gamedata):
        dirs[:] = sorted((d for d in dirs if d not in (".svn", "PluginData", "zDeprecated")), key=str.lower)  # UrlDir.cs:627
        for name in sorted(files, key=str.lower):
            if name.lower().endswith(".cfg"):
                with open(os.path.join(base, name), encoding="utf-8", errors="replace") as fh:
                    yield base, files, parse(fh.read())


def vec(s, default=(0.0, 0.0, 0.0)):
    if s is None:
        return list(default)
    parts = [p for p in s.replace("\t", " ").replace(",", " ").split() if p]
    return [f32(float(p)) for p in parts[:3]]


def color(s, default):
    if s is None:
        return list(default)
    p = [f32(float(x)) for x in s.replace(",", " ").split()]
    return p + [1.0] if len(p) == 3 else p


def boolean(s, default):
    return default if s is None else s.strip().lower() == "true"


def number(s, default):
    return default if s is None else f32(float(s))


# ---- Unity quaternions (x, y, z, w) in double --------------------------------------------------------------------------------------
IDENT = (0.0, 0.0, 0.0, 1.0)


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def qinv(q):
    return (-q[0], -q[1], -q[2], q[3])


def qrot(q, v):
    r = qmul(qmul(q, (v[0], v[1], v[2], 0.0)), qinv(q))
    return [r[0], r[1], r[2]]


def norm(v):
    n = math.sqrt(sum(x * x for x in v))
    return [x / n for x in v] if n > 1e-5 else [0.0, 0.0, 0.0]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def angle_axis(deg, axis):
    a = norm(axis)
    h = math.radians(deg) / 2.0
    return (a[0] * math.sin(h), a[1] * math.sin(h), a[2] * math.sin(h), math.cos(h))


def euler(x, y, z):
    return qmul(qmul(angle_axis(y, (0, 1, 0)), angle_axis(x, (1, 0, 0))), angle_axis(z, (0, 0, 1)))


def from_to(a, b):
    a, b = norm(a), norm(b)
    if not any(a) or not any(b):
        return IDENT
    c = cross(a, b)
    w = 1.0 + dot(a, b)
    n = math.sqrt(dot(c, c) + w * w)
    return (c[0] / n, c[1] / n, c[2] / n, w / n)


def look(forward, up):
    z = norm(forward)
    c = cross(up, z)
    if math.sqrt(dot(c, c)) < 1e-5:  # forward along up (an empty target direction): Unity's LookRotation gives identity
        return IDENT
    x = norm(c)
    y = cross(z, x)
    m = [[x[0], y[0], z[0]], [x[1], y[1], z[1]], [x[2], y[2], z[2]]]
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        return ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4)
    i = max(range(3), key=lambda k: m[k][k])
    j, k = (i + 1) % 3, (i + 2) % 3
    s = math.sqrt(1.0 + m[i][i] - m[j][j] - m[k][k]) * 2
    q = [0.0, 0.0, 0.0, (m[k][j] - m[j][k]) / s]
    q[i], q[j], q[k] = s / 4, (m[j][i] + m[i][j]) / s, (m[k][i] + m[i][k]) / s
    return tuple(q)


def canon(q):
    for c in (q[3], q[0], q[1], q[2]):
        if abs(c) > 1e-3:
            return [-x for x in q] if c < 0 else list(q)
    return list(q)


# ---- Mathf -----------------------------------------------------------------------------------------------------------------------
def clamp01(t):
    return 0.0 if t < 0 else 1.0 if t > 1 else t


def lerp(a, b, t):
    return f32(a + (b - a) * clamp01(t))


def lerp3(a, b, t):
    t = clamp01(t)
    return [f32(a[i] + (b[i] - a[i]) * t) for i in range(3)]


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


# ---- the interiors ---------------------------------------------------------------------------------------------------------------
class Library:
    def __init__(self, gamedata):
        self.gamedata = gamedata
        self.props, self.spaces, self.parts = {}, {}, []
        self.prop_count = 0
        for base, files, root in configs(gamedata):
            url = os.path.relpath(base, gamedata).replace("\\", "/")
            mus = sorted((f for f in files if f.lower().endswith(".mu")), key=str.lower)
            default = url + "/" + mus[0][:-3] if mus else None
            for n in root.nodes:
                if n.name == "PROP" and n.get("name"):
                    self.prop_count += 1
                    self.props.setdefault(n.get("name"), (n, default))
                elif n.name == "INTERNAL" and n.get("name"):
                    self.spaces[n.get("name")] = (n, default)
                elif n.name == "PART":
                    for i in n.all("INTERNAL")[:1]:
                        self.parts.append((n.get("name", "").replace("_", "."), i.get("name", ""), int(n.get("CrewCapacity", "0"))))


def model_entries(cfg, default):
    out = []
    for m in cfg.all("MODEL"):
        r = euler(*vec(m.get("rotation"))) if m.get("rotation") else IDENT
        out.append((m.get("model", ""), vec(m.get("position")), vec(m.get("scale"), (1, 1, 1)), r))
    if not out and default:
        out.append((default, [0.0] * 3, [1.0] * 3, IDENT))
    return out


class Prop:
    def __init__(self, pid, name, has_model, modules):
        self.id, self.name, self.has_model, self.modules = pid, name, has_model, modules
        self.pos, self.rot, self.scale = [0.0] * 3, [0.0, 0.0, 0.0, 1.0], [1.0] * 3


class Model:
    def __init__(self, lib, name):
        cfg, self.default = lib.spaces[name]
        self.name, self.cfg, self.props = name, cfg, []
        for n in cfg.nodes:  # InternalModel.Load
            if n.name == "PROP":
                pname = n.get("name")
                if pname not in lib.props:
                    continue
                pcfg, pdefault = lib.props[pname]
                p = Prop(len(self.props), pname, True, pcfg.all("MODULE") + n.all("MODULE"))
                p.entries = model_entries(pcfg, pdefault)
                p.pos = vec(n.get("position")) if n.get("position") else p.pos
                if n.get("rotation"):
                    q = [f32(float(x)) for x in n.get("rotation").split(",")]
                    p.rot = q[:4] if len(q) >= 4 else p.rot
                p.scale = vec(n.get("scale"), (1, 1, 1))
                self.props.append(p)
            elif n.name == "MODULE":  # AddPropModule
                p = Prop(len(self.props), "Module " + n.get("name"), False, [n])
                p.entries = []
                self.props.append(p)
        self.scale = vec(cfg.get("scaleAll"), (1, 1, 1))
        self.offset = vec(cfg.get("offset"))
        self.model_scale = vec(cfg.get("scale"), (1, 1, 1))
        for p in self.props:
            p.pos = [f32(p.pos[i] + self.offset[i]) for i in range(3)]
            p.scale = [f32(p.scale[i] * self.model_scale[i]) for i in range(3)]
        self.seats = [(p, m) for p in self.props for m in p.modules if m.get("name") == "InternalSeat"]


def colliders(model):
    out = {}
    for p in model.props:
        for m in p.modules:
            kind = m.get("name")
            key = flag = None
            if kind == "InternalSpeed" and boolean(m.get("useToggleButton"), True):
                key, flag = m.get("buttonName", "toggleButton"), 0
            elif kind == "InternalButtonLight":
                key, flag = m.get("buttonName", "button"), 0
            elif kind == "InternalLeverThrottle":
                key, flag = m.get("leverName", "throttleLever"), 2
            elif kind == "InternalCameraSwitch":
                key, flag = m.get("colliderTransformName", "colliderName"), 1
            if key is not None:
                out.setdefault((p.id, key), [0, 0, 0])[flag] = 1
    return out


# ---- seats (Part.cs, InternalModel.cs) -------------------------------------------------------------------------------------------
class Crew:
    def __init__(self, name):
        self.name, self.seat = name, -1


class Seating:
    def __init__(self, count):
        self.n = count
        self.part = []
        self.seats = [None] * count
        self.spawned = [False] * count

    def next_free(self):
        for i in range(self.n):
            if self.seats[i] is None:
                return i
        return -1

    def initialize(self):
        self.seats = [None] * self.n
        for c in self.part:
            if c.seat != -1 and c.seat < self.n:
                self.seats[c.seat] = c
        for c in self.part:
            if c.seat == -1:
                c.seat = self.next_free()
                if c.seat != -1:
                    self.seats[c.seat] = c

    def spawn(self):
        for i in range(self.n):
            if self.seats[i] is not None:
                self.spawned[i] = True

    def sit(self, c, i):
        if self.seats[i] is None:
            self.seats[i] = c
            c.seat = i

    def remove(self, c):
        if c not in self.part:
            return
        self.part.remove(c)
        for i in range(self.n):
            if self.seats[i] is c:
                self.seats[i] = None
                self.spawned[i] = False
        c.seat = -1

    def add(self, c, capacity, at=None):
        if c in self.part or len(self.part) >= capacity:
            return
        if at is None:
            self.part.append(c)
            i = self.next_free()
            if i >= 0:
                self.sit(c, i)
            else:
                c.seat = -1
        elif 0 <= at < self.n:
            self.part.append(c)
            self.sit(c, at)


def seat_cases(lib):
    rows = []
    count = len(Model(lib, scenario.SEAT_SPACE).seats)
    for case, (initial, ops) in enumerate(scenario.SEAT_CASES):
        s, people, step = Seating(count), {}, [0]

        def person(n):
            return people.setdefault(n, Crew(n))

        def dump(what):
            rows.append([str(case), step[0], what, " ".join(f"{c.name}:{c.seat}" for c in s.part),
                         " ".join((c.name if c else "-") + ("+" if s.spawned[i] else "") for i, c in enumerate(s.seats))])
            step[0] += 1

        for name, seat in initial:
            person(name).seat = seat
            s.part.append(person(name))
        s.initialize()
        s.spawn()
        dump("spawn")
        for op in ops:
            kind, name = op[0], op[1] if len(op) > 1 else ""
            if kind == "remove":
                s.remove(person(name))
            elif kind == "add":
                s.add(person(name), 3)
            elif kind == "addat":
                s.add(person(name), 3, op[2])
            elif kind == "respawn":
                s.spawned = [False] * count
                s.initialize()
                s.spawn()
            dump(f"{kind} {name}")
    return rows


# ---- instruments -----------------------------------------------------------------------------------------------------------------
GAS_CONSTANT = 8.31447  # PhysicsGlobals.cs:99
BODY = dict(P0=101.325, T0=288.15, M=0.0289644)  # the dataset's test body (inputs)
FRAME_FIELDS = "dt alt vs hdg throttle pitch roll yaw radar hft mode obt srf tgt g rcs sas gear dens".split()


def localization(gamedata):
    out = {}
    with open(os.path.join(gamedata, "Squad", "Localization", "dictionary.cfg"), encoding="utf-8-sig") as fh:
        for line in fh:
            line = line.strip()
            if line.startswith("#autoLOC_") and "=" in line:
                k, v = line.split("=", 1)
                out.setdefault(k.strip(), v.split("//")[0].strip())
    return out


def number_text(num, fmt):
    d = Decimal("%.15g" % num)
    digits = {"N0": 0, "F1": 1, "F2": 2}[fmt]
    d = d.quantize(Decimal(1).scaleb(-digits), rounding=ROUND_HALF_UP)
    return f"{d:,.{digits}f}" if fmt == "N0" else f"{d:.{digits}f}"


def calculate_angle(inc, v):  # InternalDialIncrement.CalculateAngle
    neg = v < 0
    num = 0.0
    v = -v if neg else v
    for n in range(len(inc) - 1, -1, -1):
        if not v <= inc[n][1]:
            if n >= len(inc) - 1:
                num = inc[n][0]
            else:
                num = lerp(inc[n][0], inc[n + 1][0], f32((v - inc[n][1]) / (inc[n + 1][1] - inc[n][1])))
            break
    return -num if neg else num


class Instruments:
    def __init__(self, model, strings, world):
        self.w, self.s = world, strings
        self.out = {}  # (prop, kind, target, base) -> record, in the order of creation
        self.mods = []
        for p in model.props:
            for m in p.modules:
                self.mods.append((p, m, {}))
        for p, m, st in self.mods:
            self.awake(p, m, st)

    def rec(self, p, m, kind, target):
        r = self.out.get((p.id, id(m), kind, target))
        if r is None:
            r = self.out[(p.id, id(m), kind, target)] = dict(prop=p.id, kind=kind, target=target, base="", value=0.0,
                                                             v=[0.0] * 4, active=0, text="", q=None)
        return r

    def hand(self, p, m, target, base, angle, axis):
        r = self.rec(p, m, 1, target)
        r.update(base=base, value=angle, q=angle_axis(angle, axis))

    def light(self, p, m, on, intensity):
        r = self.rec(p, m, 6, m.get("lightName", "light"))
        r.update(active=int(on), value=intensity, v=color(m.get("lightColor"), (1, 1, 1, 1)))

    def set_indicator(self, p, m, i, on):
        r = self.rec(p, m, 5, i["name"])
        r.update(active=int(on), v=list(i["on"] if on else i["off"]))

    def awake(self, p, m, st):
        kind = m.get("name")
        if kind == "InternalButtonLight":
            st["on"] = boolean(m.get("defaultValue"), False)
            self.light(p, m, st["on"], -1.0)
        elif kind == "InternalIndicatorPanel":
            st["list"] = []
            for group in m.all("indicators")[:1]:
                for c in group.all("indicator"):
                    if c.get("name") is None:
                        continue
                    i = dict(name=c.get("name"), on=color(c.get("colorOn"), (0, 1, 0, 1)), off=color(c.get("colorOff"), (0, 0, 0, 1)),
                             value=c.get("value", "SAS"))
                    st["list"].append(i)
                    self.set_indicator(p, m, i, False)
        elif kind == "InternalSpeed":
            r = self.rec(p, m, 7, m.get("textTransform", "textLabel"))
            r.update(value=number(m.get("textSize"), f32(0.1333333)),
                     v=color(m.get("textColor"), [f32(0.8627)] * 3 + [1.0]))

    def press(self, target, kind, dx, dy):
        done = set()
        for p, m, st in self.mods:
            k = m.get("name")
            if (p.id, target) in done:
                continue
            if k == "InternalSpeed" and m.get("buttonName", "toggleButton") == target and boolean(m.get("useToggleButton"), True):
                if kind == "tap" or kind == "drag":  # OnDown
                    mode = (self.w["mode"] + 1) % 3
                    self.w["mode"] = 0 if mode == 2 else mode  # no target: CycleSpeedModes runs again
            elif k == "InternalButtonLight" and m.get("buttonName", "button") == target and kind == "tap":
                self.set_light(p, m, st, not st["on"])
            elif k == "InternalLeverThrottle" and m.get("leverName", "throttleLever") == target and kind == "drag":
                t = f32(self.w["throttle"] + (dx + dy) * number(m.get("speed"), 1.5) * self.w["dt"])
                self.w["throttle"] = clamp01(t)
            else:
                continue
            done.add((p.id, target))

    def set_light(self, p, m, st, on):
        st["on"] = on
        low = number(m.get("lightIntensityOff"), 0.0)
        if on:
            self.light(p, m, True, number(m.get("lightIntensityOn"), 1.0))
        elif low <= 0.0:
            self.rec(p, m, 6, m.get("lightName", "light"))["active"] = 0
        else:
            self.light(p, m, True, low)
        if boolean(m.get("useButtonColor"), False):
            r = self.rec(p, m, 5, p.name)
            r.update(active=int(on), v=color(m.get("buttonColorOn"), (0, 1, 0, 1)) if on
                     else color(m.get("buttonColorOff"), (0, 0, 0, 1)))

    def update(self):
        w, dt = self.w, self.w["dt"]
        for p, m, st in self.mods:
            kind = m.get("name")
            if kind == "InternalAltimeterThreeHands":
                st["alt"] = lerp(st.get("alt", 0.0), f32(w["alt"]), f32(number(m.get("smoothing"), 10.0) * dt))
                names = [m.get("hand100Name", "hand100"), m.get("hand1000Name", "hand1000"), m.get("hand10000Name", "hand10000")]
                axis = vec(m.get("handAxis"), (0, 0, 1))
                for name, base, div in zip(names, [names[0], names[0], names[2]], [1000.0, 10000.0, 100000.0]):
                    turns = f32(st["alt"] / div) if st["alt"] != 0.0 else 0.0
                    self.hand(p, m, name, base, f32(turns * 360.0), axis)
            elif kind == "InternalCompass":
                cur = st.get("cur", 0.0)
                d = f32(w["hdg"] - cur)
                d = f32(d - math.floor(d / 360.0) * 360.0)
                d = clamp(d, 0.0, 360.0)
                if d > 180.0:
                    d -= 360.0
                st["cur"] = f32(cur + d * clamp01(f32(number(m.get("smooth"), 10.0) * dt)))
                name = m.get("indicatorName", "indicator")
                self.hand(p, m, name, name, st["cur"], vec(m.get("axis"), (0, 0, 1)))
            elif kind in ("InternalVSI", "InternalRadarAltitude"):
                if kind == "InternalVSI":
                    value = f32(w["vs"])
                else:
                    value = f32(w["radar"])
                    if value < 0.0 and f32(w["hft"]) > 0.0:
                        value = f32(w["hft"])
                st["v"] = lerp(st.get("v", 0.0), value, f32(number(m.get("smooth"), 10.0) * dt))
                inc = []
                for n in m.all("increments")[:1]:
                    inc = [vec(v) for k, v in n.values if k == "inc"]
                if inc:
                    name = m.get("indicatorName", "indicator")
                    self.hand(p, m, name, name, calculate_angle(inc, st["v"]), vec(m.get("axis"), (0, 0, 1)))
            elif kind == "InternalAtmosphereDepth":
                density = BODY["P0"] * 1000.0 * BODY["M"] / (GAS_CONSTANT * BODY["T0"])
                depth = f32(w["dens"] * (1.0 / density))
                depth = 1.0 if depth > 1.0 else depth
                tgt = f32(math.pow(depth, 0.25))
                lo, hi = vec(m.get("min")), vec(m.get("max"), (10, 0, 0))
                st["pos"] = lerp3(st.get("pos", [0.0] * 3), lerp3(lo, hi, tgt), f32(dt * number(m.get("smooth"), 10.0)))
                self.rec(p, m, 3, m.get("indicatorName", "indicator")).update(value=tgt, v=st["pos"] + [0.0])
            elif kind.startswith("InternalAxisIndicator"):
                axis = {"Pitch": "pitch", "Roll": "roll", "Yaw": "yaw"}[kind[len("InternalAxisIndicator"):]]
                st["cur"] = lerp(st.get("cur", 0.0), f32(w[axis]), f32(number(m.get("smooth"), 10.0) * dt))
                lo, hi = vec(m.get("min"), (-10, 0, 0)), vec(m.get("max"), (10, 0, 0))
                mid = [f32(f32(hi[i] + lo[i]) / 2.0) for i in range(3)]
                pos = lerp3(mid, lo, -st["cur"]) if st["cur"] < 0 else lerp3(mid, hi, st["cur"])
                self.rec(p, m, 3, m.get("indicatorName", "indicator")).update(value=st["cur"], v=pos + [0.0])
            elif kind == "InternalLeverThrottle":
                name = m.get("leverName", "throttleLever")
                angle = lerp(number(m.get("angleMin"), -1.0), number(m.get("angleMax"), -90.0), w["throttle"])
                self.hand(p, m, name, name, angle, vec(m.get("axis"), (1, 0, 0)))
            elif kind == "InternalSpeed":
                label, num = [("#autoLOC_7003235", w["obt"]), ("#autoLOC_7003236", w["srf"]), ("#autoLOC_7003237", w["tgt"])][w["mode"]]
                unit = "#autoLOC_180095"
                if num >= 10000000.0:
                    unit, num = "#autoLOC_180098", num / 1000000.0
                if num >= 10000.0:
                    unit, num = "#autoLOC_180103", num / 1000.0
                fmt = "N0" if num >= 1000.0 else "F1" if num >= 100.0 else "F2"
                self.rec(p, m, 7, m.get("textTransform", "textLabel"))["text"] = \
                    f"{self.s[label]}: {number_text(num, fmt)} {self.s[unit]}"
            elif kind == "InternalIndicatorPanel":
                for i in st["list"]:
                    v = i["value"]
                    on = {"HighG": w["g"] > 9.0, "RCS": w["rcs"] != 0, "Gear": w["gear"] != 0, "SAS": w["sas"] != 0,
                          "KillRot": w["sas"] != 0, "Stage": False}.get(v)
                    if on is not None:
                        self.set_indicator(p, m, i, on)


def run_instruments(lib, strings, t):
    for name in lib.spaces:
        model = Model(lib, name)
        world = dict(zip(FRAME_FIELDS, scenario.FRAMES[0]))
        world.update(mode=1, throttle=0.0)
        ins = None
        for f, frame in enumerate(scenario.FRAMES):
            world.update(zip(FRAME_FIELDS, frame))
            world["dt"], world["throttle"] = f32(frame[0]), f32(frame[4])
            world["mode"] = int(frame[10])
            if ins is None:
                ins = Instruments(model, strings, world)
            for b in scenario.BUTTONS:
                if b[0] == f:
                    ins.press(b[3], b[1], b[4], b[5])
            ins.update()
            t["state"].append([name, f, world["throttle"], world["mode"]])
            for r in ins.out.values():
                head = [name, f, r["prop"], r["kind"], r["target"], r["base"], r["value"]]
                if r["q"] is not None:
                    t["hands"].append(head + canon(r["q"]))
                else:
                    t["outputs"].append(head + r["v"] + [r["active"], r["text"]])


# ---- nav ball (InternalNavBall.cs) -------------------------------------------------------------------------------------------------
def run_navball(lib, t):
    model = Model(lib, "mk1pod_IVA")
    root = euler(90, 180, 0)
    prop, m = next((p, m) for p in model.props for m in p.modules if m.get("name") == "InternalNavBall")
    icon = vec(m.get("iconUp"), (0, 0, 1))
    voff = euler(*vec(m.get("vesselOffset"), (90, 0, 0)))
    goff = euler(*vec(m.get("gaugeOffset"), (90, 0, 0)))
    threshold = number(m.get("vectorVelocityThreshold"), 0.1)

    def name(field, default):
        return m.get(field, default)

    parent = qmul(root, tuple(prop.rot))
    out = {}

    def active(target, on):
        out[(4, target)] = (int(on), list(IDENT))

    def point(target, v, offset):
        local = qmul(qmul(qmul(voff, offset), from_to(icon, v)), goff)
        forward = qrot(qmul(parent, local), (0, 0, 1))
        up = [-x for x in qrot(parent, (0, 0, 1))]
        world = qmul(angle_axis(-90.0, forward), look(forward, up))
        out[(2, target)] = (0, canon(qmul(qinv(parent), world)))

    active(name("navWaypointVectorName", "NavWaypointVector"), False)
    active(name("maneuverArrowName", "ManeuverArrow"), False)
    orientations = [IDENT, euler(10, 200, -30), euler(-75, 45, 120)]
    vels = [(2200.0, 30.0, -10.0), (-5.0, 180.0, 900.0), (0.05, 0.0, 0.0)]
    coms = [(0.0, 0.0, 0.0), (120.0, 40.0, -7.0), (-3.0, 2.0, 1.0)]
    k = 0
    for q in orientations:
        for j in range(3):
            mode = (k + j) % 3
            off = qinv(q)
            vector = [vels[j], vels[(j + 1) % 3], vels[(j + 2) % 3]][mode]
            obt = [10.0, 2200.0, 0.0]  # Orbit.GetVel of the state vector (10, 0, 2200): y and z swapped
            com = coms[j]
            radius = [com[0], com[1] + 600000.0, com[2]]
            radial = norm(radius)
            on = norm(obt)
            radial = norm([radial[i] - on[i] * dot(radial, on) for i in range(3)])
            normal = cross(radial, on)
            out[(2, name("navBallName", "navBall"))] = (0, canon(qmul(qmul(voff, q), goff)))
            flag = math.sqrt(dot(vector, vector)) >= threshold
            point(name("progradeVectorName", "progradeVector"), vector, off)
            active(name("progradeVectorName", "progradeVector"), flag)
            point(name("retrogradeVectorName", "retrogradeVector"), [-x for x in vector], off)
            active(name("retrogradeVectorName", "retrogradeVector"), flag)
            flag = flag and mode == 0
            for field, default, v in [("normalVectorName", "NormalVector", [-x for x in normal]),
                                      ("antiNormalVectorName", "antiNormalVector", normal),
                                      ("radialInVectorName", "RadialInVector", [-x for x in radial]),
                                      ("radialOutVectorName", "RadialOutVector", radial)]:
                point(name(field, default), v, off)
                active(name(field, default), flag)
            active(name("progradeDeltaVName", "progradeDeltaV"), False)
            active(name("retrogradeDeltaVName", "retrogradeDeltaV"), False)
            for field, default in [("progradeWaypointName", "progradeWaypoint"), ("retrogradeWaypointName", "retrogradeWaypoint")]:
                active(name(field, default), False)  # no target
                point(name(field, default), [0.0, 0.0, 0.0], off)
            for (kind, target), (a, quat) in out.items():
                t["nav"].append([k, kind, target, a] + quat)
            k += 1


# ---- interior camera (InternalCamera.cs, CameraManager.cs:300-320) ------------------------------------------------------------------
def run_camera(lib, t):
    model = Model(lib, "mk1pod_IVA")
    prop, seat = model.seats[0]
    for female in (0, 1):
        org = [0.5, 2.0, -0.25]
        root = qmul(euler(0, 30, 0), euler(90, 180, 0))
        t["camin"].append([female, 1] + org + [0.0, 0.0, 0.0] + canon(root))
        eye = vec(seat.get("kerbalEyeOffset"))
        if female:
            scale = f32(2.03)
            add = [0.0, f32(0.009083331), f32(0.03378779)]
            eye = [f32(f32(eye[i] * scale) + add[i]) for i in range(3)]
        initial = [f32(0.01), f32(0.25), f32(0.05)]
        eye = [f32(initial[i] + eye[i]) for i in range(3)]
        ks, ko = vec(seat.get("kerbalScale"), (1, 1, 1)), vec(seat.get("kerbalOffset"))
        inner = [ko[i] + ks[i] * eye[i] for i in range(3)]
        inner = qrot(tuple(prop.rot), [prop.scale[i] * inner[i] for i in range(3)])
        inner = [prop.pos[i] + inner[i] for i in range(3)]
        inner = qrot(root, [model.scale[i] * inner[i] for i in range(3)])
        pos = [org[i] + inner[i] for i in range(3)]
        orbit_sens, zoom_sens = f32(f32(0.04) * 20.0), f32(f32(0.1) * 10.0)
        pitch = rot = fov = 0.0
        zoom = 1.0
        for step, (dt, look_on, mx, my, wheel, middle) in enumerate(scenario.CAMERA):
            dt, mx, my, wheel = f32(dt), f32(mx), f32(my), f32(wheel)
            if look_on:
                rot = f32(rot + mx * orbit_sens)
                pitch = f32(pitch - my * orbit_sens)
            wheel = clamp(wheel, -1.0, 1.0)  # AxisBinding_Single.GetAxis (AxisBinding_Single.cs:233)
            if wheel != 0.0:
                zoom = f32(zoom - wheel * zoom_sens)
            mod = 0.5 if middle else 1.0
            pitch, rot, zoom = clamp(pitch, -30.0, 60.0), clamp(rot, -60.0, 60.0), clamp(zoom, f32(0.333), 2.0)
            fov = lerp(fov, f32(f32(mod * 60.0) * zoom), f32(dt * 10.0))
            q = qmul(qmul(root, tuple(prop.rot)), euler(pitch, rot, 0.0))
            t["camera"].append([female, step, pitch, rot, zoom, fov] + pos + canon(q))


# ---- tables ------------------------------------------------------------------------------------------------------------------------
TABLES = [
    ("counts", 1, "what:s value:i"),
    ("parts", 1, "part:s internal:s crew_capacity:i seats:i"),
    ("spaces", 1, "space:s model_data:i sx:f sy:f sz:f hx:f hy:f hz:f hsx:f hsy:f hsz:f"),
    ("meshes", 3, "space:s prop:i index:i url:s px:f py:f pz:f sx:f sy:f sz:f qx:d qy:d qz:d qw:d"),
    ("props", 2, "space:s prop:i name:s has_model:i px:f py:f pz:f rx:f ry:f rz:f rw:f sx:f sy:f sz:f modules:s"),
    ("seats", 2, "space:s seat:i prop:i transform:s helmet:i ex:f ey:f ez:f sx:f sy:f sz:f ox:f oy:f oz:f camera:s"),
    ("colliders", 3, "space:s prop:i node:s taps:i double_taps:i drags:i"),
    ("assign", 2, "case:s step:i op:s crew:s seats:s"),
    ("state", 2, "space:s frame:i throttle:f speed_mode:i"),
    ("outputs", 6, "space:s frame:i prop:i kind:i target:s base:s value:f v0:f v1:f v2:f v3:f active:i text:s"),
    ("hands", 6, "space:s frame:i prop:i kind:i target:s base:s value:f qx:d qy:d qz:d qw:d"),
    ("nav", 3, "case:i kind:i target:s active:i qx:d qy:d qz:d qw:d"),
    ("camin", 1, "female:i ok:i px:f py:f pz:f sx:f sy:f sz:f qx:d qy:d qz:d qw:d"),
    ("camera", 2, "female:i step:i pitch:f rot:f zoom:f fov:f px:d py:d pz:d qx:d qy:d qz:d qw:d"),
]
TYPES = {"s": "str", "i": "i64", "f": "f32", "d": "f64"}


def main(gamedata, out):
    lib = Library(gamedata)
    t = {name: [] for name, _, _ in TABLES}
    t["counts"] = [["spaces", len(lib.spaces)], ["props", lib.prop_count]]
    for part, internal, crew in lib.parts:
        t["parts"].append([part, internal, crew, len(Model(lib, internal).seats) if internal in lib.spaces else -1])
    for name in lib.spaces:
        m = Model(lib, name)
        t["spaces"].append([name, 0] + m.scale + m.offset + m.model_scale)

        def meshes(prop, entries):
            for i, (url, pos, scale, q) in enumerate(entries):
                t["meshes"].append([name, prop, i, url] + pos + scale + canon(q))

        meshes(-1, model_entries(m.cfg, m.default))
        for p in m.props:
            t["props"].append([name, p.id, p.name, int(p.has_model)] + p.pos + list(p.rot) + p.scale
                              + [",".join(x.get("name") for x in p.modules)])
            meshes(p.id, p.entries)
        for i, (p, s) in enumerate(m.seats):
            t["seats"].append([name, i, p.id, s.get("seatTransformName", ""), int(boolean(s.get("allowCrewHelmet"), True))]
                              + vec(s.get("kerbalEyeOffset")) + vec(s.get("kerbalScale"), (1, 1, 1)) + vec(s.get("kerbalOffset"))
                              + [s.get("portraitCameraName", "")])
        for (prop, node), flags in colliders(m).items():
            t["colliders"].append([name, prop, node] + flags)
    t["assign"] = seat_cases(lib)
    run_instruments(lib, localization(gamedata), t)
    run_navball(lib, t)
    run_camera(lib, t)

    tables = []
    for name, keys, spec in TABLES:
        cols = [c.rsplit(":", 1) for c in spec.split()]
        tables.append({"name": name, "description": name, "key": [c[0] for c in cols[:keys]],
                       "columns": [{"name": c[0], "type": TYPES[c[1]]} for c in cols], "row_count": len(t[name]), "rows": t[name]})
    with open(out, "w", newline="\n", encoding="utf-8") as fh:
        fh.write('{\n "schema": "ksp-golden/1",\n "dataset": "wp34a_interior",\n "trust": "python reference (WP-34a)",\n')
        fh.write(' "description": "cockpit interiors (WP-34a)",\n "tables": [\n')
        for k, table in enumerate(tables):
            rows = table.pop("rows")
            fh.write(json.dumps(table)[:-1] + ', "rows": [\n' + ",\n".join(json.dumps(r) for r in rows) + "\n]}")
            fh.write(",\n" if k + 1 < len(tables) else "\n")
        fh.write(" ]\n}\n")
    print({name: len(t[name]) for name, _, _ in TABLES})


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
