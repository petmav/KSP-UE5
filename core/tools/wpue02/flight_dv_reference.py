"""Per-stage expectations of the flight delta-v on the launch pad for ctest capi.host (WP-UE-02).

Source: the in-game capture harness/captures/out2/deltav_readout.json (C5: VesselDeltaV in the EDITOR, Kerbin rows). The flight
scene has no capture. The columns taken here do not depend on where the vessel stands: vacuum delta-v, vacuum TWR (Kerbin's GeeASL),
stage masses and burn time. The actual and sea-level columns do and stay ungated. The crew row is the mass the hosted vessel lacks
(core does not port Part.FixedUpdate's crew mass), which the ctest takes off the captured stage masses.

    python -I core/tools/wpue02/flight_dv_reference.py
"""
import hashlib
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[3]
SRC = ROOT / "harness/captures/out2/deltav_readout.json"
OUT = ROOT / "core/tests/data/wpue02_kerbal_x_stages.csv"

raw = SRC.read_bytes()
tables = {t["name"]: t for t in json.loads(raw)["tables"]}
stages = tables["stages"]
cols = [c["name"] for c in stages["columns"]]
rows = [r if isinstance(r, dict) else dict(zip(cols, r)) for r in stages["rows"]]
out = [
    "# origin harness/captures/out2/deltav_readout.json sha256 " + hashlib.sha256(raw).hexdigest(),
    "# written by core/tools/wpue02/flight_dv_reference.py; craft_Kerbal_X, body Kerbin",
    "# stage,deltaVinVac,TWRVac,startMass,endMass (float32 bits),stageBurnTime (float64 bits)",
]
def table(name):
    t = tables[name]
    c = [x["name"] for x in t["columns"]]
    return [r if isinstance(r, dict) else dict(zip(c, r)) for r in t["rows"]]


# the crew the capture's editor manifest adds: the craft's total mass less the sum of its parts
craft = [r for r in table("craft") if r["craft_id"] == "craft_Kerbal_X"][0]
parts = [r for r in table("parts") if r["craft_id"] == "craft_Kerbal_X"]
out.append("crew,%.7f" % (craft["total_mass"] - sum(p["mass"] + p["resource_mass"] for p in parts)))
for r in rows:
    if r["craft_id"] == "craft_Kerbal_X" and r["body"] == "Kerbin" and r["deltaVinVac"] > 0:
        out.append("%d,%s,%s,%s,%s,%s" % (r["stage"], r["deltaVinVac_hex"], r["TWRVac_hex"], r["startMass_hex"], r["endMass_hex"],
                                          r["stageBurnTime_hex"]))
OUT.write_bytes(("\n".join(out) + "\n").encode())
print(len(out) - 4, "rows")
