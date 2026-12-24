#!/usr/bin/env python
"""WP-39c: the reference for capi.commnet. From the sampled positions alone it says for every sample whether the probe has a link home
(line of sight past the Mun and Kerbin, directly or over the relay) and how strong the direct link is, and compares that with what the game
said. No kspcore code: body radii from the golden body catalog, the KSC's place from the stock city table, ranges and antenna powers from
the part configs, the range and strength formulas as tools/wp39/commnet_reference.py holds them.

    python -I check_links.py samples.tsv probe_antenna.cfg
"""
import json
import math
import os
import re
import sys

CORE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(CORE, "tools", "wp39"))
from commnet_reference import dsn_range  # noqa: E402

OCC_VAC, OCC_ATM = 0.9, 0.75   # CommNetParams.cs:15-24, the defaults
MARGIN = 5000.0                # samples that pass a body this close are not judged: the station's height and the node offset


def radius(name):
    d = json.load(open(os.path.join(CORE, "..", "harness", "golden", "body_catalog", "body_catalog.json")))
    for t in d["tables"]:
        cols = [c["name"] if isinstance(c, dict) else c for c in t.get("columns", [])]
        if "Radius" not in cols:
            continue
        for row in t["rows"]:
            r = dict(zip(cols, row)) if isinstance(row, list) else row
            if name in (r.get("name"), r.get("bodyName"), r.get("body")):
                v = r["Radius"]
                return float.fromhex(v) if isinstance(v, str) and "x" in v else float(v)
    raise SystemExit("no radius of %s in the body catalog" % name)


def ksc_local(body_radius):
    text = open(os.path.join(CORE, "src", "space_center", "pqs_city_data.cpp")).read()
    m = re.search(r'"Kerbin", "Kerbin/KSC", .*?\{([-0-9.]+)f, ([-0-9.]+)f, ([-0-9.]+)f\}, ([0-9.]+),', text, re.S)
    v = [float(m.group(i)) for i in (1, 2, 3)]
    n = math.sqrt(sum(x * x for x in v))
    return [x / n * (body_radius + float(m.group(4))) for x in v]


def rotate(q, v):
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


def clearance(a, b, centre, r):
    """how far the segment a-b stays outside the sphere (negative: it goes through)"""
    d = [b[i] - a[i] for i in range(3)]
    t = max(0.0, min(1.0, sum((centre[i] - a[i]) * d[i] for i in range(3)) / sum(x * x for x in d)))
    return math.sqrt(sum((a[i] + t * d[i] - centre[i]) ** 2 for i in range(3))) - r


def main():
    path, antenna_cfg = sys.argv[1], sys.argv[2]
    cfg = open(antenna_cfg, encoding="utf-8-sig").read()
    power = float(re.search(r"name = ModuleDataTransmitter.*?antennaPower = ([0-9.eE+]+)", cfg, re.S).group(1))
    mun_r, kerbin_r = radius("Mun"), radius("Kerbin")
    local = ksc_local(kerbin_r)
    bad, judged, seen = [], 0, {"linked": 0, "cut": 0, "relayed": 0, "weak": 0}
    for n, line in enumerate(open(path)):
        f = line.rstrip("\n").split("\t")
        scenario = f[0]
        x = [float(v) for v in f[1:14]]
        probe, kerbin, q, relay = x[0:3], x[3:6], x[6:10], x[10:13]
        has_relay, connected, home, hops = (int(v) for v in f[14:18])
        strength, distance = float(f[18]), float(f[19])
        mun = [0.0, 0.0, 0.0]
        ksc = [kerbin[i] + rotate(q, local)[i] for i in range(3)]

        def sees(a, b):
            c = min(clearance(a, b, mun, OCC_VAC * mun_r), clearance(a, b, kerbin, OCC_ATM * kerbin_r))
            return None if abs(c) < MARGIN else c > 0

        direct = sees(probe, ksc)
        via = False
        if has_relay:
            up, down = sees(probe, relay), sees(relay, ksc)
            via = None if None in (up, down) else (up and down)
        if direct is None or (not direct and via is None):
            continue
        judged += 1
        want = bool(direct or via)
        seen["linked" if want else "cut"] += 1
        if bool(connected) != want or bool(home) != want:
            bad.append((n, scenario, "connected", connected, home, want))
            continue
        if want and hops == 1:
            d = math.sqrt(sum((probe[i] - ksc[i]) ** 2 for i in range(3)))
            if abs(d - distance) > 200.0:
                bad.append((n, scenario, "distance", distance, d))
            weak = scenario == "weak"
            reach = math.sqrt(power * (1.0e-4 if weak else 1.0) * dsn_range(1.0) * (3.0e-4 if weak else 1.0))
            t = 1.0 - distance / reach
            expect = t * t * (3.0 - 2.0 * t)
            seen["weak"] += weak
            if abs(expect - strength) > 1.0e-5:
                bad.append((n, scenario, "strength", strength, expect))
        elif want:
            seen["relayed"] += 1
    print("check_links: %d samples judged, %s, %d wrong" % (judged, seen, len(bad)))
    for b in bad[:10]:
        print("  ", b)
    if bad or not seen["linked"] or not seen["cut"] or not seen["weak"] or not seen["relayed"]:
        sys.exit(1)


if __name__ == "__main__":
    main()
