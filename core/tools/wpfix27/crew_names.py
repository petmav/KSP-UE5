#!/usr/bin/env python3
"""WP-FIX-27: the kerbal name tables of CrewGenerator (TextAssets/CrewGenerator/en-us/*, CrewGenerator.cs:126) as the CREW_NAMES block of
kspcore_sc_set_prefab_data, read from a vanilla install (READ ONLY) with the loader and the reader of ue5/Tools/extract_career.py.
Usage: python -I crew_names.py <game_root> <harness/lib> <out dir>. Writes crew_names.cfg and crew_names.sources.json."""
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "ue5", "Tools"))
import extract_career as ec  # noqa: E402
import ksp_unity  # noqa: E402

game = ksp_unity.Game(sys.argv[1], sys.argv[2])
table = ec.resources(game)
names, sources = [], {}
for t in ec.NAME_TABLES:
    key, text = ec.text_asset(game, table, "TextAssets/CrewGenerator/%s/%s" % (ec.LANGUAGE, t))
    sources[t] = {"asset": key[0], "pathID": key[1], "sha256_of_file": ksp_unity.sha256_file(os.path.join(game.data_dir, key[0]))}
    names += text.rstrip("\n").split("\n")
data = ("\n".join(ec.block("CREW_NAMES", ["lastName = Kerman"] + names)) + "\n").encode("utf-8")
os.makedirs(sys.argv[3], exist_ok=True)
with open(os.path.join(sys.argv[3], "crew_names.cfg"), "wb") as f:
    f.write(data)
with open(os.path.join(sys.argv[3], "crew_names.sources.json"), "w", encoding="utf-8", newline="\n") as f:
    json.dump({"game": "vanilla KSP 1.12.5", "sha256": ksp_unity.sha256_bytes(data), "tables": sources}, f, indent=1)
    f.write("\n")
print("crew_names.cfg: %d bytes, %d lines" % (len(data), data.count(b"\n")))
