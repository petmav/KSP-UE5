#!/usr/bin/env python
"""WP-32b: the EVA gate on any kerbals and any pod: the game's own, or the stand-ins of make_test_data.py.

The kerbals' prefab data is what extract_eva_kerbals.py wrote (never committed; <extraction root>/eva/kerbals.json). The pod's model is the
game's when --game is a real game folder. The repository's GameData mirror has empty .mu files: then the run is on a copy of the mirror (in
--work) that has a stand-in of tests/data/wp32b in the place of the pod's model, so the core reads it the way it reads the real one: short_pod.mu,
whose ladder is too short to measure a speed on, and pod.mu with a 24 m ladder for the section "ladder" (the section "ship" on that pod).

  python -I core/tools/wp32b/extract_eva_kerbals.py --game <KSP folder> --out ue5/GameAssets
  python -I core/tools/wp32b/eva_real.py --exe core/build/RelWithDebInfo/tests/capi_eva.exe --game <KSP folder> --extraction-root ue5/GameAssets

Exit status: 0 all sections passed, 1 a section failed (the others run all the same), 77 no extracted kerbals (ctest: skipped).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import extract_eva_kerbals  # noqa: E402
import reference  # noqa: E402

POD = os.path.join("GameData", "Squad", "Parts", "Command", "Mk1-3Pod", "Mk1-3.mu")
SKIPPED = 77


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True, help="capi_eva")
    ap.add_argument("--game", default=os.path.join(CORE, "testdata", "GameData-mirror"), help="the game folder (read only)")
    ap.add_argument("--extraction-root", required=True, help="has eva/kerbals.json")
    ap.add_argument("--craft", default=os.path.join(CORE, "..", "harness", "inputs", "Ships", "VAB", "Kerbal X.craft"))
    ap.add_argument("--work", default=None, help="for the save files (default: next to the exe)")
    ap.add_argument("--sections", default=None, help="of ship, ground, orbit and, on a stand-in pod only, ladder (default: all)")
    a = ap.parse_args()
    a.exe, a.game, a.extraction_root = os.path.abspath(a.exe), os.path.abspath(a.game), os.path.abspath(a.extraction_root)
    kerbals = os.path.join(a.extraction_root, "eva", "kerbals.json")
    if not os.path.exists(kerbals):
        print("no %s: nothing to run on" % kerbals)
        return SKIPPED
    with open(kerbals, encoding="utf-8") as f:
        schema = json.load(f)["schema"]
    if schema != extract_eva_kerbals.SCHEMA:
        print("%s is of an older kind (%s): run extract_eva_kerbals.py again" % (kerbals, schema))
        return SKIPPED
    pod = os.path.join(a.game, POD)
    real_pod = os.path.exists(pod) and os.path.getsize(pod) > 0
    work = os.path.abspath(a.work or os.path.join(os.path.dirname(a.exe), "eva_real_work"))
    if not real_pod:
        shutil.copytree(a.game, os.path.join(work, "game"), dirs_exist_ok=True)
        a.game = os.path.join(work, "game")
    expected = reference.kerbal_values(kerbals)
    print("kerbals: %s, pod: %s" % ("stand-ins" if expected["synthetic"] == "1" else "the game's", "the game's" if real_pod else "a stand-in"))
    failed = []
    for section in (a.sections or ("ship,ground,orbit" if real_pod else "ship,ground,orbit,ladder")).split(","):
        if section == "ladder" and real_pod:
            ap.error("the section ladder needs a stand-in pod")
        if not real_pod:
            stand_in = "pod.mu" if section == "ladder" else "short_pod.mu"
            shutil.copyfile(os.path.join(CORE, "tests", "data", "wp32b", stand_in), os.path.join(a.game, POD))
        saves = os.path.join(work, section, "ksp", "saves")
        os.makedirs(saves, exist_ok=True)
        values = os.path.join(work, section, "expected.txt")
        with open(values, "w", encoding="utf-8", newline="\n") as f:
            f.writelines("%s %s\n" % kv for kv in expected.items())
        print("== %s" % section, flush=True)
        env = dict(os.environ, KSP_GAMEDATA_ROOT=a.game)
        r = subprocess.run([a.exe, a.game, os.path.join(CORE, "data"), os.path.join(CORE, "tests", "data"), saves, os.path.normpath(a.craft), a.extraction_root, values, "ship" if section == "ladder" else section], env=env)
        print("== %s: %s" % (section, "passed" if r.returncode == 0 else "FAILED (%d)" % r.returncode), flush=True)
        if r.returncode != 0:
            failed.append(section)
    print("eva_real: " + ("failed: " + ", ".join(failed) if failed else "ok"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
