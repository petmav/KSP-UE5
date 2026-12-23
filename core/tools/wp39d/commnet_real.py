#!/usr/bin/env python
"""WP-39d: the hosted network with the game's own ground stations. The station file is game data that the extraction tool writes into the
extraction root (gitignored); without it this exits 77 (ctest "Skipped"). Otherwise it runs capi_commnet_real and recomputes, from the
sampled positions alone, which stations the probe has a link to and how strong each link is. No kspcore code: the range and strength
formulas as tools/wp39/commnet_reference.py holds them, radii from the golden body catalog, station places from the stock city table and
the file's own latitudes and longitudes. A station's height (terrain under it) is taken from the game's line ends and only bounded.

    python -I commnet_real.py --exe <capi_commnet_real> --work <dir> --game <GameData root> --data <dir> --reduced <dir>
        --craft=<probe.craft> --extraction-root <dir>

Standard library only.
"""
import argparse
import math
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.join(HERE, "..", "..")
sys.path.insert(0, os.path.join(CORE, "tools", "wp39"))
sys.path.insert(0, os.path.join(CORE, "tools", "wp39c"))
from commnet_reference import dsn_range  # noqa: E402
from check_links import clearance, radius, rotate  # noqa: E402

OCC_VAC, OCC_ATM = 0.9, 0.75   # CommNetParams.cs:15-24, the defaults
MARGIN = 5000.0                # a line passing a body this close is not judged
PLACE_TOLERANCE = 1500.0       # metres along the surface: the node's offset inside its city is not modelled here


def stations(text):
    out = []
    for block in re.findall(r"STATION\s*\{(.*?)\}", text, re.S):
        v = dict((k, s.strip()) for k, s in re.findall(r"^\s*(\w+)\s*=(.*)$", block, re.M))
        if "/" in v["object"]:   # a prefab of its own has no place (the host leaves it out too)
            out.append(v)
    return out


def direction(station):
    """unit vector in the body's frame"""
    if "cityLat" in station:
        lat, lon = math.radians(float(station["cityLat"])), math.radians(float(station["cityLon"]))
        return [math.cos(lat) * math.cos(lon), math.sin(lat), math.cos(lat) * math.sin(lon)]
    table = open(os.path.join(CORE, "src", "space_center", "pqs_city_data.cpp")).read()
    entry = table[table.index('"Kerbin", "%s",' % station["object"]):]
    v = [float(x) for x in re.search(r"\{(-?[0-9.]+)f, (-?[0-9.]+)f, (-?[0-9.]+)f\},", entry).groups()]
    n = math.sqrt(sum(x * x for x in v))
    return [x / n for x in v]


def main():
    ap = argparse.ArgumentParser()
    for name in ("exe", "work", "game", "data", "reduced", "craft", "extraction-root"):
        ap.add_argument("--" + name, required=True)
    a = ap.parse_args()
    path = os.path.join(a.extraction_root, "commnet", "commnet_stations.cfg")
    if not os.path.isfile(path):
        print("skipped: no %s (core/tools/wp39c/extract_commnet_homes.py writes it)" % path)
        return 77
    listed = stations(open(path, encoding="utf-8").read())
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(os.path.join(a.work, "saves"))
    samples = os.path.join(a.work, "samples.tsv")
    env = dict(os.environ, KSP_GAMEDATA_ROOT=a.game)
    subprocess.run([a.exe, a.game, a.data, a.reduced, os.path.join(a.work, "saves"), a.craft, path, samples, str(len(listed))],
                   check=True, env=env)

    cfg = open(os.path.join(a.game, "GameData", "Squad", "Parts", "Utility", "commDish88-88", "commDish88-88.cfg"),
               encoding="utf-8-sig").read()
    power = float(re.search(r"name = ModuleDataTransmitter.*?antennaPower = ([0-9.eE+]+)", cfg, re.S).group(1))
    kerbin_r, mun_r = radius("Kerbin"), radius("Mun")
    names = [s["nodeName"] for s in listed]
    assert len(set(names)) == len(names), "station names are not unique"

    blocks = []
    for line in open(samples, encoding="utf-8"):
        f = line.rstrip("\n").split("\t")
        if f[0] == "S":
            x = [float(v) for v in f[1:]]
            blocks.append((x[0:3], x[3:6], x[6:10], []))
        else:
            blocks[-1][3].append((f[1], f[2], [float(v) for v in f[3:6]], [float(v) for v in f[6:9]], float(f[9])))

    seen_at, judged, linked, cut, skipped, bad = {}, 0, 0, 0, 0, []
    for n, (probe, mun, q, lines) in enumerate(blocks):
        got = {}
        for from_name, to_name, p_from, p_to, strength in lines:
            for name, here, there, other in ((from_name, p_from, p_to, to_name), (to_name, p_to, p_from, from_name)):
                if name in names and other not in names:
                    got[name] = (here, there, strength)
        for s in listed:
            name = s["nodeName"]
            want_dir = rotate(q, direction(s))
            if name in got:
                pos = got[name][0]
                r = math.sqrt(sum(x * x for x in pos))
                miss = r and math.sqrt(sum((pos[i] / r - want_dir[i]) ** 2 for i in range(3))) * kerbin_r
                if miss > PLACE_TOLERANCE or not kerbin_r - 100.0 <= r <= kerbin_r + 8000.0:
                    bad.append((n, name, "place", miss, r - kerbin_r))
                seen_at[name] = r
            station = [want_dir[i] * seen_at.get(name, kerbin_r + 100.0) for i in range(3)]
            c = min(clearance(probe, station, [0.0, 0.0, 0.0], OCC_ATM * kerbin_r), clearance(probe, station, mun, OCC_VAC * mun_r))
            if abs(c) < MARGIN:
                skipped += 1
                continue
            judged += 1
            own = float(s["antennaPower"])
            reach = math.sqrt(power * (own if own > 0 else dsn_range(1.0)))
            distance = math.sqrt(sum((probe[i] - station[i]) ** 2 for i in range(3)))
            want = c > 0 and distance < reach
            linked += want
            cut += not want
            if want != (name in got):
                bad.append((n, name, "link", name in got, want))
            elif want:
                here, there, strength = got[name]
                d = math.sqrt(sum((here[i] - there[i]) ** 2 for i in range(3)))
                t = 1.0 - d / reach
                expect = t * t * (3.0 - 2.0 * t)
                if abs(expect - strength) > 1.0e-5 or abs(d - distance) > PLACE_TOLERANCE + 200.0:
                    bad.append((n, name, "strength", strength, expect, d, distance))
    print("commnet_real: %d stations, %d samples, %d station sights judged (%d linked, %d cut, %d too close to judge), %d seen, %d wrong"
          % (len(listed), len(blocks), judged, linked, cut, skipped, len(seen_at), len(bad)))
    for b in bad[:12]:
        print("  ", b[0], names.index(b[1]), b[2:])
    return 1 if bad or not linked or not cut or len(seen_at) != len(listed) else 0


if __name__ == "__main__":
    sys.exit(main())
