#!/usr/bin/env python3
"""WP-44c: writes core/tests/data/wp44c/fleet.tsv, the orbits of capi.tracking_station's vessels, from the in-game capture C8.

Source: harness/captures/out2/orbit_rails_ingame.json, table "initial" (KSP 1.12.5 orbits as the game held them); its sha256 is
written into the header line of the output. REF is the body's flightGlobalsIndex in a stock save (Kerbin 1, Mun 2).
Run: python -I core/tools/wp44c/make_fleet.py
"""
import hashlib
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[3]
SOURCE = "harness/captures/out2/orbit_rails_ingame.json"
OUT = ROOT / "core" / "tests" / "data" / "wp44c" / "fleet.tsv"
# capture case, vessel name, VesselType name, manoeuvre seconds after the save's UT (0: none)
FLEET = [
    ("kerbin_leo_circ_equ_a", "Low Probe", "Probe", 0),
    ("kerbin_gto_a", "Transfer Station", "Station", 0),
    ("kerbin_e081_sma4000km", "Survey Ship", "Ship", 1500),
    ("kerbin_hyp12_a", "Leaving Relay", "Relay", 0),
    ("mun_incl_ell_a", "Mun Lander", "Lander", 0),
]
REF = {"Kerbin": 1, "Mun": 2}


def main():
    raw = (ROOT / SOURCE).read_bytes()
    table = json.loads(raw)["tables"][0]
    cols = [c["name"] for c in table["columns"]]
    rows = {r[0]: dict(zip(cols, r)) for r in table["rows"]}
    digest = hashlib.sha256(raw.replace(b"\r\n", b"\n")).hexdigest()
    lines = [f"# source {SOURCE} sha256(LF) {digest}", "# name\ttype\tref\tsma\tecc\tinc\tlpe\tlan\tmna\tepoch\tmu\tnode_after"]
    for case, name, vtype, node in FLEET:
        r = rows[case]
        values = [r["semiMajorAxis"], r["eccentricity"], r["inclination"], r["argumentOfPeriapsis"], r["LAN"], r["meanAnomalyAtEpoch"],
                  r["epoch"], r["mu"]]
        lines.append("\t".join([name, vtype, str(REF[r["body"]])] + [repr(float(v)) for v in values] + [str(node)]))
    OUT.write_bytes(("\n".join(lines) + "\n").encode())
    print(f"{OUT}: {len(FLEET)} vessels")


if __name__ == "__main__":
    main()
