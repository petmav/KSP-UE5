"""WP-46c: runs capi_career_dialogs and checks every "value <name> <number>" it prints against the same numbers computed here from the
craft file and the config files (ScienceDefs.cfg, the experiments' xmitDataScalar of the part configs, part costs) and the formulas of
the decompiled C# (cited per line). The config readers are those of tools/wp46b/career_flight_reference.py.

    python -I career_dialogs_reference.py <GameData> <exe> <game_root> <data_dir> <reduced_dir> <saves_dir> <send craft>
"""
import importlib.util
import pathlib
import re
import subprocess
import sys

_spec = importlib.util.spec_from_file_location(
    "wp46b", pathlib.Path(__file__).resolve().parent.parent / "wp46b" / "career_flight_reference.py")
wp46b = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(wp46b)
blocks, walk, get = wp46b.blocks, wp46b.walk, wp46b.get

LANDED = 0.3  # CelestialBodyScienceParams.LandedDataValue of Kerbin (the prefab value the port's science tables hold)


def main():
    gamedata, exe, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    craft = rest[4]
    run = subprocess.run([exe] + rest, capture_output=True, text=True, errors="replace")
    sys.stdout.write("".join(l + "\n" for l in run.stdout.splitlines()
                             if l.startswith(("value", "--", "message", "goo", "barometer:", "thermometer:", "question", "summary", "part:",
                                              "resource:", "science:", "crew:", "button", "capi", "FAIL"))))
    if run.returncode != 0:
        sys.stdout.write(run.stdout[-3000:])
        sys.exit("capi_career_dialogs failed: %d" % run.returncode)
    got = {m.group(1): float(m.group(2)) for m in re.finditer(r"^value (\S+) (\S+)$", run.stdout, re.M)}

    defs = {get(n, "id"): n for n in walk(blocks(pathlib.Path(gamedata) / "Squad/Resources/ScienceDefs.cfg"))
            if n[0] == "EXPERIMENT_DEFINITION"}
    xmit = {}
    entry = {}
    for cfg in (pathlib.Path(gamedata) / "Squad/Parts").rglob("*.cfg"):
        for part in walk(blocks(cfg)):
            if part[0] != "PART":
                continue
            if get(part, "entryCost") is not None:
                entry[get(part, "name").replace("_", ".")] = float(get(part, "entryCost"))
            for module in walk(part):
                if get(module, "experimentID") is not None and get(module, "xmitDataScalar") is not None:
                    xmit[get(module, "experimentID")] = float(get(module, "xmitDataScalar"))

    expected = {}
    for tag, experiment in (("goo", "mysteryGoo"), ("thermometer", "temperatureScan"), ("barometer", "barometerScan")):
        d = defs[experiment]
        base, cap, scale = float(get(d, "baseValue")), float(get(d, "scienceCap")), float(get(d, "dataScale"))
        # ScienceExperiment data = baseValue * dataScale; a new subject: science 0, scientificValue 1, subjectValue = LandedDataValue
        data = base * scale
        # ResearchAndDevelopment.cs GetReferenceDataValue / GetScienceValue, capped at scienceCap * subjectValue
        reference = data / scale * LANDED
        value = min(reference, cap * LANDED)
        expected[tag + ".data"] = data
        expected[tag + ".recovery"] = value
        expected[tag + ".transmit"] = value * xmit[experiment]  # no signal bonus: ScienceEnvironment's CommNet curve is not hosted
        expected[tag + ".reference"] = reference
        expected[tag + ".remaining"] = cap * LANDED

    costs, units = wp46b.part_costs(gamedata), wp46b.unit_costs(gamedata)
    rollout = wp46b.rollout(craft, costs, units)
    parts = sum(1 for n in walk(blocks(craft)) if n[0] == "PART")
    # ProtoVessel.cs:1061 counts the crew's inventory too; ProtoCrewMember.cs:810: one pilot with the default parts of the EVA kerbal
    suit = (pathlib.Path(gamedata) / "Squad/Parts/Prebuilt/kerbalEVA.cfg").read_text(encoding="utf-8-sig", errors="replace")
    parts += len(re.findall(r"name\s*=", re.search(r"DEFAULTPARTS\s*\{(.*?)\}", suit, re.S).group(1)))
    expected.update({
        "goo.science_transmitted": expected["goo.transmit"],
        "recover.launch_cost": rollout,
        "recover.parts": parts,
        "recover.widgets_total": rollout,  # recovered on the pad: the whole value back, part by part
        "recover.funds_earned": rollout,
        # with the first science from the home world, a milestone (see career_flight_reference.py; since WP-FIX-20)
        "recover.funds_saved": rollout + wp46b.Progression(gamedata).standard(0, 0.2, 1.0),
        "recover.science_listed": expected["thermometer.recovery"],
        "recover.science_earned": expected["thermometer.recovery"],
        "recover.science_saved": expected["thermometer.recovery"],
        "recover.reputation": 25.0,  # Reputation.cs:164, one crew member, flat curve
        "buy.entry_cost": entry["liquidEngine2.v2"],
        "buy.paid": entry["liquidEngine2.v2"],
    })
    bad = 0
    for name, want in expected.items():
        have = got.get(name)
        ok = have is not None and abs(have - want) <= 1e-4 * max(1.0, abs(want))
        bad += not ok
        print("%-28s expected %12.4f got %s %s" % (name, want, have, "ok" if ok else "DIFFERS"))
    # FlightAutoSave.cs:52: AUTOSAVE_INTERVAL (GameSettings.cs:1050, 300 s) after the scene started
    seconds = got.get("autosave.seconds")
    ok = seconds is not None and 295.0 <= seconds <= 305.0
    bad += not ok
    print("%-28s expected  295..305 s got %s %s" % ("autosave.seconds", seconds, "ok" if ok else "DIFFERS"))
    print("career_dialogs_reference: %d values, %d differ" % (len(expected) + 1, bad))
    sys.exit(1 if bad or len(got) != len(expected) + 1 else 0)


if __name__ == "__main__":
    main()
