#!/usr/bin/env python3
"""WP-58a: the reference of capi.debug, independent of core: it reads what the C program read (facts.tsv) and the saves it made.

Written from decompiled/KSP-Decompiled/Assembly-CSharp/ (ConsoleCommands.cs, the Alt+F12 screens) and the game's cfgs:
  orbits      a two-body solution from the elements the set orbit command was given (Cheats/SetOrbit.cs -> Orbit.SetOrbit)
  rendezvous  the distance asked for (FlightGlobals.cs:1104)
  position    latitude, longitude and height above the sea (FlightGlobals.cs:1161)
  gravity     halving GeeASL takes g / 2 off the fall (Cheats/HackGravity.cs:147)
  mass        the craft's parts from their cfgs plus their resources (Debug/ScreenVesselMassInfo.cs)
  career      the values written into the save (Cheats/CheatsCareer.cs, ConsoleCommands.cs:312-560)

usage: check_debug.py <work_dir> <game_root> <craft>
"""
import math
import pathlib
import re
import sys

MU = {"Kerbin": 3.5316e12, "Mun": 6.5138398e10}  # the bodies' gravitational parameters (m^3/s^2)
# below the body's inverse rotation altitude the world axes turn with the body (rad/s; Kerbin's orbit here is above its 100 km, Mun's below)
FRAME_RATE = {"Kerbin": 0.0, "Mun": math.sqrt(MU["Kerbin"] / 12.0e6**3)}  # the Mun is tidally locked: its orbit (12,000 km) gives the rate
KERBIN_RADIUS = 600000.0
fails = []


def check(cond, what):
    if not cond:
        fails.append(what)
        print("FAIL", what)


# ---- ConfigNode text --------------------------------------------------------------------------------------------------------------


def parse(path):
    root = {"name": "", "values": [], "nodes": []}
    stack, last = [root], None
    for raw in pathlib.Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines():
        line = raw.split("//")[0].strip()
        while line:
            if line.startswith("{"):
                node = {"name": last or "", "values": [], "nodes": []}
                stack[-1]["nodes"].append(node)
                stack.append(node)
                line, last = line[1:].strip(), None
            elif line.startswith("}"):
                if len(stack) > 1:
                    stack.pop()
                line = line[1:].strip()
            else:
                cut = min([line.find(c) for c in "{}" if c in line] or [len(line)])
                part, line = line[:cut].strip(), line[cut:].strip()
                if "=" in part:
                    key, value = part.split("=", 1)
                    stack[-1]["values"].append((key.strip(), value.strip()))
                elif part:
                    last = part
    return root


def nodes(node, name):
    return [n for n in node["nodes"] if n["name"] == name]


def value(node, key, default=None):
    for k, v in node["values"]:
        if k == key:
            return v
    return default


def deep(node, name):
    for n in node["nodes"]:
        if n["name"] == name:
            yield n
        yield from deep(n, name)


# ---- orbits -----------------------------------------------------------------------------------------------------------------------


def turn(x, y, angle):
    c, s = math.cos(angle), math.sin(angle)
    return c * x - s * y, s * x + c * y


def position(mu, sma, ecc, inc, lan, lpe, mna, epoch, ut):
    mean = math.fmod(mna + math.sqrt(mu / sma**3) * (ut - epoch), 2 * math.pi)
    u = mean
    for _ in range(100):
        u -= (u - ecc * math.sin(u) - mean) / (1 - ecc * math.cos(u))
    x, y = sma * (math.cos(u) - ecc), sma * math.sqrt(1 - ecc * ecc) * math.sin(u)
    x, y = turn(x, y, math.radians(lpe))
    y, z = turn(y, 0.0, math.radians(inc))
    x, y = turn(x, y, math.radians(lan))
    return x, z, y  # world axes


def check_orbits(rows):
    theta = {}
    worst, count = 0.0, 0
    for name, body, *nums in rows:
        sma, ecc, inc, lan, lpe, mna, epoch, ut, px, py, pz = map(float, nums)
        rx, ry, rz = position(MU[body], sma, ecc, inc, lan, lpe, mna, epoch, ut)
        if name not in theta:
            # the rotating frame's angle: fitted once per orbit, about the polar axis only
            theta[name] = (math.atan2(pz, px) - math.atan2(rz, rx), ut)
        angle, since = theta[name]
        rx, rz = turn(rx, rz, angle - FRAME_RATE[body] * (ut - since))
        d = math.dist((px, py, pz), (rx, ry, rz)) / math.sqrt(rx * rx + ry * ry + rz * rz)
        worst, count = max(worst, d), count + 1
    print(f"orbits: {count} positions, max relative {worst:.3g}")
    check(count == 8 and worst < 2e-5, f"orbit positions ({count}, {worst})")


# ---- mass --------------------------------------------------------------------------------------------------------------------------


def check_mass(lines, game_root, craft):
    data = pathlib.Path(game_root) / "GameData"
    part_mass, density, stock = {}, {}, {}
    for cfg in data.rglob("*.cfg"):
        text = cfg.read_text(encoding="utf-8-sig", errors="replace")
        if "PART" not in text and "RESOURCE_DEFINITION" not in text:
            continue
        tree = parse(cfg)
        for p in nodes(tree, "PART"):
            if value(p, "name") and value(p, "mass"):
                name = value(p, "name").replace("_", ".")
                part_mass[name] = float(value(p, "mass"))
                stock[name] = [(value(r, "name"), float(value(r, "amount"))) for r in nodes(p, "RESOURCE")]
        for r in nodes(tree, "RESOURCE_DEFINITION"):
            density[value(r, "name")] = float(value(r, "density"))
    total, count = 0.0, 0
    for p in nodes(parse(craft), "PART"):
        name = value(p, "part").rsplit("_", 1)[0]
        total += part_mass[name]
        count += 1
        saved = [(value(r, "name"), float(value(r, "amount"))) for r in nodes(p, "RESOURCE")]
        for resource, amount in saved or stock[name]:
            total += amount * density[resource]
    got = float(lines[0].split()[-2])
    print(f"mass: {count} parts, {total:.4f} t from the cfgs, {got} t shown")
    check(abs(got - total) < 0.01 and len(lines) == count + 2, f"vessel mass {got} against {total}, {len(lines) - 2} rows")


# ---- career ------------------------------------------------------------------------------------------------------------------------


def scenario(save, name):
    for s in deep(parse(save), "SCENARIO"):
        if value(s, "name") == name:
            return s
    raise KeyError(name)


def check_career(folder, game_root):
    folder = pathlib.Path(folder)
    funds, science, rep = 501000.0, 2400.0, None
    tree = parse(pathlib.Path(game_root) / "GameData/Squad/Resources/TechTree.cfg")
    tech = sorted(value(n, "id") for n in deep(tree, "RDNode"))
    for which in ("cheated", "reloaded", "maxed"):
        save = folder / f"{which}.sfs"
        f = float(value(scenario(save, "Funding"), "funds"))
        rnd = scenario(save, "ResearchAndDevelopment")
        s = float(value(rnd, "sci"))
        r = float(value(scenario(save, "Reputation"), "rep"))
        have = sorted(value(n, "id") for n in nodes(rnd, "Tech"))
        check(f == funds and s == science, f"{which}: funds {f}, science {s}")
        # /reputation 100, then +50 through curves that are 1 everywhere (SYNTHETIC): 150 less float rounding of the 50 steps
        check(abs(r - 150.0) < 0.01, f"{which}: reputation {r}")
        check(rep is None or r == rep, f"{which}: reputation changed by the load {rep} -> {r}")
        rep = r
        check(have == tech, f"{which}: {len(have)} of {len(tech)} tech nodes")
        upgrades = scenario(save, "ScenarioUpgradeableFacilities")
        for name in ("Administration", "AstronautComplex", "MissionControl", "ResearchAndDevelopment"):
            level = [value(n, "lvl") for n in upgrades["nodes"] if n["name"] == f"SpaceCenter/{name}"]
            check(level == ["1"], f"{which}: {name} level {level}")
        progress = nodes(scenario(save, "ProgressTracking"), "Progress")[0]
        names = {n["name"] for n in progress["nodes"]}
        kerbin = {n["name"] for k in nodes(progress, "Kerbin") for n in k["nodes"]}
        check({"FirstLaunch", "ReachedSpace", "Kerbin"} <= names and {"Orbit", "Science"} <= kerbin, f"{which}: early progress {sorted(names)} {sorted(kerbin)}")
        check(("Mun" in names) == (which == "maxed"), f"{which}: Mun progress {'Mun' in names}")
        print(f"career {which}: funds {f}, science {s}, reputation {r}, {len(have)} tech nodes")
    badass = folder / "badass.sfs"
    check(float(value(scenario(badass, "Funding"), "funds")) == 31415926.0, "b4d455 funds")
    check(float(value(scenario(badass, "ResearchAndDevelopment"), "sci")) == 1337.0, "b4d455 science")
    check(float(value(scenario(badass, "Reputation"), "rep")) == 1000.0, "b4d455 reputation")
    crew = [k for k in deep(parse(folder / "cheated.sfs"), "KERBAL") if value(k, "type") == "Crew"]
    logs = [[v for _, v in log["values"] if v.startswith("Training5,")] for k in crew for log in nodes(k, "CAREER_LOG")]
    check(len(crew) > 0 and len(logs) == len(crew) and all(len(x) == 1 for x in logs), f"max experience: {logs}")
    print(f"career crew: {len(crew)}, career log {logs}")


def main():
    work, game_root, craft = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
    facts = {}
    for line in (work / "facts.tsv").read_text(encoding="utf-8", errors="replace").splitlines():
        key, *rest = line.split("\t")
        facts.setdefault(key, []).append(rest)
    text = lambda key: ["\t".join(r) for r in facts[key]]

    # the stock commands of ConsoleCommands.cs:15-35, in order, with their help texts
    cs = ["help", "time", "comment", "info", "stacktrace", "vessels", "switch", "waypoint", "ksc", "funds", "science", "reputation",
          "rendezvous", "targetv", "b4d455", "settingsload", "settingssave"]
    names = [c[0] for c in facts["command"]]
    check(names[: len(cs)] == cs and len(set(names)) == len(names), f"command list {names}")
    check(text("help")[1] == " ".join("/" + n for n in names), "help lists every command")
    check(text("help_funds")[1] == 'Sets the amount of funds available in your game. Example: "/funds 1000000"', "help of /funds")
    check("did not" not in text("help_similar")[0] and "/setorbit" in text("help_similar")[1], "similar commands")
    check(text("unknown")[0] == '[DebugConsole]: Command /"nosuchthing 1" was not recognized. Please use /help for a full list of commands.', "unknown command")

    check_mass(text("vesselmass"), game_root, craft)
    check_orbits(facts["orbit"])
    for want, got in facts["rendezvous"]:
        print(f"rendezvous: asked {float(want)} m, got {float(got):.3f} m")
        check(abs(float(got) - float(want)) < 1.0, f"rendezvous distance {got} for {want}")
    for lat, lon, alt, x, y, z in ([float(v) for v in r] for r in facts["position"]):
        r = math.sqrt(x * x + y * y + z * z)
        got_lat, got_lon = math.degrees(math.asin(y / r)), math.degrees(math.atan2(z, x))
        print(f"position: lat {got_lat:.6f} lon {got_lon:.6f} height {r - KERBIN_RADIUS:.2f}")
        check(abs(got_lat - lat) < 1e-3 and abs(got_lon - lon) < 1e-3 and abs(r - KERBIN_RADIUS - alt) < 10.0, "set position")
    full, half = float(facts["fall_full"][0][0]), float(facts["fall_half"][0][0])
    g = MU["Kerbin"] / (KERBIN_RADIUS + 20000.0) ** 2
    print(f"gravity: speed change in 1 s {full:.4f} and {half:.4f}, difference {full - half:.4f}, -g/2 = {-g / 2:.4f}")
    check(abs((full - half) + g / 2) < 0.03 * g / 2, "hack gravity")
    check_career(facts["career_dir"][0][0], game_root)
    print("check_debug:", "FAILED " + str(len(fails)) if fails else "ok")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
