#!/usr/bin/env python3
"""WP-44c: the reference of capi.tracking_station, independent of core.

Orbits: every position the test read (relative to the body orbited) against a two-body solution from the elements of
tests/data/wp44c/fleet.tsv. World axes are (x, z, y) of the orbit's z-up frame, turned about the polar axis by the planetarium's
rotating-frame angle; that one angle is fitted from the first sample and holds for every other one.
Recovery: the funds gained against the sum of the parts' costs from the game's cfgs (a launch pad recovery pays 100 % of the parts and of what the crew carry, without module costs), the
science against data / data scale x subject value of the one report.

usage: check_tracking.py <fleet.tsv> <work_dir> <game_root>
"""
import math
import pathlib
import re
import sys


def solve(mean, ecc):
    if ecc < 1.0:
        x = mean if ecc < 0.8 else math.pi
        mean = math.fmod(mean, 2 * math.pi)
        x = mean if ecc < 0.8 else math.pi
        for _ in range(100):
            x -= (x - ecc * math.sin(x) - mean) / (1 - ecc * math.cos(x))
        return x
    x = math.asinh(mean / ecc)
    for _ in range(100):
        x -= (ecc * math.sinh(x) - x - mean) / (ecc * math.cosh(x) - 1)
    return x


def turn(x, y, angle):
    c, s = math.cos(angle), math.sin(angle)
    return c * x - s * y, s * x + c * y


def position(el, ut):
    a, e, inc, lpe, lan, mna, epoch, mu = el
    mean = mna + math.sqrt(mu / abs(a) ** 3) * (ut - epoch)
    u = solve(mean, e)
    if e < 1.0:
        x, y = a * (math.cos(u) - e), a * math.sqrt(1 - e * e) * math.sin(u)
    else:
        x, y = a * (math.cosh(u) - e), -a * math.sqrt(e * e - 1) * math.sinh(u)
    x, y = turn(x, y, math.radians(lpe))
    y, z = turn(y, 0.0, math.radians(inc))
    x, y = turn(x, y, math.radians(lan))
    return x, z, y  # world axes


def check_orbits(fleet_path, work):
    fleet = {}
    for line in fleet_path.read_text().splitlines():
        if not line.startswith("#"):
            f = line.split("\t")
            fleet[f[0]] = [float(v) for v in f[3:11]]
    theta = None
    worst_abs = worst_rel = 0.0
    rows = 0
    for line in (work / "positions.tsv").read_text().splitlines():
        name, ut, x, y, z = line.split("\t")
        ut, got = float(ut), (float(x), float(y), float(z))
        rx, ry, rz = position(fleet[name], ut)
        if theta is None:
            theta = math.atan2(got[2], got[0]) - math.atan2(rz, rx)
            print(f"rotating-frame angle {math.degrees(theta):.9f} deg")
            continue
        rx, rz = turn(rx, rz, theta)
        d = math.dist(got, (rx, ry, rz))
        worst_abs, worst_rel = max(worst_abs, d), max(worst_rel, d / math.hypot(rx, ry, rz))
        rows += 1
    print(f"orbits: {rows} positions, max {worst_abs:.6g} m, max relative {worst_rel:.3g}")
    return rows == 14 and worst_rel < 1e-9


def blocks(text, name):
    """The bodies of the top-level `name { ... }` blocks of a ConfigNode file."""
    out = []
    for m in re.finditer(r"^[ \t]*" + name + r"[ \t]*\r?\n[ \t]*\{", text, re.M):
        depth, i = 1, m.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        out.append(text[m.end():i - 1])
    return out


def value(block, name, default=None):
    """A value of the block itself (not of a child node)."""
    depth = 0
    for line in block.splitlines():
        s = line.split("//")[0].strip()
        if s == "{":
            depth += 1
        elif s == "}":
            depth -= 1
        elif depth == 0 and "=" in s:
            k, v = s.split("=", 1)
            if k.strip() == name:
                return v.strip()
    return default


def check_recovery(work, game_root):
    path, vessel_id, funds0, funds1, sci0, sci1 = (work / "recovery.tsv").read_text().strip().split("\t")
    parts, unit_cost = {}, {}
    for cfg in (game_root / "GameData").rglob("*.cfg"):
        text = cfg.read_text(encoding="utf-8-sig", errors="replace")
        for b in blocks(text, "PART"):
            if value(b, "name"):
                parts.setdefault(value(b, "name").replace("_", "."), float(value(b, "cost", "0")))
        for b in blocks(text, "RESOURCE_DEFINITION"):
            unit_cost[value(b, "name")] = float(value(b, "unitCost", "0"))
    save = pathlib.Path(path).read_text(encoding="utf-8-sig")
    vessel = next(v for v in blocks(save, "VESSEL") if value(v, "persistentId") == vessel_id)
    total = 0.0
    count = 0
    for part in blocks(vessel, "PART"):
        dry = parts[value(part, "name")]  # Funding.cs:127: a recovery pays without the module costs (modCost)
        fuel = 0.0
        for res in blocks(part, "RESOURCE"):
            price = unit_cost[value(res, "name")]
            dry -= float(value(res, "maxAmount")) * price
            fuel += float(value(res, "amount")) * price
        total += dry + fuel
        count += 1
    # ProtoVessel.cs:1127 GetAllProtoPartsFromCrew: what the crew carry in their own inventories is recovered too
    carried = 0
    aboard = [value(part, "crew") for part in blocks(vessel, "PART") if value(part, "crew")]
    for kerbal in blocks(save, "KERBAL"):
        if value(kerbal, "name") not in aboard:
            continue
        for stored in blocks(kerbal, "STOREDPART"):
            total += parts[value(stored, "partName")] * float(value(stored, "quantity", "1"))
            carried += 1
    assert carried == 2, carried  # the parachute and the jetpack of a kerbal's suit
    # The crew report is also the first science from the home world: the tracking station runs ProgressTracking (ProgressTracking.cs:7), whose
    # "Science" node (KSPAchievements/CelestialBodyScience.cs) pays the passive share of a world first (FinePrint/Utilities/ProgressUtilities.cs:488):
    # BaseReward x PassiveBaseRatio x ScoreProgressType(SCIENCE, home) = 0.2 (ProgressUtilities.cs:372); the prestige factor (Trivial) and the
    # home world's destination weight are 1
    cfg_text = (game_root / "GameData" / "Squad" / "Contracts" / "Contracts.cfg").read_text(encoding="utf-8-sig", errors="replace")
    progression = blocks(re.sub(r"//[^\n]*", "", cfg_text), "Progression")[0]
    milestone = round(float(value(blocks(progression, "Funds")[0], "BaseReward")) * float(value(progression, "PassiveBaseRatio")) * 0.2)
    total += milestone
    funds_gain = float(funds1) - float(funds0)
    science_gain = float(sci1) - float(sci0)
    science = 5.0 / 1.0 * 0.3  # the report's data / data scale x subject value (crewReport baseValue 5, landed at Kerbin 0.3)
    print(f"recovery: {count} parts + {carried} carried, funds +{funds_gain:.4f} (reference {total:.4f}), science +{science_gain:.6f} (reference {science})")
    return count > 0 and abs(funds_gain - total) <= 0.01 and abs(science_gain - science) <= 1e-5


def main():
    fleet, work, root = (pathlib.Path(a) for a in sys.argv[1:4])
    results = [check_orbits(fleet, work), check_recovery(work, root)]
    print("passed" if all(results) else "FAILED")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
