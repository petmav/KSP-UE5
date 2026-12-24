#!/usr/bin/env python3
"""WP-48a: the hosted flights of core/tests/capi/capi_lights.c and their judge, written from the C# (no core code).

  --cases DIR   writes DIR/*.craft (test craft of stock parts), DIR/cases.txt (the script), DIR/mucollider_reference.json, DIR/*.mu and
                DIR/data: SYNTHETIC stand-ins for part models whose .mu is an empty stub in the GameData mirror (nodes with a Light or a
                MeshRenderer, named as the cfg names them; the lamp numbers are made up). DIR/data is core/data hard-linked, with those
                nodes added to the reduced SmallGearBay rig of core/data/wheel_models. No data of the game's models beyond that rig.
  --judge DUMP  recomputes what was watched: ModuleLight.cs FixedUpdate / SetLightState / Blink, ModuleColorChanger.cs FixedUpdate /
                SetState, ModuleStatusLight.cs SetStatus, ModuleAblator.cs UpdateColor, ModuleResourceHandler's demand.
"""
import argparse
import importlib.util
import json
import math
import os
import pathlib
import shutil
import struct
import sys

CORE = pathlib.Path(__file__).resolve().parents[2]
PARTS = CORE / "testdata" / "GameData-mirror" / "GameData" / "Squad" / "Parts"


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    argv, sys.argv = sys.argv, [str(path)]
    spec.loader.exec_module(module)
    sys.argv = argv
    return module


TABLES = load("wp48a_tables", pathlib.Path(__file__).with_name("tables_reference.py"))
WP28C = load("wp28c", CORE / "tools" / "wp28c" / "processing_flight_reference.py")


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


# ------------------------------------------------------------------------------------------------------------------ synthetic models
TYPE_LIGHT, RANGE, ANGLE = 0, 40.0, 70.0


def s_(t):
    return bytes([len(t)]) + t.encode("ascii")


def light_entry(intensity):
    return struct.pack("<iiff4fif", 23, TYPE_LIGHT, intensity, RANGE, 1.0, 1.0, 1.0, 1.0, -1, ANGLE)


RENDERER = struct.pack("<iBBi", 8, 1, 1, 0)


def node(name, entries=b"", children=()):
    out = s_(name) + struct.pack("<10f", 0, 0, 0, 0, 0, 0, 1, 1, 1, 1) + entries
    for c in children:
        out += struct.pack("<i", 0) + c + struct.pack("<i", 1)
    return out


def mu(root):
    return struct.pack("<ii", 76543, 5) + s_("synthetic WP-48a model") + root


def lamp_model(name, renderer, light="spotlight"):
    return mu(node(name, children=[node(renderer, RENDERER), node(light, light_entry(0.0))]))


# mu file -> (origin below GameData/Squad, bytes)
MODELS = {
    "dome.mu": ("Parts/Utility/Lights/Assets/light_04.mu", lamp_model("dome", "light_04")),
    "spot.mu": ("Parts/Utility/spotLightMk1_v2/model.mu", lamp_model("spot", "lightMesh")),
    "ground.mu": ("Parts/Utility/Lights/Assets/light_12.mu",
                  mu(node("ground", children=[node("light_12.002", children=[node("Lamp", RENDERER, [node("spotlight", light_entry(0.0))])])]))),
    "port.mu": ("Parts/Utility/dockingPort/dockingPort.mu", mu(node("port", children=[node("ring", RENDERER)]))),
    "pod.mu": ("Parts/Command/mk1pod_v2/Mk1Pod_v2.mu", mu(node("pod", children=[node("window", RENDERER)]))),
    "shield.mu": ("Parts/Aero/HeatShield/HeatShield1.mu", mu(node("shield", children=[node("skin", RENDERER)]))),
}
GEAR_RIG = "SmallGearBay__GearSmall.mu"


def patch_gear(data):
    """adds a Light to the rig's "Spotlight" node and a MeshRenderer to "BrakeIndicator", "Lamp" and the flare node"""
    flare = "Flare" if s_("Flare") in data else "flare"
    for name, entry in (("Spotlight", light_entry(0.75)), ("BrakeIndicator", RENDERER), ("Lamp", RENDERER), (flare, RENDERER)):
        at = data.index(s_(name)) + 1 + len(name) + 40
        data = data[:at] + entry + data[at:]
    return data, flare


def link_data(folder):
    """core/data as hard links (a copy where the file system has none), the gear rig replaced by the patched one"""
    target = folder / "data"
    shutil.rmtree(target, ignore_errors=True)
    for src in sorted((CORE / "data").rglob("*")):
        dst = target / src.relative_to(CORE / "data")
        if src.is_dir():
            dst.mkdir(parents=True, exist_ok=True)
            continue
        dst.parent.mkdir(parents=True, exist_ok=True)
        if src.name == GEAR_RIG:
            data, _ = patch_gear(src.read_bytes())
            dst.write_bytes(data)
            continue
        try:
            os.link(src, dst)
        except OSError:
            shutil.copyfile(src, dst)


def flare_name():
    return "Flare" if s_("Flare") in (CORE / "data" / "wheel_models" / GEAR_RIG).read_bytes() else "flare"


# ------------------------------------------------------------------------------------------------------------------------- the craft
def craft(name, stack, radial=(), pairs=()):
    """wp28c's craft writer; pairs: (i, j) indices of parts that are symmetry counterparts"""
    text = WP28C.craft(name, stack, radial)
    names = stack + [r[0] for r in radial]
    ident = lambda i: "%s_%d" % (names[i], 4294900000 + 2 * i)
    for a, b in pairs:
        for x, y in ((a, b), (b, a)):
            head = "\tpart = %s\n" % ident(x)
            start = text.index(head)
            at = text.index("\tsymMethod = Radial\n", start)
            text = text[:at] + "\tsym = %s\n" % ident(y) + text[at:]
    return text


CORE_PART = "probeCoreOcto2.v2"
SIDE = lambda part, parent, x: (part, parent, (x, 0.0, 0.0))


def crafts():
    return {
        "spots": craft("WP48a spots", [CORE_PART, "batteryBankLarge"],
                       [SIDE("spotLight1.v2", 1, 0.7), SIDE("spotLight1.v2", 1, -0.7)], pairs=((2, 3),)),
        "ground": craft("WP48a ground", [CORE_PART, "batteryBankLarge"], [SIDE("groundLight1", 1, 0.7), SIDE("domeLight1", 1, -0.7)]),
        "changers": craft("WP48a changers", ["dockingPort2", "mk1pod.v2", "batteryBankLarge", "HeatShield1"]),
        "gear": craft("WP48a gear", [CORE_PART, "batteryBankLarge"], [SIDE("SmallGearBay", 1, 0.7)]),
        "staged": craft("WP48a staged", [CORE_PART, "batteryBankLarge", "Decoupler.1", "fuelTank"], [SIDE("spotLight1.v2", 3, 0.7)]),
        "hundred": craft("WP48a hundred", [CORE_PART, "batteryBankLarge"],
                         [("spotLight1.v2", 1, (0.7 * math.cos(i * 0.628), 0.1 * (i // 10) - 0.45, 0.7 * math.sin(i * 0.628))) for i in range(100)]),
    }


# ------------------------------------------------------------------------------------------------------------------------ the script
KEY_U, KEY_B, KEY_G = 117, 98, 103


def script():
    out = []
    say = lambda *w: out.append("\t".join(str(x) for x in w))
    both = lambda what: [say("watch", "spotLight1.v2", i, what) for i in (0, 1)]

    # the switch, the fade, the demand, running out, the charge coming back
    say("case", "drain")
    say("craft", "spots.craft")
    say("quick")
    say("resource", "batteryBankLarge", 0, "ElectricCharge", 0.4)
    say("resource", CORE_PART, 0, "ElectricCharge", 0)
    say("write", "drain")
    say("fly", "drain")
    say("watch", CORE_PART, 0, "total ElectricCharge")
    both("lamp spotlight")
    both("mc lightMesh _EmissiveColor")
    both("ModuleLight[0].isOn")
    say("frames", 20)
    say("key", KEY_U)
    say("frames", 400)
    say("key", KEY_U)
    say("frames", 5)
    say("key", KEY_U)
    say("frames", 5)

    say("case", "recharge")
    say("craft", "spots.craft")
    say("watch", "batteryBankLarge", 0, "res ElectricCharge")
    both("lamp spotlight")
    both("ModuleLight[0].isOn")
    say("key", KEY_U)
    say("frames", 100)
    say("flow", "batteryBankLarge", 0, "ElectricCharge", 0)
    say("flow", CORE_PART, 0, "ElectricCharge", 0)
    say("frames", 20)
    say("flow", "batteryBankLarge", 0, "ElectricCharge", 1)
    say("frames", 100)
    say("key", KEY_U)
    say("frames", 5)
    say("key", KEY_U)
    say("frames", 100)

    # colour picker with symmetry, blinking, save, load, space center
    say("case", "persist")
    say("craft", "spots.craft")
    both("lamp spotlight")
    both("mc lightMesh _EmissiveColor")
    both("ModuleLight[0].isOn")
    both("ModuleLight[0].isBlinking")
    both("ModuleLight[0].blinkRate")
    say("key", KEY_U)
    say("frames", 60)
    say("color", "spotLight1.v2", 0, "ModuleLight", "0.2,0.4,0.6")
    say("frames", 5)
    say("field", "spotLight1.v2", 0, "ModuleLight", "blinkRate", 0.5)
    say("press", "spotLight1.v2", 0, "ToggleBlink")
    say("frames", 260)
    say("save", "persist")
    say("fly", "persist")
    say("frames", 120)
    say("spacecenter")
    say("frames", 120)

    # pitch and rotation, a second kind of blinking lamp
    say("case", "ground")
    say("craft", "ground.craft")
    say("watch", "groundLight1", 0, "rot light_12.002")
    say("watch", "groundLight1", 0, "rot Lamp")
    say("watch", "groundLight1", 0, "lamp spotlight")
    say("watch", "domeLight1", 0, "lamp spotlight")
    say("field", "groundLight1", 0, "ModuleLight", "rotationAngle", 90)
    say("field", "groundLight1", 0, "ModuleLight", "pitchAngle", 20)
    say("frames", 3)
    say("key", KEY_U)
    say("frames", 60)

    # colour changers: the Light group, and the heat shield's char
    say("case", "changers")
    say("craft", "changers.craft")
    say("quick")
    say("resource", "HeatShield1", 0, "Ablator", 100)
    say("write", "changers")
    say("fly", "changers")
    say("frames", 30)
    say("watch", "dockingPort2", 0, "mc ring _EmissiveColor")
    say("watch", "mk1pod.v2", 0, "mc window _EmissiveColor")
    say("watch", "HeatShield1", 0, "mc skin _BurnColor")
    say("watch", "HeatShield1", 0, "res Ablator")
    say("frames", 10)
    say("key", KEY_U)
    say("frames", 80)
    say("key", KEY_U)
    say("frames", 80)

    say("case", "gear")
    say("craft", "gear.craft")
    say("watch", "SmallGearBay", 0, "lamp Spotlight")
    say("watch", "SmallGearBay", 0, "mc BrakeIndicator _EmissiveColor")
    say("watch", "SmallGearBay", 0, "mc %s _TintColor" % flare_name())
    say("watch", "SmallGearBay", 0, "ModuleLight[0].isOn")
    say("watch", "SmallGearBay", 0, "ModuleWheelDeployment[0].stateString")
    say("frames", 5)
    say("key", KEY_U)
    say("frames", 60)
    say("key", KEY_B)
    say("frames", 5)
    say("key", KEY_G)
    say("frames", 600)
    say("key", KEY_G)
    say("frames", 600)

    # the lamp's part leaves the vessel, then is destroyed
    say("case", "staged")
    say("craft", "staged.craft")
    say("watch", "spotLight1.v2", 0, "lamp spotlight")
    say("key", KEY_U)
    say("frames", 60)
    say("press", "Decoupler.1", 0, "Decouple")
    say("frames", 100)
    say("case", "destroyed")
    say("craft", "spots.craft")
    both("lamp spotlight")
    say("watch", CORE_PART, 0, "count")
    say("key", KEY_U)
    say("frames", 40)
    say("console", "/setposition Kerbin -0.0972 -74.5575 400 force")
    say("frames", 700)

    say("case", "hundred")
    say("craft", "hundred.craft")
    say("time", "off", 200)
    say("key", KEY_U)
    say("frames", 80)
    say("time", "on", 200)

    # the editor: the picker and blinking with symmetry, no electricity
    say("case", "editor")
    say("editor", "spots.craft")
    both("lamp spotlight")
    both("mc lightMesh _EmissiveColor")
    say("press", "spotLight1.v2", 0, "ToggleLights")
    say("frames", 5)
    say("color", "spotLight1.v2", 0, "ModuleLight", "1,0.5,0.25")
    say("frames", 5)
    say("press", "spotLight1.v2", 0, "ToggleBlink")
    say("frames", 160)
    return "".join(line + "\n" for line in out)


def write_cases(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for name, text in crafts().items():
        (folder / (name + ".craft")).write_text(text, encoding="utf-8", newline="\n")
    parts = {}
    for file, (origin, data) in MODELS.items():
        (folder / file).write_bytes(data)
        parts[file] = {"mu": {"origin": origin, "note": "synthetic, see core/tools/wp48a/lights_reference.py"}, "reduced": {"file": file}}
    (folder / "mucollider_reference.json").write_text(json.dumps({"parts": parts}), encoding="utf-8")
    link_data(folder)
    (folder / "cases.txt").write_text(script(), encoding="utf-8", newline="\n")
    shutil.rmtree(folder / "ksp", ignore_errors=True)


# ------------------------------------------------------------------------------------------------------------------------- the judge
ON, ENABLED = 1, 2
FAILED = []
CHECKS = [0]


def check(cond, message):
    CHECKS[0] += 1
    if not cond:
        FAILED.append(message)
    return cond


class Lamp:
    def __init__(self, text):
        v = text.split(";")
        self.flags = int(v[0])
        self.color = [f32(float(x)) for x in v[1:5]]
        self.intensity, self.range, self.angle = (f32(float(x)) for x in v[5:8])
        self.type = int(v[8])
        self.on = bool(self.flags & ON)
        self.enabled = bool(self.flags & ENABLED)


def rgba(text):
    v = text.split(";")
    return [f32(float(x)) for x in v[:4]]


def lerp(a, b, t):
    """Mathf.Lerp / Color.Lerp under Mono's float rule"""
    t = min(max(t, 0.0), 1.0)
    return f32(a + (b - a) * t)


def lerp_color(a, b, t):
    return [lerp(x, y, t) for x, y in zip(a, b)]


BLACK = [0.0, 0.0, 0.0, 1.0]
DT = f32(0.02)


def read_dump(path):
    cases = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        t = line.split("\t")
        c = cases.setdefault(t[1], {"rows": [], "head": [], "other": []})
        if t[0] == "H":
            c["head"] = t[5:]
        elif t[0] == "S":
            row = {"n": int(t[2]), "dt": float(t[3])}
            row.update(zip(c["head"], t[5:]))
            c["rows"].append(row)
        else:
            c["other"].append(t)
    return cases


def column(rows, key):
    return [r[key] for r in rows if key in r]


def fade_in(lamps, colors, color, speed, what):
    """from the first frame with the lamp on: ModuleLight.FixedUpdate's Lerp of the intensity and of the emissive colour"""
    first = next(i for i, l in enumerate(lamps) if l.on)
    step = f32(speed * DT)
    for start in (0, 1):  # whether the frame of the key press already had a physics step
        current, time, ok = 0.0, 0.0, True
        for k in range(first, len(lamps)):
            if k > first or start:
                time = f32(time + DT)
                current = lerp(current, 1.0, step)
            t = f32(time / speed)
            ok = ok and lamps[k].intensity == current and lamps[k].on
            if colors is not None and 0 < time and t < 1.0:
                ok = ok and rgba(colors[k]) == lerp_color(BLACK, color, t)
            if colors is not None and t >= 1.0 + 0.05:
                ok = ok and max(abs(a - b) for a, b in zip(rgba(colors[k])[:3], color[:3])) < 0.02
            if not ok or k - first > 250:
                break
        if ok:
            check(True, what)
            return
    check(False, "%s: fade in, first lamps %s" % (what, [(l.on, l.intensity) for l in lamps[first:first + 4]]))


WHITE = [f32(0.875), f32(0.875), f32(0.875), 1.0]


def judge_drain(c):
    rows = c["rows"]
    ec = [float(r[CORE_PART + "/0/total ElectricCharge"]) for r in rows]
    a = [Lamp(r["spotLight1.v2/0/lamp spotlight"]) for r in rows]
    b = [Lamp(r["spotLight1.v2/1/lamp spotlight"]) for r in rows]
    mc = column(rows, "spotLight1.v2/0/mc lightMesh _EmissiveColor")
    for l in (a[0], b[0]):
        check(not l.on and l.intensity == 0.0, "drain: dark before the key")
        check((l.type, l.range, l.angle) == (TYPE_LIGHT, RANGE, ANGLE), "drain: type, range and angle of the model's light")
    on = [i for i, l in enumerate(a) if l.on]
    if not check(bool(on) and on[0] >= 19, "drain: key U switches on"):
        return
    check(all(b[i].on for i in on), "drain: both lamps")
    # the frames of the first run (the key is pressed twice more after the charge is gone)
    run = on[0]
    while run + 1 < len(a) and a[run + 1].on:
        run += 1
    later, on = [i for i in on if i > run], [i for i in on if i <= run]
    check(len(later) == 1, "drain: the second press of U finds no charge: on for one frame, then off again (%s)" % later)
    fade_in(a[:on[-1] + 1], mc[:on[-1] + 1], WHITE, f32(2.5), "drain")
    check(a[on[0]].color == [WHITE[0], WHITE[1], WHITE[2], 1.0], "drain: the lamp's colour")
    check(a[on[0]].enabled, "drain: castLight enables the light")
    # demand: 0.04 /s per lamp (cfg resourceAmount) times the physics step
    demand = f32(0.04) * float(DT)
    base = ec[0] - ec[1]
    check(abs(base - 0.03 * float(DT)) < 1e-6, "drain: only the probe core draws besides (%g)" % base)
    steps = [ec[i - 1] - ec[i] for i in range(on[1], on[-1])]
    check(all(abs(s - base - 2 * demand) < 1e-9 for s in steps), "drain: two lamps take 2 x 0.04 x dt per step: %s" % sorted(set(steps))[:4])
    expected = int(ec[on[0]] / (2 * demand + base))
    check(abs(len(on) - expected) <= 2, "drain: %d frames on, the charge lasts %d steps" % (len(on), expected))
    off = on[-1] + 1
    check(ec[off] < demand, "drain: out of charge")
    check(all(not a[i].on and not b[i].on for i in range(off, len(rows)) if i not in later), "drain: they stay off, the keys cannot light them without charge")
    check(all(r["spotLight1.v2/0/ModuleLight[0].isOn"] == "0" for i, r in enumerate(rows) if i > off and i not in later), "drain: isOn false")
    # ModuleLight.cs:1060: the intensity falls with lightDimSpeed
    check(a[off + 3].intensity == lerp(a[off + 2].intensity, 0.0, f32(f32(2.5) * DT)), "drain: the dimming step")
    check(a[-1].intensity < 0.02, "drain: dimmed out")


def judge_recharge(c):
    rows = c["rows"]
    bank = [float(r["batteryBankLarge/0/res ElectricCharge"]) for r in rows]
    a = [Lamp(r["spotLight1.v2/0/lamp spotlight"]) for r in rows]
    on = "".join("1" if l.on else "0" for l in a)
    runs = [r for r in on.split("0") if r]
    check(len(runs) == 2 and on.endswith("1"), "recharge: on, out, stays out, on again by the key: %d runs" % len(runs))
    first_off = on.index("0", on.index("1"))
    again = on.index("1", first_off)
    check(again - first_off > 110, "recharge: the charge coming back does not light the lamp (off for %d frames)" % (again - first_off))
    check(bank[first_off + 40] > 10.0, "recharge: there was charge again")
    check(bank[-1] < bank[again - 1], "recharge: draws again")


def judge_persist(c):
    rows = c["rows"]
    names = ["spotLight1.v2/%d/" % i for i in (0, 1)]
    picked = [f32(0.2), f32(0.4), f32(0.6), 1.0]
    presses = [t for t in c["other"] if t[0] == "F" or t[0] == "P"]
    check(all(t[-1] == "1" for t in presses) and len(presses) == 3, "persist: picker, slider and button offered: %s" % presses)
    lamps = [[Lamp(r[n + "lamp spotlight"]) for r in rows] for n in names]
    coloured = next(i for i, l in enumerate(lamps[0]) if l.color == picked)
    for i in (0, 1):
        check(all(l.color == picked for l in lamps[i][coloured:]), "persist: part %d keeps the picked colour through save, load and visit" % i)
        check(all(r[names[i] + "ModuleLight[0].blinkRate"] == "0.5" for r in rows[coloured + 6:]), "persist: blinkRate")
        check(all(r[names[i] + "ModuleLight[0].isBlinking"] == "1" for r in rows[coloured + 10:]), "persist: blinking after reload")
        check(all(l.on for l in lamps[i][5:]), "persist: stays on")
    # blinking: ModuleLight.cs:993 counts currentBlinkTime down by fixedDeltaTime and toggles at <= 0
    period, t = 0, f32(0.5)
    while t > 0.0:
        t = f32(t - DT)
        period += 1
    enabled = [l.enabled for l in lamps[0]]
    check(enabled == [l.enabled for l in lamps[1]], "persist: the counterparts blink together")
    edges = [i for i in range(coloured + 10, len(rows)) if enabled[i] != enabled[i - 1] and rows[i]["n"] == rows[i - 1]["n"] + 1]
    gaps = [b - a for a, b in zip(edges, edges[1:])]
    check(gaps.count(period) >= 8, "persist: the period is %d steps: %s" % (period, gaps))
    # (right after a load nothing was written yet: the material is the model's until the first physics step)
    mc = [rgba(r[names[0] + "mc lightMesh _EmissiveColor"]) if r[names[0] + "mc lightMesh _EmissiveColor"] != "-" else None for r in rows]
    check(all(mc[i][:3] == picked[:3] for i in edges[2:8] if enabled[i]), "persist: on phase shows the colour")
    check(all(mc[i][:3] == [0.0, 0.0, 0.0] for i in edges[2:8] if not enabled[i]), "persist: off phase is black")


def judge_ground(c):
    rows = c["rows"]
    h = math.radians(45.0)
    for key, want in (("groundLight1/0/rot light_12.002", (0.0, math.sin(h), 0.0, math.cos(h))),
                      ("groundLight1/0/rot Lamp", (math.sin(math.radians(10.0)), 0.0, 0.0, math.cos(math.radians(10.0))))):
        q = [float(x) for x in rows[-1][key].split(";")]
        check(max(abs(a - b) for a, b in zip(q, want)) < 1e-6, "ground: %s is %s" % (key, q))
    for part in ("groundLight1", "domeLight1"):
        l = Lamp(rows[-1][part + "/0/lamp spotlight"])
        check(l.on and l.enabled and l.intensity > 0.9, "ground: %s lit" % part)


def judge_changers(c):
    rows = c["rows"]
    for part, key, cfg in (("dockingPort2", "mc ring", "Utility/dockingPort/dockingPort.cfg"),
                           ("mk1pod.v2", "mc window", "Command/mk1pod_v2/mk1Pod_v2.cfg")):
        curves = curves_of(cfg)
        values = [r["%s/0/%s _EmissiveColor" % (part, key)] for r in rows if r["%s/0/%s _EmissiveColor" % (part, key)] != "-"]
        step = f32(f32(0.8) * DT)
        state, target, at, ok = 0.0, 0.0, 0, 0
        for i, v in enumerate(values):
            want = [f32(k(state)) for k in curves]
            if rgba(v) == want:
                ok += 1
            else:
                moved = None
                for target in (1.0, 0.0):
                    s = min(f32(state + step), 1.0) if target else max(f32(state - step), 0.0)
                    if rgba(v) == [f32(k(s)) for k in curves]:
                        moved = s
                        break
                if not check(moved is not None, "changers: %s frame %d is %s, state %g" % (part, i, v, state)):
                    return
                state, at = moved, i
                ok += 1
            check(int(v.split(";")[4]) == 1, "changers: written to the property block")
        check(ok == len(values) and state < 0.02, "changers: %s goes up with U and down with the second press (%g)" % (part, state))
        top = max(rgba(v)[0] for v in values)
        check(top == f32(curves[0](1.0)), "changers: %s reaches the curve's end" % part)
    # ModuleAblator.cs:238-245 with charMin 0.1, charMax 0.85; nominalAmountRecip from the launch: half of the ablator is left
    r = rows[-1]
    amount = float(r["HeatShield1/0/res Ablator"])
    num = min(f32(amount * (1.0 / 200.0)), 1.0)
    scalar = f32(f32(0.1) + f32(f32(0.85) - f32(0.1)) * num)
    got = rgba(r["HeatShield1/0/mc skin _BurnColor"])
    check(amount == 100.0 and got == [scalar, scalar, scalar, f32(0.8)], "changers: char colour %s, scalar %.9g" % (got, scalar))


def curves_of(cfg):
    T = TABLES
    root = T.parse((PARTS / cfg).read_text(encoding="utf-8-sig", errors="replace"))
    for m in root[2][0][2]:
        if m[0] == "MODULE" and T.values(m).get("name") == "ModuleColorChanger":
            nodes = {n[0]: n for n in m[2]}
            return [T.Curve(nodes.get(c)) for c in ("redCurve", "greenCurve", "blueCurve", "alphaCurve")]
    raise SystemExit("no ModuleColorChanger in " + cfg)


def judge_gear(c):
    rows = c["rows"]
    flare = "SmallGearBay/0/mc %s _TintColor" % flare_name()
    lamp = [Lamp(r["SmallGearBay/0/lamp Spotlight"]) for r in rows]
    brake = [r["SmallGearBay/0/mc BrakeIndicator _EmissiveColor"] for r in rows]
    state = [r["SmallGearBay/0/ModuleWheelDeployment[0].stateString"] for r in rows]
    red = [1.0, f32(0x44 / 255.0), f32(0x33 / 255.0), 1.0]
    lit = [i for i, v in enumerate(brake) if rgba(v) == red]
    check(rgba(brake[0]) == [0.0, 0.0, 0.0, 1.0], "gear: the status lamp is black without brakes")
    check(1 <= len(lit) <= 2 and all(int(v.split(";")[4]) == 0 for v in brake), "gear: red (#ff4433) while B is held: %s" % lit)
    check(rgba(brake[-1]) == [0.0, 0.0, 0.0, 1.0], "gear: black again")
    on = next((i for i, l in enumerate(lamp) if l.on), None)
    if not check(on is not None, "gear: key U"):
        return
    check(all(l.on for l in lamp[on:]), "gear: the switch stays on while the gear moves")
    up = [i for i, s in enumerate(state) if s == "Retracted"]
    check(bool(up), "gear: retracts: %s" % sorted(set(state)))
    if up:
        check(rgba(rows[up[-1]][flare])[:3] == [0.0, 0.0, 0.0], "gear: flare black when retracted (ModuleWheelDeployment.cs:494)")
        check(rgba(rows[on + 30][flare])[0] > 0.0 and rgba(rows[-1][flare]) == [1.0, 1.0, 1.0, 1.0], "gear: flare white when out again")


def judge_staged(c):
    rows = c["rows"]
    lamps = [Lamp(r["spotLight1.v2/0/lamp spotlight"]) for r in rows if r["spotLight1.v2/0/lamp spotlight"] != "-"]
    check(any(l.on for l in lamps), "staged: lit")
    check(rows[-1]["spotLight1.v2/0/lamp spotlight"] != "-" and not lamps[-1].on and lamps[-1].intensity < 0.02,
          "staged: the tank that left has no charge: the lamp went out (ModuleLight.cs:1043)")
    check([t for t in c["other"] if t[0] == "P"][0][-1] == "1", "staged: decoupled")


def judge_destroyed(c):
    rows = c["rows"]
    count = [r[CORE_PART + "/0/count"] for r in rows]
    seen = [[r["spotLight1.v2/%d/lamp spotlight" % i] for i in (0, 1)] for r in rows]
    check([t[3] for t in c["other"] if t[0] == "K"] == ["0"], "destroyed: the craft is dropped from 400 m: %s" % c["other"])
    check(any(v != "-" and Lamp(v).on for v in seen[40]) and count[40] == "2;2", "destroyed: lit (%s)" % count[40])
    check(seen[-1] == ["-", "-"] and count[-1] == "0;0", "destroyed: the lamps left with their parts: %s %s" % (seen[-1], count[-1]))


def judge_hundred(c):
    times = {t[2]: (float(t[3]), float(t[4]), int(t[5]), int(t[6])) for t in c["other"] if t[0] == "C"}
    for name in ("off", "on"):
        print("hundred lamps %s: %.3f ms per frame, %.4f ms per read of both lists (%d lamps, %d colours)" % ((name,) + times[name]))
    check(times["on"][2] == 100, "hundred: 100 lamps listed")
    check(times["on"][0] < times["off"][0] + 20.0, "hundred: the lamps cost less than 20 ms a frame")
    check(times["on"][1] < 20.0, "hundred: reading the lists")


def judge_editor(c):
    rows = c["rows"]
    names = ["spotLight1.v2/%d/" % i for i in (0, 1)]
    picked = [1.0, 0.5, 0.25, 1.0]
    lamps = [[Lamp(r[n + "lamp spotlight"]) for r in rows] for n in names]
    for i in (0, 1):
        check(any(l.on for l in lamps[i]), "editor: the window's ToggleLights reaches part %d" % i)
        check(lamps[i][-1].color == picked, "editor: the colour reaches part %d" % i)
    edges = [i for i in range(20, len(rows)) if lamps[0][i].enabled != lamps[0][i - 1].enabled]
    check(len(edges) >= 3, "editor: blinks (%s)" % edges)
    check([l.enabled for l in lamps[0]] == [l.enabled for l in lamps[1]], "editor: together")


def judge(path):
    cases = read_dump(path)
    for name, fn in (("drain", judge_drain), ("recharge", judge_recharge), ("persist", judge_persist), ("ground", judge_ground),
                     ("changers", judge_changers), ("gear", judge_gear), ("staged", judge_staged), ("destroyed", judge_destroyed),
                     ("hundred", judge_hundred), ("editor", judge_editor)):
        if not check(name in cases, "no case " + name):
            continue
        before = len(FAILED)
        try:
            fn(cases[name])
        except Exception as e:
            FAILED.append("%s: %r" % (name, e))
        print("%-10s %s" % (name, "ok" if len(FAILED) == before else "FAILED"))
    for f in FAILED[:40]:
        print("FAIL " + f[:300])
    print("%d checks, %d failed" % (CHECKS[0], len(FAILED)))
    return 1 if FAILED else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cases", type=pathlib.Path)
    ap.add_argument("--judge", type=pathlib.Path)
    a = ap.parse_args()
    if a.cases:
        write_cases(a.cases)
    if a.judge:
        sys.exit(judge(a.judge))


if __name__ == "__main__":
    main()
