"""WP-33c gate: runs capi_inventory_full and compares its records with what the rules of core/STATUS.md "WP-33c" give.

The expected records are written here from the script of the C program, the part configs' stack sizes and the rules (KSP's from the C#:
ModuleParachute.cs:246-256, ModuleWheelDamage.cs:452-481, Part.cs:3871 for the overlap; this package's for the held part), with nothing of kspcore.

    python -I check_full.py --exe capi_inventory_full --root <GameData mirror> --data <data> --models <stand-in models> --craft <Kerbal X> --work <dir>
"""
import argparse
import json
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


def expected_vab(root):
    out = []
    kit, lamp = "evaRepairKit", "groundLight1"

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
    return out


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

    out.extend(expected_vab(root))
    # EVA: two lamps, and no second one where the first stands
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


def state_records(out, tag, vessels, first, second):
    out.append("vessels\t%s\t%d" % (tag, vessels))
    for i, (name, count) in enumerate((first, second)):
        out.append("slot\t%s\t%d\t%s\t%d" % (tag, i, name, count))


def expected_stack(root):
    """Two lamps in one slot of a kerbal: each placement takes one lamp (own behaviour, STATUS.md), each retrieval puts one into the
    first free slot, and no save changes a count."""
    lamp, none = "groundLight1", ("-", 0)
    assert stack_capacity(root, lamp) >= 2
    out = expected_vab(root) + ["call\tlamps\t1\t0"]
    state_records(out, "start", 0, (lamp, 2), none)
    state_records(out, "first-placed", 1, (lamp, 1), none)
    state_records(out, "first-loaded", 1, (lamp, 1), none)
    out.append("still-placing\t0")
    out.append("call\treturn\t1\t0")
    state_records(out, "emptied", 1, (lamp, 1), none)
    state_records(out, "second-placed", 2, none, none)
    state_records(out, "second-loaded", 2, none, none)
    state_records(out, "one-back", 1, (lamp, 1), none)
    state_records(out, "one-back-loaded", 1, (lamp, 1), none)
    state_records(out, "both-back", 0, (lamp, 1), (lamp, 1))
    state_records(out, "both-back-loaded", 0, (lamp, 1), (lamp, 1))
    return out


def expected_refused(root):
    """A retrieval pressed after the last free slot was taken does nothing: the lamp stays out."""
    kit = "evaRepairKit"
    out = expected_vab(root) + ["call\tlamps\t1\t0", "call\tkits\t1\t0"]
    state_records(out, "placed", 1, ("-", 0), (kit, 2))
    state_records(out, "full", 1, (kit, 1), (kit, 1))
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
        # ModuleWheelDamage.cs:139: mass / PART_REPAIR_MASS_PER_KIT (0.05) kits, at least 1: two for Kerbal X's leg of 0.1 t, both of them
        slots("kits-used", ("evaChute", 1), ("-", 0))
    else:
        attempt("leg-with-kits", 1, 1, 1)
        slots("kits-used", ("evaChute", 1), ("evaRepairKit", 2))
    return out


# The mirror's lamp model is a zero-byte stub, so a lamp would have no collider and no two lamps could overlap. This adds a SYNTHETIC one, a
# made-up box of 0.2 m standing on the part's origin, to a copy of the stand-in model list in the work folder.
def stand_in_models(models, work):
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mucollider"))
    import mu_colliders_reference as mu  # the repository's own .mu writer

    out = os.path.join(work, "models")
    os.makedirs(out)
    with open(os.path.join(models, "mucollider_reference.json"), encoding="utf-8") as f:
        parts = json.load(f)["parts"]
    for p in parts.values():
        p["reduced"]["file"] = os.path.relpath(os.path.join(os.path.abspath(models), p["reduced"]["file"]), os.path.abspath(out)).replace(os.sep, "/")
    root = mu.mk_node("wp33c_lamp", tag="Untagged", layer=0)
    body = mu.add(root, mu.mk_node("body", pos=(0, 0.1, 0), tag="Untagged", layer=0))
    body.colliders = [mu.mk_collider(mu.w17.BoxCollider2, False, size=(0.2, 0.2, 0.2), center=(0, 0, 0))]
    with open(os.path.join(out, "lamp.mu"), "wb") as f:
        f.write(mu.write_mu(5, root))
    parts["groundLight1"] = {"mu": {"origin": "GameData/Squad/Parts/Utility/Lights/Assets/light_12.mu"},
                             "reduced": {"file": "lamp.mu", "synthetic": True}}
    # likewise the parachute on Kerbal X: without the two transforms its config names (canopyName, capName) Repack cannot run
    root = mu.mk_node("wp33c_chute", tag="Untagged", layer=0)
    for name in ("canopy", "cap"):
        mu.add(root, mu.mk_node(name, pos=(0, 0.1, 0), tag="Untagged", layer=0))
    body = mu.add(root, mu.mk_node("body", pos=(0, 0.1, 0), tag="Untagged", layer=0))
    body.colliders = [mu.mk_collider(mu.w17.BoxCollider2, False, size=(0.2, 0.2, 0.2), center=(0, 0, 0))]
    with open(os.path.join(out, "chute.mu"), "wb") as f:
        f.write(mu.write_mu(5, root))
    parts["parachuteLarge"] = {"mu": {"origin": "GameData/Squad/Parts/Utility/parachuteMk16-XL/model.mu"},
                               "reduced": {"file": "chute.mu", "synthetic": True}}
    with open(os.path.join(out, "mucollider_reference.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"parts": parts}, f, indent=1)
    return out


def main():
    a = argparse.ArgumentParser()
    for name in ("exe", "root", "data", "models", "craft", "work"):
        a.add_argument("--" + name, required=True)
    a = a.parse_args()
    shutil.rmtree(a.work, ignore_errors=True)
    models = stand_in_models(a.models, a.work)
    bad = total = 0
    runs = [("main", expected(a.root), []),
            ("stack", expected_stack(a.root), ["stack"]),
            ("refused", expected_refused(a.root), ["refused"]),
            ("pilot", expected_repairs(False), ["Jebediah Kerman"]),
            ("engineer", expected_repairs(True), ["Bill Kerman"])]
    for label, want, extra in runs:
        saves = os.path.join(a.work, label, "ksp", "saves")
        os.makedirs(saves)
        result = os.path.join(a.work, label, "records.txt")
        run = subprocess.run([a.exe, a.root, a.data, models, saves, a.craft, a.models, result] + extra)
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
