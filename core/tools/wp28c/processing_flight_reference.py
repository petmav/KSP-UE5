#!/usr/bin/env python3
"""WP-28c: the flights of capi.processing* and their judge, independent of the C++ port.

  --cases DIR   writes DIR/*.craft (test craft of stock parts), DIR/cases.txt (the script capi_processing plays), DIR/mucollider_reference.json
                and DIR/drill.mu (a SYNTHETIC stand-in for the model of the MiniDrill, whose .mu is an empty stub in the GameData mirror: a box
                collider, "ImpactTransform" 0.2 m below the part, clips "Deploy" and "Drill". No data of the game's model.)
  --judge DUMP  recomputes every watched quantity by the formulas of the C# from the part cfgs, step by step, and compares:
                ModuleGenerator.cs FixedUpdate, ModuleAlternator.cs FixedUpdate, BaseConverter.cs FixedUpdate / GetDeltaTime / GetBestDeltaTime,
                ResourceConverter.cs ProcessRecipe, ModuleResourceHarvester.cs PrepareRecipe / PostProcess, ModuleCoreHeat.cs FixedUpdate /
                MoveCoreEnergyToRadiators, ModuleAblator.cs FixedUpdate, ModuleScienceConverter.cs PostProcess.
                What a step needs from outside its module (the clocks, the part's temperature and thermal mass, the engine's normalizedOutput)
                is read from the dump; every resource amount and every core energy is computed and compared.

  python -I core/tools/wp28c/processing_flight_reference.py --cases DIR
  python -I core/tools/wp28c/processing_flight_reference.py --judge DUMP [--only rtg alternator ...]
"""
import argparse
import decimal
import importlib.util
import json
import math
import pathlib
import re
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
CORE = HERE.parents[1]
PARTS = CORE / "testdata/GameData-mirror/GameData/Squad/Parts"


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


# ------------------------------------------------------------------------------------------------------------------------- cfg files
def parse_cfg(text):
    """ConfigNode text -> ("", [(key, value)], [child nodes]); "// #autoLOC_x = Text" comments are collected in LOC"""
    root = ("", [], [])
    stack = [root]
    pending = None
    for raw in text.splitlines():
        for m in re.finditer(r"//\s*(#autoLOC_\d+)\s*=\s*(.*?)\s*$", raw):
            LOC[m.group(1)] = m.group(2)
        line = raw.split("//")[0].strip().lstrip("﻿")
        for tok in re.split(r"([{}])", line):
            tok = tok.strip()
            if not tok:
                continue
            if tok == "{":
                node = (pending, [], [])
                stack[-1][2].append(node)
                stack.append(node)
                pending = None
            elif tok == "}":
                stack.pop()
            elif "=" in tok:
                k, v = tok.split("=", 1)
                stack[-1][1].append((k.strip(), v.strip()))
            else:
                pending = tok
    return root


LOC = {}
CFG = {}


def val(node, key, default=None):
    for k, v in node[1]:
        if k == key:
            return v
    return default


def nodes(node, name):
    return [n for n in node[2] if n[0] == name]


def part_cfg(name):
    """the PART node of the part (KSP turns '_' of a part name into '.')"""
    if not CFG:
        for f in sorted(PARTS.rglob("*.cfg")):
            for n in nodes(parse_cfg(f.read_text(encoding="utf-8-sig", errors="replace")), "PART"):
                CFG.setdefault(val(n, "name").replace("_", "."), n)
    return CFG[name]


def module_cfg(part, cls, index=0):
    return [m for m in nodes(part_cfg(part), "MODULE") if val(m, "name") == cls][index]


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


class Curve:
    """FloatCurve.cs Load over Unity's AnimationCurve, clamped ends: four numbers are a key with its tangents, two numbers go through
    AnimationCurve.AddKey(time, value), whose smooth tangent is the mean of the slopes to both neighbours (the slope itself at an end)."""

    def __init__(self, node):
        keys = []
        smooth = []
        for k, v in node[1]:
            if k != "key":
                continue
            n = [f32(float(x)) for x in re.split(r"[ ,;\t]+", v) if x]
            keys.append(n if len(n) == 4 else [n[0], n[1], 0.0, 0.0])
            smooth.append(len(n) != 4)
        order = sorted(range(len(keys)), key=lambda i: keys[i][0])
        self.k = [keys[i] for i in order]
        for i, src in enumerate(order):
            if not smooth[src]:
                continue
            s = [f32(f32(self.k[j + 1][1] - self.k[j][1]) / f32(self.k[j + 1][0] - self.k[j][0])) for j in (i - 1, i) if 0 <= j < len(self.k) - 1]
            if s:
                self.k[i][2] = self.k[i][3] = f32(sum(s) / len(s))

    def noise(self, x):
        """what the float32 rounding of the four Hermite terms can make of the value at x"""
        i = max([j for j in range(len(self.k) - 1) if self.k[j][0] <= x] or [0])
        a, b = self.k[i], self.k[i + 1]
        return 4 * 6e-8 * max(abs(a[1]), abs(b[1]), abs(a[3] * (b[0] - a[0])), abs(b[2] * (b[0] - a[0])))

    def __call__(self, x):
        x = f32(x)
        k = self.k
        if x <= k[0][0]:
            return k[0][1]
        if x >= k[-1][0]:
            return k[-1][1]
        i = max(j for j in range(len(k)) if k[j][0] <= x)
        (t0, v0, _, m0), (t1, v1, m1, _) = k[i], k[i + 1]
        dt = t1 - t0
        s = (x - t0) / dt
        return f32((2 * s ** 3 - 3 * s ** 2 + 1) * v0 + (s ** 3 - 2 * s ** 2 + s) * dt * m0 + (s ** 3 - s ** 2) * dt * m1 + (3 * s ** 2 - 2 * s ** 3) * v1)


# --------------------------------------------------------------------------------------------------------------------------- the craft
def stack_y(part, end):
    return float(re.split(r"[ ,]+", val(part_cfg(part), "node_stack_" + end))[1])


def craft(name, stack, radial=(), stages=()):
    """stack: part names from the root down; radial: (part, index of its parent in the stack, (x, y, z) from the parent's origin);
    stages: the parts that carry a stage icon (all in stage 0)"""
    parts = []
    y = 15.0
    for i, p in enumerate(stack):
        if i:
            y = y + stack_y(stack[i - 1], "bottom") - stack_y(p, "top")
        parts.append({"name": p, "pos": (0.0, y, 0.0), "parent": i - 1 if i else None, "radial": False})
    for p, parent, d in radial:
        q = parts[parent]["pos"]
        parts.append({"name": p, "pos": (q[0] + d[0], q[1] + d[1], q[2] + d[2]), "parent": parent, "radial": True})
    ident = lambda i: "%s_%d" % (parts[i]["name"], 4294900000 + 2 * i)
    v3 = lambda v: "%.9g,%.9g,%.9g" % tuple(v)
    out = ["ship = " + name, "version = 1.12.5", "description = WP-28c test craft", "type = VAB", "size = 2,5,2", "persistentId = 700001",
           "rot = 0,0,0,1", "missionFlag = Squad/Flags/default", "vesselType = Probe"]
    for i, p in enumerate(parts):
        rel = p["pos"] if p["parent"] is None else tuple(a - b for a, b in zip(p["pos"], parts[p["parent"]]["pos"]))
        staged = p["name"] in stages
        out += ["PART", "{", "\tpart = " + ident(i), "\tpartName = Part", "\tpersistentId = %d" % (800001 + i), "\tpos = " + v3(p["pos"]),
                "\tattPos = 0,0,0", "\tattPos0 = " + v3(rel), "\trot = 0,0,0,1", "\tattRot = 0,0,0,1", "\tattRot0 = 0,0,0,1", "\tmir = 1,1,1",
                "\tsymMethod = Radial", "\tautostrutMode = Off", "\trigidAttachment = False", "\tistg = %d" % (0 if staged else -1), "\tresPri = 0",
                "\tdstg = 0", "\tsidx = %d" % (0 if staged else -1), "\tsqor = %d" % (0 if staged else -1), "\tsepI = -1",
                "\tattm = %d" % (1 if p["radial"] else 0), "\tmodCost = 0", "\tmodMass = 0", "\tmodSize = 0,0,0"]
        out += ["\tlink = " + ident(j) for j, q in enumerate(parts) if q["parent"] == i]
        if p["radial"]:
            out.append("\tsrfN = srfAttach," + ident(p["parent"]))
        else:
            if p["parent"] is not None:
                out.append("\tattN = top," + ident(p["parent"]))
            if i + 1 < len(stack):
                out.append("\tattN = bottom," + ident(i + 1))
        out += ["\tEVENTS", "\t{", "\t}", "\tACTIONS", "\t{", "\t}", "\tPARTDATA", "\t{", "\t}", "}"]
    return "\n".join(out) + "\n"


CORE_PART = "probeCoreOcto2.v2"
EXHAUST_ENGINE = "liquidEngine3.v2"
EXHAUST_MULTIPLIER = 165.0  # ModuleEngines.cs:41 exhaustDamageMultiplier, which the part does not set
CRAFT = {
    "exhaust": craft("WP28c exhaust", [CORE_PART, "fuelTank", EXHAUST_ENGINE, "fuelTank"], stages=(EXHAUST_ENGINE,)),
    # root down; radial: (part, parent in the stack, offset)
    "generator": craft("WP28c generator", [CORE_PART, "batteryBankMini"], [("rtg", 1, (0.45, 0.0, 0.0))]),
    "alternator": craft("WP28c alternator", [CORE_PART, "batteryBankMini", "fuelTank", "liquidEngine2.v2"], stages=("liquidEngine2.v2",)),
    "fuel_cell": craft("WP28c fuel cell", [CORE_PART, "batteryBankLarge", "fuelTank"], [("FuelCell", 2, (0.625, 0.0, 0.0))]),
    "drill": craft("WP28c drill", [CORE_PART, "batteryBankLarge", "fuelTank"],
                   [("MiniDrill", 2, (0.825, -0.5, 0.0)), ("RadialOreTank", 2, (-0.625, 0.0, 0.0))]),
    "isru": craft("WP28c isru", [CORE_PART, "batteryBankLarge", "batteryBankLarge", "MiniISRU", "SmallTank", "fuelTank"]),
    "isru_cooled": craft("WP28c isru cooled", [CORE_PART, "batteryBankLarge", "batteryBankLarge", "MiniISRU", "SmallTank", "fuelTank"],
                         [("radPanelSm", 3, (0.625, 0.0, 0.0)), ("radPanelSm", 3, (-0.625, 0.0, 0.0))]),
    "lab": craft("WP28c lab", [CORE_PART, "batteryBankLarge", "Large.Crewed.Lab", "batteryBankLarge"]),
    "shield": craft("WP28c shield", ["mk1pod.v2", "HeatShield1"]),
}


def drill_model():
    """a .mu of version 1 (PartReader.cs:189-900): see the module text"""
    b = bytearray()
    i32 = lambda v: b.extend(struct.pack("<i", v))
    fl = lambda *v: b.extend(struct.pack("<%df" % len(v), *v))

    def s(t):
        b.append(len(t))
        b.extend(t.encode("ascii"))

    def node(name, pos=(0, 0, 0), rot=(0, 0, 0, 1)):
        s(name)
        fl(*pos)
        fl(*rot)
        fl(1, 1, 1)

    i32(76543)
    i32(1)
    s("synthetic WP-28c drill (no data of the game's model)")
    node("MiniDrill")
    i32(2)  # Animation
    i32(2)
    for clip in ("Deploy", "Drill"):
        s(clip)
        fl(0, 0, 0, 1, 1, 1)
        i32(1)
        i32(1)
        s("Arm")
        s("m_LocalPosition.y")
        i32(0)
        i32(1)
        i32(1)
        i32(2)
        for t in (0.0, 1.0):
            fl(t, 0.0, 0.0, 0.0)
            i32(0)
    s("Deploy")
    b.append(0)
    i32(0)  # ChildTransformStart
    node("Arm")
    i32(28)  # BoxCollider2: isTrigger, size, centre
    b.append(0)
    fl(0.2, 0.3, 0.2, 0.0, 0.1, 0.0)
    i32(1)  # ChildTransformEnd
    i32(0)
    node("ImpactTransform", (0.0, -0.2, 0.0), (math.sqrt(0.5), 0.0, 0.0, math.sqrt(0.5)))  # forward = down
    i32(1)
    i32(1)
    return bytes(b)


# ----------------------------------------------------------------------------------------------------------------------- the flights
BATTERIES = [CORE_PART, "batteryBankLarge", "FuelCell"]  # of the fuel cell's craft
HOME, SMA = 1, 800000.0  # Kerbin, 200 km
KERBIN = (3531600000000.0, 600000.0, 21549.425183089825, 90.0)
KEY_FASTER, KEY_SLOWER = 46, 44  # GameSettings.TIME_WARP_INCREASE / _DECREASE: Period, Comma


def flights():
    out = []

    def case(name, *lines):
        out.append(["case", name])
        out.extend(list(l) for l in lines)

    watch = lambda part, *whats, index=0: [["watch", part, index, w] for w in whats]
    faster = lambda n: [["key", KEY_FASTER]] * n
    slower = lambda n: [["key", KEY_SLOWER]] * n
    orbit = ["orbit", HOME, SMA, 0, 0, 0]
    total = lambda *names: [["watch", CORE_PART, 0, "total " + n] for n in names]

    # an RTG charges a battery, at 1x and in time warp
    case("rtg", ["craft", "generator.craft"], orbit, ["resource", "batteryBankMini", 0, "ElectricCharge", 20], ["resource", CORE_PART, 0, "ElectricCharge", 1],
         ["write", "rtg"], ["fly", "rtg"], *total("ElectricCharge"), *watch("rtg", "ModuleGenerator[0].efficiency"), ["window", "rtg", 0, 1], ["frames", 300],
         ["window", "rtg", 0, 0], *faster(3), ["frames", 300])
    # an engine's alternator charges a battery while it burns, and stops with it
    case("alternator", ["craft", "alternator.craft"], orbit, ["resource", "batteryBankMini", 0, "ElectricCharge", 10], ["write", "alt"], ["fly", "alt"],
         *total("ElectricCharge", "LiquidFuel"), *watch("liquidEngine2.v2", "ModuleEngines[0].output", "ModuleAlternator[0].outputRate"),
         ["frames", 60], ["throttle", 1.0], ["stage"], ["window", "liquidEngine2.v2", 0, 1], ["frames", 200], ["window", "liquidEngine2.v2", 0, 0],
         ["throttle", 0.5], ["frames", 200], ["throttle", 0.0], ["frames", 100])
    # a fuel cell burns fuel until the batteries are at its FillAmount (95 %), then only what the probe core takes
    cell = "FuelCell"
    conv = "ModuleResourceConverter[0]."
    cell_watch = total("ElectricCharge", "LiquidFuel", "Oxidizer") + watch(cell, conv + "IsActivated", conv + "updated", conv + "factor", conv + "status")
    charge = [["watch", p, 0, "res ElectricCharge"] for p in BATTERIES]
    case("fuel_cell", ["craft", "fuel_cell.craft"], orbit, ["resource", "batteryBankLarge", 0, "ElectricCharge", 3790], ["resource", cell, 0, "ElectricCharge", 47.6],
         ["resource", CORE_PART, 0, "ElectricCharge", 4.8], ["write", "cell"], ["fly", "cell"], *cell_watch, *charge, ["frames", 80], ["window", cell, 0, 1], ["press", cell, 0, "StartResourceConverter"],
         ["frames", 700], ["window", cell, 0, 0], ["press", cell, 0, "StopResourceConverter"], ["frames", 50], ["window", cell, 0, 0])
    # it goes on in time warp, after a save and a load, and catches up the time its vessel was not loaded (FLIGHTSTATE.UT moved on by 1000 s)
    case("fuel_cell_warp", ["craft", "fuel_cell.craft"], orbit, ["resource", cell, 0, "ElectricCharge", 45], ["resource", "batteryBankLarge", 0, "ElectricCharge", 10], ["write", "cell2"], ["fly", "cell2"], *cell_watch, *charge,
         ["frames", 80], ["press", cell, 0, "StartResourceConverter"], ["frames", 50], *faster(3), ["frames", 500], *slower(3), ["frames", 200],
         ["save", "cell3"], ["fly", "cell3"], ["frames", 200], ["save", "cell4"], ["open", "cell4"], ["skip", 1000], ["write", "cell5"], ["fly", "cell5"],
         ["frames", 200])
    # an ISRU turns ore into fuel and heats up; with two radiators on it its core stays cooler
    isru = "MiniISRU"
    core_watch = lambda part: watch(part, "temperature", "thermalMass", "ModuleCoreHeat[0].CoreThermalEnergy", "ModuleCoreHeat[0].updated")
    for name in ("isru", "isru_cooled"):
        rad = [w for k in (0, 1) for w in watch("radPanelSm", "ModuleActiveRadiator[0].IsCooling", "ModuleActiveRadiator[0].status", "temperature", index=k)
               if name == "isru_cooled"]
        cool = [["press", "radPanelSm", 0, "Activate"], ["press", "radPanelSm", 1, "Activate"]] if name == "isru_cooled" else []
        case(name, ["craft", name + ".craft"], orbit, ["resource", "SmallTank", 0, "Ore", 300], ["resource", "fuelTank", 0, "LiquidFuel", 0],
             ["resource", "fuelTank", 0, "Oxidizer", 0], ["module", isru, 0, "ModuleCoreHeat", 0, "CoreThermalEnergy", "@core 995"], ["write", name],
             ["fly", name], *total("ElectricCharge", "Ore", "LiquidFuel", "Oxidizer"), *core_watch(isru),
             *watch(isru, conv + "IsActivated", conv + "updated", conv + "factor"), *rad, ["frames", 80], *cool, ["window", isru, 0, 1],
             ["press", isru, 0, "StartResourceConverter"], ["frames", 1500], ["window", isru, 0, 0])
    # a drill on the launch pad: deploy, start, ore into the tank, heat in the core; on in time warp
    drill = "MiniDrill"
    harv = "ModuleResourceHarvester[0]."
    case("drill", ["craft", "drill.craft"], ["seed", ORE_SEED], ["write", "drill"], ["fly", "drill"], *total("ElectricCharge", "Ore"), *core_watch(drill),
         *watch(drill, "vessel latitude", "vessel longitude", harv + "IsActivated", harv + "updated", harv + "factor", harv + "status", harv + "ResourceStatus", "ModuleAnimationGroup[0].isDeployed"),
         ["frames", 80], ["window", drill, 0, 1], ["press", drill, 0, "StartResourceConverter"], ["press", drill, 0, "DeployModule"], ["frames", 80],
         ["window", drill, 0, 0], ["press", drill, 0, "StartResourceConverter"], ["frames", 500], ["window", drill, 0, 0], *faster(4), ["frames", 500])
    # the science lab turns data into science, with a scientist aboard
    lab = "Large.Crewed.Lab"
    sci = "ModuleScienceConverter[0]."
    case("lab", ["craft", "lab.craft"], orbit, ["module", lab, 0, "ModuleScienceLab", 0, "dataStored", 500], ["crew", lab, 0, "Bob Kerman"], ["write", "lab"],
         ["fly", "lab"], *total("ElectricCharge"), *watch(lab, sci + "IsActivated", sci + "updated", "ModuleScienceLab[0].dataStored",
         "ModuleScienceLab[0].storedScience", sci + "status", sci + "sciString", sci + "datString", sci + "rateString"),
         ["frames", 80], ["window", lab, 0, 1], ["press", lab, 0, "StartResourceConverter"], ["frames", 100], *faster(3), ["frames", 300],
         ["window", lab, 0, 0])
    # an engine that fires onto a tank of its own ship: the exhaust heats the tank and pushes it back as hard as the engine pushes forward
    # the tank over its limit is lost on a draw per tick (Part.cs:4222, UnityEngine.Random, which the asteroid spawner draws from too):
    # the burn is long enough for that draw to come in any sequence
    engine = EXHAUST_ENGINE
    case("exhaust", ["craft", "exhaust.craft"], orbit, ["write", "exhaust"], ["fly", "exhaust"], *watch(engine, "ModuleEngines[0].finalThrust", "vessel geeForce", "vessel mass"),
         *watch("fuelTank", "skinTemperature", "skinThermalMass", index=1), *watch("fuelTank", "skinMaxTemp", index=1), ["frames", 60], ["throttle", 1.0], ["stage"], ["frames", 400])
    # a heat shield in reentry, with its ablator and without
    shield = "HeatShield1"
    for name, amount in (("shield", 200), ("shield_bare", 0)):
        case(name, ["craft", "shield.craft"], *reentry(6400.0, 20000.0, 69000.0, 2000.0),
             ["resource", shield, 0, "Ablator", amount], ["write", name], ["fly", name],
             *watch(shield, "res Ablator", "skinTemperature", "temperature", "ModuleAblator[0].loss", "ModuleAblator[0].flux"), *watch("mk1pod.v2", "temperature", "skinTemperature", "vessel altitude"),
             ["window", shield, 0, 1], ["frames", 2000])
    return out


ORE_SEED = 7  # of the game: gives the launch pad an ore content over the MiniDrill's HarvestThreshold (checked by the judge's own number)


def reentry(v_inf, pe_altitude, altitude, ut):
    """script lines: the vessel at `altitude` over Kerbin on its way down to a periapsis, on a hyperbola with v_inf, its bottom towards where it flies.
    Kerbin (Kerbin's CelestialBody, harness/golden/body_catalog): gravParameter, Radius, rotationPeriod, initialRotation."""
    mu, radius, day, turn = KERBIN
    a, r = mu / v_inf ** 2, radius + altitude
    e = 1.0 + (radius + pe_altitude) / a
    h = -math.acosh((r / a + 1.0) / e)
    nu = -math.acos((a * (e * e - 1.0) / r - 1.0) / e)  # true anomaly: before the periapsis
    down = math.atan2(e * math.sin(nu), 1.0 + e * math.cos(nu))
    lon = nu - math.radians(turn + 360.0 * ut / day)
    # the body's own axes: x to longitude 0, y to the pole, z to longitude 90 east; the vessel's up = against its velocity
    up = (-(math.cos(down) * -math.sin(lon) + math.sin(down) * math.cos(lon)), 0.0, -(math.cos(down) * math.cos(lon) + math.sin(down) * math.sin(lon)))
    s = math.sqrt(0.5)  # from (0, 1, 0) to a horizontal axis: 90 degrees about (0, 1, 0) x up
    return [["game", "UT", ut], ["orbit", HOME, "%.17g" % -a, "%.17g" % e, 0, "%.17g" % (e * math.sinh(h) - h)],
            ["set", "rot", "%.17g,0,%.17g,%.17g" % (s * up[2], -s * up[0], s)]]



def cases(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for name, text in CRAFT.items():
        (folder / (name + ".craft")).write_text(text, encoding="utf-8", newline="\n")
    (folder / "drill.mu").write_bytes(drill_model())
    (folder / "mucollider_reference.json").write_text(json.dumps({"parts": {"MiniDrill": {
        "mu": {"origin": "Parts/Resources/MiniDrill/MiniDrill.mu", "note": "synthetic, see core/tools/wp28c/processing_flight_reference.py"},
        "reduced": {"file": "drill.mu"}}}}), encoding="utf-8")
    text = "".join("\t".join(str(x) for x in line) + "\n" for line in flights())
    (folder / "cases.txt").write_text(text, encoding="utf-8", newline="\n")
    print("processing_flight_reference: %d flights, %d craft" % (sum(l.startswith("case\t") for l in text.splitlines()), len(CRAFT)))


# ------------------------------------------------------------------------------------------------------------------------- the judge
R28 = load_module("wp28_processing_reference", HERE.parent / "wp28/processing_reference.py")  # Tanks, ProcessRecipe, GetBestDeltaTime
MAX_DELTA_TIME = 21600.0  # ResourceGameSettings.MaxDeltaTime


class Flight:
    """the samples between two loads of a case: one per frame, columns by name"""

    def __init__(self, case, columns):
        self.case, self.columns, self.rows = case, columns, []

    def num(self, i, col):
        return float(self.rows[i][self.columns.index(col)])

    def text(self, i, col):
        return self.rows[i][self.columns.index(col)]


class Dump:
    def __init__(self, path):
        self.flights, self.window, self.pressed, self.told = {}, [], [], []
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            f = line.split("\t")
            if f[0] == "H":
                self.flights.setdefault(f[1], []).append(Flight(f[1], f[2:]))
            elif f[0] == "S":
                self.flights[f[1]][-1].rows.append(f[2:])
            elif f[0] == "W":
                self.window.append((f[1], int(f[2]), f[3], f[4], f[5], f[6], f[7], f[8] if len(f) > 8 else ""))
            elif f[0] == "P":
                self.pressed.append((f[1], int(f[2]), f[3], f[4], f[5] == "1"))
            elif f[0] == "T":
                self.told.append((f[1], int(f[2]), f[3]))


class Judge:
    def __init__(self, dump):
        self.d, self.bad, self.n = dump, 0, 0

    def fail(self, text):
        self.bad += 1
        if self.bad <= 40:
            print("FAIL " + text)

    def true(self, ok, text):
        self.n += 1
        if not ok:
            self.fail(text)

    def step(self, what, before, want, got, rel=1e-9, slack=0.0):
        """`got` after one step from `before`, `want` the reference's: the CHANGE to rel, plus the rounding of the amount itself, plus `slack`:
        what the float32 rounding of a curve's terms makes of this change where the terms cancel (the curve crosses zero)"""
        self.n += 1
        room = rel * abs(want - before) + 4 * 2.3e-16 * max(abs(want), abs(before), 1e-30) + slack
        if not abs(got - want) <= room:
            self.fail("%s: %.17g -> %.17g, reference %.17g (change %.6g, reference %.6g)" % (what, before, got, want, got - before, want - before))


def resource_block(part, name):
    return [n for n in nodes(part_cfg(part), "RESOURCE") if val(n, "name") == name][0]


def rate_of(node, kind="RESOURCE", index=0):
    return float(val(nodes(node, kind)[index], "rate"))


CORE_RATE = lambda: rate_of(module_cfg(CORE_PART, "ModuleCommand"))  # ModuleCommand.cs: its RESOURCE, every FixedUpdate


EC_MIN_SCALE = lambda: float(re.search(r"ECMinScale\s*=\s*(\d+)", (RESOURCES / "ResourceDefaults.cfg").read_text(encoding="utf-8-sig")).group(1))


def electric(fl):
    return "%s/0/total ElectricCharge" % CORE_PART


def judge_rtg(j, fl, capacity):
    """ModuleGenerator.cs FixedUpdate: OUTPUT_RESOURCE rate x efficiency 1 x fixedDeltaTime, always active"""
    rate = rate_of(module_cfg("rtg", "ModuleGenerator"), "OUTPUT_RESOURCE")
    ec = electric(fl)
    for i in range(1, len(fl.rows)):
        dt, a = fl.num(i, "dt"), fl.num(i - 1, ec)
        j.step("rtg %d EC" % i, a, min(capacity, a - min(a, CORE_RATE() * dt) + rate * dt), fl.num(i, ec))
    j.true(fl.num(len(fl.rows) - 1, ec) == capacity, "rtg: the battery is full in the end")
    j.true(max(fl.num(i, "dt") for i in range(len(fl.rows))) > 0.9, "rtg: time warp was on")


def judge_alternator(j, fl, capacity):
    """ModuleAlternator.cs FixedUpdate: rate x engine.normalizedOutput x fixedDeltaTime while the output is above 0 (the engine's module comes
    first in the part, so it is this tick's output)"""
    rate = rate_of(module_cfg("liquidEngine2.v2", "ModuleAlternator"))
    ec, out = electric(fl), "liquidEngine2.v2/0/ModuleEngines[0].output"
    burning = 0
    for i in range(1, len(fl.rows)):
        dt, a, o = fl.num(i, "dt"), fl.num(i - 1, ec), fl.num(i, out)
        burning += o > 0.0
        j.step("alternator %d EC (output %.4g)" % (i, o), a, min(capacity, a - min(a, CORE_RATE() * dt) + rate * o * dt), fl.num(i, ec), 1e-6)
        if o > 0.0:
            j.step("alternator %d outputRate" % i, 0.0, f32(rate * o), fl.num(i, "liquidEngine2.v2/0/ModuleAlternator[0].outputRate"), 1e-6)
    j.true(burning > 300, "alternator: the engine burned (%d ticks)" % burning)


class Converter:
    """BaseConverter.cs over tools/wp28/processing_reference.py's ProcessRecipe. State that the dump does not show: catchupRetries."""

    def __init__(self, node, recipe=None):
        self.node = node
        self.fill = f32(float(val(node, "FillAmount", "1")))
        self.retries = 0
        self.recipe = recipe or {"inputs": self.ratios("INPUT_RESOURCE"), "outputs": self.ratios("OUTPUT_RESOURCE"), "reqs": []}

    def ratios(self, kind):
        return [{"name": val(r, "ResourceName"), "ratio": f32(float(val(r, "Ratio"))), "dump": val(r, "DumpExcess", "false").lower() == "true"}
                for r in nodes(self.node, kind)]

    def delta_time(self, since, ut, dt, last, active, tanks):
        """GetDeltaTime (:246) -> (step, lastUpdateTime)"""
        if since < 1.0:
            return -1.0, last
        if abs(last) < 1e-9:
            return -1.0, ut
        num = min(ut - last, MAX_DELTA_TIME)
        num2 = min(dt, 0.02)
        if num > num2 and self.retries < 10 and active:
            best = R28.best_delta_time(self.recipe, tanks, num)
            if best < num:
                self.retries += 1
                num = max(num2, best)
        return num, last + num


def tanks_of(fl, i, capacity):
    return Tanks({n: {"amount": fl.num(i, "%s/0/total %s" % (CORE_PART, n)), "max": m, "density": 0.0} for n, m in capacity.items()})


class Tanks(R28.Tanks):
    """ResourceBroker.cs:29 RequestResource: a converter's request for electric charge is divided by step / 0.02 once its step is over
    0.02 x ECMinScale (ResourceDefaults.cfg), i.e. above 100x time warp"""
    scale = 1.0

    def convert(self, step, recipe, fill, efficiency):
        self.scale = step / 0.02 if step > 0.02 * EC_MIN_SCALE() else 1.0
        factor = R28.process_recipe(self, step, recipe, fill, 1.0, efficiency)
        self.scale = 1.0
        return factor

    def request(self, name, amount):
        return super().request(name, amount / self.scale if name == "ElectricCharge" else amount)


class Charge(Tanks):
    """ElectricCharge over the parts that hold it (PartSet.cs: ALL_VESSEL, no priorities): a request takes from every part in proportion to what
    it has, a store fills every part in proportion to its free room (ProcessRequest :359), and the room below a fill level is the sum over the
    parts below it (GetConnectedResourceTotals :192), not the room below that level of the whole"""

    def __init__(self, amounts, maxima, others):
        super().__init__(others)
        self.a, self.m = list(amounts), list(maxima)

    def avail(self, name):
        return super().avail(name) if name in self.t else sum(self.a)

    def storage(self, name, fill):
        return super().storage(name, fill) if name in self.t else sum(max(0.0, m * fill - a) for a, m in zip(self.a, self.m))

    def request(self, name, amount):
        if name in self.t:
            return super().request(name, amount)
        amount /= self.scale
        have = sum(self.a)
        take = min(amount, have)
        self.a = [a - take * a / have for a in self.a] if have > 0.0 else self.a
        return take

    def store(self, name, amount):
        if name in self.t:
            return super().store(name, amount)
        free = sum(self.m) - sum(self.a)
        put = min(amount, free)
        self.a = [a + put * (m - a) / free for a, m in zip(self.a, self.m)] if free > 0.0 else self.a
        return put


def compare_tanks(j, what, fl, i, tanks, rel, slack=None):
    for n in tanks.t:
        col = "%s/0/total %s" % (CORE_PART, n)
        j.step("%s %d %s" % (what, i, n), fl.num(i - 1, col), tanks.t[n]["amount"], fl.num(i, col), rel, (slack or {}).get(n, 0.0))


def judge_fuel_cell(j, fl, capacity):
    c = Converter(module_cfg("FuelCell", "ModuleResourceConverter"))
    m = "FuelCell/0/ModuleResourceConverter[0]."
    made = longest = 0
    for i in range(1, len(fl.rows)):
        dt, ut = fl.num(i, "dt"), fl.num(i, "ut")
        active = fl.num(i - 1, m + "IsActivated") != 0.0
        fuel = {n: {"amount": fl.num(i - 1, "%s/0/total %s" % (CORE_PART, n)), "max": capacity[n], "density": 0.0} for n in ("LiquidFuel", "Oxidizer")}
        tanks = Charge([fl.num(i - 1, "%s/0/res ElectricCharge" % p) for p in BATTERIES], [capacity[p] for p in BATTERIES], fuel)
        tanks.request("ElectricCharge", CORE_RATE() * dt)
        step, last = c.delta_time(fl.num(i - 1, "since"), ut, dt, fl.num(i - 1, m + "updated"), active, tanks)
        j.step("%s %d lastUpdateTime" % (fl.case, i), fl.num(i - 1, m + "updated"), last, fl.num(i, m + "updated"))
        if step >= 1e-9 and active:
            factor = tanks.convert(step, c.recipe, c.fill, 1.0)
            j.step("%s %d time factor" % (fl.case, i), 0.0, factor / step, fl.num(i, m + "factor"), 1e-6)
            made += 1
            longest = max(longest, step)
        compare_tanks(j, fl.case, fl, i, tanks, 1e-6)
        for p, a in zip(BATTERIES, tanks.a):
            col = "%s/0/res ElectricCharge" % p
            j.step("%s %d charge of %s" % (fl.case, i, p), fl.num(i - 1, col), a, fl.num(i, col), 1e-6)
    return made, longest


class CoreHeat:
    """ModuleCoreHeat.cs FixedUpdate over the part's temperature and thermal mass of the tick before"""

    def __init__(self, part, converter, crew_heat):
        self.c = module_cfg(part, "ModuleCoreHeat")
        self.passive = Curve(nodes(self.c, "PassiveEnergy")[0]) if nodes(self.c, "PassiveEnergy") else (lambda t: 0.0)
        self.modifier = Curve(nodes(converter, "TemperatureModifier")[0])
        self.last_temp = 0.0
        self.crew_heat = crew_heat

    def __getitem__(self, key):
        return float(val(self.c, key))

    def step(self, energy, mass, temp, since, ut, dt, last, active, factor, radiators):
        """-> (CoreThermalEnergy, lastUpdateTime); radiators: the maxEnergyTransfer of each cooling radiator on the part"""
        if since < 1.0:
            delta = -1.0
        elif abs(last) < 1e-9:
            delta, last = -1.0, ut
        elif abs(self.last_temp - energy / mass) < 1e-9:
            delta, last = dt, ut
        else:
            self.last_temp = energy / mass
            delta = min(ut - last, self["MaxCalculationWarp"] / 50.0)
            last += delta
        if energy / mass < 5.0:
            energy = mass * temp
        if delta < 1e-9:
            return energy, last
        goal_temp = self["CoreTempGoal"] + self["CoreTempGoalAdjustment"]
        add = self.passive(energy / mass) * delta
        part, goal = mass * temp, mass * goal_temp
        k = self["CoreEnergyMultiplier"] * self["CoreToPartRatio"]
        flow = 0.0
        working = active and factor > 1e-9
        if energy > part:
            coolant = energy * k * self["CoolantTransferMultiplier"]
            flow = -min(coolant, energy - goal) if working else -coolant
        elif energy < part:
            flow = energy * k * self["HeatTransferMultiplier"]
        add += flow * delta
        if active and not factor < 1e-9:
            e = self.modifier(energy / mass) * delta
            if factor > 1.0:
                e /= factor
            if energy / mass > goal_temp:
                e -= e * self.crew_heat
            add += e
        energy += add
        excess = energy - goal if energy > goal else (energy - part if energy > part and not active else None)
        if excess is not None and radiators:  # MoveCoreEnergyToRadiators, one part with a core on the vessel
            space = self["MaxCoolant"] * self["radiatorHeatingFactor"] if energy / mass >= goal_temp else 0.0
            if energy / mass > temp and space >= 1e-9:
                pull = min(min(sum(radiators) * 1.0 * delta, self["MaxCoolant"] * 50.0 * delta), excess)
                energy -= pull * self["radiatorCoolingFactor"]
        return energy, last


def judge_heated(j, fl, part, module, capacity, recipe=None, crew_eff=1.0, crew_heat=0.0, radiators=None, other_ec=0.0):
    """a converter or drill with a core: MiniISRU, MiniDrill"""
    c = Converter(module, recipe)
    core = CoreHeat(part, module, crew_heat)
    efficiency = Curve(nodes(module, "ThermalEfficiency")[0])
    name = val(module, "name")
    m, h = "%s/0/%s[0]." % (part, name), "%s/0/ModuleCoreHeat[0]." % part
    made = 0
    for i in range(1, len(fl.rows)):
        dt, ut, since = fl.num(i, "dt"), fl.num(i, "ut"), fl.num(i - 1, "since")
        active = fl.num(i - 1, m + "IsActivated") != 0.0
        mass, temp, energy = (fl.num(i - 1, "%s/0/%s" % (part, k)) for k in ("thermalMass", "temperature", "ModuleCoreHeat[0].CoreThermalEnergy"))
        tanks = tanks_of(fl, i - 1, capacity)
        tanks.request("ElectricCharge", CORE_RATE() * dt)
        if mass <= 0.0:  # before the first step of the flight integrator
            continue
        step, last = c.delta_time(since, ut, dt, fl.num(i - 1, m + "updated"), active, tanks)
        factor = fl.num(i - 1, m + "factor")
        slack = efficiency.noise(energy / mass) * crew_eff
        if step >= 1e-9 and active:
            eff = f32(f32(efficiency(energy / mass) * f32(float(val(module, "EfficiencyBonus", "1")))) * crew_eff)
            factor = tanks.convert(step, c.recipe, c.fill, eff) / step
            j.step("%s %d time factor (core %.1f K)" % (fl.case, i, energy / mass), 0.0, factor, fl.num(i, m + "factor"), 3e-6, slack)
            made += 1
        rad = radiators(i) if radiators else []
        for r in rad:
            tanks.request("ElectricCharge", r[1] * dt)
        want, last_core = core.step(energy, mass, temp, since, ut, dt, fl.num(i - 1, h + "updated"), active, factor, [r[0] for r in rad])
        j.step("%s %d core energy" % (fl.case, i), energy, want, fl.num(i, h + "CoreThermalEnergy"), 3e-6, core.modifier.noise(energy / mass) * dt)
        j.step("%s %d core lastUpdateTime" % (fl.case, i), fl.num(i - 1, h + "updated"), last_core, fl.num(i, h + "updated"))
        compare_tanks(j, fl.case, fl, i, tanks, 3e-6, {r["name"]: r["ratio"] * abs(step) * slack for r in c.recipe["inputs"] + c.recipe["outputs"]})
    return made


def float_text(x):
    """a float in the format 0.000: Mono takes its 7 significant digits and rounds those again, halves up (499.99945 -> 499.9995 -> 500.000)"""
    return str(decimal.Decimal("%.6e" % x).quantize(decimal.Decimal("0.001"), decimal.ROUND_HALF_UP))


def judge_lab(j, fl, capacity):
    """ModuleScienceConverter.cs PrepareRecipe / PostProcess with one scientist aboard. A sandbox game has no kerbal experience: everybody is
    at the highest level, 5 (ProtoCrewMember.cs:1293, KerbalRoster.cs:1121)"""
    lab = "Large.Crewed.Lab/0/"
    m = lab + "ModuleScienceConverter[0]."
    node = module_cfg("Large.Crewed.Lab", "ModuleScienceConverter")
    power, bonus, multiplier, time, worth = (float(val(node, k)) for k in ("powerRequirement", "scientistBonus", "dataProcessingMultiplier", "researchTime",
                                                                           "scienceMultiplier"))
    c = Converter(node, {"inputs": [{"name": "ElectricCharge", "ratio": power, "dump": True}], "outputs": [], "reqs": []})
    scientists = 1.0 + bonus * 5
    science = 0.0
    for i in range(1, len(fl.rows)):
        dt, ut = fl.num(i, "dt"), fl.num(i, "ut")
        active = fl.num(i - 1, m + "IsActivated") != 0.0
        tanks = tanks_of(fl, i - 1, capacity)
        tanks.request("ElectricCharge", CORE_RATE() * dt)
        step, last = c.delta_time(fl.num(i - 1, "since"), ut, dt, fl.num(i - 1, m + "updated"), active, tanks)
        data, stored = fl.num(i - 1, lab + "ModuleScienceLab[0].dataStored"), fl.num(i - 1, lab + "ModuleScienceLab[0].storedScience")
        if step >= 1e-9 and active:
            num = tanks.convert(step, c.recipe, 1.0, 1.0) / step
            num2 = step * num * multiplier * scientists * data / math.pow(10.0, time)
            shown = ("%s/%s" % (float_text(stored), val(node, "scienceCap")), "%s/%s" % (float_text(data), val(module_cfg("Large.Crewed.Lab", "ModuleScienceLab"), "dataStorage")))
            j.true((fl.text(i, m + "sciString"), fl.text(i, m + "datString")) == shown, "lab %d window %r" % (i, shown))  # PreProcessing: before the step
            data, stored = f32(data - f32(num2)), f32(stored + f32(worth * num2))
        j.true(fl.num(i, lab + "ModuleScienceLab[0].dataStored") == data, "lab %d data %r, reference %r" % (i, fl.num(i, lab + "ModuleScienceLab[0].dataStored"), data))
        science = fl.num(i, lab + "ModuleScienceLab[0].storedScience")
        j.true(science == stored, "lab %d science %r, reference %r" % (i, science, stored))
        compare_tanks(j, "lab", fl, i, tanks, 1e-6)
    return science


RESOURCES = CORE / "testdata/GameData-mirror/GameData/Squad/Resources"


def definition(name):
    for f in sorted(RESOURCES.glob("*.cfg")):
        for n in nodes(parse_cfg(f.read_text(encoding="utf-8-sig", errors="replace")), "RESOURCE_DEFINITION"):
            if val(n, "name") == name:
                return n


def judge_shield(j, fl):
    """ModuleAblator.cs FixedUpdate -> the tick in which the shield was lost (or None)"""
    part = "HeatShield1/0/"
    m = module_cfg("HeatShield1", "ModuleAblator")
    exp, const, factor, threshold = (float(val(m, k)) for k in ("lossExp", "lossConst", "pyrolysisLossFactor", "ablationTempThresh"))
    d = definition("Ablator")
    density, capacity = f32(float(val(d, "density"))), f32(float(val(d, "hsp")))
    most = float(val(resource_block("HeatShield1", "Ablator"), "maxAmount"))
    burned = 0
    for i in range(1, len(fl.rows)):
        if fl.text(i, part + "skinTemperature") == "-":
            return i, burned
        dt, skin, amount = fl.num(i, "dt"), fl.num(i - 1, part + "skinTemperature"), fl.num(i - 1, part + "res Ablator")
        loss = const * math.exp(exp / skin) * most if skin > threshold and amount > 0.0 else 0.0
        left = amount - loss * dt
        if left < 0.0:
            left, loss = 0.0, amount / dt
        burned += loss > 0.0
        j.step("%s %d ablator" % (fl.case, i), amount, left, fl.num(i, part + "res Ablator"), 1e-6)
        j.step("%s %d loss" % (fl.case, i), 0.0, loss * density * 1000.0, fl.num(i, part + "ModuleAblator[0].loss"), 1e-6)
        j.step("%s %d flux" % (fl.case, i), 0.0, factor * capacity * density * loss, fl.num(i, part + "ModuleAblator[0].flux"), 1e-6)
    return None, burned


def judge_exhaust(j, fl):
    """ModuleEngines.cs:1302 EngineExhaustDamage: the part the exhaust hits gets finalThrust x exhaustDamageMultiplier / (distance + offset) kW into its
    skin and the thrust as a force. The distance: from the thrust transform (part space, from the game's model) to the top of the tank below."""
    engine, tank = EXHAUST_ENGINE + "/0/", "fuelTank/1/"
    m = module_cfg(EXHAUST_ENGINE, "ModuleEngines")
    nozzle = json.loads((CORE / "data/engine_thrust_transforms.json").read_text(encoding="utf-8"))["parts"][EXHAUST_ENGINE]["thrustTransforms"]
    assert len(nozzle) == 1
    distance = struct.unpack(">f", bytes.fromhex(nozzle[0]["partSpacePosition"][1]))[0] - stack_y(EXHAUST_ENGINE, "bottom")
    share = EXHAUST_MULTIPLIER / (distance + float(val(m, "exhaustDamageDistanceOffset")))
    heat = got = free = felt = 0.0
    burned, lost = 0, None
    for i in range(1, len(fl.rows)):
        dt, thrust = fl.num(i, "dt"), fl.num(i, engine + "ModuleEngines[0].finalThrust")
        if thrust <= 0.0:
            continue
        burned += 1
        if fl.text(i, tank + "skinTemperature") == "-":  # Part.cs:4215: over skinMaxTemp it explodes, with a chance that grows with the excess
            if lost is None:
                lost = i
                last_skin, most = fl.num(i - 1, tank + "skinTemperature"), fl.num(i - 1, tank + "skinMaxTemp")
            elif i > lost + 2:
                j.step("exhaust %d g without the tank" % i, 0.0, thrust / fl.num(i, engine + "vessel mass") / 9.80665, fl.num(i, engine + "vessel geeForce"), 2e-3)
            continue
        if burned > 20:  # later the skin gives off more than a few percent of what it gets
            continue
        heat += thrust * share * dt
        got += (fl.num(i, tank + "skinTemperature") - fl.num(i - 1, tank + "skinTemperature")) * fl.num(i, tank + "skinThermalMass")
        free, felt = max(free, thrust / fl.num(i, engine + "vessel mass") / 9.80665), max(felt, fl.num(i, engine + "vessel geeForce"))
    j.true(free > 0.5, "exhaust: the engine burned (%.3g g)" % free)
    j.true(felt < 0.02 * free, "exhaust: %.4g g felt, the free engine gives %.4g" % (felt, free))
    j.true(heat > 0.0 and abs(got / heat - 1.0) < 0.05, "exhaust: %.4g kJ in the tank's skin, reference %.4g" % (got, heat))
    j.true(lost is not None and last_skin > most, "exhaust: the tank is lost once its skin is too hot")
    return "%.4g kJ into the skin (reference %.4g), %.3g g felt (free engine %.3g), tank lost in tick %s" % (got, heat, felt, free, lost)


def judge_windows(j, only):
    """the buttons: found when pressed, and the window shows the other one after"""
    names = {}
    for part, cls in (("FuelCell", "ModuleResourceConverter"), ("MiniISRU", "ModuleResourceConverter"), ("MiniDrill", "ModuleResourceHarvester")):
        m = module_cfg(part, cls)
        names[part] = (cls, LOC[val(m, "StartActionName")], LOC[val(m, "StopActionName")])
    for case, at, part, event, found in j.d.pressed:
        if case in only:
            folded = case == "drill" and event == "StartResourceConverter" and at < 100  # ModuleAnimationGroup.cs LateSetup -> BaseConverter.DisableModule
            j.true(found != folded, "%s %d: the window of %s has %s button %s" % (case, at, part, "a" if found else "no", event))
    shown = lambda case, part, event: [w for w in j.d.window if w[0] == case and w[2] == part and w[3] == "event" and w[5] == event]
    for case, part in (("fuel_cell", "FuelCell"), ("isru", "MiniISRU"), ("drill", "MiniDrill")):
        if case not in only:
            continue
        cls, start, stop = names[part]
        j.true(any(w[4] == cls and w[6] == start for w in shown(case, part, "StartResourceConverter")), "%s: button '%s'" % (case, start))
        j.true(any(w[4] == cls and w[6] == stop for w in shown(case, part, "StopResourceConverter")), "%s: button '%s'" % (case, stop))


def last(fl, col):
    return fl.num(len(fl.rows) - 1, col)


def judge(path, only):
    d = Dump(path)
    j = Judge(d)
    only = only or list(d.flights)
    cap = lambda parts, name: sum(float(val(resource_block(p, name), "maxAmount")) for p in parts)
    for case in only:
        j.true(case in d.flights, "no flight " + case)
        if case not in d.flights:
            continue
        fls = d.flights[case]
        before = j.n
        note = ""
        if case == "rtg":
            judge_rtg(j, fls[0], cap([CORE_PART, "batteryBankMini"], "ElectricCharge"))
            note = "EC %.3f -> %.3f" % (fls[0].num(0, electric(fls[0])), last(fls[0], electric(fls[0])))
        elif case == "alternator":
            judge_alternator(j, fls[0], cap([CORE_PART, "batteryBankMini"], "ElectricCharge"))
            note = "EC %.3f -> %.3f" % (fls[0].num(0, electric(fls[0])), last(fls[0], electric(fls[0])))
        elif case.startswith("fuel_cell"):
            capacity = {"LiquidFuel": cap(["fuelTank"], "LiquidFuel"), "Oxidizer": cap(["fuelTank"], "Oxidizer"),
                        **{p: cap([p], "ElectricCharge") for p in BATTERIES}}
            res = [judge_fuel_cell(j, fl, capacity) for fl in fls]
            ec = [(fl.num(0, electric(fl)), last(fl, electric(fl))) for fl in fls]
            note = "steps %s, longest %s s, EC %s" % ([r[0] for r in res], ["%.3g" % r[1] for r in res], ["%.2f -> %.2f" % e for e in ec])
            if case == "fuel_cell":
                fl, fuel = fls[0], CORE_PART + "/0/total LiquidFuel"
                stop = max(i for i in range(1, len(fl.rows)) if fl.num(i, "FuelCell/0/ModuleResourceConverter[0].IsActivated") != 0.0)
                burned = lambda a, b: (fl.num(a, fuel) - fl.num(b, fuel)) / sum(fl.num(i, "dt") for i in range(a + 1, b + 1))
                rate = float(val(nodes(module_cfg("FuelCell", "ModuleResourceConverter"), "INPUT_RESOURCE")[0], "Ratio"))
                j.true(abs(burned(100, 200) - rate) < 1e-6 * rate, "fuel_cell: full burn at first")
                # full: what the probe core takes, 0.03 of the 1.5 a second it can make
                j.true(burned(stop - 200, stop) < 0.05 * rate, "fuel_cell: idles once the batteries are at 95 %% (%.3g of %.3g)" % (burned(stop - 200, stop), rate))
                j.true(res[0][0] > 500, "fuel_cell: it worked")
            else:
                j.true(len(fls) == 3 and all(r[0] > 140 for r in res), "fuel_cell_warp: works in every flight of the save")
                j.true(res[2][1] > 999.0, "fuel_cell_warp: catches up the time out of the scene")
        elif case in ("isru", "isru_cooled"):
            capacity = {"ElectricCharge": cap([CORE_PART, "batteryBankLarge", "batteryBankLarge"], "ElectricCharge"), "Ore": cap(["SmallTank"], "Ore"),
                        "LiquidFuel": cap(["fuelTank"], "LiquidFuel"), "Oxidizer": cap(["fuelTank"], "Oxidizer")}
            fl, node = fls[0], module_cfg("MiniISRU", "ModuleResourceConverter")
            radiators = None
            if case == "isru_cooled":
                r = module_cfg("radPanelSm", "ModuleActiveRadiator")
                one = (float(val(r, "maxEnergyTransfer")), rate_of(r))
                on = lambda i, k: fl.text(i - 1, "radPanelSm/%d/ModuleActiveRadiator[0].IsCooling" % k)
                radiators = lambda i: [one for k in (0, 1) if on(i, k) != "0"]
            bonus, base, heat = (f32(float(val(node, k))) for k in ("SpecialistEfficiencyFactor", "SpecialistBonusBase", "SpecialistHeatFactor"))
            made = judge_heated(j, fl, "MiniISRU", node, capacity, None, f32(base + (1.0 - 1.0) * bonus), (1.0 - 1.0) * heat, radiators)
            temp = lambda i: fl.num(i, "MiniISRU/0/ModuleCoreHeat[0].CoreThermalEnergy") / fl.num(i, "MiniISRU/0/thermalMass")
            note = "%d steps, fuel %.4g, core %.2f -> %.2f K" % (made, last(fl, CORE_PART + "/0/total LiquidFuel"), temp(90), temp(len(fl.rows) - 1))
            j.true(made > 1400, case + ": it worked")
            j.true(last(fl, CORE_PART + "/0/total LiquidFuel") > 0.0, case + ": made fuel")
            cores = j.__dict__.setdefault("cores", {})
            cores[case] = temp(len(fl.rows) - 1)
            if len(cores) == 2:
                j.true(cores["isru_cooled"] < cores["isru"] - 1.0, "the radiators cool the core: %r" % cores)
        elif case == "drill":
            fl, node = fls[0], module_cfg("MiniDrill", "ModuleResourceHarvester")
            capacity = {"ElectricCharge": cap([CORE_PART, "batteryBankLarge"], "ElectricCharge"), "Ore": cap(["RadialOreTank"], "Ore")}
            lat, lon = (last(fl, "MiniDrill/0/vessel " + k) for k in ("latitude", "longitude"))
            ore = pad_ore(ORE_SEED, lat, lon)
            j.true(ore > float(val(node, "HarvestThreshold")), "drill: ore at the pad %r" % ore)
            recipe = {"inputs": Converter(node).recipe["inputs"], "reqs": [],
                      "outputs": [{"name": "Ore", "ratio": f32(ore * f32(float(val(node, "Efficiency")))), "dump": False}]}
            made = judge_heated(j, fl, "MiniDrill", node, capacity, recipe, f32(float(val(node, "SpecialistBonusBase"))), 0.0)
            temp = lambda i: fl.num(i, "MiniDrill/0/ModuleCoreHeat[0].CoreThermalEnergy") / fl.num(i, "MiniDrill/0/thermalMass")
            note = "%d steps, ore content %.4f, ore %.4g, core %.2f -> %.2f K" % (made, ore, last(fl, CORE_PART + "/0/total Ore"), temp(90), temp(len(fl.rows) - 1))
            j.true(made > 900, "drill: it worked")
            j.true(last(fl, CORE_PART + "/0/total Ore") > 0.01, "drill: ore in the tank")
            j.true(temp(len(fl.rows) - 1) > temp(90) + 10.0, "drill: heats up")
        elif case == "lab":
            science = judge_lab(j, fls[0], {"ElectricCharge": cap([CORE_PART, "batteryBankLarge", "batteryBankLarge"], "ElectricCharge")})
            note = "science %.6f" % science
            j.true(science > 0.0, "lab: science")
        elif case == "exhaust":
            note = judge_exhaust(j, fls[0])
        elif case.startswith("shield"):
            lost, burned = judge_shield(j, fls[0])
            note = "burned in %d ticks, lost in tick %s" % (burned, lost)
            ends = j.__dict__.setdefault("ends", {})
            ends[case] = lost if lost is not None else 10 ** 9
            if case == "shield":
                j.true(burned > 100, "shield: ablates")
            if len(ends) == 2:
                j.true(ends["shield_bare"] < ends["shield"], "the ablator saves the shield: %r" % ends)
        print("%s: %d values, %s" % (case, j.n - before, note))
    judge_windows(j, only)
    print("processing_flight_reference: %d flights, %d values, %d wrong" % (len(only), j.n, j.bad))
    return 1 if j.bad else 0


def pad_ore(seed, lat, lon):
    """ResourceMap.GetAbundance of Ore on Kerbin (tools/wp15/abundance_reference.py) in the biome under the KSC pad, as the game's own map
    gives it (the "#pad" row that tools/wpfix30/biome_reference.py wrote from the game's files)"""
    a = load_module("wp15_abundance_reference", HERE.parent / "wp15/abundance_reference.py")
    table = (HERE.parents[1] / "testdata/biomes/reference.tsv").read_text(encoding="utf-8").splitlines()
    _, body, lat0, lon0, biome = next(line for line in table if line.startswith("#pad\t")).split("\t")
    assert abs(lat - float.fromhex(lat0)) < 0.002 and abs(lon - float.fromhex(lon0)) < 0.002, "the drill is not at the pad: %r %r" % (lat, lon)
    return a.abundance(a.load_resource_configs(), seed, body, 1, "Ore", 0, biome, lat, lon, False, False, False, 1.0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cases", type=pathlib.Path)
    ap.add_argument("--judge", type=pathlib.Path)
    ap.add_argument("--only", nargs="*", default=[])
    a = ap.parse_args()
    if a.cases:
        cases(a.cases)
    return judge(a.judge, a.only) if a.judge else 0


if __name__ == "__main__":
    sys.exit(main())
