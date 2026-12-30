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
            if "zDeprecated" in f.parts:  # UrlDir.cs:627
                continue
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
                    self.words[k] = re.sub(r"\\u([0-9a-fA-F]{4})", lambda m: chr(int(m.group(1), 16)), v)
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
        seats = int(p.get("CrewCapacity", "0")) if p.get("applyKerbalMassModification", "true").lower() == "true" else 0  # PartLoader.cs:1282
        return float(p.get("mass", "0")) - seats * (self.command_seat if "ModuleCommand" in self.modules(name) else self.seat)

    def modules_mass(self, name):
        """IPartMassModifier of the stock prefabs: only ModulePartFirework (ModulePartFirework.cs:769) returns the part's mass plus its shells"""
        for m in self.parts[name].sub("MODULE"):
            if m.get("name") == "ModulePartFirework":
                return self.dry(name) + float(m.get("fireworkShots", "32")) * float(m.get("shellMass", "0")) * 0.001
        return 0.0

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
                "srf": next((index.get(v.split(",")[1].split("|")[0]) for v in n.all("srfN")), None), "node": n})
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
            steps.append(["surface", p["name"]] + hit + [x / norm(n) for x in n] + [index[p["parent"]], len(p["sym"]) + 1, 1 if p["method"] == "Mirror" else 0,
                                                                             snapped(p, craft.parts[p["parent"]], rotate(root["rot"], n))])
        else:
            steps.append(["stack", p["name"]] + rel + [0, 0, 0, index[p["parent"]], len(p["sym"]) + 1, 1 if p["method"] == "Mirror" else 0, 0])
        # the parts on the sides first: the box that stands in for a stack neighbour's colliders could cover the place
        order += sorted(p["links"], key=lambda k: craft.parts[k]["attm"] != 1)
    return steps


def snapped(p, parent, normal):
    """the author had angle snap on (EditorLogic.cs:3655): the part sits at a multiple of 15 degrees around its parent, and the horizontal part of its
    normal points exactly outwards"""
    inv = conj(parent["rot"])
    d, n = rotate(inv, sub(p["pos"], parent["pos"])), rotate(inv, normal)
    if math.hypot(d[0], d[2]) < 1e-3 or math.hypot(n[0], n[2]) < 1e-3:
        return 0
    at, out = math.degrees(math.atan2(d[0], d[2])), math.degrees(math.atan2(n[0], n[2]))
    return int(abs((at + 7.5) % 15 - 7.5) < 0.05 and abs((at - out + 180) % 360 - 180) < 0.05)


def write_steps(g, args):
    lines = ["craft\trocket"]
    pos = rocket_poses(g)
    for (part, parent, own, _, sym), p in zip(ROCKET, pos):
        if parent < 0:
            lines.append("root\t" + part)
        else:
            n = [0, 0, -1] if own == "surface" else [0, 0, 0]
            lines.append("\t".join(["surface" if own == "surface" else "stack", part] + [repr(float(x)) for x in p + n] + [str(parent), str(sym), "0", "0"]))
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


def check_delta_v(g, r, m, mass, what, limit=1.0):
    """one engine stage: Tsiolkovsky with the tank's propellant, thrust / weight at Kerbin's surface, burn time from the mass flow; `limit`: the thrust limiter"""
    vac, thrust = isp(g, "liquidEngine3.v2", 0.0)
    thrust *= limit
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


def close_ships(r, got, want, move, turn, what):
    """every part of `want` has its partner in `got` (same name) at move(part) with the rotation turn(part); returns the pairs"""
    pairs, free = [], list(ship(got))
    for p in ship(want):
        target = move(p)
        q = min((x for x in free if x["name"] == p["name"]), key=lambda x: norm(sub(x["pos"], target)), default=None)
        if not r.ok(q is not None, "%s: %s is missing" % (what, p["name"])):
            continue
        free.remove(q)
        r.near3(q["pos"], target, 1e-5, "%s: position of %s" % (what, p["name"]))
        if turn is not None:
            r.near(angle(q["rot"], turn(p)), 0.0, 0.05, "%s: rotation of %s" % (what, p["name"]))
        pairs.append((p, q))
    r.ok(not free, what + ": parts too many")
    return pairs


def check_tools(g, r, marks):
    """offset, rotate and root tool; the C program drags the handles by the distance / angle given here"""
    rocket = marks["rocket"]
    for label in ("offset_undone", "rotate_undone", "reroot_undone"):
        r.ok(tree_of(marks[label]) == tree_of(rocket), label + ": the ship is the built rocket")

    def shifted(dx, dy):  # the engine by dx along x, the fins (all four: symmetry) by dy along y
        return lambda p: add(p["pos"], {"liquidEngine3.v2": [dx, 0, 0], "basicFin": [0, dy, 0]}.get(p["name"], [0, 0, 0]))

    same = lambda p: p["rot"]
    close_ships(r, marks["offset_engine"], rocket, shifted(0.25, 0.0), same, "offset engine")
    close_ships(r, marks["offset_fins"], rocket, shifted(0.25, 0.2), same, "offset fins")
    # 33 degrees with angle snap: steps of 15 (GameSettings.VAB_ANGLE_SNAP... EditorLogic.srfAttachAngleSnap), about each fin's own x axis
    for old, new in close_ships(r, marks["rotate_fins"], rocket, lambda p: p["pos"], None, "rotate fins"):
        rel = mul(conj(old["rot"]), new["rot"])
        rel = [-x for x in rel] if rel[3] < 0 else rel
        h = math.radians(15.0) if old["name"] == "basicFin" else 0.0
        r.near3(rel[:3], [math.sin(h), 0.0, 0.0], 1e-5, "rotate fins: turn of %s" % old["name"])

    # the tank becomes the root (EditorReRootUtil): its former parents hang below it, nothing moves inside the ship
    base = next(p for p in ship(rocket) if p["name"] == "fuelTankSmall")
    for label in ("reroot_in_hand", "reroot"):
        m = marks[label]
        parts = {p["id"]: p for p in m["parts"]}
        tank = next(p for p in m["parts"] if p["name"] == "fuelTankSmall")
        parents = sorted((p["name"], parts[p["parent"]]["name"] if p["parent"] in parts else "") for p in m["parts"])
        r.ok(parents == sorted([("fuelTankSmall", ""), ("Decoupler.1", "fuelTankSmall"), ("mk1pod.v2", "Decoupler.1"), ("parachuteSingle", "mk1pod.v2"),
                                ("liquidEngine3.v2", "fuelTankSmall")] + [("basicFin", "fuelTankSmall")] * 4), "%s: the tree hangs at the tank: %s" % (label, parents))
        for p in m["parts"]:
            r.ok(any(q["name"] == p["name"] and norm(sub(sub(p["pos"], tank["pos"]), sub(q["pos"], base["pos"]))) < 2e-5 for q in ship(rocket)),
                 "%s: %s keeps its place in the ship" % (label, p["name"]))
        # grabbed 0.3 above the tank's origin, let go with the mouse on (origin + (1, 0, 1)): EditorLogic.selPartGrabOffset
        r.near3(tank["pos"], add(base["pos"], [1.0, -0.3, 1.0]), 1e-4, label + ": the ship hangs at the mouse")
        r.near(m["view"]["mass"], rocket["view"]["mass"], 1e-6, label + ": mass")


def check_stages(g, r, marks):
    rocket, added = marks["rocket"], marks["stage_added"]
    old = {p["name"]: p["stage"] for p in ship(rocket)}
    # StageGroup.AddStageAfter on stage 0: everything in later stages moves down by one, a new empty stage 1
    r.ok(all(p["stage"] == old[p["name"]] + (1 if old[p["name"]] >= 1 else 0) for p in ship(added)), "stage added: later parts move by one")
    r.ok(len(added["stages"]) == len(rocket["stages"]) + 1 and not [i for i in added["icons"] if i[0] == 1], "stage added: stage 1 is there and empty")
    # the parachute into the empty stage: its former stage is empty then and goes (StageIcon.cs:636 SortIcons), so the numbers are the old ones
    for label in ("stage_moved", "stage_restored"):
        r.ok(tree_of(marks[label]) == tree_of(rocket) and len(marks[label]["stages"]) == len(rocket["stages"]), label + ": the numbers of the built rocket")


def check_part_window(g, r, marks):
    """PartModule.ToggleStaging (PartModule.cs:303), Part.UpdateStageability (Part.cs:7777): without its icon the decoupler and the tank below it carry the
    pod's number (-1) and the stage goes; switched on again the icon with the number -1 is put into stage 0 (StageManager.cs:426 clamps it), not into its old stage"""
    rocket = marks["rocket"]
    chute, engine, decoupler = (0, "PARACHUTES"), "LIQUID_ENGINE", "DECOUPLER_VERT"
    for label, want in (("staging_off", [chute, (1, engine)]), ("staging_on", [(0, decoupler), chute, (1, engine)])):
        m = marks[label]
        r.ok(sorted((i[0], i[2]) for i in m["icons"]) == sorted(want) and len(m["stages"]) == 2, "%s: the staging stack is %s" % (label, m["icons"]))
    stage = {p["name"]: p["stage"] for p in ship(marks["staging_off"])}
    r.ok(stage["Decoupler.1"] == -1 and stage["fuelTankSmall"] == -1, "staging off: the decoupler carries its parent's number: %s" % stage)
    r.ok(tree_of(marks["staging_restored"]) == tree_of(rocket), "staging restored: the numbers of the built rocket")
    # the thrust limiter: half the thrust and twice the burn time, the same delta-v
    check_delta_v(g, r, marks["limited"], rocket["view"]["mass"], "thrust limiter at 50 %", 0.5)
    check_delta_v(g, r, marks["unlimited"], rocket["view"]["mass"], "thrust limiter back at 100 %")


def check_snap_mirror(g, r, m):
    """clicked 38 degrees around the booster: angle snap gives 45 (EditorLogic.cs:3655, steps of 15), the mirror partner is its image in the plane x = 0"""
    parts = ship(m)
    fins = [p for p in parts if p["name"] == "basicFin"]
    booster = next(p for p in parts if p["name"] == "solidBooster.sm.v2")
    if not r.ok(len(parts) == 4 and len(fins) == 2 and all(p["sym"] == 1 and p["parent"] == booster["id"] for p in fins), "snap: a pod, a booster, two fins"):
        return
    bearing = []
    for p in fins:
        d = rotate(conj(booster["rot"]), sub(p["pos"], booster["pos"]))
        bearing.append(math.degrees(math.atan2(d[0], d[2])))
        r.ok(0.55 < math.hypot(d[0], d[2]) < 0.70, "snap: a fin stands on the booster's side (radius 0.625 m): %s" % d)
        inward = rotate(conj(booster["rot"]), rotate(p["rot"], [1, 0, 0]))
        n = [-math.sin(math.radians(bearing[-1])), 0.0, -math.cos(math.radians(bearing[-1]))]
        r.near3(inward, n, 1e-3, "snap: a fin points to the axis")
    a = min(bearing, key=lambda b: abs(b - 45.0))
    r.near(a, 45.0, 1e-3, "snap: 38 degrees become 45")
    b = next(x for x in bearing if x is not a)
    one, two = (fins if bearing[0] is a else fins[::-1])
    r.near3(two["pos"], [-one["pos"][0], one["pos"][1], one["pos"][2]], 2e-5, "mirror: the partner's place (bearing %.3f)" % b)


KERBALS = [("Jebediah Kerman", "Pilot"), ("Bill Kerman", "Engineer"), ("Bob Kerman", "Scientist"), ("Valentina Kerman", "Pilot")]  # KerbalRoster.cs: the four of a new game


def check_crew(g, r, marks):
    rocket = marks["rocket"]["view"]
    mass, cost = g.kerbal()
    for label, who in (("crew_default", KERBALS[0]), ("crew_cleared", ("", "")), ("crew_valentina", KERBALS[3]), ("crew_reset", KERBALS[0]), ("reverted", KERBALS[0])):
        m = marks[label]
        seats = [x for x in m["extra"] if x[0] == "seat"]
        r.ok([(x[1], x[2], x[3], x[4]) for x in seats] == [("mk1pod.v2", "0") + who], "%s: seats %s" % (label, seats))
        r.ok([(x[1], x[2]) for x in m["extra"] if x[0] == "available"] == [k for k in KERBALS if k[0] != who[0]], label + ": available kerbals")
        gone = 0.0 if who[0] else 1.0
        r.near(m["view"]["mass"], rocket["mass"] - gone * mass, 1e-6, label + ": mass")
        r.near(m["view"]["cost"], rocket["cost"] - gone * cost, 1e-3, label + ": cost")

    # EngineersReport: MonoPropellant in the pod and nothing that uses it (ResourceContainersReachable.cs:23, not a stack resource; notice 0); without a
    # crew also MissingCrew (notice 0, the pod) and NoControlSources (critical 2, no parts). Every other stock test passes on this rocket.
    mono = ("ResourceContainersReachable", "0", "mk1pod.v2")
    for label, want in (("crew_reset", [mono]), ("crew_cleared", [mono, ("MissingCrew", "0", "mk1pod.v2"), ("NoControlSources", "2", "")])):
        got = sorted(tuple(x[1:4]) for x in marks[label]["extra"] if x[0] == "concern")
        r.ok(got == sorted(want), "%s: engineer's report %s, expected %s" % (label, got, sorted(want)))


# ---- the part list -----------------------------------------------------------------------------------------------------------------------
FUNCTION = [("Pods", "Pods"), ("Fuel Tanks", "FuelTank"), ("Engines", "Engine"), ("Command and Control", "Control"), ("Structural", "Structural"),
            ("Coupling", "Coupling"), ("Payload", "Payload"), ("Aerodynamics", "Aero"), ("Ground", "Ground"), ("Thermal", "Thermal"), ("Electrical", "Electrical"),
            ("Communication", "Communication"), ("Science", "Science"), ("Cargo", "Cargo"), ("Utility", "Utility")]  # PartCategorizer.cs:904-942
ENGINES = ("ModuleEngines", "ModuleEnginesFX")


def split_terms(text):  # BasePartCategorizer.cs:246
    return [x for x in re.split(r"[ |;,\-]", text.strip().lower()) if x]


def term_matches(term, tag):  # BasePartCategorizer.cs:166 TagMatchType, :207
    kind, bare = tag[0], tag[1:]
    rules = {"?": lambda: term == bare, "[": lambda: term.startswith(bare), "]": lambda: term.endswith(bare), "{": lambda: bare.startswith(term),
             "}": lambda: bare.endswith(term), "(": lambda: term.startswith(bare) or bare.startswith(term), ")": lambda: term.endswith(bare) or bare.endswith(term),
             "<": lambda: bare in term, ">": lambda: term in bare}
    return rules[kind]() if kind in rules else (tag in term or term in tag)


def tags_of(g, name):  # PartLoader.cs:960, BasePartCategorizer.cs:311
    p = g.parts[name]
    words = lambda tag: g.text("#autoLOC_" + tag).split(" ")
    out = split_terms(g.text(p.get("tags", "")))
    out += [("(" if len(w) > 3 else "?") + w for w in split_terms(g.text(p.get("title", "")))]
    out += ["?" + w for w in split_terms(g.text(p.get("manufacturer", "")) + " " + p.get("category", ""))]
    profiles = [x.strip() for x in p.get("bulkheadProfiles", "").split(",") if x.strip()]
    sizes = {"size0": "8003192", "size1": "8003193", "size1p5": "8003194", "size2": "8003195", "size3": "8003196", "size4": "8003197"}
    for x in profiles:
        if x in sizes:
            out += words(sizes[x])
        elif x == "srf":
            out += words("8003198") + (words("8003202") if len(profiles) == 1 else [])
    if p.get("fuelCrossFeed", "True").lower() == "true":
        out += words("8003199")
    if p.get("vesselType", "Debris") != "Debris":
        out += words("8003200") if int(p.get("CrewCapacity", "0")) > 0 else words("8003201")
    if "ModuleCargoPart" in g.modules(name):
        out += words("8003411")
    return [w for w in split_terms(" ".join(out)) if w]


def matches_search(g, name, terms):  # BasePartCategorizer.cs:251
    if g.parts[name].get("category") == "none":
        return False
    tags = tags_of(g, name)
    return all(any(len(t) >= min(len(term), 3) and term_matches(term, t) for t in tags) for term in terms)


def check_part_list(g, r, m):
    rows = m["extra"]
    info = {x[1]: x for x in rows if x[0] == "info"}
    # EditorLogic.cs:484 (Unresearcheable), PartLoader.cs: parts of the cfg files with a model; the kerbals and the flag come from code / other nodes
    listed = [n for n in g.parts if n in info]
    prebuilt = [n for n in g.parts if "Prebuilt" in g.url[n].parts]  # the kerbals and the flag: their list entries are in the PartLoader prefab
    r.ok(len(listed) > 300, "part list: %d parts" % len(listed))
    hidden = sorted(n for n in g.parts if n not in info)
    want = sorted(n for n in g.parts if n in prebuilt or g.parts[n].get("TechRequired") == "Unresearcheable" or g.parts[n].get("category") == "none")
    r.ok(hidden == want, "part list: hidden parts, difference %s" % sorted(set(hidden) ^ set(want)))
    by_function = {x[3]: x for x in rows if x[0] == "category" and x[1] == "0"}
    r.ok([x[3] for x in rows if x[0] == "category" and x[1] == "0"] == [t for t, _ in FUNCTION], "part list: the function categories in their order")
    for title, key in FUNCTION:
        def member(n):  # PartCategorizer.cs:732-762
            c = g.parts[n].get("category")
            engine = any(x in ENGINES for x in g.modules(n))
            return c == key or (c == "Propulsion" and (key == "Engine" and engine or key == "FuelTank" and not engine))
        got = [n for n in by_function[title][5].split(",") if n]
        want = sorted(n for n in listed if member(n))
        r.ok(sorted(got) == want, "part list: %s, difference %s" % (title, sorted(set(got) ^ set(want))))
        r.ok(int(by_function[title][4]) == len(got), "part list: the count of " + title)
    for n in listed:
        p, x = g.parts[n], info[n]
        r.ok(x[2] == g.text(p.get("title")), "part list: title of %s: %s" % (n, x[2]))
        r.near(float(x[3]), float(p.get("cost", "0")), 1e-3 + 1e-6 * float(p.get("cost", "0")), "part list: cost of " + n)
        dry = g.dry(n) + g.modules_mass(n)  # PartListTooltip.cs:276
        r.near(float(x[5]), dry, 1e-6 + 1e-6 * dry, "part list: dry mass of " + n)
        r.near(float(x[4]), dry + g.fuel_mass(n), 1e-5 + 1e-6 * g.fuel_mass(n), "part list: mass of " + n)
        r.ok(int(x[6]) == int(p.get("CrewCapacity", "0")), "part list: seats of " + n)
        r.ok(x[7] == p.get("TechRequired", ""), "part list: technology of " + n)
        res = sorted((a.split(":")[0], float(a.split(":")[1])) for a in x[8].split(",") if a)
        r.ok(res == sorted((a, b) for a, b, _ in g.full(n)), "part list: resources of %s: %s" % (n, res))
    for x in rows:
        if x[0] == "search":
            got = sorted(n for n in x[2].split(",") if n in g.parts)
            want = sorted(n for n in listed if matches_search(g, n, split_terms(x[1])))
            r.ok(got == want, "part list: search '%s', difference %s" % (x[1], sorted(set(got) ^ set(want))))
        elif x[0] == "sorted":  # EditorPartList.cs:142 SortingCallback; 0 name, 1 mass, 2 cost
            names = [n for n in x[2].split(",") if n in g.parts]
            r.ok(sorted(names) == sorted(listed), "part list: every part in the sorted list %s" % x[1])
            if x[1] in "12":
                values = [round(g.dry(n), 6) if x[1] == "1" else float(info[n][3]) for n in names]  # partPrefab.mass, without the modules'
                r.ok(all(a <= b for a, b in zip(values, values[1:])), "part list: ascending order of list " + x[1])


# ---- files and flight --------------------------------------------------------------------------------------------------------------------
def check_ship_sums(g, r, m, what, crew):
    names = [p["name"] for p in ship(m)]
    mass, cost = g.kerbal()
    r.near(m["view"]["mass"], sum(g.dry(n) + g.fuel_mass(n) for n in names) + crew * mass, 1e-6, what + ": mass")
    r.near(m["view"]["cost"], sum(float(g.parts[n].get("cost")) for n in names) + crew * cost, 1e-3, what + ": cost")


def check_rocket_file(g, r, path):
    c = Craft(path)
    h = c.root
    r.ok(h.get("ship") == "Gate Rocket" and h.get("description") == "built with the mouse" and h.get("type") == "VAB", "craft file: name, description, type")
    r.ok(len(c.parts) == 9, "craft file: 9 parts")
    names, parents = [x[0] for x in ROCKET], [x[1] for x in ROCKET]
    stages, pos = stage_numbers(g, names, parents), rocket_poses(g)

    def text(i):  # what Craft.canon must give, from the list ROCKET
        name, parent, own, other, sym = ROCKET[i]
        nodes = [] if parent < 0 or own == "surface" else ["%s>%s" % (own, names[parent])]
        nodes += ["%s>%s" % (o, n) for n, q, w, o, _ in ROCKET if q == i and w != "surface"]
        icon = has_icon(g, name)  # stage data: the number, its place in the stage, the original stage (Part.cs: originalStage = inverseStage when placed)
        extra = ",istg %d,sidx %d,sqor %d" % (stages[i], 0 if icon else -1, stages[i] if icon else -1)
        kids = [text(k) for k, q in enumerate(parents) if q == i for _ in range(ROCKET[k][4])]
        return "%s[%d,%d%s]{%s;srf>%s}(%s)" % (name, 1 if own == "surface" else 0, sym - 1, extra, ";".join(sorted(nodes)), names[parent] if own == "surface" else "",
                                             ",".join(sorted(kids)))

    got = re.sub(r",dstg -?\d+", "", re.sub(r"\[(\d+),(\d+),(?:Radial|Mirror)", r"[\1,\2", c.canon()))
    r.ok(got == text(0), "craft file: the tree\n    %s\n    %s" % (got, text(0)))
    for i, (name, *_ ) in enumerate(ROCKET):
        r.ok(any(p["name"] == name and norm(sub(p["pos"], pos[i])) < 2e-6 for p in c.parts), "craft file: position of " + name)
    r.ok(len({p["node"].get("part") for p in c.parts}) == 9, "craft file: every part has its own id")


def check_flight(g, r, marks, saves):
    names = sorted(n for n, _, _, _, k in ROCKET for _ in range(k))
    sfs = parse_cfg(saves / "launched.sfs").sub("GAME")[0]
    # the craft: without the asteroids and comets ScenarioDiscoverableObjects adds (ScenarioDiscoverableObjects.cs:183)
    v = [x for x in sfs.sub("FLIGHTSTATE")[0].sub("VESSEL") if x.get("type") != "SpaceObject"]
    if r.ok(len(v) == 1, "flight: one vessel in the save"):
        v = v[0]
        r.ok(v.get("name") == "Gate Rocket" and v.get("sit") == "PRELAUNCH" and v.get("landedAt") in ("LaunchPad", "KSC_LaunchPad_Platform"),
             "flight: %s %s at %s" % (v.get("name"), v.get("sit"), v.get("landedAt")))
        parts = v.sub("PART")
        r.ok(sorted(p.get("name") for p in parts) == names, "flight: the parts of the rocket")
        r.ok([p.get("name") for p in parts for _ in p.all("crew")] == ["mk1pod.v2"] and parts[0].get("crew") == "Jebediah Kerman", "flight: Jebediah in the pod")
        for p in parts:
            r.near(float(p.get("mass")), g.dry(p.get("name")) + (g.kerbal()[0] if p.all("crew") else 0.0), 1e-5, "flight: mass of " + p.get("name"))
    flight = {k: next(x for x in m["extra"] if x[0] == "flight") for k, m in marks.items() if any(x[0] == "flight" for x in m["extra"])}
    # name, parts, situation (Vessel.Situations: 4 PRELAUNCH), current stage (StageManager.CurrentStage: the count before the first), vessels
    stages = len(marks["rocket"]["stages"])
    for label, want in (("pad", ("Gate Rocket", 9, stages, 1)), ("engine_on", ("Gate Rocket", 9, stages - 1, 1)), ("burning", ("Gate Rocket", 9, stages - 1, 1)),
                        ("decoupled", ("Gate Rocket", 2, stages - 2, 2)), ("runway", ("Jumping Flea", 8, 2, 1))):
        x = flight[label]
        r.ok((x[1], int(x[2]), int(x[4]), int(x[5])) == want, "flight %s: %s, expected %s" % (label, x, want))
    r.ok(flight["pad"][3] == "4" and flight["runway"][3] == "4", "flight: both start as PRELAUNCH")
    # the engine burns its mass flow (ModuleEngines.cs: maxFuelFlow = maxThrust / (isp(0) * g)) from the tick after the key to the save
    burnt = parse_cfg(saves / "burning.sfs").sub("GAME")[0].sub("FLIGHTSTATE")[0].sub("VESSEL")[0]
    tank = next(p for p in burnt.sub("PART") if p.get("name") == "fuelTankSmall")
    left = {x.get("name"): float(x.get("amount")) for x in tank.sub("RESOURCE")}
    used = {n: a - left[n] for n, a, _ in g.full("fuelTankSmall")}
    vac, thrust = isp(g, "liquidEngine3.v2", 0.0)
    flow = thrust / (vac * G0)
    dt = float(flight["burning"][7]) - float(flight["engine_on"][7])
    got = sum(used[n] * g.resources[n][0] for n in used)
    r.near(used["LiquidFuel"] / used["Oxidizer"], 0.9 / 1.1, 1e-5, "flight: mixture")
    r.near(got, flow * (dt + 0.05), flow * 0.05, "flight: propellant burnt in %.2f s" % dt)


def check_stock(g, r, marks, args, saves):
    stock, own = Craft(args.craft), Craft(saves / "Ships/VAB/Gate Stock.craft")
    r.ok(own.canon() == stock.canon(), "stock craft: the tree with its nodes, symmetry and stages\n    %s\n    %s" % (own.canon(), stock.canon()))
    ra, rb = own.parts[own.top], stock.parts[stock.top]
    free = list(own.parts)
    for p in stock.parts:
        rel = rotate(conj(rb["rot"]), sub(p["pos"], rb["pos"]))
        q = min((x for x in free if x["name"] == p["name"]), key=lambda x: norm(sub(rotate(conj(ra["rot"]), sub(x["pos"], ra["pos"])), rel)))
        free.remove(q)
        got = rotate(conj(ra["rot"]), sub(q["pos"], ra["pos"]))
        if p["name"] == "GooExperiment":
            continue  # they sit on the pod, whose model is not in the repository: the box of its drag cube is picked instead of the hull
        r.near3(got, rel, 0.003, "stock craft: position of " + p["name"])
        r.near(angle(mul(conj(ra["rot"]), q["rot"]), mul(conj(rb["rot"]), p["rot"])), 0.0, 0.2, "stock craft: rotation of " + p["name"])
    check_ship_sums(g, r, marks["stock"], "stock craft", 1)
    # the file itself, loaded in the other building
    m = marks["sph"]
    r.ok(names_of(ship(m)) == sorted(p["name"] for p in stock.parts), "stock file: its parts")
    for p, q in zip(stock.parts, ship(m)):
        r.ok(p["name"] == q["name"] and p["istg"] == q["stage"], "stock file: name and stage of " + p["name"])
        r.near3(sub(q["pos"], ship(m)[stock.top]["pos"]), sub(p["pos"], rb["pos"]), 1e-5, "stock file: position of " + p["name"])
        r.near(angle(q["rot"], p["rot"]), 0.0, 0.05, "stock file: rotation of " + p["name"])
    check_ship_sums(g, r, m, "stock file", 1)
    vac, _ = isp(g, "solidBooster.sm.v2", 0.0)
    asl, _ = isp(g, "solidBooster.sm.v2", 1.0)
    full = m["view"]["mass"]
    burnt = g.fuel_mass("solidBooster.sm.v2")
    stage = next(s for s in m["stages"] if s[0] == 1)
    r.near(stage[2], vac * G0 * math.log(full / (full - burnt)), 0.5, "stock file: vacuum delta-v")
    r.near(stage[3], asl * G0 * math.log(full / (full - burnt)), 0.5, "stock file: sea level delta-v")
    # the size that the game wrote for this craft (Renderer.bounds of the meshes; here the boxes of PartDatabase.cfg, 4 digits)
    again = parse_cfg(saves / "Ships/SPH/Auto-Saved Ship.craft").get("size")
    r.near3(floats(again), floats(stock.root.get("size")), 1e-3, "stock file: size of the craft")
    r.near3(floats(own.root.get("size"))[1:2] + [0, 0], floats(stock.root.get("size"))[1:2] + [0, 0], 1e-3, "stock craft: height of the craft")


def check_events(r, m):
    """one request, switch, load and GUI per scene (SceneFlow); 2 main menu, 5 space centre, 6 editor, 7 flight"""
    route = [2, 6, 7, 6, 5, 6, 7, 2]
    want = " ".join("request:%d switch:%d>%d loaded:%d gui:%d" % (b, a, b, b, b) for a, b in zip(route, route[1:]))
    got = next(x for x in m["extra"] if x[0] == "events")[1].strip()
    r.ok(got == want, "scenes: %s\n    expected %s" % (got, want))


def check(g, args):
    r, marks = Report(), read_dump(args.dump)
    check_rocket(g, r, marks["rocket"])
    check_edits(g, r, marks)
    check_tools(g, r, marks)
    check_stages(g, r, marks)
    check_part_window(g, r, marks)
    check_crew(g, r, marks)
    check_snap_mirror(g, r, marks["snap_mirror"])
    check_part_list(g, r, marks["part_list"])
    saves = pathlib.Path(args.saves)
    r.ok(tree_of(marks["loaded"]) == tree_of(marks["rocket"]), "loaded: the file gives the built rocket")
    r.ok(tree_of(marks["reverted"]) == tree_of(marks["rocket"]), "reverted: the editor has the rocket again")
    r.near(marks["loaded"]["view"]["mass"], marks["rocket"]["view"]["mass"], 1e-6, "loaded: mass")
    check_delta_v(g, r, marks["loaded"], marks["rocket"]["view"]["mass"], "loaded")
    check_rocket_file(g, r, saves / "Ships/VAB/Gate Rocket.craft")
    check_flight(g, r, marks, saves)
    check_stock(g, r, marks, args, saves)
    check_events(r, marks["events"])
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
