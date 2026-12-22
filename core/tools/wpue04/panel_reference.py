"""WP-UE-04 reference for the resource panel and the screen-message queue: independent Python written from
KSP/UI/Screens/ResourceDisplay.cs, KSP/UI/Screens/ResourceItem.cs and ScreenMessages.cs (no kspcore import, never fed a C++ output).

Inputs are recorded game values: the part lists of the crafts of capture C8 (aero_forces_vessel.json, table `structure`), each part's
resources (name, amount, maxAmount, isVisible) from capture part_database.json (table `resources`), the frame times of capture C6
(thermal_step.json, `fixedDeltaTime`). How amounts change from step to step (drain, then refill) is a fixed rule below: the numbers are
the game's, the schedule is synthetic.

    python -I core/tools/wpue04/panel_reference.py  ->  core/tests/data/wpue04_panel_reference.json
"""
import hashlib
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hud_ref_math as M  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
CAP = os.path.join(ROOT, "harness", "captures", "out2")
SOURCES = {
    "c8": os.path.join(CAP, "aero_forces_vessel.json"),
    "parts": os.path.join(CAP, "part_database.json"),
    "c6": os.path.join(CAP, "thermal_step.json"),
    "dictionary": os.path.join(ROOT, "core", "testdata", "GameData-mirror", "GameData", "Squad", "Localization", "dictionary.cfg"),
    "resources_cfg": os.path.join(ROOT, "core", "testdata", "GameData-mirror", "GameData", "Squad", "Resources", "ResourcesGeneric.cfg"),
}
F, D = M.fhex, M.dhex


def table(path, name):
    d = json.load(open(path, encoding="utf-8"))
    t = [t for t in d["tables"] if t["name"] == name][0]
    cols = [c["name"] for c in t["columns"]]
    return [dict(zip(cols, r)) for r in t["rows"]]


def display_names():
    """RESOURCE_DEFINITION name -> displayName key (ResourcesGeneric.cfg)"""
    out, name = {}, None
    for line in open(SOURCES["resources_cfg"], encoding="utf-8-sig"):
        s = line.split("//")[0].strip()
        if s.startswith("name ") or s.startswith("name="):
            name = s.split("=", 1)[1].strip()
        elif s.startswith("displayName") and name:
            out[name] = s.split("=", 1)[1].strip()
    return out


def localize_number(value, fmt, is_float=False):
    neg, ip, fp = M.fmt_fixed(value, int(fmt[1:]), is_float)
    return ("-" if neg else "") + ip + ("." + fp if fp else "")


class Item:  # ResourceItem.cs
    def __init__(self, rid, name_key):
        text = M.loc(name_key)
        caret = text.rfind("^")  # LingoonaGrammarExtensions.LocalizeRemoveGender
        self.id, self.name = rid, text if caret < 0 else text[:caret]
        self.first, self.previous, self.delta, self.smoothed = True, 0.0, 0.0, 0.0

    def fixed_update(self, current, total, dt):
        self.current, self.total = current, total
        self.value = current / total if total != 0.0 else (float("nan") if current == 0.0 else float("inf"))
        if not self.first:
            self.delta = M.f32(M.f32(self.previous - current) * (1.0 / dt))
            t = M.f32(dt * 50.0)
            t = 0.0 if t < 0.0 else 1.0 if t > 1.0 else t  # Mathf.Lerp clamps t
            self.smoothed = M.f32(self.smoothed + (self.delta - self.smoothed) * t)
        else:
            self.delta = self.smoothed = 0.0
            self.first = False
        self.previous = current

    def texts(self):
        def black(s):
            return "<color=#000000>" + s + "</color>"

        amount = black(localize_number(self.current, "F0" if self.current > 100.0 else "F2"))
        maximum = black(localize_number(self.total, "F0" if self.total > 100.0 else "F2"))
        if self.smoothed == 0.0:
            rate = black("(0)")
        elif self.smoothed < 0.0:
            rate = "<color=#110000>(-" + localize_number(self.smoothed, "F2", True) + ")</color>"
        else:
            rate = "<color=#000011>(" + localize_number(self.smoothed, "F2", True) + ")</color>"
        return amount, maximum, rate


def craft_parts():
    res = {}
    for r in table(SOURCES["parts"], "resources"):
        res.setdefault(r["part"], []).append(
            (r["name"], M.from_dhex(r["amount_hex"]), M.from_dhex(r["maxAmount_hex"]), bool(r["isVisible"])))
    crafts = {}
    for r in table(SOURCES["c8"], "structure"):
        crafts.setdefault(r["craft"], []).append((r["part_index"], r["part"]))
    out = {c: ([res.get(p, []) for _, p in sorted(v)], 120) for c, v in crafts.items()}
    # every stock part with resources on its own (the panel of a one-part vessel: the small totals the crafts do not reach)
    for p in sorted(res):
        out["part:" + p] = ([res[p]], 8)
    return out


def run_resources():
    names = display_names()
    ids = {n: i + 1 for i, n in enumerate(sorted(names))}  # a stable id per definition; only its identity matters
    dts = [M.from_fhex(r["fixedDeltaTime_hex"]) for r in table(SOURCES["c6"], "vessel")][:4] or [M.f32(0.02)]
    sessions = []
    for craft, (parts, step_count) in sorted(craft_parts().items()):
        # CreateResourceList: a HashSet filled from the parts and their resources back to front
        order = []
        for part in reversed(parts):
            for name, _a, _m, visible in reversed(part):
                if visible and name not in order:
                    order.append(name)
        items = [Item(ids[n], names[n]) for n in order]
        steps = []
        half = step_count // 2
        for k in range(step_count):
            dt = dts[k % len(dts)]
            # drain part j by (k * (1 + j % 7)) / 400 of its recorded amount up to the half of the session, then refill at twice that pace
            phase = k if k < half else max(0, half - 2 * (k - half))
            amounts = [[D(max(0.0, a - a * (phase * (1 + j % 7)) / 400.0)) for _n, a, _m, _v in part] for j, part in enumerate(parts)]
            rows = []
            for name, item in zip(order, items):
                current = total = 0.0
                for j in range(len(parts) - 1, -1, -1):  # ResourceItem.cs:101: parts back to front
                    for r, (n, _a, m, _v) in enumerate(parts[j]):
                        if n == name:
                            total += m
                            current += M.from_dhex(amounts[j][r])
                item.fixed_update(current, total, dt)
                amount, maximum, rate = item.texts()
                rows.append([item.id, item.name, D(current), D(total), F(M.f32(item.value)), F(item.smoothed), amount, maximum, rate])
            steps.append({"dt": F(dt), "amounts": amounts, "rows": rows})
        sessions.append({"craft": craft,
                         "parts": [[[ids[n], names[n], D(m), v] for n, _a, m, v in part] for part in parts], "steps": steps})
    return sessions


def run_messages():
    """ScreenMessages.cs: PostMessage (:327) and the expiry pass of Update (:108); every message counts as laid out"""
    keys = ["#autoLOC_180095", "#autoLOC_7001411", "#autoLOC_501000", "#autoLOC_501001", "#autoLOC_501002"]
    texts = [M.loc(k) for k in keys]
    frames = [M.from_fhex(r["fixedDeltaTime_hex"]) for r in table(SOURCES["c6"], "vessel")][:16] or [M.f32(0.02)]
    now, active, steps = 0.0, [], []
    for k in range(900):
        posts = []
        if k % 37 == 0 or k % 53 == 5:
            n = (k * 7 + k // 53) % len(texts)
            duration, style = [1.0, 2.5, 3.0, 5.0][(k // 37) % 4], (k // 11) % 5
            posts.append([texts[n], F(duration), style])
            for m in active:
                if m[0] == texts[n]:  # the same text: reused, keeps its duration
                    m[2], m[3] = now, style
                    break
            else:
                active.append([texts[n], duration, now, style])
        i = len(active)
        while i > 0:
            i -= 1
            m = active[i]
            if m[2] == 0.0:
                m[2] = now
            if now >= m[2] + m[1]:
                del active[i]
        steps.append({"now": F(now), "posts": posts, "active": [[m[0], F(m[1]), F(m[2]), m[3]] for m in active]})
        now = M.f32(now + frames[k % len(frames)])
    return steps


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def main():
    out = {
        "about": "WP-UE-04 reference (core/tools/wpue04/panel_reference.py): resource panel and screen messages",
        "origin": {k: {"path": os.path.relpath(p, ROOT).replace(os.sep, "/"), "sha256": sha(p)} for k, p in SOURCES.items()},
        "resources": run_resources(),
        "messages": run_messages(),
    }
    dst = os.path.join(ROOT, "core", "tests", "data", "wpue04_panel_reference.json")
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, separators=(",", ":"), ensure_ascii=False)
    print("sessions:", len(out["resources"]), "resource rows:", sum(len(t["rows"]) for s in out["resources"] for t in s["steps"]),
          "message steps:", len(out["messages"]))
    print("wrote", dst, os.path.getsize(dst), "bytes, sha256", sha(dst))


if __name__ == "__main__":
    main()
