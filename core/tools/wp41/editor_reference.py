#!/usr/bin/env python3
"""WP-41a: independent reference for capi.editor (tests/capi/capi_editor.c).

Reads the game's part .cfg files, PartDatabase.cfg, Physics.cfg, ResourcesGeneric.cfg, the localisation dictionary and stock .craft files with its
own small parser; uses nothing of kspcore. Two modes:

  steps  --mirror DIR --craft STOCK.craft --out steps.tsv
      what the C program does with the mouse: per part the point the held part's origin has to be aimed at (node to node, from the cfg's node_stack
      lines) or the point and normal of the surface to click. The test rocket is written here; the stock craft's steps come from its file.
  check  --mirror DIR --craft STOCK.craft --dump dump.tsv --saves DIR
      checks everything the C program saw: positions, masses, costs, stage numbers, delta-v, edits, the saved craft files, the part list.

C# sources of the rules used here (Assembly-CSharp): PartLoader.cs:664/:731 (rescaleFactor, scale), PartLoader.cs:1249 ff (seat mass reduction,
Physics.cfg), Part.cs:4041 ff (crew mass), ShipConstruct.cs:791/:827 (cost, mass), KSP/UI/Screens/StageManager.cs:1408 (stage numbers),
PartCategorizer.cs:732-762 (function filter), EditorLogicBase.cs:75 (rotation keys).
"""
import argparse
import math
import pathlib
import re
import sys

G0 = 9.80665        # PhysicsGlobals.GravitationalAcceleration
KERBIN_G = 9.81     # GeeASL 1.0006... of the home body: only TWR's denominator, compared with 1e-3


# ---- cfg ---------------------------------------------------------------------------------------------------------------------------------
class Node:
    def __init__(self, name):
        self.name, self.values, self.nodes = name, [], []

    def get(self, key, default=None):
        return next((v for k, v in self.values if k == key), default)

    def all(self, key):
        return [v for k, v in self.values if k == key]

    def sub(self, name):
        return [n for n in self.nodes if n.name == name]


def parse_cfg(path):
    root = Node("root")
    stack, pending = [root], ""
    text = pathlib.Path(path).read_text(encoding="utf-8-sig", errors="replace")
    for raw in text.splitlines():
        line = raw.split("//", 1)[0].strip()
        for piece in re.split(r"([{}])", line):
            piece = piece.strip()
            if not piece:
                continue
            if piece == "{":
                n = Node(pending)
                stack[-1].nodes.append(n)
                stack.append(n)
                pending = ""
            elif piece == "}":
                stack.pop()
                pending = ""
            elif "=" in piece:
                k, v = piece.split("=", 1)
                stack[-1].values.append((k.strip(), v.strip()))
            else:
                pending = piece
    return root


def floats(s):
    return [float(x) for x in s.split(",")]


class Game:
    def __init__(self, mirror):
        self.mirror = pathlib.Path(mirror)
        gd = self.mirror / "GameData"
        self.parts, self.url = {}, {}
        for f in sorted(gd.rglob("*.cfg")):
            if "PART" not in f.read_text(encoding="utf-8-sig", errors="replace"):
                continue
            for n in parse_cfg(f).sub("PART"):
                name = n.get("name")
                if name:
                    name = name.replace("_", ".")  # PartLoader.cs:645
                    self.parts[name] = n
                    self.url[name] = f
        self.resources = {}
        for f in gd.rglob("*.cfg"):
            if "Resources" in f.parts and "Parts" not in f.parts:
                for r in parse_cfg(f).sub("RESOURCE_DEFINITION"):
                    self.resources[r.get("name")] = (float(r.get("density", "0")), float(r.get("unitCost", "0")))
        ph = parse_cfg(self.mirror / "Physics.cfg")
        self.crew_mass = float(ph.get("kerbalCrewMass"))
        self.seat, self.command_seat = float(ph.get("perSeatReduction")), float(ph.get("perCommandSeatReduction"))
        self.words = {}
        for lang in parse_cfg(gd / "Squad/Localization/dictionary.cfg").sub("Localization"):
            for block in lang.sub("en-us"):
                for k, v in block.values:
                    self.words[k] = v
        self.cubes = {}
        for n in parse_cfg(self.mirror / "PartDatabase.cfg").sub("PART"):
            cube = n.sub("DRAG_CUBE")
            if cube and cube[0].get("cube"):
                self.cubes[n.get("url").rsplit("/", 1)[1].replace("_", ".")] = floats(cube[0].get("cube").split(",", 1)[1])

    def modules(self, name):
        return [m.get("name") for m in self.parts[name].sub("MODULE")]

    def scale(self, name):  # PartLoader.cs:664, :731
        p = self.parts[name]
        return float(p.get("scale", p.get("exportScale", "1"))) * float(p.get("rescaleFactor", "1.25"))

    def node(self, part, node):
        """node_stack_<node> of the cfg, or of the base variant when the variant overrides it (the base variant has no NODES of its own)"""
        v = floats(self.parts[part].get("node_stack_" + node))
        s = self.scale(part)
        return [x * s for x in v[:3]]

    def dry(self, name):
        p = self.parts[name]
        seats = int(p.get("CrewCapacity", "0"))
        return float(p.get("mass", "0")) - seats * (self.command_seat if "ModuleCommand" in self.modules(name) else self.seat)

    def full(self, name):
        """[(resource, amount, max)]"""
        return [(r.get("name"), float(r.get("amount", "0")), float(r.get("maxAmount", "0"))) for r in self.parts[name].sub("RESOURCE")]

    def fuel_mass(self, name):
        return sum(a * self.resources[r][0] for r, a, _ in self.full(name))

    def kerbal(self):
        """a crew member with the default inventory of the kerbal part: (mass, cost)"""
        eva = self.parts["kerbalEVA"]
        inv = next(m for m in eva.sub("MODULE") if m.get("name") == "ModuleInventoryPart")
        names = [v.strip() for d in inv.sub("DEFAULTPARTS") for v in d.all("name")]
        mass = self.crew_mass + self.fuel_mass("kerbalEVA") + sum(self.dry(n) + self.fuel_mass(n) for n in names)
        return mass, sum(float(self.parts[n].get("cost")) for n in names)

    def text(self, s):
        return self.words.get(s, s)


# ---- small vector maths ------------------------------------------------------------------------------------------------------------------
def rotate(q, v):
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


def mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by + ay * bw + az * bx - ax * bz, aw * bz + az * bw + ax * by - ay * bx, aw * bw - ax * bx - ay * by - az * bz]


def conj(q):
    return [-q[0], -q[1], -q[2], q[3]]


def add(a, b):
    return [x + y for x, y in zip(a, b)]


def sub(a, b):
    return [x - y for x, y in zip(a, b)]


def norm(a):
    return math.sqrt(sum(x * x for x in a))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def look_inverse(forward, v):
    """Quaternion.Inverse(Quaternion.LookRotation(forward, Vector3.up)) * v: v in the basis (up x forward, its up, forward)"""
    f = [x / norm(forward) for x in forward]
    r = cross([0, 1, 0], f)
    r = [x / norm(r) for x in r] if norm(r) > 1e-6 else [1, 0, 0]
    u = cross(f, r)
    return [sum(a * b for a, b in zip(e, v)) for e in (r, u, f)]


def angle(q, r):
    """degrees between two rotations"""
    return 2 * math.degrees(math.acos(min(1.0, abs(sum(a * b for a, b in zip(q, r))) / (norm(q) * norm(r)))))


# ---- the test rocket ---------------------------------------------------------------------------------------------------------------------
SPAWN = [0.0, 15.0, 0.0]
# (part, parent index, own node, parent node) or (part, parent index, "surface", height above the parent's origin); symmetry
ROCKET = [
    ("mk1pod.v2", -1, None, None, 1),
    ("parachuteSingle", 0, "bottom", "top", 1),
    ("Decoupler.1", 0, "top", "bottom", 1),
    ("fuelTankSmall", 2, "top", "bottom", 1),
    ("liquidEngine3.v2", 3, "top", "bottom", 1),
    ("basicFin", 3, "surface", -0.3, 4),
]


def rocket_poses(g):
    pos = []
    for part, parent, own, other, _ in ROCKET:
        if parent < 0:
            pos.append(list(SPAWN))
        elif own == "surface":
            # the tank's model is not in the repository: it is picked by the box of its drag cube (PartDatabase.cfg: centre, size)
            cube = g.cubes[ROCKET[parent][0]]
            pos.append(add(pos[parent], [0.0, other, cube[18 + 2] - cube[21 + 2] / 2]))
        else:
            pos.append(sub(add(pos[parent], g.node(ROCKET[parent][0], other)), g.node(part, own)))
    return pos


# ---- stock craft --------------------------------------------------------------------------------------------------------------------------
class Craft:
    def __init__(self, path):
        self.root = parse_cfg(path)
        self.parts = []
        index = {}
        for i, n in enumerate(self.root.sub("PART")):
            index[n.get("part")] = i
        for n in self.root.sub("PART"):
            self.parts.append({
                "name": n.get("part").rsplit("_", 1)[0], "pos": floats(n.get("pos")), "rot": floats(n.get("rot")), "attm": int(n.get("attm", "0")),
                "istg": int(n.get("istg")), "sidx": int(n.get("sidx")), "dstg": int(n.get("dstg")), "sqor": int(n.get("sqor")), "method": n.get("symMethod"),
                "links": [index[x] for x in n.all("link")], "sym": [index[x] for x in n.all("sym")], "mir": floats(n.get("mir")),
                # attN = <node>,<part>_<id>_<slot>|<position>|... (1.12) or attN = <node>,<part>_<id>
                "attn": [(v.split(",", 1)[0], index.get("_".join(v.split(",", 1)[1].split("|")[0].split("_")[:2]))) for v in n.all("attN")],
                "srf": next((index.get(v.split(",", 1)[1].split("|")[0]) for v in n.all("srfN")), None), "node": n})
        for p in self.parts:
            p["parent"] = -1
        for i, p in enumerate(self.parts):
            for k in p["links"]:
                self.parts[k]["parent"] = i
        self.top = next(i for i, p in enumerate(self.parts) if p["parent"] < 0)

    def canon(self, i=None, stages=True):
        """the part tree as a string: names, attach nodes and their partners, symmetry, stage data; children in a sorted order"""
        p = self.parts[self.top if i is None else i]
        nodes = sorted("%s>%s" % (n, self.parts[k]["name"] if k is not None else "-") for n, k in p["attn"] if k is not None)
        srf = self.parts[p["srf"]]["name"] if p["srf"] is not None else ""
        extra = "" if not stages else ",istg %d,sidx %d,dstg %d,sqor %d" % (p["istg"], p["sidx"], p["dstg"], p["sqor"])
        return "%s[%d,%d,%s%s]{%s;srf>%s}(%s)" % (p["name"], p["attm"], len(p["sym"]), p["method"], extra, ";".join(nodes), srf,
                                                 ",".join(sorted(self.canon(k, stages) for k in p["links"])))


def craft_steps(g, craft):
    """leaders of the symmetry sets in tree order; positions relative to the craft's root, at the spawn point"""
    root = craft.parts[craft.top]
    inv = conj(root["rot"])
    skip, order, steps = set(), [craft.top], []
    index = {}
    while order:
        i = order.pop(0)
        p = craft.parts[i]
        if i in skip:
            continue
        for s in p["sym"]:
            todo = [s]
            while todo:
                k = todo.pop()
                skip.add(k)
                todo += craft.parts[k]["links"]
        rel = add(SPAWN, rotate(inv, sub(p["pos"], root["pos"])))
        rot = mul(inv, p["rot"])
        index[i] = len(steps)
        if p["parent"] < 0:
            steps.append(["root", p["name"]])
        elif p["attm"] == 1:
            srf = floats(g.parts[p["name"]].get("node_attach"))
            s = g.scale(p["name"])
            hit = add(rel, rotate(rot, [x * s for x in srf[:3]]))
            n = rotate(rot, look_inverse(srf[3:6], [0, 0, 1]))  # EditorLogic.cs:3653: rotation = LookRotation(normal) * LookRotation(orientation)
            steps.append(["surface", p["name"]] + hit + [x / norm(n) for x in n] + [index[p["parent"]], len(p["sym"]) + 1, 1 if p["method"] == "Mirror" else 0])
        else:
            steps.append(["stack", p["name"]] + rel + [0, 0, 0, index[p["parent"]], len(p["sym"]) + 1, 1 if p["method"] == "Mirror" else 0])
        order += p["links"]
    return steps


def write_steps(g, args):
    lines = ["craft\trocket"]
    pos = rocket_poses(g)
    for (part, parent, own, _, sym), p in zip(ROCKET, pos):
        if parent < 0:
            lines.append("root\t" + part)
        else:
            n = [0, 0, -1] if own == "surface" else [0, 0, 0]
            lines.append("\t".join(["surface" if own == "surface" else "stack", part] + [repr(float(x)) for x in p + n] + [str(parent), str(sym), "0"]))
    lines.append("craft\tstock")
    for s in craft_steps(g, Craft(args.craft)):
        lines.append("\t".join(x if isinstance(x, str) else repr(x) for x in s))
    pathlib.Path(args.out).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("%d steps -> %s" % (len(lines) - 2, args.out))


# ---- check ---------------------------------------------------------------------------------------------------------------------------------
F_SHIP, F_ROOT, F_HELD, F_SELECTED, F_DETACHED = 1, 2, 4, 8, 16
F_FIXTURE = 0x100
VIEW = ["state", "mode", "part_count", "root", "selected", "hovered", "held", "possible", "attach_parent", "sym_count", "sym_method", "mass", "mass_dry", "mass_fuel",
        "cost", "cost_dry", "cost_fuel", "undo", "undo_count"]


class Report:
    def __init__(self):
        self.checks, self.failures = 0, []

    def ok(self, cond, what):
        self.checks += 1
        if not cond:
            self.failures.append(what)
        return cond

    def near(self, got, want, tol, what):
        return self.ok(abs(got - want) <= tol, "%s: %.9g, expected %.9g (tolerance %g)" % (what, got, want, tol))

    def near3(self, got, want, tol, what):
        return self.ok(norm(sub(got, want)) <= tol, "%s: %s, expected %s (tolerance %g)" % (what, got, want, tol))


def read_dump(path):
    marks, cur = {}, None
    for line in pathlib.Path(path).read_text(encoding="utf-8").splitlines():
        f = line.split("\t")
        if f[0] == "mark":
            cur = marks[f[1]] = {"parts": [], "stages": [], "icons": [], "extra": []}
        elif f[0] == "view":
            cur["view"] = {k: (v if k == "state" else float(v)) for k, v in zip(VIEW, f[1:])}
        elif f[0] == "camera":
            cur["camera"] = [float(x) for x in f[1:4]]
        elif f[0] == "part":
            cur["parts"].append({"id": int(f[1]), "name": f[2], "parent": int(f[3]), "flags": int(f[4]), "stage": int(f[5]), "mass": float(f[6]), "cost": float(f[7]),
                                 "sym": int(f[8]), "variant": int(f[9]), "pos": [float(x) for x in f[10:13]], "rot": [float(x) for x in f[13:17]]})
        elif f[0] == "stage":
            cur["stages"].append([float(x) for x in f[1:]])
        elif f[0] == "icon":
            cur["icons"].append((int(f[1]), int(f[2]), f[3]))
        else:
            cur["extra"].append(f)
    return marks


def ship(m):
    return [p for p in m["parts"] if p["flags"] & F_SHIP]


def tree_of(m, digits=3):
    """the ship as a string: name, pose, stage, children sorted; the ids differ after an undo"""
    parts = ship(m)

    def text(p):
        q = p["rot"]
        q = [-x for x in q] if next((x for x in reversed(q) if abs(x) > 1e-3), 1) < 0 else q
        kids = sorted(text(c) for c in parts if c["parent"] == p["id"])
        return "%s@%s/%s#%d(%s)" % (p["name"], [round(x, digits) + 0.0 for x in p["pos"]], [round(x, 2) + 0.0 for x in q], p["stage"], ",".join(kids))

    return ",".join(sorted(text(p) for p in parts if not any(p["parent"] == q["id"] for q in parts)))


def has_icon(g, name):  # the parts of the test rocket: Part.hasStagingIcon through their modules' IsStageable
    return any(m in ("ModuleEngines", "ModuleEnginesFX", "ModuleParachute", "ModuleDecouple") for m in g.modules(name))


def stage_numbers(g, names, parents):
    """StageManager.FindStageIndices (:1408) from the cfg's stageOffset / childStageOffset"""
    out = [None] * len(names)

    def walk(i, this, carried):
        p = g.parts[names[i]]
        icon = has_icon(g, names[i])
        this = max(0, this + (int(p.get("stageOffset", "0")) if icon else 0))
        out[i] = this if icon else carried
        carried = out[i] if icon else carried
        this = max(0, this + (int(p.get("childStageOffset", "0")) if icon else 0))
        for k, q in enumerate(parents):
            if q == i:
                walk(k, this, carried)

    walk(parents.index(-1), -1, -1)
    return out


def check_rocket(g, r, m):
    pos = rocket_poses(g)
    parts, view = ship(m), m["view"]
    r.ok(len(parts) == 9 and len(m["parts"]) == 9 and view["part_count"] == 9, "rocket: 9 parts in the ship")
    names = [x[0] for x in ROCKET]
    stages = stage_numbers(g, names, [x[1] for x in ROCKET])
    by_name = {}
    for p in parts:
        by_name.setdefault(p["name"], []).append(p)
    for (name, parent, own, _, sym), want, stage in zip(ROCKET, pos, stages):
        found = by_name.get(name, [])
        if not r.ok(len(found) == sym, "rocket: %d x %s" % (sym, name)):
            continue
        lead = found[0]
        r.near3(lead["pos"], want, 2e-6, "rocket: position of " + name)
        for p in found:
            r.ok(p["parent"] == (by_name[names[parent]][0]["id"] if parent >= 0 else 0), "rocket: parent of " + name)
            r.near(p["mass"], g.dry(name) + g.fuel_mass(name) + (g.kerbal()[0] if parent < 0 else 0.0), 1e-6, "rocket: mass of " + name)
            r.near(p["cost"], float(g.parts[name].get("cost")), 1e-3, "rocket: cost of " + name)
            r.ok(p["stage"] == stage, "rocket: stage of %s is %d, expected %d" % (name, p["stage"], stage))
            r.ok(p["sym"] == sym - 1, "rocket: counterparts of " + name)
        if own == "surface":
            axis = pos[parent]
            radius = norm(sub(want, [axis[0], want[1], axis[2]]))
            ang = []
            for p in found:
                d = sub(p["pos"], [axis[0], want[1], axis[2]])
                r.near(norm(d), radius, 2e-6, "rocket: distance of %s from the axis" % name)
                # the fin's node_attach orientation (1, 0, 0) points at the surface: against its normal
                r.near3(rotate(p["rot"], [1, 0, 0]), [-x / radius for x in d], 1e-6, "rocket: a %s stands on the surface" % name)
                r.near3(rotate(p["rot"], [0, 1, 0]), [0, 1, 0], 1e-6, "rocket: a %s is upright" % name)
                ang.append(math.degrees(math.atan2(d[0], d[2])) % 360)
            ang.sort()
            for a, b in zip(ang, ang[1:] + [ang[0] + 360]):
                r.near(b - a, 360 / sym, 1e-4, "rocket: angle between two of " + name)

    # ShipConstruct.GetShipMass / GetShipCosts with the default crew (one kerbal in the pod, ShipConstruction.ShipManifest)
    everything = [n for n, _, _, _, k in ROCKET for _ in range(k)]
    kerbal_mass, kerbal_cost = g.kerbal()
    dry, fuel = sum(g.dry(n) for n in everything), sum(g.fuel_mass(n) for n in everything)
    r.near(view["mass_dry"], dry, 1e-6, "rocket: dry mass")
    r.near(view["mass_fuel"], fuel, 1e-6, "rocket: fuel mass")
    r.near(view["mass"], dry + fuel + kerbal_mass, 1e-6, "rocket: mass")
    cost = sum(float(g.parts[n].get("cost")) for n in everything)
    fuel_cost = sum(a * g.resources[x][1] for n in everything for x, a, _ in g.full(n))
    r.near(view["cost"], cost + kerbal_cost, 1e-3, "rocket: cost")
    r.near(view["cost_fuel"], fuel_cost, 1e-3, "rocket: cost of the resources")
    r.near(view["cost_dry"], cost - fuel_cost, 1e-3, "rocket: dry cost")
    check_delta_v(g, r, m, dry + fuel + kerbal_mass, "rocket")


def isp(g, name, pressure):
    e = next(m for m in g.parts[name].sub("MODULE") if m.get("name").startswith("ModuleEngines"))
    keys = [[float(x) for x in k.split()] for k in e.sub("atmosphereCurve")[0].all("key")]
    return next(v[1] for v in keys if v[0] == pressure), float(e.get("maxThrust"))


def check_delta_v(g, r, m, mass, what):
    """one engine stage: Tsiolkovsky with the tank's propellant, thrust / weight at Kerbin's surface, burn time from the mass flow"""
    vac, thrust = isp(g, "liquidEngine3.v2", 0.0)
    asl, _ = isp(g, "liquidEngine3.v2", 1.0)
    burnt = g.fuel_mass("fuelTankSmall")
    stage = next((s for s in m["stages"] if s[0] == 2), None)
    if not r.ok(stage is not None and stage[1] == 1, what + ": delta-v of stage 2 is there"):
        return
    _, _, dv_vac, dv_asl, twr_vac, twr_asl, start, end, burn = stage
    r.near(start, mass, 2e-5, what + ": start mass of the engine stage")
    r.near(end, mass - burnt, 2e-5, what + ": end mass of the engine stage")
    r.near(dv_vac, vac * G0 * math.log(mass / (mass - burnt)), 0.5, what + ": vacuum delta-v")
    r.near(dv_asl, asl * G0 * math.log(mass / (mass - burnt)), 0.5, what + ": sea level delta-v")
    r.near(twr_vac, thrust / (mass * KERBIN_G), 1e-3, what + ": vacuum TWR")
    r.near(twr_asl, thrust * asl / vac / (mass * KERBIN_G), 1e-3, what + ": sea level TWR")
    r.near(burn, burnt * vac * G0 / thrust, 0.05, what + ": burn time")
    for s in m["stages"]:
        if s[0] != 2:
            r.ok(s[2] == 0, what + ": no delta-v without an engine in stage %d" % s[0])


def names_of(parts):
    return sorted(p["name"] for p in parts)


def check_edits(g, r, marks):
    rocket = marks["rocket"]
    full = tree_of(rocket)
    r.ok(names_of(ship(marks["undone"])) == ["mk1pod.v2"], "undo: the pod is left")
    for label in ("redone", "engine_back", "copy_deleted", "after_rotation_keys"):
        if r.ok(label in marks, "mark %s missing" % label):
            r.ok(tree_of(marks[label]) == full, "%s: the ship is the built rocket\n    %s\n    %s" % (label, tree_of(marks[label]), full))
            r.near(marks[label]["view"]["mass"], rocket["view"]["mass"], 1e-6, label + ": mass")
            r.near(marks[label]["view"]["cost"], rocket["view"]["cost"], 1e-3, label + ": cost")
    engine_mass, engine_cost = g.dry("liquidEngine3.v2"), float(g.parts["liquidEngine3.v2"].get("cost"))
    for label, flag in (("engine_in_hand", F_HELD), ("engine_loose", F_DETACHED), ("engine_deleted", 0)):
        m = marks[label]
        r.ok(names_of(ship(m)) == names_of(p for p in ship(rocket) if p["name"] != "liquidEngine3.v2"), label + ": the ship without its engine")
        r.near(m["view"]["mass"], rocket["view"]["mass"] - engine_mass, 1e-6, label + ": mass")
        r.near(m["view"]["cost"], rocket["view"]["cost"] - engine_cost, 1e-3, label + ": cost")
        others = [p for p in m["parts"] if not p["flags"] & F_SHIP]
        r.ok([p["name"] for p in others] == (["liquidEngine3.v2"] if flag else []) and all(p["flags"] & flag for p in others), label + ": the engine's own state")
    m = marks["copy_in_hand"]
    copy = [p for p in m["parts"] if p["flags"] & F_HELD]
    r.ok(tree_of(m) == full, "copy: the ship keeps its parts")
    r.ok(names_of(copy) == ["basicFin"] * 4 + ["fuelTankSmall", "liquidEngine3.v2"], "copy: the tank with its engine and fins: %s" % names_of(copy))
    tank = next((p for p in copy if p["name"] == "fuelTankSmall"), None)
    if r.ok(tank is not None and tank["parent"] == 0, "copy: led by the tank"):
        base = next(p for p in ship(rocket) if p["name"] == "fuelTankSmall")
        for p in copy:
            if p is not tank:
                rel = rotate(conj(tank["rot"]), sub(p["pos"], tank["pos"]))
                r.ok(p["parent"] == tank["id"] and any(norm(sub(rel, rotate(conj(base["rot"]), sub(q["pos"], base["pos"])))) < 2e-5 for q in ship(rocket) if q["name"] == p["name"]),
                     "copy: %s sits where the original does" % p["name"])

    # the rotation keys (EditorLogicBase.cs:75): +-90 degrees, +-5 with shift, about the building's axes; space resets
    q = [0.0, 0.0, 0.0, 1.0]
    turns = [("rot:start", None, 0), ("rot:pitchUp", [1, 0, 0], -90), ("rot:pitchDown", [1, 0, 0], 5), ("rot:yawLeft", [0, 0, 1], 90), ("rot:yawRight", [0, 0, 1], -5),
             ("rot:rollLeft", [0, 1, 0], 90), ("rot:rollRight", [0, 1, 0], -5), ("rot:reset", None, 0)]
    for label, axis, deg in turns:
        if axis is None:
            q = [0.0, 0.0, 0.0, 1.0]
        else:
            h = math.radians(deg) / 2
            q = mul([x * math.sin(h) for x in axis] + [math.cos(h)], q)
        held = [p for p in marks[label]["parts"] if p["flags"] & F_HELD]
        if r.ok(len(held) == 1, label + ": one part in the hand"):
            r.near(angle(held[0]["rot"], q), 0.0, 0.05, label + ": angle to the expected rotation")
            # EditorLogic.dragOverPlane (EditorLogic.cs:2656): where the mouse ray meets the upright plane through the last grabbed point (the tank's
            # axis: x = z = 0) that faces the camera's side
            cam = marks[label]["camera"]
            ray, n = sub([4.0, 14.0, 0.0], cam), [-cam[0], 0.0, -cam[2]]
            t = (n[0] * n[0] + n[2] * n[2]) / (ray[0] * n[0] + ray[2] * n[2])
            r.near3(held[0]["pos"], [c + t * d for c, d in zip(cam, ray)], 1e-4, label + ": the part stays under the mouse")


def check(g, args):
    r, marks = Report(), read_dump(args.dump)
    check_rocket(g, r, marks["rocket"])
    check_edits(g, r, marks)
    for f in r.failures:
        print("FAIL " + f)
    print("%d checks, %d failures, %d states" % (r.checks, len(r.failures), len(marks)))
    return 1 if r.failures else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["steps", "check"])
    ap.add_argument("--mirror", required=True)
    ap.add_argument("--craft", required=True)
    ap.add_argument("--out")
    ap.add_argument("--dump")
    ap.add_argument("--saves")
    args = ap.parse_args()
    g = Game(args.mirror)
    if args.mode == "steps":
        write_steps(g, args)
        return 0
    return check(g, args)


if __name__ == "__main__":
    sys.exit(main())
