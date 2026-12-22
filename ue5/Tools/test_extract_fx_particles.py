#!/usr/bin/env python
"""WP-UE-16c: tests extract_fx_particles.py on SYNTHETIC type trees (ctest tools.ue5_fx_extract). No game data, no UnityPy: what this
shows is the tool's logic (name collection, object tree, base values, what it reports as missing, its exit status), not that the real
prefabs have these shapes.

    python -I ue5/Tools/test_extract_fx_particles.py [--mirror core/testdata/GameData-mirror] [--fixture core/tests/data/wpue16c]
    python -I ue5/Tools/test_extract_fx_particles.py --write-fixture core/tests/data/wpue16c

--write-fixture runs the tool's extraction over the synthetic prefabs for every name the mirror cfgs ask for (but ABSENT) and writes
<dir>/fx/particles.json, the input of the core tests and of ctest capi.fx_legacy*. Every value in it is derived from the prefab's name.
"""
import argparse
import io
import json
import os
import shutil
import sys
import tempfile
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extract_fx_particles as E  # noqa: E402

REPO = os.path.dirname(os.path.dirname(HERE))
ABSENT = {"fx_exhaustSparks_flameout"}   # left out of the synthetic data: the unresolved path


def fnv(s):
    h = 0xcbf29ce484222325
    for b in s.encode():
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return h


def mmc(lo, hi, mode=3):
    return {"minMaxState": mode, "minScalar": lo, "scalar": hi}


def particle_system(seed):
    h = fnv(seed)
    return {"InitialModule": {"startSize": mmc(0.125 * (1 + h % 5), 0.25 * (3 + h % 7)),
                              "startLifetime": mmc(0.5 * (1 + (h >> 8) % 4), 0.5 * (5 + (h >> 12) % 4))},
            "EmissionModule": {"rateOverTime": mmc(0.0, float(20 + (h >> 16) % 40), 0), "m_BurstCount": int((h >> 24) % 5 == 0)},
            "VelocityModule": {"x": mmc(0.0, 0.0, 0), "y": mmc(0.0, -0.5 * ((h >> 28) % 4), 0), "z": mmc(0.0, 0.25 * ((h >> 32) % 6), 0)},
            "SyntheticNote": "made up by test_extract_fx_particles.py"}


class FakeSource:
    """The UnitySource interface over dictionaries. A spec: name -> node; node = {name, ps, light, active, pos, rot, scale, children}."""

    def __init__(self, specs):
        self.trees, self.comps, self.kids, self.roots = {}, {}, {}, {}
        self.next = 0
        for name, spec in specs.items():
            self.roots[name.lower()] = (self.add(name, spec), "synthetic", "effects/" + name.lower())

    def key(self):
        self.next += 1
        return ("synthetic.assets", self.next)

    def add(self, prefab, node):
        go = self.key()
        self.trees[go] = {"m_Name": node.get("name", prefab), "m_IsActive": node.get("active", True)}
        t = self.key()
        pos, rot, scale = node.get("pos", (0, 0, 0)), node.get("rot", (0, 0, 0, 1)), node.get("scale", (1, 1, 1))
        self.trees[t] = {"m_LocalPosition": dict(zip("xyz", pos)), "m_LocalRotation": dict(zip("xyzw", rot)),
                         "m_LocalScale": dict(zip("xyz", scale))}
        comps = [("Transform", t)]
        if "ps" in node:
            k = self.key()
            self.trees[k] = node["ps"]
            comps.append(("ParticleSystem", k))
        if "light" in node:
            k = self.key()
            self.trees[k] = {"m_Intensity": node["light"], "m_Range": 10.0}
            comps.append(("Light", k))
        self.comps[go] = comps
        self.kids[go] = [self.add(prefab, c) for c in node.get("children", [])]
        return go

    def tt(self, key):
        return self.trees[key]

    def components(self, go):
        return self.comps[go]

    def children(self, go):
        return self.kids[go]

    def origin(self, key):
        return {"file": key[0], "pathID": key[1], "type": "synthetic"}

    def prefab_index(self):
        return self.roots

    def renderer(self, key, name, missing):
        return None

    def script(self, key, name, missing):
        return {"class": "?", "data": None}


def synthetic_spec(name):
    """One made-up prefab per name, in the shapes PartLoader.cs:826 distinguishes."""
    h = fnv(name)
    scale = 0.5 * (1 + h % 3)
    if "Light" in name:
        return {"light": 0.25 * (2 + h % 6), "scale": (scale, scale, scale)}
    if name == "fx_smokeTrail_light":    # no system on the root: the children's, the inactive one left out
        return {"scale": (scale, scale, scale), "children": [
            {"name": "puff", "ps": particle_system(name + "/puff"), "pos": (0.0, 0.25, 0.5), "rot": (0.0, 0.0, 0.6, 0.8), "scale": (2, 2, 2)},
            {"name": "off", "ps": particle_system(name + "/off"), "active": False},
            {"name": "core", "ps": particle_system(name + "/core"), "pos": (0.125, 0.0, 0.0)}]}
    return {"ps": particle_system(name), "scale": (scale, scale, scale)}


def fixture(mirror):
    names = E.needed_names(os.path.join(mirror, "GameData"))
    wanted = {n: w for n, w in names.items() if n not in ABSENT}
    doc = E.extract(FakeSource({n: synthetic_spec(n) for n in wanted}), wanted)
    doc["SYNTHETIC"] = "made-up values from ue5/Tools/test_extract_fx_particles.py --write-fixture; NOT KSP particle data"
    return doc


failures = 0


def check(cond, what):
    global failures
    if not cond:
        failures += 1
        print("FAILED: " + what)


def test_logic(mirror):
    names = E.needed_names(os.path.join(mirror, "GameData"))
    legacy = sorted(n for n in names if n.startswith("fx_"))
    check(len(legacy) >= 17, "the mirror cfgs name at least 17 fx_ prefabs, got %d" % len(legacy))
    for n in ("fx_exhaustFlame_blue", "fx_gasBurst_white", "fx_exhaustSparks_flameout_2"):
        check(n in names, n + " is asked for")
    check("Firework_01_Classic" not in names, "a prefabName outside a PREFAB_ effect (ModulePartFirework) is not an effect prefab")
    check("fxOffset" not in names and "fxPrefix" not in names, "module fields are not prefab names")
    parsed = E.parse_cfg_names("PART\n{\n MODULE\n {\n  name = ModuleRCS\n }\n EFFECTS {\n running {\n PREFAB_PARTICLE\n {\n"
                               "  prefabName = fx_a // c\n }\n }\n }\n fx_b = 0,0,0, 0,1,0, running\n}\n", {}, "x.cfg")
    check(set(parsed) == {"fx_a", "fx_b", E.RCS_DEFAULT_PREFAB}, "parsed names: %s" % sorted(parsed))

    spec = {"a": {"ps": particle_system("a"), "children": [{"name": "c", "ps": particle_system("c")}, {"name": "c"}]},
            "bare": {"children": [{"name": "c"}]},
            "bad": {"ps": {"InitialModule": {}}}}
    doc = E.extract(FakeSource(spec), {n: {"t.cfg"} for n in ("a", "bare", "bad", "gone")})
    check([o["path"] for o in doc["prefabs"]["a"]["objects"]] == ["", "c", "c#1"], "object paths")
    base = doc["prefabs"]["a"]["objects"][0]["particleSystem"]["base"]
    ps = spec["a"]["ps"]
    check(base["startSizeMin"] == ps["InitialModule"]["startSize"]["minScalar"], "startSizeMin")
    check(base["startLifetimeMax"] == ps["InitialModule"]["startLifetime"]["scalar"], "startLifetimeMax")
    check(base["rateOverTime"] == ps["EmissionModule"]["rateOverTime"]["scalar"], "rateOverTime")
    check(doc["prefabs"]["a"]["origin"]["route"] == "synthetic" and len(doc["prefabs"]["a"]["sha256"]) == 64, "origin and sha256")
    told = {(m["prefab"], m["what"].split()[0]) for m in doc["missing"]}
    check(("gone", "the") in told, "a prefab that is nowhere is reported")
    check(("bare", "a") in told, "a prefab without ParticleSystem or Light is reported")
    check(("bad", "ParticleSystem") in told, "a ParticleSystem of another shape is reported")
    check(doc["prefabs"]["bad"]["objects"][0]["particleSystem"] is None, "and not given values")

    # exit status and output of the command itself, with the synthetic source in place of the game copy
    tmp = tempfile.mkdtemp()
    real = E.UnitySource
    try:
        os.makedirs(os.path.join(tmp, "game", "KSP_x64_Data"))
        os.makedirs(os.path.join(tmp, "game", "GameData"))
        with open(os.path.join(tmp, "game", "GameData", "p.cfg"), "w") as f:
            f.write("PART\n{\n fx_a = 0,0,0, 0,1,0, running\n fx_gone = 0,0,0, 0,1,0, running\n}\n")

        class Exporter:
            entries, used_sources = {}, set()

        class Fake(FakeSource):
            unity_version, exporter = "synthetic", Exporter()

            def __init__(self, game, out, lib):
                super().__init__(Fake.specs)

            def provenance(self):
                return {}

        E.UnitySource = Fake
        for specs, status in (({"fx_a": spec["a"]}, 1), ({"fx_a": spec["a"], "fx_gone": spec["a"]}, 0)):
            Fake.specs = specs
            out = io.StringIO()
            with redirect_stdout(out):
                got = E.main(["--game", os.path.join(tmp, "game"), "--out", os.path.join(tmp, "out")])
            check(got == status, "exit status %s, expected %d" % (got, status))
            check(("fx_gone" in out.getvalue()) == (status == 1), "the missing prefab is named")
            with open(os.path.join(tmp, "out", "fx", "particles.json"), encoding="utf-8") as f:
                check(json.load(f)["schema"] == E.SCHEMA, "schema")
    finally:
        E.UnitySource = real
        shutil.rmtree(tmp)


def dump(doc):
    return json.dumps(doc, indent=1, sort_keys=True, allow_nan=False) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mirror", default=os.path.join(REPO, "core", "testdata", "GameData-mirror"))
    ap.add_argument("--fixture", default=os.path.join(REPO, "core", "tests", "data", "wpue16c"))
    ap.add_argument("--write-fixture")
    args = ap.parse_args()
    if args.write_fixture:
        print(E.write(fixture(args.mirror), os.path.join(args.write_fixture, "fx")))
        return 0
    test_logic(args.mirror)
    with open(os.path.join(args.fixture, "fx", "particles.json"), encoding="utf-8") as f:
        check(f.read().replace("\r\n", "\n") == dump(fixture(args.mirror)), "the committed fixture is what the tool writes")
    print("test_extract_fx_particles: %d failures (synthetic type trees only)" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
