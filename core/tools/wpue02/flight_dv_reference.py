"""Per-stage expectations of the flight delta-v on the launch pad for ctest capi.host (WP-UE-02).

Source: the in-game capture harness/captures/out2/deltav_readout.json (C5: VesselDeltaV in the EDITOR, Kerbin rows). The flight
scene has no capture. The columns taken here do not depend on where the vessel stands: vacuum delta-v, vacuum TWR (Kerbin's GeeASL),
stage masses and burn time. The actual and sea-level columns do and stay ungated. The captured masses hold the three kerbals of the
editor's crew manifest (Part.FixedUpdate's editor branch, Part.cs:4100-4151); the hosted vessel flies with three kerbals too.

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
for r in rows:
    if r["craft_id"] == "craft_Kerbal_X" and r["body"] == "Kerbin" and r["deltaVinVac"] > 0:
        out.append("%d,%s,%s,%s,%s,%s" % (r["stage"], r["deltaVinVac_hex"], r["TWRVac_hex"], r["startMass_hex"], r["endMass_hex"],
                                          r["stageBurnTime_hex"]))
OUT.write_bytes(("\n".join(out) + "\n").encode())
print(len(out) - 3, "rows")
