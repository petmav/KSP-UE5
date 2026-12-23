"""WP-33c gate: runs capi_inventory_full and compares its records with what the rules of core/STATUS.md "WP-33c" give.

The expected records are written here from the script of the C program, the part configs' stack sizes and the rules (KSP's from the C#:
ModuleParachute.cs:246-256, ModuleWheelDamage.cs:452-481, Part.cs:3871 for the overlap; this package's for the held part), with nothing of kspcore.

    python -I check_full.py --exe capi_inventory_full --root <GameData mirror> --data <data> --models <stand-in models> --craft <Kerbal X> --work <dir>
"""
import argparse
import os
import shutil
import subprocess
import sys

NO_SLOT = 3


def stack_capacity(root, part):
    """stackableQuantity of the part's cargo module (ModuleCargoPart.cs), 1 without one."""
    for base, _, files in os.walk(os.path.join(root, "GameData")):
        for name in files:
            if not name.endswith(".cfg") or "zDeprecated" in base:
                continue
            with open(os.path.join(base, name), encoding="utf-8-sig", errors="replace") as f:
                lines = [line.split("//")[0].strip() for line in f]
            if "name = " + part not in lines:
                continue
            for line in lines:
                if line.startswith("stackableQuantity"):
                    return int(line.split("=")[1])
            return 1
    raise SystemExit("no config of " + part)


def expected(root):
    out = []
    kit, lamp = "evaRepairKit", "groundLight1"
    assert stack_capacity(root, kit) >= 2 and stack_capacity(root, lamp) >= 2

    def slots(tag, *content):
        for i, (name, count) in enumerate(content):
            out.append("slot\t%s\t%d\t%s\t%d" % (tag, i, name, count))

    def call(tag, result, reason=0):
        out.append("call\t%s\t%d\t%d" % (tag, result, reason))

    def held(tag, name="-"):
        out.append("held\t%s\t%s" % (tag, name))

    # the VAB: the pod's three slots hold two kits, a lamp and, once its kerbal has left the seat with it on the cursor, that jetpack
    full = ((kit, 2), (lamp, 1), ("evaJetpack", 1))
    call("return-gone", 1)
    held("return-gone")
    slots("return-gone", *full)
    call("swap-1", 2)
    held("swap-1", lamp)
    call("return-1", 1)
    held("return-1")
    slots("return-1", *full)
    call("swap-a", 2)
    call("swap-b", 2)
    held("swap-b", "evaJetpack")
    call("return-2", 1)
    held("return-2")
    slots("return-2", *full)
    call("swap-save", 2)
    held("after-save")
    slots("reloaded", *full)
    # the pad: a broken leg and a cut parachute. Buttons: (leg repair, repack)
    out.append("buttons\tpilot\t1\t1")
    # no engineer: both say so (#autoLOC_214609 / #autoLOC_246904) and nothing changes
    out.append("message\tpilot-repack\t1\t1")
    out.append("message\tpilot-leg\t1\t1")
    out.append("buttons\tpilot-after\t1\t1")
    # an engineer: the parachute is repacked without kits; the leg asks for kits (#autoLOC_6006097, another text)
    out.append("message\tengineer-repack\t0\t0")
    out.append("message\tengineer-no-kits\t0\t1")
    out.append("buttons\tengineer-no-kits\t1\t0")
    slots("kits-taken", ("evaJetpack", 1), (kit, 2))
    out.append("message\tengineer-kits\t0\t0")
    out.append("buttons\tengineer-kits\t0\t0")
    # ModuleWheelDamage: mass / PART_REPAIR_MASS_PER_KIT (0.05) kits, at least 1: one for a landing leg of 0.05 t
    slots("kits-used", ("evaJetpack", 1), (kit, 1))
    # EVA: two lamps, and no second one where the first stands
    call("lamps-taken", 1)
    slots("lamps", (lamp, 2), ("-", 0))
    out.append("ghost\tfirst\t1")
    out.append("vessels\tfirst\t1")
    slots("after-first", (lamp, 1), ("-", 0))
    out.append("ghost\tsecond\t0")
    out.append("still-placing\t1")
    out.append("vessels\tsecond\t1")
    slots("after-second", (lamp, 1), ("-", 0))
    return out


def main():
    a = argparse.ArgumentParser()
    for name in ("exe", "root", "data", "models", "craft", "work"):
        a.add_argument("--" + name, required=True)
    a = a.parse_args()
    shutil.rmtree(a.work, ignore_errors=True)
    saves = os.path.join(a.work, "ksp", "saves")
    os.makedirs(saves)
    result = os.path.join(a.work, "records.txt")
    run = subprocess.run([a.exe, a.root, a.data, a.models, saves, a.craft, a.models, result])
    with open(result, encoding="utf-8") as f:
        got = f.read().splitlines()
    want = expected(a.root)
    bad = 0
    for i in range(max(len(want), len(got))):
        w = want[i] if i < len(want) else "(none)"
        h = got[i] if i < len(got) else "(none)"
        if w != h:
            bad += 1
            if bad <= 30:
                print("record %d\n  expected %r\n  got      %r" % (i, w, h))
    print("%d records expected, %d differences, exit code %d" % (len(want), bad, run.returncode))
    return 1 if bad or run.returncode != 0 else 0


if __name__ == "__main__":
    sys.exit(main())
