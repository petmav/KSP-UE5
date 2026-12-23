#!/usr/bin/env python3
"""Splits the Windows CI job over several runners (.github/workflows/ci.yml, core/README.md "CI speed (Windows)").

  win_split.py objects K N <targets.txt>              object files of compile part K of N (input: `ninja -t targets all`)
  win_split.py tests K N <ctest.json> <names.txt>     test names of test part K of N (input: `ctest --show-only=json-v1`)
  win_split.py verify N <dir>                         every registered test ran in one of the N parts, none failed

The compile parts only fill the compiler cache: the test jobs build the whole tree again, so an object no part compiled is
compiled there. The test split is a partition of the list ctest itself reports; `verify` checks the JUnit results of all
parts against that list, so a test that no part ran turns the check red.
"""
import json
import pathlib
import sys
import xml.etree.ElementTree as ET

# Seconds per test of 10 s or more, Windows test jobs of run 51383261678. Only used to balance the parts: a wrong or
# missing number changes the duration of a part, never which tests run.
WEIGHTS = {
    "unit.shard.7": 295, "unit.shard.3": 168, "unit.random_order.11": 163, "unit.random_order.27": 151,
    "unit.random_order.42": 145, "unit.shard.0": 92, "unit.shard.5": 80, "unit.shard.1": 77, "unit.shard.2": 66,
    "unit.shard.6": 63, "capi.moon_flight_landed": 62, "capi.moon_flight": 58, "capi.eva_pod": 46, "capi.scatter": 39,
    "unit.shard.4": 34, "capi.career_flight_setup": 33, "capi.flight_slice": 33, "capi.fx_legacy": 32, "capi.eva": 27,
    "capi.tracking_station": 27, "wheels.native": 27, "wheels.geometry": 26, "capi.moon_flight_descent": 25,
    "capi.flight_slice_twin": 21, "capi.flight_followups": 20, "capi.fx_legacy_reference": 19, "capi.kerbalx_orbit": 19,
    "capi.scene_flow": 18, "robotics": 17, "capi.flight_data": 16, "capi.fx": 16, "capi.career_earn": 15,
    "capi.mission": 15, "capture.libm_mono": 15, "wheels.leftovers": 15, "capi.docking": 14, "aircraft": 13,
    "wheels.damage": 13, "capi.vessel_switch": 12, "capi.warp_to": 12, "capi.debug": 11, "wheels.modules": 10,
}
DEFAULT_WEIGHT = 5


def parse_part(k, n):
    k, n = int(k), int(n)
    if not 1 <= k <= n:
        sys.exit(f"part {k} of {n} does not exist")
    return k, n


def objects(k, n, targets_file):
    k, n = parse_part(k, n)
    names = []
    for line in pathlib.Path(targets_file).read_text(encoding="utf-8-sig").splitlines():
        target, _, rule = line.rpartition(": ")
        if target.endswith(".obj") and "_COMPILER_" in rule:
            names.append(target)
    if not names:
        sys.exit("no object targets found")
    print("\n".join(sorted(names)[k - 1::n]))


def test_names(ctest_json):
    tests = json.loads(pathlib.Path(ctest_json).read_text(encoding="utf-8-sig"))["tests"]
    if not tests:
        sys.exit("ctest lists no test")
    return tests


def split(tests, n):
    """Partition into n lists. Tests that share a fixture stay together (ctest would otherwise run the setup twice)."""
    parent = {t["name"]: t["name"] for t in tests}

    def find(name):
        while parent[name] != name:
            name = parent[name]
        return name

    fixtures = {}
    for t in tests:
        for p in t.get("properties", []):
            if p["name"] in ("FIXTURES_SETUP", "FIXTURES_REQUIRED", "FIXTURES_CLEANUP"):
                for fixture in p["value"]:
                    fixtures.setdefault(fixture, []).append(t["name"])
    for members in fixtures.values():
        for name in members[1:]:
            parent[find(name)] = find(members[0])
    groups = {}
    for t in tests:
        groups.setdefault(find(t["name"]), []).append(t["name"])

    def weight(group):
        return sum(WEIGHTS.get(name, DEFAULT_WEIGHT) for name in group)

    parts, load = [[] for _ in range(n)], [0] * n
    for group in sorted(groups.values(), key=lambda g: (-weight(g), g[0])):
        i = load.index(min(load))
        parts[i] += group
        load[i] += weight(group)
    return parts


def tests(k, n, ctest_json, names_file):
    k, n = parse_part(k, n)
    part = split(test_names(ctest_json), n)[k - 1]
    if not part:
        sys.exit(f"test part {k} of {n} is empty")
    pathlib.Path(names_file).write_text("".join(name + "\n" for name in part), encoding="ascii", newline="\n")
    print(f"test part {k} of {n}: {len(part)} tests")


def verify(n, directory):
    """<directory> holds ctest-<k>.json (the registered tests) and junit-<k>.xml (the results) of every part k."""
    n, directory = int(n), pathlib.Path(directory)
    registered, ran, failed, skipped, errors = None, {}, [], [], []
    for k in range(1, n + 1):
        listing, junit = directory / f"ctest-{k}.json", directory / f"junit-{k}.xml"
        if not listing.is_file() or not junit.is_file():
            errors.append(f"part {k}: no result files")
            continue
        names = sorted(t["name"] for t in test_names(listing))
        if registered is None:
            registered = names
        elif names != registered:
            errors.append(f"part {k} registers a different test list than part 1")
        for case in ET.parse(junit).getroot().iter("testcase"):
            name, status = case.get("name"), case.get("status")
            ran.setdefault(name, []).append(k)
            if status == "fail" or case.find("failure") is not None:
                failed.append(name)
            elif status != "run" or case.find("skipped") is not None:
                skipped.append(f"{name} ({status})")
    if registered:
        missing = [name for name in registered if name not in ran]
        if missing:
            errors.append(f"{len(missing)} test(s) ran in no part: {' '.join(missing)}")
        for name in registered:
            print(f"{name}\tpart {','.join(map(str, ran.get(name, [])))}")
        print(f"{len(registered)} tests registered, {len(registered) - len(missing)} ran")
    else:
        errors.append("no test list")
    print(f"skipped: {', '.join(skipped) or 'none'}")
    if failed:
        errors.append(f"failed: {' '.join(failed)}")
    if errors:
        sys.exit("\n".join(errors))


if __name__ == "__main__":
    command, args = sys.argv[1], sys.argv[2:]
    {"objects": objects, "tests": tests, "verify": verify}[command](*args)
