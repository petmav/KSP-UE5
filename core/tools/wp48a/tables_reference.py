#!/usr/bin/env python3
"""WP-48a reference for every stock MODULE node of ModuleLight, ModuleColorChanger and ModuleStatusLight in the GameData mirror, written
from the C# (no core code): the field values (the cfg value, else the C# default), the four colour curves sampled in float32, the ranges of
the light's tweakables. tests/test_lighting.cpp compares the loaded parts with core/testdata/wp48a/lighting_tables.json bit for bit.

  python -I tables_reference.py            rewrite the table
  python -I tables_reference.py --check    fail unless the committed table is what the cfgs give (ctest tools.wp48a_tables)
"""
import json
import pathlib
import struct
import sys

CORE = pathlib.Path(__file__).resolve().parents[2]
PARTS = CORE / "testdata" / "GameData-mirror" / "GameData" / "Squad" / "Parts"
OUT = CORE / "testdata" / "wp48a" / "lighting_tables.json"


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def parse(text):
    """ConfigNode.PreFormatConfig / RecurseFormat: comments, braces on their own lines, name = value"""
    lines = []
    for raw in text.replace("\r", "\n").split("\n"):
        s = raw.split("//")[0].strip()
        if not s:
            continue
        if "=" in s:
            lines.append(s)
            continue
        for tok in s.replace("{", "\n{\n").replace("}", "\n}\n").split("\n"):
            if tok.strip():
                lines.append(tok.strip())
    root = ("", [], [])
    stack, pending = [root], ""
    for ln in lines:
        if ln == "{":
            node = (pending, [], [])
            stack[-1][2].append(node)
            stack.append(node)
        elif ln == "}":
            stack.pop()
        elif "=" in ln:
            k, v = ln.split("=", 1)
            stack[-1][1].append((k.strip(), v.strip()))
        else:
            pending = ln
    return root


def values(node):
    out = {}
    for k, v in node[1]:
        out.setdefault(k, v)  # ConfigNode.GetValue: the first
    return out


class Curve:
    """FloatCurve.cs Load over Unity's AnimationCurve with clamped ends: four numbers are a key and its tangents, two numbers are
    AnimationCurve.AddKey, whose smooth tangent is the mean of the slopes to the neighbours. Evaluation: the float32 cubic of
    AnimationCurveTpl<float>::CalculateCacheData."""

    def __init__(self, node):
        keys, smooth = [], []
        for k, v in node[1] if node else []:
            if k != "key":
                continue
            n = [f32(float(x)) for x in v.replace(",", " ").replace(";", " ").split()]
            smooth.append(len(n) != 4)
            keys.append(n if len(n) == 4 else [n[0], n[1], 0.0, 0.0])
        order = sorted(range(len(keys)), key=lambda i: keys[i][0])
        self.k = [keys[i] for i in order]
        for i, src in enumerate(order):
            if smooth[src]:
                s = [f32(f32(self.k[j + 1][1] - self.k[j][1]) / f32(self.k[j + 1][0] - self.k[j][0]))
                     for j in (i - 1, i) if 0 <= j < len(self.k) - 1]
                if s:
                    self.k[i][2] = self.k[i][3] = s[0] if len(s) == 1 else f32(f32(s[0] + s[1]) * 0.5)

    def __call__(self, x):
        k = self.k
        if not k:
            return 0.0
        if len(k) == 1 or x < k[0][0]:
            return k[0][1]
        if x >= k[-1][0]:
            return k[-1][1]
        i = max(j for j in range(len(k)) if not k[j][0] > x)
        (t0, v0, _, m0), (t1, v1, m1, _) = k[i], k[i + 1]
        dx, dy = f32(t1 - t0), f32(v1 - v0)
        length = f32(1e-4) if f32(1e-4) > dx else dx
        d1, d0 = f32(length * m1), f32(length * m0)
        inv = f32(1.0 / f32(length * length))
        a = f32(f32(f32(f32(d1 + d0) - dy) - dy) * inv)
        a = f32(a / length)
        b = f32(f32(f32(f32(f32(f32(dy + dy) + dy) - d0) - d0) - d1) * inv)
        t = f32(x - t0)
        r = f32(f32(t * a) + b)
        r = f32(f32(r * t) + m0)
        return f32(f32(r * t) + v0)


# field -> (kind, C# default). ModuleLight.cs:19-143, :198; ModuleColorChanger.cs:8-79; ModuleStatusLight.cs:6-18
LIGHT = {
    "lightName": ("s", "toggleableLight"), "lightMeshRendererName": ("s", ""), "flareRendererName": ("s", "Flare"), "isOn": ("b", False),
    "uiWriteLock": ("b", False), "useResources": ("b", False), "resourceName": ("s", "ElectricCharge"),
    "animationName": ("s", "LightAnimation"), "resourceAmount": ("f", 0.01), "useAnimationDim": ("b", False), "useAutoDim": ("b", False),
    "lightBrightenSpeed": ("f", 0.3), "lightDimSpeed": ("f", 0.8), "disableColorPicker": ("b", True), "lightR": ("f", 0.875),
    "lightG": ("f", 0.875), "lightB": ("f", 0.875), "castLight": ("b", True), "movementTransformName": ("s", "movementTransformName"),
    "movementRotateTransformName": ("s", "movementRotateTransformName"), "movementPitchTransformName": ("s", "movementPitchTransformName"),
    "canRotate": ("b", False), "rotateAxisName": ("s", "Z"), "canPitch": ("b", False), "pitchAxisName": ("s", "Y"), "rotateMin": ("f", 0.0),
    "rotateMax": ("f", 360.0), "pitchMin": ("f", 0.0), "pitchMax": ("f", 360.0), "canBlink": ("b", False), "isBlinking": ("b", False),
    "blinkMin": ("f", 0.2), "blinkMax": ("f", 2.0), "rotationAngle": ("f", 0.0), "pitchAngle": ("f", 0.0), "blinkRate": ("f", 1.0),
    "moduleID": ("s", "lightModule"),
}
COLOR = {
    "moduleID": ("s", "colorChanger"), "shaderProperty": ("s", ""), "animRate": ("f", 1.0), "animState": ("b", False), "useRate": ("b", True),
    "toggleInEditor": ("b", True), "toggleInFlight": ("b", True), "toggleUnfocused": ("b", False), "toggleAction": ("b", False),
    "unfocusedRange": ("f", 5.0), "useMaterialsList": ("b", False), "materialsNames": ("s", ""), "alphaOnly": ("b", False),
    "redColor": ("f", 0.0), "blueColor": ("f", 0.0), "greenColor": ("f", 0.0),
}
STATUS = {
    "lightObjName": ("s", ""), "lightMeshRendererName": ("s", ""), "lightMatPropertyName": ("s", "TintColor"), "colorOn": ("s", ""),
    "colorOff": ("s", ""),
}
CLASSES = {"ModuleLight": LIGHT, "ModuleColorChanger": COLOR, "ModuleStatusLight": STATUS}
SAMPLES = [f32(i / 20.0) for i in range(21)] + [-0.5, 1.5, f32(0.001), f32(0.333), f32(0.999)]


def field(kind, text, default):
    if text is None:
        return bits(default) if kind == "f" else default
    if kind == "f":
        return bits(float(text))
    if kind == "b":
        return text.strip().lower() == "true"
    return text


def build():
    rows = []
    for cfg in sorted(PARTS.rglob("*.cfg"), key=lambda p: p.as_posix()):
        root = parse(cfg.read_text(encoding="utf-8-sig", errors="replace"))
        for part in [n for n in root[2] if n[0] == "PART"]:
            name = values(part)["name"].replace("_", ".")
            index = -1
            for m in [n for n in part[2] if n[0] == "MODULE"]:
                index += 1
                v = values(m)
                cls = v.get("name", "")
                if cls not in CLASSES:
                    continue
                row = {"part": name, "cfg": cfg.relative_to(PARTS).as_posix(), "module": cls, "index": index,
                       "fields": {k: field(kind, v.get(k), d) for k, (kind, d) in CLASSES[cls].items()}}
                if cls == "ModuleColorChanger":
                    nodes = {n[0]: n for n in m[2]}
                    row["curves"] = {c: [[bits(x), bits(Curve(nodes.get(c))(x))] for x in SAMPLES]
                                     for c in ("redCurve", "greenCurve", "blueCurve", "alphaCurve")}
                    row["defaultActionGroup"] = v.get("defaultActionGroup", "None")
                if cls == "ModuleLight":
                    fv = lambda k: float(v[k]) if k in v else LIGHT[k][1]
                    # ModuleLight.cs:843-866: minValue / maxValue of the field and of both UI_FloatRange controls, the value clamped
                    row["ranges"] = {a: [bits(fv(lo)), bits(fv(hi)), bits(min(max(f32(fv(a)), f32(fv(lo))), f32(fv(hi))))]
                                     for a, lo, hi in (("rotationAngle", "rotateMin", "rotateMax"), ("pitchAngle", "pitchMin", "pitchMax"),
                                                       ("blinkRate", "blinkMin", "blinkMax"))}
                rows.append(row)
    return rows


def main():
    rows = build()
    text = "[\n" + ",\n".join(json.dumps(r, sort_keys=True) for r in rows) + "\n]\n"
    count = {c: sum(r["module"] == c for r in rows) for c in CLASSES}
    print("%d MODULE nodes: %s" % (len(rows), ", ".join("%s %d" % x for x in count.items())))
    if "--check" in sys.argv:
        if OUT.read_text(encoding="utf-8") != text:
            sys.exit("lighting_tables.json is not what the cfgs give")
    else:
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
