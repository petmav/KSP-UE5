"""WP-57a: the models the training vessels need to be flown by the scripted player, reduced as core/tools/wp29d/reduce_mu.py does it
(transforms, tags, colliders and animations; no meshes to draw, no materials): a parachute opens with its own animation and a capsule
comes to rest on its own colliders.

    python -I core/tools/wp57/reduce_models.py <game install, read only>

Writes core/tests/data/wp57/<part>.mu and mucollider_reference.json (the origin and sha256 of every original), the form
core/src/host/game_process.cpp ProcessModelFile reads.
"""
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "wp29d"))
import reduce_mu  # noqa: E402

CORE = os.path.abspath(os.path.join(HERE, "..", ".."))
MIRROR = os.path.join(CORE, "testdata", "GameData-mirror", "GameData")
OUT = os.path.join(CORE, "tests", "data", "wp57")
# the parts of the flight trainings are read from the saves
SAVES = ["B_flightBasics", "B_fsuborbital", "B_goForOrbit", "C_Orbit101",
         "E_MunFlight1", "F_MunFlight2", "F_MunFlight3", "G_Docking", "I_Asteroid1", "J_Asteroid2"]  # WP-57b
# WP-57c: the parts the construction lessons build with (their part list filters)
BUILD_PARTS = ["mk1pod.v2", "mk1pod", "solidBooster.sm", "parachuteSingle", "Decoupler.1", "GooExperiment", "fuelTankSmallFlat", "liquidEngine2.v2", "basicFin", "RCSFuelTank",
               "fuelTank", "liquidEngine3.v2", "RCSBlock.v2", "solarPanels5", "batteryPack", "radialDecoupler", "solidBooster.v2", "solidBooster.sm.v2",
               "noseCone", "R8winglet"]


def parts_of(save):
    text = open(os.path.join(CORE, "testdata", "GameData-mirror", "saves", "training", save + ".sfs"), encoding="utf-8-sig").read()
    return re.findall(r"^\s*PART\s*\n\s*\{\s*\n\s*name = (\S+)", text, re.M)


def configs():
    """part name (as a save writes it: dots) -> cfg path"""
    out = {}
    for root, _, files in os.walk(MIRROR):
        for f in files:
            if not f.lower().endswith(".cfg"):
                continue
            path = os.path.join(root, f)
            text = open(path, encoding="utf-8-sig", errors="replace").read()
            m = re.search(r"^PART\s*\{[^{}]*?^\s*name\s*=\s*(\S+)", text, re.M | re.S)
            if m:
                out.setdefault(m.group(1).replace("_", "."), path)
    return out


def models_of(cfg):
    """the .mu files of a part, GameData relative with forward slashes"""
    text = open(cfg, encoding="utf-8-sig", errors="replace").read()
    folder = os.path.dirname(cfg)
    found = [m.strip() + ".mu" for m in re.findall(r"^\s*model\s*=\s*([^\s,/]+/[^\s,]+)", text, re.M)]
    if not found:
        mesh = re.search(r"^\s*mesh\s*=\s*(\S+)", text, re.M)
        here = sorted(f for f in os.listdir(folder) if f.lower().endswith(".mu"))
        name = mesh.group(1) if mesh and mesh.group(1) in here else here[0]
        found = [os.path.relpath(os.path.join(folder, name), MIRROR).replace("\\", "/")]
    return found


def main():
    game = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    cfg = configs()
    wanted = sorted({p for s in SAVES for p in parts_of(s)} | set(BUILD_PARTS))
    parts = {}
    done = {}
    for name in wanted:
        if name not in cfg:
            print("no config for", name)
            continue
        for n, rel in enumerate(models_of(cfg[name])):
            key = name if n == 0 else "%s#%d" % (name, n)
            source = os.path.join(game, "GameData", rel)
            if not os.path.isfile(source):  # a zDeprecated config whose model path is the folder it had before: the file beside it
                beside = os.path.join(os.path.dirname(cfg[name]), os.path.basename(rel))
                if os.path.isfile(beside):
                    rel = os.path.relpath(beside, MIRROR).replace("\\", "/")
                    source = os.path.join(game, "GameData", rel)
            if not os.path.isfile(source):
                print("no model", source)
                continue
            data = open(source, "rb").read()
            if rel not in done:
                reduced = reduce_mu.reduce(data)
                file = key.replace("#", "_") + ".mu"
                open(os.path.join(OUT, file), "wb").write(reduced)
                done[rel] = (file, len(reduced), hashlib.sha256(reduced).hexdigest())
            file, size, sha = done[rel]
            parts[key] = {"mu": {"origin": "GameData/" + rel, "sha256": hashlib.sha256(data).hexdigest()},
                          "reduced": {"file": file, "bytes": size, "sha256": sha}}
    with open(os.path.join(OUT, "mucollider_reference.json"), "w", newline="\n") as f:
        json.dump({"about": "core/tools/wp57/reduce_models.py: the reduced models of the training vessels", "parts": parts}, f, indent=1)
        f.write("\n")
    print(len(wanted), "parts,", len(done), "models,", sum(v[1] for v in done.values()), "bytes")


if __name__ == "__main__":
    main()
