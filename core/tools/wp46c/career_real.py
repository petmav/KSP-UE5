"""WP-46c: capi_career_real against the values of the extracted prefab file, computed here at run time (nothing of the file is in the
repo). Exit code 77 (ctest "Skipped") when <extraction root>/career/career_prefab.cfg is not there.

    python -I career_real.py --exe <capi_career_real> --work <dir> --game <game_root> --data <data_dir> --reduced <dir> --craft <craft>
        --extraction-root <dir>
"""
import argparse
import importlib.util
import math
import os
import pathlib
import re
import shutil
import subprocess
import sys

_spec = importlib.util.spec_from_file_location(
    "wp46b", pathlib.Path(__file__).resolve().parent.parent / "wp46b" / "career_flight_reference.py")
wp46b = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(wp46b)
blocks, walk, get = wp46b.blocks, wp46b.walk, wp46b.get

VAB = "VehicleAssemblyBuilding"
CREW_RECOVERY_REPUTATION = 25.0  # GameVariables.cs:24 reputationKerbalRecovery
REP_RANGE = 1000.0               # Reputation.RepRange


def curve(keys, time):
    """UnityEngine.AnimationCurve.Evaluate over keys "time value inTangent outTangent": cubic Hermite, clamped at the ends."""
    if time <= keys[0][0]:
        return keys[0][1]
    for (t0, v0, _, out), (t1, v1, into, _) in zip(keys, keys[1:]):
        if time <= t1:
            d = t1 - t0
            s = (time - t0) / d
            return ((2 * s**3 - 3 * s**2 + 1) * v0 + (s**3 - 2 * s**2 + s) * d * out
                    + (-2 * s**3 + 3 * s**2) * v1 + (s**3 - s**2) * d * into)
    return keys[-1][1]


def add_reputation(rep, value, addition, subtraction):
    """Reputation.cs:90 addReputation_granular with :105 ModifyReputationDelta."""
    def modify(delta):
        return delta * curve(subtraction if delta < 0 else addition, rep / REP_RANGE)

    steps = int(abs(value))
    done = 0.0
    for i in range(steps + 1):
        change = modify(value - done) if i == steps else modify(math.copysign(1.0, value))
        rep += change
        done += change
    return rep


def main():
    parser = argparse.ArgumentParser()
    for name in ("exe", "work", "game", "data", "reduced", "craft", "extraction-root"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    prefab = pathlib.Path(os.environ.get("KSP_EXTRACTION_ROOT") or args.extraction_root) / "career" / "career_prefab.cfg"
    if not prefab.is_file():
        print("Skipped: no %s (ue5/Tools/extract_career.py makes it from a game copy)" % prefab)
        sys.exit(77)

    root = blocks(prefab)
    costs, curves = {}, {}
    for node in root[2]:
        if node[0] == "FACILITY":
            costs[get(node, "id").split("/", 1)[1]] = [float(get(c, "cost")) for c in node[2] if c[0] == "LEVEL"]
        if node[0] == "REPUTATION_CURVES":
            for c in node[2]:
                curves[c[0]] = [tuple(float(x) for x in v.split()) for k, v in c[1] if k == "key"]

    shutil.rmtree(args.work, ignore_errors=True)
    pathlib.Path(args.work).mkdir(parents=True)
    run = subprocess.run([args.exe, args.game, args.data, args.reduced, args.work + "/saves", args.craft, str(prefab)],
                         capture_output=True, text=True, errors="replace")
    sys.stdout.write("".join(l + "\n" for l in run.stdout.splitlines() if l.startswith(("value", "--", "capi", "FAIL"))))
    if run.returncode != 0:
        sys.exit("capi_career_real failed: %d" % run.returncode)
    got = {m.group(1): float(m.group(2)) for m in re.finditer(r"^value (\S+) (\S+)$", run.stdout, re.M)}

    expected = {}
    for name, levels in costs.items():
        expected["start.%s.max_level" % name] = len(levels) - 1
        expected["start.%s.level" % name] = 0
        expected["start.%s.upgrade_cost" % name] = levels[1]
    # GameVariables.cs:463 GetRecruitHireCost with the starting four kerbals on the roster (normal difficulty)
    expected["hire.cost"] = wp46b.mathf_round(2000.0 + 80000.0 * math.log(0.25 * 4 + 1.12))
    expected["upgrade.cost"] = costs[VAB][1]
    expected["after.%s.max_level" % VAB] = len(costs[VAB]) - 1
    expected["after.%s.level" % VAB] = 1
    expected["after.%s.upgrade_cost" % VAB] = costs[VAB][2]
    expected["recovery.reputation_before"] = 0.0
    expected["recovery.reputation_after"] = add_reputation(0.0, CREW_RECOVERY_REPUTATION, curves["addition"], curves["subtraction"])

    bad = 0
    shape = len(costs) == 9 and all(len(v) == 3 for v in costs.values())
    print("file: %d facilities, levels %s" % (len(costs), sorted({len(v) for v in costs.values()})))
    bad += not shape
    for name, want in expected.items():
        have = got.get(name)
        ok = have is not None and abs(have - want) <= 1e-4 * max(1.0, abs(want))
        bad += not ok
        if not ok:
            print("%s expected %.6f got %s" % (name, want, have))
    print("career_real: %d values, %d differ" % (len(expected), bad))
    sys.exit(1 if bad or len(got) != len(expected) else 0)


if __name__ == "__main__":
    main()
