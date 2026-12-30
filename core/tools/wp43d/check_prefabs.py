#!/usr/bin/env python3
"""WP-43d: the constants of the panels' sources are the prefab values extract_panels.py took from the game.

    python -I check_prefabs.py <core dir>
"""
import json
import pathlib
import re
import sys


def main():
    core = pathlib.Path(sys.argv[1])
    data = json.loads((core / "tests/data/wp43d_prefabs.json").read_text(encoding="utf-8"))
    host = (core / "src/host/panels_host.cpp").read_text(encoding="utf-8")
    kb = (core / "src/ui/kb_panels.cpp").read_text(encoding="utf-8")
    bad = []

    apps = [(a["appName"], a["appTitle"], a["targetType"]) for a in data["apps"] if a["targetType"] != 0]
    target = {"KSPCORE_KB_VESSEL": 1, "KSPCORE_KB_BODY": 2, "KSPCORE_KB_UNOWNED": 3}
    in_host = [(n, t, target[k]) for k, n, t in re.findall(r'\{KSPCORE_KB_APP_\w+, (KSPCORE_KB_\w+), "([^"]+)", "([^"]+)"\}', host)]
    if in_host != apps:
        bad.append("apps: %s != %s" % (in_host, apps))
    for name, key in (("kHigh", "stateTextHigh"), ("kLow", "stateTextLow")):
        body = re.search(name + r"\[8\] = \{(.*?)\};", host, re.S).group(1)
        if re.findall(r'"([^"]*)"', body) != data["time_warp"][key]:
            bad.append(name)
    gallery = data["portrait_gallery"]
    for constant, key in (("kPortraitWidth", "PortraitWidth"), ("kLeftScreenEdge", "leftScreenEdge"), ("kLeftEdgePadding", "leftEdgePadding")):
        if float(re.search(constant + r" = ([0-9.]+)f", host).group(1)) != gallery[key]:
            bad.append(constant)
    if data["met_display"]["displayUT"] != 0 or "bool clockUT_ = false;" not in (core / "src/host/panels_host.hpp").read_text(encoding="utf-8"):
        bad.append("met_display")
    # txtLastSeen is rewritten by the app at every update (KbApp_UnownedInfo.cs), so its prefab text is never seen
    seen = [v for k, v in list(data["vessel_box"].items()) + list(data["unowned_box"].items()) if k not in ("key", "txtLastSeen")]
    for tag in seen:
        if '"%s"' % tag not in kb:
            bad.append("box label " + tag)

    for line in bad:
        print("differs from the prefabs:", line)
    print("checked %d apps, 16 tooltips, the gallery and the box labels: %s" % (len(apps), "FAIL" if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
