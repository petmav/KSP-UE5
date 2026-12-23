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

    # a kerbal's DEFAULTPARTS (kerbalEVA.cfg): the parachute in slot 0, the jetpack in slot 1
    # the VAB: the pod's three slots hold two kits, a lamp and, once its kerbal has left the seat with it on the cursor, that parachute
    full = ((kit, 2), (lamp, 1), ("evaChute", 1))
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
    held("swap-b", "evaChute")
    call("return-2", 1)
    held("return-2")
    slots("return-2", *full)
    call("swap-save", 2)
    held("after-save")
    slots("reloaded", *full)
    # EVA: two lamps, and no second one where the first stands
    # KSP clears the whole slot when it deploys from a stack (ModuleInventoryPart.cs:1313), so each lamp has a slot of its own
    call("lamp-a", 1)
    call("lamp-b", 1)
    slots("lamps", (lamp, 1), (lamp, 1))
    out.append("ghost\tfirst\t1")
    out.append("vessels\tfirst\t1")
    slots("after-first", ("-", 0), (lamp, 1))
    out.append("ghost\tsecond\t0")
    out.append("still-placing\t1")
    out.append("vessels\tsecond\t1")
    slots("after-second", ("-", 0), (lamp, 1))
    return out


def expected_repairs(engineer):
    """A kerbal of Kerbal X outside, beside a cut parachute and a broken leg (both offered within 4 m, unfocusedRange)."""
    out = []

    def attempt(tag, no_engineer, spoke, still):
        out.append("offered\t%s\t1" % tag)
        out.append("message\t%s\t%d\t%d" % (tag, no_engineer, spoke))
        out.append("still-offered\t%s\t%d" % (tag, still))

    def slots(tag, *content):
        for i, (name, count) in enumerate(content):
            out.append("slot\t%s\t%d\t%s\t%d" % (tag, i, name, count))

    if engineer:
        attempt("repack", 0, 0, 0)     # no kits needed for a parachute
        attempt("leg", 0, 1, 1)        # "needs kits" (#autoLOC_6006097)
    else:
        attempt("repack", 1, 1, 1)     # "needs an engineer" (#autoLOC_214609)
        attempt("leg", 1, 1, 1)        # (#autoLOC_246904)
    out.append("call\tkits-swap\t2\t0")
    out.append("call\tjetpack-away\t1\t0")
    slots("kits-taken", ("evaChute", 1), ("evaRepairKit", 2))
    if engineer:
        attempt("leg-with-kits", 0, 0, 0)
        # ModuleWheelDamage: mass / PART_REPAIR_MASS_PER_KIT (0.05) kits, at least 1: one for a landing leg of 0.05 t
        slots("kits-used", ("evaChute", 1), ("evaRepairKit", 1))
    else:
        attempt("leg-with-kits", 1, 1, 1)
        slots("kits-used", ("evaChute", 1), ("evaRepairKit", 2))
    return out


def main():
    a = argparse.ArgumentParser()
    for name in ("exe", "root", "data", "models", "craft", "work"):
        a.add_argument("--" + name, required=True)
    a = a.parse_args()
    shutil.rmtree(a.work, ignore_errors=True)
    bad = total = 0
    runs = [("main", expected(a.root), []),
            ("pilot", expected_repairs(False), ["Jebediah Kerman"]),
            ("engineer", expected_repairs(True), ["Bill Kerman"])]
    for label, want, extra in runs:
        saves = os.path.join(a.work, label, "ksp", "saves")
        os.makedirs(saves)
        result = os.path.join(a.work, label, "records.txt")
        run = subprocess.run([a.exe, a.root, a.data, a.models, saves, a.craft, a.models, result] + extra)
        with open(result, encoding="utf-8") as f:
            got = f.read().splitlines()
        for i in range(max(len(want), len(got))):
            w = want[i] if i < len(want) else "(none)"
            h = got[i] if i < len(got) else "(none)"
            if w != h:
                bad += 1
                if bad <= 30:
                    print("%s record %d\n  expected %r\n  got      %r" % (label, i, w, h))
        total += len(want)
        if run.returncode != 0:
            bad += 1
            print("%s: exit code %d" % (label, run.returncode))
    print("%d records expected in %d runs, %d differences" % (total, len(runs), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
