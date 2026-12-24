"""WP-46b: runs capi_career_earn and checks every "value <name> <number>" it prints against the same numbers computed here from the craft
file and the config files (part costs, ScienceDefs.cfg, Contracts.cfg Progression) and the formulas of the decompiled C# (cited per line).

    python -I career_flight_reference.py <GameData> <exe> <game_root> <data_dir> <reduced_dir> <saves_dir> <pad craft> <send craft>
"""
import math
import pathlib
import re
import subprocess
import sys


def blocks(path):
    """ConfigNode text as nested (name, values, children) tuples."""
    lines = []
    for raw in pathlib.Path(path).read_text(encoding="utf-8-sig", errors="replace").splitlines():
        line = raw.split("//")[0].strip()
        lines.extend(t.strip() for t in re.split(r"([{}])", line) if t.strip())
    root = ("", [], [])
    stack, name = [root], ""
    for line in lines:
        if line == "{":
            node = (name, [], [])
            stack[-1][2].append(node)
            stack.append(node)
            name = ""
        elif line == "}":
            stack.pop()
        elif "=" in line:
            key, value = line.split("=", 1)
            stack[-1][1].append((key.strip(), value.strip()))
        else:
            name = line
    return root


def walk(node):
    yield node
    for child in node[2]:
        yield from walk(child)


def get(node, key, default=None):
    return next((v for k, v in node[1] if k == key), default)


def part_costs(gamedata):
    costs = {}
    for cfg in (pathlib.Path(gamedata) / "Squad").rglob("*.cfg"):
        for node in walk(blocks(cfg)):
            if node[0] == "PART" and get(node, "cost") is not None:
                costs[get(node, "name").replace("_", ".")] = float(get(node, "cost"))
    return costs


def unit_costs(gamedata):
    return {get(n, "name"): float(get(n, "unitCost", 0))
            for n in walk(blocks(pathlib.Path(gamedata) / "Squad/Resources/ResourcesGeneric.cfg")) if n[0] == "RESOURCE_DEFINITION"}


# ShipConstruction.cs GetPartCosts: PartInfo.cost holds the full tanks; what a tank lacks is taken off at the resource's unitCost
# The old RCS block in a saved craft becomes RCSBlock.v2 when it is loaded (the game's upgrade script for it). Each crew member of the
# one seat pod takes an EVA chute and jetpack along in the inventory, and their costs count.
def rollout(craft, costs, units, crew=1):
    total = crew * (costs["evaChute"] + costs["evaJetpack"])
    for node in walk(blocks(craft)):
        if node[0] == "PART":
            name = get(node, "part").rsplit("_", 1)[0]
            total += costs["RCSBlock.v2" if name == "RCSBlock" else name] + float(get(node, "modCost", 0))
        if node[0] == "RESOURCE":
            total -= (float(get(node, "maxAmount")) - float(get(node, "amount"))) * units[get(node, "name")]
    return total


def mathf_round(x):  # Mathf.Round: to even, as Python's round
    return float(round(x))


class Progression:
    def __init__(self, gamedata):
        root = blocks(pathlib.Path(gamedata) / "Squad/Contracts/Contracts.cfg")
        node = next(n for n in walk(root) if n[0] == "Progression" and get(n, "PassiveBaseRatio") is not None)
        sub = {c[0]: c for c in node[2]}
        self.base = [float(get(sub[k], "BaseReward")) for k in ("Funds", "Science", "Reputation")]
        self.passive = float(get(node, "PassiveBaseRatio"))
        self.split = int(get(node, "RecordSplit"))
        self.max_speed = float(get(node, "MaxSpeedRecord"))
        self.max_distance = float(get(node, "MaxDistanceRecord"))

    # ProgressUtilities.cs:488 WorldFirstStandardReward. score: ScoreProgressType (:372); factor: GameVariables.cs:32-36 by the prestige
    # of ProgressTypePrestige (:451): first launch Trivial (1), records Exceptional (1.5). Normal difficulty: career multipliers 1.
    def standard(self, currency, score, factor):
        return mathf_round(self.base[currency] * self.passive * score * factor)

    # ProgressUtilities.cs:534 WorldFirstIntervalReward
    def interval(self, currency, score, factor, current):
        total = self.standard(currency, score, factor)
        share = total / self.split
        if share > 1.0:
            return share
        if share <= 0.0:
            return 0.0
        if math.floor(share * (current - 1)) < math.floor(share * current):
            return 1.0
        return mathf_round(total % 1.0) if current == self.split else 0.0

    # ProgressUtilities.cs:624 FindNextRecord: how many of the track's thresholds a record has passed
    def reached(self, record, maximum, rounding):
        x = 100.0 ** (1.0 / (self.split - 1.0))
        return sum(1 for n in range(self.split) if record >= round(maximum * (0.01 * x ** n) / rounding) * rounding)


def progress(path):
    records = {}
    for node in walk(blocks(path)):
        if get(node, "record") is not None:
            records[node[0]] = float(get(node, "record"))
    return records


def main():
    gamedata, exe, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    saves, pad_craft, send_craft = pathlib.Path(rest[3]), rest[4], rest[5]
    run = subprocess.run([exe] + rest, capture_output=True, text=True, errors="replace")
    sys.stdout.write("".join(l + "\n" for l in run.stdout.splitlines() if l.startswith(("value", "--", "pad:", "capi"))))
    if run.returncode != 0:
        sys.stdout.write(run.stdout[-3000:])
        sys.exit("capi_career_earn failed: %d" % run.returncode)
    got = {m.group(1): float(m.group(2)) for m in re.finditer(r"^value (\S+) (\S+)$", run.stdout, re.M)}

    costs = part_costs(gamedata)
    units = unit_costs(gamedata)
    science_defs = blocks(pathlib.Path(gamedata) / "Squad/Resources/ScienceDefs.cfg")
    report = next(n for n in walk(science_defs) if get(n, "id") == "crewReport")
    # ResearchAndDevelopment.cs GetScienceValue: baseValue * subjectValue, capped at scienceCap * subjectValue; a first crew report,
    # landed at home: CelestialBodyScienceParams.LandedDataValue of Kerbin, 0.3; the pod's xmitDataScalar is 1
    crew_report = min(float(get(report, "baseValue")), float(get(report, "scienceCap"))) * 0.3

    p = Progression(gamedata)
    records = progress(saves / "earn_launch/progress.cfg")
    tracks = [("RecordsAltitude", 70000.0, 500.0), ("RecordsSpeed", p.max_speed, 5.0), ("RecordsDistance", p.max_distance, 1000.0)]
    funds, science, reputation = [p.standard(i, 0.1, 1.0) for i in range(3)]
    for name, maximum, rounding in tracks:
        for n in range(1, p.reached(records[name], maximum, rounding) + 1):
            funds += p.interval(0, 2.0, 1.5, n)
            science += p.interval(1, 2.0, 1.5, n)
            reputation += p.interval(2, 2.0, 1.5, n)
    # ExplorationContract.cs SetRewards (:331): per parameter half of the CONTRACT share (rounded up); the contract pays the other
    # half, its funds split into a 35% advance (paid at accept, before the flight) and the completion
    share = [p.base[i] * (1.0 - p.passive) * 0.1 for i in range(3)]
    half = [float(math.ceil(share[i] / 2.0)) for i in range(3)]
    funds += half[0] + mathf_round(half[0] - half[0] * 0.35)
    science += 2 * half[1]
    reputation += 2 * half[2]

    # the first science from the home world is a milestone (CelestialBodyScience.cs:42-55, ProgressType.SCIENCE): score 0.2 at home
    # (ProgressUtilities.cs:441), Trivial (:473), destination weight of Kerbin 1 (GameVariables.cs:30, :155: RecoveryValue 1), so the
    # body adds nothing (:527). Until WP-FIX-20 the hosted game never reached it
    first_science = [p.standard(i, 0.2, 1.0) for i in range(3)]

    # GameVariables.cs:463 GetRecruitHireCost with the starting four kerbals on the roster
    hire = mathf_round(2000.0 + 80000.0 * math.log(0.25 * 4 + 1.12))
    expected = {
        "pad.launch_cost": rollout(pad_craft, costs, units),
        "pad.funds_recovered": rollout(pad_craft, costs, units) + first_science[0],  # recovered on the pad: the whole value back
        "pad.science_recovered": crew_report + first_science[1],
        "pad.reputation": 25.0 + first_science[2],  # Reputation.cs:164, GameVariables.cs:24, one crew member, flat curve
        "send.launch_cost": rollout(send_craft, costs, units),
        "send.science_transmitted": crew_report + first_science[1],
        "send.funds": first_science[0],
        "launch.funds": funds,
        "launch.science": science,
        "launch.reputation": reputation,
        "vab.hire_cost": hire,
    }
    bad = 0
    print("records " + " ".join("%s=%.1f" % kv for kv in sorted(records.items())))
    for name, want in expected.items():
        have = got.get(name)
        ok = have is not None and abs(have - want) <= 1e-4 * max(1.0, abs(want))
        bad += not ok
        print("%-28s expected %12.4f got %s %s" % (name, want, have, "ok" if ok else "DIFFERS"))
    print("career_flight_reference: %d values, %d differ" % (len(expected), bad))
    sys.exit(1 if bad or len(got) != len(expected) else 0)


if __name__ == "__main__":
    main()
