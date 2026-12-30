#!/usr/bin/env python3
"""WP-43d: the prefab values of the flight information panels, from the game's own assets (read only).

    python -I extract_panels.py <ue5/Tools> <game_root> <harness/lib> <out.json>

Written: the knowledge base apps in KnowledgeBase.appPrefabs order (flight scene, level7), the time warp controller's tooltip tags,
the flight clock's start mode, the portrait gallery's sizes and the temperature gauge's thresholds. Each entry records its asset file
and path id; the file's sha256 is in "sources".
"""
import json
import os
import sys

sys.path.insert(0, sys.argv[1])
import ksp_unity  # noqa: E402


def main():
    game = ksp_unity.Game(sys.argv[2], sys.argv[3])
    used = {}

    def fields(key):
        used[key[0]] = ksp_unity.sha256_file(os.path.join(game.data_dir, key[0]))
        out = game.mb_fields(key)
        out["_key"] = "%s:%d" % key
        return out

    def only(cls, file):
        hits = [k for k in game.all("MonoBehaviour", file=file) if game.mb_class(k).split(".")[-1] == cls]
        if len(hits) != 1:
            raise SystemExit("%s in %s: %d hits" % (cls, file, len(hits)))
        return fields(hits[0])

    base = only("KnowledgeBase", "level7")
    apps = []
    for p in base["appPrefabs"]:
        key = game.ptr("level7", p)
        a = fields(key)
        apps.append({"class": game.mb_class(key).split(".")[-1], "key": a["_key"], "appName": a["appName"], "appTitle": a["appTitle"],
                     "targetType": a["targetType"]})
    def labels(cls, names):
        item = only(cls, "sharedassets7.assets")
        out = {"key": item["_key"]}
        for n in names:
            out[n] = fields(game.ptr("sharedassets7.assets", item[n]))["m_text"]
        return out

    vessel_box = labels("KbItem_vesselInfo", ("txtPartcount", "txtMass"))
    unowned_box = labels("KbItem_unownedInfo", ("txtSizeClass", "txtSignalStrength", "txtLastSeen"))
    warp = only("UITimeWarpController", "sharedassets7.assets")
    met = only("METDisplay", "sharedassets7.assets")
    gallery = only("KerbalPortraitGallery", "sharedassets7.assets")
    gauge = only("TemperatureGauge", "sharedassets7.assets")
    doc = {
        "origin": "Kerbal Space Program 1.12.5, KSP_x64_Data",
        "apps": apps,
        "vessel_box": vessel_box,
        "unowned_box": unowned_box,
        "time_warp": {"key": warp["_key"], "stateTextHigh": warp["stateTextHigh"], "stateTextLow": warp["stateTextLow"],
                      "setInstant": warp["setInstant"]},
        "met_display": {"key": met["_key"], "displayUT": met["displayUT"]},
        "portrait_gallery": {"key": gallery["_key"], **{k: gallery[k] for k in ("PortraitWidth", "leftScreenEdge", "leftEdgePadding")}},
        "temperature_gauge": {"key": gauge["_key"], **{k: round(gauge[k], 6) for k in ("edgeHighlightThreshold", "gaugeThreshold")}},
        "sources": dict(sorted(used.items())),
    }
    with open(sys.argv[4], "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")


if __name__ == "__main__":
    main()
