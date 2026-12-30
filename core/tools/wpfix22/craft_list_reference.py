"""WP-FIX-22: independent reference for the craft lists, written from the craft files, the part .cfg files and the C#; nothing of kspcore.

  plan   --mirror DIR --ships DIR --out DIR     the stock preset ships, the synthetic unknown-part craft and the launch set (plan.tsv)
  check  --mirror DIR --ships DIR --dump FILE [--locked FILE]   compares what capi_craft_list saw with the reference and prints the table

Rules taken from decompiled/KSP-Decompiled/Assembly-CSharp:
- part and resource values: PART { name cost mass RESOURCE } (PartLoader.cs: '_' in a name is '.'; zDeprecated is skipped, UrlDir.cs:627)
- a part of the craft: ShipConstruction.cs:1238-1289 GetPartCostsAndMass (cost + modCost - maxAmount*unitCost + amount*unitCost; mass + modMass +
  amount*density); a part cheaper than its resources costs what they cost (ShipConstruction.cs:1292)
- part count, stages (highest istg + 1), size: ShipTemplate.cs:56-200
- old part names: SaveUpgradePipeline/<script>.cs (pName -> replacementPartName), resolved by PartLoader.cs:384
"""
import argparse
import os
import re
import struct
import sys

# SaveUpgradePipeline/v1120_*.cs and v170_*.cs, the names the craft files of harness/inputs/Ships use
REPLACED = {
    "decoupler1-2": "Decoupler.2",                   # v170_stackDecoupler1_2.cs
    "fuelTank1-2": "Rockomax32.BW",                  # v170_fuelTank1_2.cs
    "fuelTank4-2": "Rockomax8BW",                    # v170_fuelTank4_2.cs
    "liquidEngine2-2": "liquidEngine2-2.v2",         # v1120_liquidEngine2_2.cs
    "RCSBlock": "RCSBlock.v2",                       # v1120_RCSBlock.cs
    "engineLargeSkipper": "engineLargeSkipper.v2",   # v1120_engineLargeSkipper.cs
    "fuelTank3-2": "Rockomax64.BW",                  # v170_fuelTank3_2.cs
    "liquidEngine1-2": "liquidEngineMainsail.v2",    # v1120_liquidEngine1_2.cs
    "microEngine": "microEngine.v2",                 # v1120_microEngine.cs
    "probeCoreOcto": "probeCoreOcto.v2",             # v1120_probeCoreOcto.cs
    "probeCoreOcto2": "probeCoreOcto2.v2",           # v1120_probeCoreOcto2.cs
    "radialEngineMini": "radialEngineMini.v2",       # v1120_radialEngineMini.cs
    "rocketNoseCone": "rocketNoseCone.v2",           # v1120_rocketNoseCone.cs
    "stackDecouplerMini": "Decoupler.0",             # v170_stackDecouplerMini.cs
    "toroidalFuelTank": "externalTankToroid",        # v170_toroidalFuelTank.cs
}
UNKNOWN = "wpfix22NoSuchPart"
# part modules of mods the preset folder's crafts carry: no such class in Assembly-CSharp (CraftProfileInfo.cs:122-126)
MOD_MODULE = re.compile(r"^(FAR\w*|GeometryPartModule|KethaneDetector|ModuleLandingGear)$")
# the names the preset ships of KSP themselves use, one launched craft per name
PRESET_NAMES = ["RCSBlock", "engineLargeSkipper", "fuelTank3-2", "liquidEngine1-2", "microEngine", "probeCoreOcto", "probeCoreOcto2",
                "radialEngineMini", "rocketNoseCone", "stackDecouplerMini", "toroidalFuelTank"]


class Node:
    def __init__(self, name):
        self.name, self.values, self.nodes = name, [], []

    def get(self, key, default=None):
        return next((v for k, v in self.values if k == key), default)


def parse(text):
    root = Node("")
    stack, pending = [root], ""
    for line in text.splitlines():
        s = line.split("//")[0].strip()
        for tok in re.split(r"([{}])", s):
            tok = tok.strip()
            if not tok:
                continue
            if tok == "{":
                n = Node(pending)
                stack[-1].nodes.append(n)
                stack.append(n)
                pending = ""
            elif tok == "}":
                if len(stack) > 1:
                    stack.pop()
            elif "=" in tok:
                k, v = tok.split("=", 1)
                stack[-1].values.append((k.strip(), v.strip()))
            else:
                pending = tok
    return root


def read(path):
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        return parse(f.read())


def database(mirror):
    parts, resources = {}, {}
    for d, dirs, files in os.walk(os.path.join(mirror, "GameData")):
        dirs[:] = [x for x in dirs if x not in ("zDeprecated", "PluginData", ".svn")]
        for f in sorted(files):
            if not f.lower().endswith(".cfg"):
                continue
            for n in read(os.path.join(d, f)).nodes:
                if n.name == "PART" and n.get("name"):
                    parts.setdefault(n.get("name").replace("_", "."), n)
                elif n.name == "RESOURCE_DEFINITION":
                    resources[n.get("name")] = (float(n.get("unitCost", "0")), float(n.get("density", "0")))
    return parts, resources


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


class Reference:
    def __init__(self, mirror):
        self.parts, self.resources = database(mirror)
        physics = read(os.path.join(mirror, "Physics.cfg"))
        self.seat = float(physics.get("perSeatReduction", "0.045"))                   # PhysicsGlobals.cs:443
        self.command_seat = float(physics.get("perCommandSeatReduction", "0.094"))    # PhysicsGlobals.cs:446

    def prefab_mass(self, part):  # partPrefab.mass: PartLoader.cs:1282-1292 takes the crew's share off a crewed part
        mass = float(part.get("mass", "0"))
        if part.get("applyKerbalMassModification", "true").lower() == "false":  # Part.cs:294 (the external command seat)
            return f32(mass)
        crew = int(part.get("CrewCapacity", "0"))
        command = any(n.name == "MODULE" and n.get("name") == "ModuleCommand" for n in part.nodes)
        return f32(mass - (self.command_seat if command else self.seat) * crew)

    def resolve(self, name):
        if name in self.parts:
            return name
        r = REPLACED.get(name)
        return r if r in self.parts else None

    def part_cost(self, part):  # AvailablePart.cost after SanitizePartCosts
        cost = float(part.get("cost", "0"))
        full = held = 0.0
        for r in part.nodes:
            if r.name == "RESOURCE" and r.get("name") in self.resources:
                unit = self.resources[r.get("name")][0]
                full += unit * float(r.get("maxAmount", "0"))
                held += unit * float(r.get("amount", "0"))
        return held if cost - full < 0 else cost

    # FlagDecalBackground.cs:417 EnableCurrentFlagMesh: the mass and cost of the last MESH of the chosen size whose variantNames hold the
    # part's variant (a size is a mesh name; sizes are numbered in the order they appear, :616). None: not a flag part
    def flag_mesh(self, part, node):
        def module(of, name):
            return next((m for m in of.nodes if m.name == "MODULE" and m.get("name") == name), None)
        prefab = module(part, "FlagDecalBackground")
        if prefab is None:
            return None
        saved, variants = module(node, "FlagDecalBackground"), module(part, "ModulePartVariants")
        chosen = module(node, "ModulePartVariants")
        variant = chosen.get("selectedVariant") if chosen is not None else None
        if variant is None and variants is not None:
            variant = variants.get("baseVariant") or next(v.get("name") for v in variants.nodes if v.name == "VARIANT")
        size = int((saved.get("flagSize") if saved is not None else None) or prefab.get("flagSize", "0"))
        sizes, out = [], (0.0, 0.0)
        for mesh in (m for m in prefab.nodes if m.name == "MESH"):
            if mesh.get("name") not in sizes:
                sizes.append(mesh.get("name"))
            if sizes.index(mesh.get("name")) == size and variant in mesh.get("variantNames", "").split(","):
                out = (float(mesh.get("mass", "0")), float(mesh.get("cost", "0")))
        return out

    def craft(self, path):
        root = read(path)
        nodes = [n for n in root.nodes if n.name == "PART"]
        out = {"parts": len(nodes), "cost": 0.0, "mass": 0.0, "live_cost": 0.0, "live_mass": 0.0, "stages": 0, "names": [], "unknown": [], "old": [],
               "live_mass_known": True, "modules": sorted({m.get("name") for n in nodes for m in n.nodes if m.name == "MODULE" and MOD_MODULE.match(m.get("name", ""))})}
        out["size"] = [float(x) for x in root.get("size", "0,0,0").split(",")]
        stage = 0
        for n in nodes:
            raw = n.get("part").rsplit("_", 1)[0]
            name = self.resolve(raw)
            if name is None:
                if raw not in out["unknown"]:
                    out["unknown"].append(raw)
                continue
            if name != raw and raw not in out["old"]:
                out["old"].append(raw)
            out["names"].append(name)
            part = self.parts[name]
            dry = f32(self.part_cost(part)) + float(n.get("modCost", "0"))
            mass = self.prefab_mass(part) + float(n.get("modMass", "0"))
            # the loaded ship: the prefab's resources, those the craft file holds replacing them (ShipConstruct.cs:597)
            held = {r.get("name"): r for r in part.nodes if r.name == "RESOURCE"}
            held.update({r.get("name"): r for r in n.nodes if r.name == "RESOURCE"})
            # modMass is what the modules added when the craft was saved; a mod's modules are not there to add it again
            modded = any(m.name == "MODULE" and MOD_MODULE.match(m.get("name", "")) for m in n.nodes)
            out["live_mass"] += mass - (float(n.get("modMass", "0")) if modded else 0.0)
            out["live_cost"] += dry
            flag = self.flag_mesh(part, n)
            if flag is not None:  # the loaded part asks its module again, whatever the file says it added
                out["live_mass"] += flag[0] - float(n.get("modMass", "0"))
                out["live_cost"] += flag[1] - float(n.get("modCost", "0"))
            # a fairing recomputes its own panels' mass, and the file's modMass mixes it with the mod's: no reference for the loaded mass
            if modded and any(m.name == "MODULE" and m.get("name") == "ModuleProceduralFairing" for m in n.nodes):
                out["live_mass_known"] = False
            for key, r in held.items():
                if key in self.resources:
                    unit, density = self.resources[key]
                    out["live_mass"] += density * float(r.get("amount", "0"))
                    out["live_cost"] += unit * (float(r.get("amount", "0")) - float(r.get("maxAmount", "0")))
            fuel = 0.0
            for r in n.nodes:
                if r.name == "RESOURCE" and r.get("name") in self.resources and r.get("amount") is not None:
                    unit, density = self.resources[r.get("name")]
                    dry -= unit * float(r.get("maxAmount"))
                    fuel += unit * float(r.get("amount"))
                    mass += density * float(r.get("amount"))
            out["cost"] += dry + fuel
            out["mass"] += mass
            stage = max([stage] + [int(v) for k, v in n.values if k == "istg"])
        out["stages"] = stage + 1
        return out


def ships(folder):
    for sub in ("VAB", "SPH"):
        for f in sorted(os.listdir(os.path.join(folder, sub))):
            if f.lower().endswith(".craft"):
                yield sub, f[:-6], os.path.join(folder, sub, f).replace("\\", "/")


def stock_ships(ref, folder):
    stock, mod = [], []
    for sub, name, path in ships(folder):
        info = ref.craft(path)
        (mod if info["unknown"] else stock).append((sub, name, path, info))
    return stock, mod


def launch_set(stock):
    wanted, chosen = set(PRESET_NAMES), []
    while wanted:  # greedy: the ship that covers most of the names still wanted
        best = max(stock, key=lambda s: (len(wanted & set(s[3]["old"])), -s[3]["parts"]))
        if not wanted & set(best[3]["old"]):
            sys.exit("no preset ship has: " + ", ".join(sorted(wanted)))
        chosen.append(best)
        wanted -= set(best[3]["old"])
    return chosen


def plan(a):
    ref = Reference(a.mirror)
    stock, mod = stock_ships(ref, a.ships)
    os.makedirs(a.out, exist_ok=True)
    # a craft with a part nothing has: Jumping Flea with its parachute renamed
    flea = os.path.join(a.ships, "VAB", "Jumping Flea.craft")
    with open(flea, "rb") as f:
        data = f.read().replace(b"parachuteSingle", UNKNOWN.encode())
    bad = os.path.join(a.out, "Unknown Part.craft").replace("\\", "/")
    with open(bad, "wb") as f:
        f.write(data)
    with open(os.path.join(a.out, "plan.tsv"), "w", newline="\n") as f:
        for sub, name, path, _ in stock:
            f.write("craft\t%s\t%s\t%s\n" % (sub, name, path))
        for sub, name, path, _ in mod:
            f.write("mod\t%s\t%s\t%s\n" % (sub, name, path))
        for sub, name, path, _ in launch_set(stock):
            f.write("launch\t%s\t%s\t%s\n" % (sub, name, path))
        f.write("bad\tVAB\tUnknown Part\t%s\n" % bad)
    print("plan: %d stock preset ships, %d with mod parts" % (len(stock), len(mod)))


def near(a, b, rel):
    return abs(a - b) <= rel * max(abs(a), abs(b), 1.0)


def check(a):
    ref = Reference(a.mirror)
    stock, mod = stock_ships(ref, a.ships)
    rows, ship_lines, launches, facts, errors = {}, {}, {}, {}, []
    with open(a.dump, encoding="utf-8", errors="replace") as f:
        for line in f:
            t = line.rstrip("\n").split("\t")
            if t[0] == "row":
                rows[t[2]] = t
            elif t[0] == "ship":
                ship_lines[t[1]] = t
            elif t[0] == "launch":
                launches[t[1]] = t
            elif t[0] == "fact":
                facts[t[1]] = t[2:]

    def need(cond, text):
        if not cond:
            errors.append(text)

    print("%-30s %5s %5s %12s %9s  %s" % ("ship", "parts", "stg", "cost", "mass t", "verdict (list / editor)"))
    for sub, name, path, info in stock:
        before = len(errors)
        r, s = rows.get(name), ship_lines.get(name)
        need(r is not None, name + ": not in the list")
        need(s is not None, name + ": not opened in the editor")
        if r is None or s is None:
            continue
        # row file name parts stages cost mass sx sy sz compatible can_load can_launch warning details
        need(int(r[3]) == info["parts"], "%s: list part count %s, craft file %d" % (name, r[3], info["parts"]))
        need(int(r[4]) == info["stages"], "%s: list stages %s, craft file %d" % (name, r[4], info["stages"]))
        need(near(float(r[5]), info["cost"], 3e-6), "%s: list cost %s, reference %.3f" % (name, r[5], info["cost"]))
        need(near(float(r[6]), info["mass"], 3e-6), "%s: list mass %s, reference %.6f" % (name, r[6], info["mass"]))
        need(all(near(float(r[7 + i]), info["size"][i], 1e-6) for i in range(3)), "%s: list size" % name)
        if info["modules"]:  # all parts there, but modules of a mod: flagged (CraftEntry.cs:345), Load asks, Launch is pressable
            need(r[10:13] == ["0", "1", "1"] and r[13] == "Unknown Part Modules" and all(m in r[14] for m in info["modules"]),
                 "%s (mod modules %s): %s" % (name, info["modules"], r[10:]))
        else:
            need(r[10:13] == ["1", "1", "1"] and r[13] == "" and r[14] == "", "%s: not offered as whole: %s" % (name, r[10:]))
        # ship label parts stages cost mass names
        need(int(s[2]) == info["parts"], "%s: editor has %s parts of %d" % (name, s[2], info["parts"]))
        need(sorted(s[6].split(",")) == sorted(info["names"]), "%s: editor part names differ" % name)
        need(near(float(s[4]), info["live_cost"], a.editor_tolerance), "%s: editor cost %s, reference %.3f" % (name, s[4], info["live_cost"]))
        need(not info["live_mass_known"] or near(float(s[5]), info["live_mass"], a.editor_tolerance), "%s: editor mass %s, reference %.6f" % (name, s[5], info["live_mass"]))
        note = "" if int(s[3]) == info["stages"] else " (staging stack %s)" % s[3]
        note += " (mod modules)" if info["modules"] else ""
        note += " (loaded mass not compared: modded fairing)" if not info["live_mass_known"] else ""
        print("%-30s %5d %5d %12.1f %9.3f  %s%s" % (sub + "/" + name, info["parts"], info["stages"], info["cost"], info["mass"],
                                              "whole" if len(errors) == before else "NOT WHOLE", note))
    for sub, name, _, info in mod:
        r = rows.get(name)
        need(r is not None, name + " (mod parts): not in the list")
        if r is None:
            continue
        need(r[10] == "0" and r[12] == "0" and r[11] == "1", "%s (mod parts): %s" % (name, r[10:13]))
        need(all(p in r[14] for p in info["unknown"]), "%s: the details do not name all of %s" % (name, info["unknown"]))
    print("%d preset ships with mod parts: listed, not launchable, their unknown parts named" % len(mod))
    for sub, name, _, info in launch_set(stock):
        t = launches.get(name)
        need(t is not None and int(t[2]) == info["parts"] and int(t[3]) == info["parts"],
             "%s: launch %s, expected %d parts at the start and after 4 s" % (name, t and t[2:], info["parts"]))
        print("launched %-28s %s (old names: %s)" % (name, "%s -> %s parts" % (t[2], t[3]) if t else "not launched", ", ".join(info["old"])))

    flea = ref.craft(os.path.join(a.ships, "VAB", "Jumping Flea.craft"))
    bad = rows.get("Unknown Part")
    need(bad is not None and bad[10] == "0" and bad[11] == "1" and bad[12] == "0" and UNKNOWN in bad[14], "unknown craft row: %s" % bad)
    need(facts.get("log_lines_first_list") == [str(len(mod) + 1)],
         "log lines on missing parts: %s for %s crafts with unknown parts" % (facts.get("log_lines_first_list"), len(mod) + 1))
    need(facts.get("log_lines_second_list") == ["0"], "a second opening of the list logged again: %s" % facts.get("log_lines_second_list"))
    for key in ("bad_load", "bad_merge", "bad_start", "bad_launch"):
        need(facts.get(key, [""])[0] == "refused" and UNKNOWN in " ".join(facts.get(key)), "%s: %s" % (key, facts.get(key)))
    need(facts.get("ship_after_bad") == [str(flea["parts"])], "the ship after the refused loads: %s" % facts.get("ship_after_bad"))
    kx = ref.craft(os.path.join(a.ships, "VAB", "Kerbal X.craft"))
    need(facts.get("start_craft") == [str(kx["parts"])], "start craft Kerbal X: %s of %d" % (facts.get("start_craft"), kx["parts"]))
    need(facts.get("merged") == [str(flea["parts"] + kx["parts"])], "merge: %s of %d" % (facts.get("merged"), flea["parts"] + kx["parts"]))
    if a.locked:
        with open(a.locked, encoding="utf-8", errors="replace") as f:
            t = dict((x.split("\t")[0], x.rstrip("\n").split("\t")[1:]) for x in f)
        lk = t.get("locked_row", [])
        need(len(lk) > 4 and lk[0] == "0" and lk[1] == "1" and lk[2] == "0" and "locked" in lk[3] and "liquidEngine1-2" in lk[4],
             "career, Kerbal X: %s" % lk)
    for e in errors:
        print("FAIL " + e)
    sys.exit(1 if errors else 0)


ap = argparse.ArgumentParser()
ap.add_argument("mode", choices=("plan", "check"))
ap.add_argument("--mirror", required=True)
ap.add_argument("--ships", required=True)
ap.add_argument("--out")
ap.add_argument("--dump")
ap.add_argument("--locked")
ap.add_argument("--editor-tolerance", type=float, default=3e-6)
args = ap.parse_args()
(plan if args.mode == "plan" else check)(args)
