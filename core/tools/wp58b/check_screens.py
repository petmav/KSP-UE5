#!/usr/bin/env python3
"""WP-58b: the reference of capi.screens, independent of core: what the C program read (facts.tsv) and the saves it made against the C# and
the game's data.

  set orbit's limit   1.025 x CelestialUtilities.GetMinimumOrbitalDistance (FinePrint/Utilities/CelestialUtilities.cs:111, :155, :187) from
                      the bodies' serialized fields (harness/golden) and the PQS mods' (core/data/terrain/pqs_prefab.json, extracted assets)
  contract types      the classes deriving from Contract are what "/contract types" may name
  physics             the multipliers as Physics.cfg has them
  database            PART / PROP / INTERNAL / RESOURCE_DEFINITION counts of the cfg files
  career              funds, science, reputation, waypoints, kerbals in quicksave.sfs, persistent.sfs and the space center's save

usage: check_screens.py <work_dir> <game_root> <data_dir> <harness_dir>
"""
import json
import math
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "wp58a"))
from check_debug import deep, nodes, parse, scenario, value  # noqa: E402  (the ConfigNode reader)

# the PQSMod classes whose "deformity" is a float: the reflection walk takes only values that are doubles (CelestialUtilities.cs:133)
FLOAT_DEFORMITY = {"PQSMod_VertexHeightNoise", "PQSMod_VertexHeightNoiseHeightMap", "PQSMod_VertexHeightNoiseVertHeight",
                   "PQSMod_VertexHeightNoiseVertHeightCurve", "PQSMod_VertexHeightNoiseVertHeightCurve2", "PQSMod_VertexRidgedAltitudeCurve"}
fails = []


def check(cond, what):
    if not cond:
        fails.append(what)
        print("FAIL", what)


def check_limits(rows, data_dir, harness):
    bodies = json.loads((harness / "golden/serialized/celestial_bodies.serialized.json").read_text())["bodies"]
    fields = {b["celestialBody"]["bodyName"]: b["celestialBody"] for b in bodies}
    terrain = json.loads((data_dir / "terrain/pqs_prefab.json").read_text())["bodies"]
    peaks = {}
    for b in terrain:
        total = 0.0
        for mod in b.get("mods", []):
            f = mod["fields"]
            for key in ("deformity", "heightMapDeformity", "heightMapOffset"):
                if key in f and not (key == "deformity" and mod["class"] in FLOAT_DEFORMITY):
                    total += f[key]
        peaks[b["bodyName"]] = total
    seen = {}
    for name, text in rows:
        body = fields[name]
        radius, peak = body["Radius"], peaks.get(name, 0.0)
        limits = body["timeWarpAltitudeLimits"]
        above = [x for x in limits if x > peak]
        warp = min(above) if above else max(limits)
        low = max(radius + (body["atmosphereDepth"] if body["atmosphere"] else 0.0), radius + warp) * 1.025
        got = float(re.search(r"sma >= ([0-9.E+]+)", text).group(1))
        seen[name] = got
        check(got == math.ceil(low), f"set orbit limit of {name}: {got}, C# rule {math.ceil(low)} (peak {peak})")
    print(f"set orbit limits: {len(seen)} bodies, Mun {seen.get('Mun')}, Kerbin {seen.get('Kerbin')}")
    check(len(seen) == 16, "a limit per body")


def count_nodes(game_root):
    counts = {"PART": 0, "PROP": 0, "INTERNAL": 0, "RESOURCE_DEFINITION": 0}
    for cfg in (game_root / "GameData").rglob("*.cfg"):
        if {".svn", "PluginData", "zDeprecated"} & set(cfg.parts):  # UrlDir skips these directories (io/url_dir.cpp)
            continue
        for node in parse(cfg)["nodes"]:
            if node["name"] in counts:
                counts[node["name"]] += 1
    return counts


def saved(folder, which):
    save = folder / f"{which}.sfs"
    funds = float(value(scenario(save, "Funding"), "funds"))
    science = float(value(scenario(save, "ResearchAndDevelopment"), "sci"))
    rep = float(value(scenario(save, "Reputation"), "rep"))
    points = [(value(w, "name"), value(w, "celestialName"), float(value(w, "latitude")), float(value(w, "longitude")))
              for w in deep(scenario(save, "ScenarioCustomWaypoints"), "WAYPOINT")]
    crew = {value(k, "name"): k for k in deep(parse(save), "KERBAL")}
    return funds, science, rep, points, crew


def main():
    work, game_root, data_dir, harness = map(pathlib.Path, sys.argv[1:5])
    facts = {}
    for line in (work / "facts.tsv").read_text(encoding="utf-8", errors="replace").splitlines():
        key, *rest = line.split("\t")
        facts.setdefault(key, []).append(rest)
    text = lambda key: ["\t".join(r) for r in facts[key]]

    check_limits(facts["limit"], data_dir, harness)

    types = text("types")
    check("ExplorationContract" in types and len(types) == len(set(types)) and len(types) > 10, f"contract types {types}")

    physics = parse(game_root / "Physics.cfg") if (game_root / "Physics.cfg").exists() else None
    for key, name in (("drag", "dragMultiplier"), ("lift", "liftMultiplier")):
        want = next((value(n, name) for n in [physics, *physics["nodes"]] if value(n, name) is not None), None) if physics else None
        got = float(facts[key][0][0])
        print(f"{name}: {got}, Physics.cfg {want}")
        check(want is None or abs(got - float(want)) < 1e-6 * abs(float(want)), f"{name} {got} against {want}")
    on, off = map(float, facts["fall"][0])
    print(f"fall from 1 km, 6 s: {on:.2f} m/s with drag, {off:.2f} m/s without")
    check(off < on < 0.0 and off < -30.0 and on - off > 1.0, "ApplyDrag off reaches the flight")

    counts, shown = count_nodes(game_root), dict(l.split() for l in text("database"))
    print("database:", shown, "cfg files:", counts)
    for key, label in (("PART", "parts"), ("PROP", "props"), ("INTERNAL", "internals"), ("RESOURCE_DEFINITION", "resources")):
        if label == "resources":
            continue  # the screen counts "RESOURCE" nodes (ScreenDatabaseOverview.cs:64), not RESOURCE_DEFINITION
        check(int(shown[label]) == counts[key], f"database {label}: {shown[label]} against {counts[key]}")

    folder = pathlib.Path(facts["career_dir"][0][0])
    funds_said = float(text("before_quicksave")[0].split()[-1])
    rep_said = float(text("reputation")[0].split()[-1])
    ksc = None
    for which in ("quicksave", "persistent", "center"):
        funds, science, rep, points, crew = saved(folder, which)
        check(funds == funds_said, f"{which}: funds {funds}, console said {funds_said}")
        check(funds >= 640000 + 1234, f"{which}: funds {funds} below what was set (contract rewards only add)")
        check(science >= 825.0, f"{which}: science {science}")
        check(abs(rep - rep_said) < 0.01 and rep >= 149.99, f"{which}: reputation {rep} / {rep_said}")
        names = [p[0] for p in points]
        check(len(points) == 3 and ("My Camp", "Kerbin", 12.5, -40.25) in points and "Kerbal Space Center" in names, f"{which}: waypoints {points}")
        ksc = next((p for p in points if p[0] == "Kerbal Space Center"), ksc)
        k = crew.get("Testra Kerman")
        check(k is not None, f"{which}: Testra Kerman")
        if k is not None:
            got = (value(k, "gender"), value(k, "trait"), float(value(k, "brave")), float(value(k, "dumb")), value(k, "veteran"), value(k, "badS"))
            check(got == ("Female", "Scientist", 0.5, 0.75, "True", "True"), f"{which}: Testra {got}")
            logs = [v for log in nodes(k, "CAREER_LOG") for _, v in log["values"] if v.startswith("Training3,")]
            check(len(logs) == 1, f"{which}: Testra's training {logs}")
        check("Delme Kerman" not in crew, f"{which}: Delme removed")
        print(f"career {which}: funds {funds}, science {science}, reputation {rep:.4f}, waypoints {names}, kerbals {len(crew)}")
    check(ksc is not None and abs(ksc[2] - -0.1) < 0.05 and abs(ksc[3] - -74.57) < 0.1, f"the space center's place {ksc}")
    states = [value(c, "state") for c in deep(parse(folder / "center.sfs"), "CONTRACT")]
    finished = [value(c, "state") for c in deep(parse(folder / "center.sfs"), "CONTRACT_FINISHED")]
    check("Active" in states and "Completed" in states + finished, f"contracts in the save {states} {finished}")
    print("check_screens:", "FAILED " + str(len(fails)) if fails else "ok")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
