#!/usr/bin/env python3
"""WP-FIX-21: does every stock engine and every stock RCS thruster push, how hard, where to and at which point?

  --cases DIR   writes the test ships DIR/*.craft and DIR/cases.txt, the list that tests/capi/capi_push.c flies
  --judge DUMP  recomputes every force of the flights from the parts' cfg files, the C# formulas and the transform tables, and compares

The ships: a probe core, a tank with the engine's propellants, the engine. Each is launched, staged and burns; the forces that its parts hand to the
physics in every tick are in the dump (push_probe.cpp). RCS parts hang beside a tank and get each of the twelve commands (translation and rotation, both
ways) in each of their variants.

What the judge takes from the dump: the state the formulas start from (pose of the part, centre of mass, command, air pressure / density / Mach number, how
much of the propellant demand was met). What it does not take from it: the thrust, the throttle of the engine (recomputed tick by tick from the command and the
limiter), the number of nozzles, their points and directions (tables of core/data, computed by tools/wp17/mu_transforms.py from the models), which nozzles a
variant shows (cfg). Only the standard library is used.

C#: ModuleEngines.cs:1355 UpdateThrottle, :1454 RequiredPropellantMass, :2055 ModifyFlow, :1536 ThrustUpdate; ModuleRCS.cs:211 Update, :277 FixedUpdate,
:360 CalculateThrust; PartVariant.cs:471 UpdateModel.
"""
import argparse
import importlib.util
import json
import math
import pathlib
import re
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
CORE = HERE.parents[1]
MIRROR = CORE / "testdata/GameData-mirror/GameData"


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


R = load_module("processing_flight_reference", CORE / "tools/wp28c/processing_flight_reference.py")
val, nodes = R.val, R.nodes
TICK = 0.02
RCS_EPSILON = 0.05  # ModuleRCS.cs:117, :570: a nozzle whose share of the command is not above it gives nothing
KEYS = {  # GameSettings.cs: the keys of a new game -> (which of rot / lin, axis of FlightCtrlState there, sign)
    "w": ("rot", 0, -1), "s": ("rot", 0, 1), "q": ("rot", 1, -1), "e": ("rot", 1, 1), "a": ("rot", 2, -1), "d": ("rot", 2, 1),
    "j": ("lin", 0, 0), "l": ("lin", 0, 0), "i": ("lin", 1, 0), "k": ("lin", 1, 0), "h": ("lin", 2, 0), "n": ("lin", 2, 0),
}


# ------------------------------------------------------------------------------------------------------------------------- the parts
def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def all_parts():
    """{name: PART node} of the stock parts that KSP loads, the first of a name (PartLoader.getPartInfoByName); a part whose model does not exist
    is not loaded (PartLoader.cs:1777, :1893), and neither is anything in a folder zDeprecated (UrlDir.cs:627)"""
    out = {}
    for d in sorted(MIRROR.glob("Squad*")):
        for f in sorted(d.rglob("*.cfg")):
            if {"zDeprecated", "PluginData"} & set(f.relative_to(MIRROR).parts):
                continue
            text = f.read_text(encoding="utf-8-sig", errors="replace")
            if "PART" not in text:
                continue
            for n in nodes(R.parse_cfg(text), "PART"):
                name = val(n, "name").replace("_", ".")
                models = [val(m, "model") for m in nodes(n, "MODEL")]
                there = all((MIRROR / (m + ".mu")).exists() for m in models) if models else any(f.parent.glob("*.mu"))
                if there:
                    out.setdefault(name, n)
    return out


def modules(part, prefix):
    return [m for m in nodes(part, "MODULE") if (val(m, "name") or "").startswith(prefix)]


def number(node, key, default):
    v = val(node, key)
    return f32(float(v.split("//")[0])) if v is not None else default


def flag(node, key, default=False):
    v = val(node, key)
    return v.strip().lower() == "true" if v is not None else default


def curve(node, key):
    n = nodes(node, key)
    return R.Curve(n[0]) if n else None


def node_y(part, end):
    """PartLoader.cs:664: the attach nodes are scaled by `scale` and rescaleFactor (default 1.25)"""
    v = val(part, "node_stack_" + end)
    return None if v is None else float(re.split(r"[ ,]+", v)[1]) * number(part, "scale", 1.0) * number(part, "rescaleFactor", 1.25)


# ------------------------------------------------------------------------------------------------------------------------- the ships
CORE_PART = "probeCoreOcto2.v2"


def ship(title, parts, stack, side=(), staged=None, extra=None):
    """stack: part names from the top down; side: (part, (x, y, z) from the last part of the stack); extra: {part: lines for its PART node}"""
    all_ = []
    y = 20.0
    for i, p in enumerate(stack):
        if i:
            y += node_y(parts[stack[i - 1]], "bottom") - node_y(parts[p], "top")
        all_.append((p, (0.0, y, 0.0), i - 1, False))
    for p, d in side:
        q = all_[len(stack) - 1][1]
        all_.append((p, tuple(a + b for a, b in zip(q, d)), len(stack) - 1, True))
    ident = lambda i: "%s_%d" % (all_[i][0], 4294900000 + 2 * i)
    v3 = lambda v: "%.9g,%.9g,%.9g" % tuple(v)
    out = ["ship = " + title, "version = 1.12.5", "description = WP-FIX-21 test ship", "type = VAB", "size = 2,5,2", "persistentId = 700021", "rot = 0,0,0,1",
           "missionFlag = Squad/Flags/default", "vesselType = Probe"]
    for i, (p, pos, parent, radial) in enumerate(all_):
        rel = pos if parent < 0 else tuple(a - b for a, b in zip(pos, all_[parent][1]))
        stage = 0 if p == staged else -1
        out += ["PART", "{", "\tpart = " + ident(i), "\tpartName = Part", "\tpersistentId = %d" % (820001 + i), "\tpos = " + v3(pos), "\tattPos = 0,0,0",
                "\tattPos0 = " + v3(rel), "\trot = 0,0,0,1", "\tattRot = 0,0,0,1", "\tattRot0 = 0,0,0,1", "\tmir = 1,1,1", "\tsymMethod = Radial",
                "\tautostrutMode = Off", "\trigidAttachment = False", "\tistg = %d" % stage, "\tresPri = 0", "\tdstg = 0", "\tsidx = %d" % stage, "\tsqor = %d" % stage,
                "\tsepI = -1", "\tattm = %d" % radial, "\tmodCost = 0", "\tmodMass = 0", "\tmodSize = 0,0,0"]
        out += ["\tlink = " + ident(j) for j, q in enumerate(all_) if q[2] == i]
        if radial:
            out.append("\tsrfN = srfAttach," + ident(parent))
        else:
            if parent >= 0:
                out.append("\tattN = top," + ident(parent))
            if i + 1 < len(stack):
                out.append("\tattN = bottom," + ident(i + 1))
        out += ["\tEVENTS", "\t{", "\t}", "\tACTIONS", "\t{", "\t}", "\tPARTDATA", "\t{", "\t}"] + (extra or {}).get(p, []) + ["}"]
    return "\n".join(out) + "\n"


def engine_ship(name, part, parts):
    need = {val(p, "name") for m in modules(part, "ModuleEngines") for p in nodes(m, "PROPELLANT")}
    tanks = []
    if "XenonGas" in need:
        tanks = ["batteryBankLarge", "xenonTank"]
    elif "MonoPropellant" in need:
        tanks = ["RCSFuelTank"]
    elif "IntakeAir" in need:
        tanks = ["MK1IntakeFuselage"] + (["fuelTank"] if "Oxidizer" in need else [])  # one: with two the tall ship of turboFanSize2 falls over on the pad
    elif "LiquidFuel" in need:
        tanks = ["fuelTank"]
    stack = [CORE_PART] + tanks
    if node_y(part, "top") is not None:
        return ship(name, parts, stack + [name], staged=name)
    if node_y(part, "bottom") is not None:  # LaunchEscapeSystem: it sits on top
        return ship(name, parts, [name] + stack + ["fuelTank"], staged=name)
    # a full tank as the weight of a solid motor on the side: a light probe tips over and crashes within the burn
    return ship(name, parts, stack if tanks else stack + ["fuelTank"], side=[(name, (1.5, 0.0, 0.0))], staged=name)


def variants(part):
    """[(name, {object: shown})] of ModulePartVariants; one entry without a name for a part without it"""
    m = modules(part, "ModulePartVariants")
    out = []
    for v in nodes(m[0], "VARIANT") if m else []:
        shown = {k: s.split("//")[0].strip().lower() == "true" for g in nodes(v, "GAMEOBJECTS") for k, s in g[1]}
        out.append((val(v, "name"), shown))
    return out or [("", {})]


def rcs_ship(name, part, parts, variant):
    if node_y(part, "top") is not None:
        return ship(name, parts, [CORE_PART, name, "RCSFuelTank"])
    lines = ["\tMODULE", "\t{", "\t\tname = ModulePartVariants", "\t\tisEnabled = True", "\t\tselectedVariant = " + variant, "\t}"] if variant else []
    return ship(name, parts, [CORE_PART, "RCSFuelTank", "fuelTank"], side=[(name, (0.7, 0.5, 0.3))], extra={name: lines})


# the name of the transform and one more field that the captured database has, as text; the C# defaults (ModuleEngines.cs:225, :29; ModuleRCS.cs:17, :23)
MODULES = {"ModuleEngines": ("thrustVectorTransformName", "thrustTransform", "throttleLocked", lambda m: str(flag(m, "throttleLocked"))),
           "ModuleRCS": ("thrusterTransformName", "RCSthruster", "thrusterPower", lambda m: "%g" % number(m, "thrusterPower", 1.0))}


def not_as_in_the_game(parts):
    """The part database that was captured in the running game (harness/captures/out2) against the parts and cfg values that this script works with: which parts have an
    engine or RCS, the transform's name, how it is throttled (engines) or its thrust (RCS). Returns what stands on one side only."""
    d = json.loads((CORE.parent / "harness/captures/out2/part_database.json").read_text(encoding="utf-8"))
    game, ours, of_module = [], [], {}
    table = {t["name"]: (t["rows"], {c["name"]: i for i, c in enumerate(t["columns"])}) for t in d["tables"]}
    r, c = table["module_fields"]
    for x in r:
        of_module.setdefault((x[c["part"]], x[c["module_index"]]), {})[x[c["field"]]] = x[c["value"]]
    r, c = table["modules"]
    for prefix, (key, default, other, of_cfg) in MODULES.items():
        for x in r:
            if x[c["class"]].startswith(prefix):
                v = of_module[x[c["part"]], x[c["module_index"]]]
                game.append((prefix, x[c["part"]], v[key], v[other]))
        ours += [(prefix, n, val(m, key, default), of_cfg(m)) for n, p in parts.items() for m in modules(p, prefix)]
    only = [x for x in game if x not in ours or game.count(x) != ours.count(x)] + [x for x in ours if x not in game]
    print("%d modules that push in the game's own part database, %d here" % (len(game), len(ours)))
    return sorted(set(only))


def comsat(parts):
    """the stock ComSat Lx (its LV-T45 is the hidden old part liquidEngine2, for which KSP has no upgrade) with the LV-T45 that the editor offers; its origin
    is at its top node, the old part's below it"""
    old, new = parts["liquidEngine2"], parts["liquidEngine2.v2"]
    up = node_y(old, "top") - node_y(new, "top")
    text = (CORE.parent / "harness/inputs/Ships/VAB/ComSat Lx.craft").read_text(encoding="latin-1")  # not UTF-8: every byte is kept
    lines = text.replace("liquidEngine2_", "liquidEngine2.v2_").splitlines()
    at = next(i for i, s in enumerate(lines) if s.strip().startswith("part = liquidEngine2.v2_"))
    pos = next(i for i in range(at, len(lines)) if lines[i].strip().startswith("pos = "))
    x, y, z = (float(v) for v in lines[pos].split("=")[1].split(","))
    lines[pos] = "\tpos = %.9g,%.9g,%.9g" % (x, y + up, z)
    return "\n".join(lines) + "\n"


def cases(folder):
    parts = all_parts()
    folder.mkdir(parents=True, exist_ok=True)
    script = []
    for name, p in sorted(parts.items()):
        if modules(p, "ModuleEngines"):
            f = "engine_%s.craft" % name
            (folder / f).write_text(engine_ship(name, p, parts), encoding="utf-8", newline="\n")
            script.append("\t".join(["engine", name, f, name, str(len(modules(p, "ModuleEngines")))]))
        if modules(p, "ModuleRCS"):
            for v, _ in variants(p):
                case = name + ("." + v if v else "")
                f = "rcs_%s.craft" % case
                (folder / f).write_text(rcs_ship(name, p, parts, v), encoding="utf-8", newline="\n")
                script.append("\t".join(["rcs", case, f, name, "0"]))
    (folder / "ComSat Lx LV-T45.craft").write_text(comsat(parts), encoding="latin-1", newline="\n")
    (folder / "cases.txt").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    print("%d ships: %d engines, %d RCS parts in all their variants" % (len(script), sum(s.startswith("engine") for s in script), sum(1 for p in parts.values() if modules(p, "ModuleRCS"))))
    wrong = not_as_in_the_game(parts)
    for w in wrong:
        print("FAILED: not the same in the game and here:", w)
    return 1 if wrong else 0


# ------------------------------------------------------------------------------------------------------------------------- vectors
def turn(q, v):
    x, y, z, w = q
    t = (2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]))
    return (v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0])


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, k):
    return tuple(x * k for x in a)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def size(a):
    return math.sqrt(dot(a, a))


def unit(a):
    n = size(a)
    return mul(a, 1.0 / n) if n > 1e-5 else (0.0, 0.0, 0.0)  # Vector3.normalized


def bits(words):
    return tuple(struct.unpack("<f", bytes.fromhex(w)[::-1])[0] for w in words)


class Table:
    """a transform table of core/data, in part space"""

    def __init__(self, file):
        self.parts = json.loads((CORE / "data" / file).read_text(encoding="utf-8"))["parts"]

    def of(self, part, name):
        out = []
        for t in self.parts.get(part, {"thrustTransforms": []})["thrustTransforms"]:
            if t["name"] == name:
                q = bits(t["partSpaceRotation"])
                out.append({"at": bits(t["partSpacePosition"]), "forward": turn(q, (0, 0, 1)), "up": turn(q, (0, 1, 0)), "path": [c["name"] for c in t["chain"]]})
        return out


# ------------------------------------------------------------------------------------------------------------------------- the judge
class Judge:
    def __init__(self):
        self.bad = 0
        self.worst = {"force": 0.0, "direction": 0.0, "point": 0.0}
        self.compared = 0

    def fail(self, text):
        self.bad += 1
        if self.bad <= 40:
            print("  FAILED " + text)
        elif self.bad == 41:
            print("  ... more; the last lines count them")

    def forces(self, where, got, want):
        """each wanted (force, point) against the one that was handed over, in order"""
        got = [(tuple(f), tuple(p)) for f, p in got if any(f)]  # the lifting surface of mk1-3pod hands over an exact 0 at rest; a nozzle that gives 0 is missed by the count
        if len(got) != len(want):
            return self.fail("%s: %d forces, %d wanted" % (where, len(got), len(want)))
        for (f, p), (wf, wp) in zip(got, want):
            self.compared += 1
            n = size(wf)
            force = abs(size(f) - n) / n
            direction = size(sub(unit(f), unit(wf)))
            point = size(sub(p, wp))
            for key, v, limit in (("force", force, 2e-5), ("direction", direction, 2e-6), ("point", point, 1e-4)):
                self.worst[key] = max(self.worst[key], v)
                if not v <= limit:
                    self.fail("%s: %s off by %.3g (limit %.0e): got %s at %s, want %s at %s" % (where, key, v, limit, f, p, wf, wp))


def flow(m, density, mach):
    """ModuleEngines.cs:2055 ModifyFlow"""
    n = 1.0
    if flag(m, "atmChangeFlow"):
        n = f32(density * 0.8163265147242933)
        if flag(m, "useAtmCurve"):
            n = curve(m, "atmCurve")(n)
    if flag(m, "useVelCurve"):
        n *= curve(m, "velCurve")(mach)
    cap, sharp = number(m, "flowMultCap", 3.4e38), number(m, "flowMultCapSharpness", 2.0)
    if n > cap:
        over = n - cap
        n = cap + over / (sharp + over / cap)
    return max(n, number(m, "CLAMP", 1e-5))


def throttle(m, on, before, command, limit):
    """ModuleEngines.cs:1355 UpdateThrottle, for the values stock parts use; an engine that is off wants 0 and spools down"""
    want = (1.0 if flag(m, "throttleLocked") else command) * limit * 0.01 if on else 0.0
    if number(m, "throttleMin", 0.0) != 0.0 or flag(m, "throttleUseAlternate"):
        raise SystemExit("a throttle rule that no stock engine had: " + val(m, "name"))
    if not flag(m, "useEngineResponseTime") or abs(before - want) <= 1e-4:
        return want
    speed = number(m, *(("engineAccelerationSpeed", 0.2) if before < want else ("engineDecelerationSpeed", 0.1)))  # ModuleEngines.cs:184, :187
    return before + (want - before) * min(1.0, speed * TICK)


def judge_engine(j, name, part, rows, table):
    mods = modules(part, "ModuleEngines")
    seen = set()
    before = [0.0] * len(mods)
    labels = set()
    for i, r in enumerate(rows):
        where = "%s %s %d" % (name, r["label"], i)
        want = []
        if r["label"] == "second" and rows[i - 1]["label"] == "mode" and any(flag(x, "carryOverThrottle") for x in modules(part, "MultiModeEngine")):
            before[1] = before[0]  # MultiModeEngine.cs:243 SetSecondary
        for k, (m, e) in enumerate(zip(mods, r["engines"])):
            t = throttle(m, e["on"], before[k], r["throttle"], e["limit"])
            if abs(t - e["throttle"]) > 2e-6 and i > 0:
                j.fail("%s: engine %d has throttle %.8g, wanted %.8g" % (where, k, e["throttle"], t))
            before[k] = e["throttle"]
            if i == 0 or not e["on"] or t <= 0.0:
                continue
            isp = curve(m, "atmosphereCurve")
            fuel = {val(p, "name") for p in nodes(m, "PROPELLANT")}
            if "IntakeAir" not in fuel and e["met"] != 100.0:
                j.fail("%s: only %.3g %% of the propellant" % (where, e["met"]))
            thrust = number(m, "maxThrust", 0.0) * t * flow(m, r["density"], r["mach"]) * isp(r["atm"]) / isp(0.0) * e["met"] / 100.0
            nozzles = table.of(name, val(m, "thrustVectorTransformName", "thrustTransform"))
            if not nozzles:
                j.fail("%s: no thrust transform in the table" % where)
            for n in nozzles:  # no stock part has a transformMultipliers node: 1 / count each (ModuleEngines.cs:692)
                want.append((mul(turn(r["rotation"], n["forward"]), -thrust / len(nozzles)), add(r["position"], turn(r["rotation"], n["at"]))))
            seen.add(k)
            labels.add(r["label"])
        if i > 0:
            j.forces(where, r["forces"], want)
    if len(seen) != len(mods) or not {"full", "half"} <= labels:
        j.fail("%s: engines that burned: %s of %d, at %s" % (name, sorted(seen), len(mods), sorted(labels)))
    # a check by the cfg alone, not by the table: together the nozzles push an engine of a stack to its top node, through its axis
    top = node_y(part, "top")
    nozzles = table.of(name, val(mods[0], "thrustVectorTransformName", "thrustTransform"))
    total = (0.0, 0.0, 0.0)
    for n in nozzles:
        total = sub(total, mul(n["forward"], 1.0 / len(nozzles)))
    mean = mul((sum(n["at"][0] for n in nozzles), sum(n["at"][1] for n in nozzles), sum(n["at"][2] for n in nozzles)), 1.0 / len(nozzles))
    if top is not None and not (dot(unit(total), (0, 1, 0)) > 0.99999 and math.hypot(mean[0], mean[2]) < 0.02 and mean[1] < top):
        j.fail("%s: pushes along %s at %s, its top node is at %.4g on its axis" % (name, total, mean, top))
    return len(nozzles)


def shown(path, objects):
    return all(objects.get(n, True) for n in path)


def judge_rcs(j, case, name, part, rows, table):
    m = modules(part, "ModuleRCS")[0]
    variant = case[len(name) + 1:]
    objects = dict(variants(part))[variant]
    nozzles = table.of(name, val(m, "thrusterTransformName", "RCSthruster"))
    active = [n for n in nozzles if shown(n["path"], objects)]
    isp, power = curve(m, "atmosphereCurve"), number(m, "thrusterPower", 1.0)
    for key in ("useZaxis", "useThrottle", "fullThrust", "useThrustCurve", "useLever", "isJustForShow"):
        if flag(m, key):
            raise SystemExit("an RCS rule that no stock part had: " + key)
    fired, commands = set(), {}
    for i, r in enumerate(rows):
        where = "%s %s" % (case, r["label"])
        # ModuleRCS.cs:211 Update: the command in the axes of the control part
        rot_in, lin_in = r["rot"], (r["lin"][0], r["lin"][2], r["lin"][1])
        axes = [("rot", k, v) for k, v in enumerate(r["rot"]) if v] + [("lin", k, v) for k, v in enumerate(r["lin"]) if v]
        kind, axis, sign = KEYS[r["label"]]
        if len(axes) != 1 or axes[0][:2] != (kind, axis) or abs(axes[0][2]) < 0.999 or (sign and axes[0][2] * sign < 0):
            j.fail("%s: the key gave the command %s" % (where, axes))
            continue
        commands[(kind, axis, axes[0][2] > 0)] = True
        rot, lin = turn(r["ref"], rot_in), turn(r["ref"], lin_in)
        want = []
        for n in active:
            at = add(r["position"], turn(r["rotation"], n["at"]))
            up = turn(r["rotation"], n["up"])
            arm = sub(at, r["com"])
            push = 0.0
            if kind == "rot":  # Vector3.Cross(inputRot, ProjectOnPlane(position - CoM, inputRot).normalized)
                arm = unit(sub(arm, mul(rot, dot(arm, rot) / dot(rot, rot))))
                push = max(dot(up, cross(rot, arm)), 0.0)
            push = min(push + max(dot(up, lin), 0.0), 1.0)
            if abs(push - RCS_EPSILON) < 1e-5:
                raise SystemExit("%s: a command at the threshold: move the part of the test ship" % where)
            if push < RCS_EPSILON:
                continue
            thrust = power * push * r["rcs"][0]["limit"] * 0.01 * isp(r["atm"]) / isp(0.0)
            want.append((mul(up, -thrust), at))
            fired.add(nozzles.index(n))
            # by the command alone: a nozzle never pushes the ship against the translation that was asked for
            if kind == "lin" and dot(mul(up, -1.0), lin) > 0.0:
                j.fail("%s: nozzle %d pushes the wrong way" % (where, nozzles.index(n)))
        j.forces(where, r["forces"], want)
    if len(commands) != 12:
        j.fail("%s: %d of the 12 commands" % (case, len(commands)))
    if fired != {nozzles.index(n) for n in active} or not active:
        j.fail("%s: nozzles %s pushed, the variant shows %s" % (case, sorted(fired), [nozzles.index(n) for n in active]))
    return len(active)


def judge(path):
    parts = all_parts()
    rows = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        r = json.loads(line)
        rows.setdefault((r["kind"], r["case"]), []).append(r)
    j = Judge()
    engines, rcs = Table("engine_thrust_transforms.json"), Table("rcs_thruster_transforms.json")
    want = {}
    for name, p in parts.items():
        if modules(p, "ModuleEngines"):
            want[("engine", name)] = (name, p)
        if modules(p, "ModuleRCS"):
            want.update({("rcs", name + ("." + v if v else "")): (name, p) for v, _ in variants(p)})
    missing = sorted(k for k in want if k not in rows)
    counts = {"engine": 0, "rcs": 0}
    nozzle_count = dict(counts)
    for (kind, case), (name, p) in sorted(want.items()):
        if (kind, case) not in rows:
            j.fail("%s: did not fly" % case)
            continue
        r = rows[(kind, case)]
        n = judge_engine(j, name, p, r, engines) if kind == "engine" else judge_rcs(j, case, name, p, r, rcs)
        counts[kind] += 1
        nozzle_count[kind] += n
    print("%d engine parts (%d nozzles), %d RCS parts and variants (%d nozzles), %d missing" % (counts["engine"], nozzle_count["engine"], counts["rcs"], nozzle_count["rcs"], len(missing)))
    print("%d forces compared; largest differences: size %.3g (relative), direction %.3g, point %.3g m" % (j.compared, j.worst["force"], j.worst["direction"], j.worst["point"]))
    print("OK" if j.bad == 0 else "%d FAILED" % j.bad)
    return 0 if j.bad == 0 else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cases", type=pathlib.Path)
    ap.add_argument("--judge", type=pathlib.Path)
    a = ap.parse_args()
    if a.cases:
        return cases(a.cases)
    if a.judge:
        return judge(a.judge)
    ap.error("--cases or --judge")


if __name__ == "__main__":
    sys.exit(main())
