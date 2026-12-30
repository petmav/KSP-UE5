#!/usr/bin/env python3
"""WP-47b: the serialized values of KSP's camera components, from the game's own scene and prefab files.

Read only on the game copy. Every value is recorded with the asset file and path id of the object it was read from and the sha256 of
that file. Writes

    core/include/ksp/cameras/camera_prefabs.hpp   the constants the C++ cameras start from
    core/tests/data/wp47b_prefabs.json         the same values (and the ones only recorded, not applied) for the Python reference

Usage: python -I core/tools/wp47b/extract_cameras.py --game "<clean KSP 1.12.5>" --lib <harness/lib> [--check]
"""
import argparse
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.abspath(os.path.join(CORE, "..", "ue5", "Tools")))
from ksp_unity import Game, sha256_file  # noqa: E402

INC = os.path.join(CORE, "include", "ksp", "cameras", "camera_prefabs.hpp")
JSON = os.path.join(CORE, "tests", "data", "wp47b_prefabs.json")

VAB_FIELDS = ["minHeight", "maxHeight", "minPitch", "maxPitch", "startDistance", "maxDistance", "minDistance", "orbitSensitivity",
              "mouseZoomSensitivity", "offsetSensitivity", "sharpness", "initialHeight", "initialPitch", "initialHeading",
              "scrollHeight", "camPitch", "camHdg", "camInitialMinDistance"]
SPH_FIELDS = ["minHeight", "maxHeight", "minPitch", "maxPitch", "startDistance", "maxDistance", "minDistance", "orbitSensitivity",
              "mouseZoomSensitivity", "offsetSensitivityAtMinDist", "offsetSensitivityAtMaxDist", "sharpness", "initialHeight",
              "initialPitch", "initialHeading", "scrollHeight", "camPitch", "camHdg", "camInitialMinDistance", "maxDisplaceX",
              "maxDisplaceZ"]
KSC_FIELDS = ["mode", "keyModeSwitch", "keyReset", "useAlphaNumKeysFactor", "rotationInitial", "rotateSpeed", "mouseSpeed",
              "movementRadius", "elevationSpeed", "elevationInitial", "elevationMin", "elevationMax", "zoomSpeed", "zoomInitial",
              "zoomMin", "zoomMax", "altitudeInitial"]
FADES = ["fxCollision", "fxSplashdown", "fxExplosion", "fxOverHeat", "fxJointBreak", "fxSeparate"]
WOBBLES = ["fxGforce", "fxGroundRoll", "fxEngineVibration", "fxAtmoFlight"]
RANGES = ["rangeGroundRollSpeed", "rangeGForceMagnitude", "rangeExplosionDistance", "rangeSplashdownSpeed", "rangeCollisionRspd",
          "rangeEngineVibrationThrust", "rangeAtmosFlightIAS"]
ENGINES = ["Generic", "SolidBooster", "LiquidFuel", "Piston", "Turbine", "ScramJet", "Electric", "Nuclear", "MonoProp"]
INTERNAL_FIELDS = ["minZoom", "baseZoom", "maxZoom", "modZoom", "minPitch", "maxPitch", "maxRot", "maxViewPointOffset"]
FLIGHT_FIELDS = ["minPitch", "maxPitch", "startDistance", "maxDistance", "minDistance", "minDistOnDestroy", "maxDistOnDestroy",
                 "minHeightAtMaxDist", "minHeightAtMinDist", "minHeight", "orbitSensitivity", "zoomScaleFactor", "sharpness",
                 "pivotTranslateSharpness", "orientationSharpness", "cameraWobbleSensitivity", "camPitch", "camHdg", "mode", "fovDefault",
                 "fovMin", "fovMax", "camera00DefaultNearClipPlane"]
# Unity scene name (BuildSettings) -> (editor facility, facility level) in the order of UpgradeableInteriorScene.scenes
EDITOR_SCENES = [("VABlvl2", "VAB", 0), ("VABlvl3", "VAB", 1), ("VABmodern", "VAB", 2),
                 ("SPHlvl1", "SPH", 0), ("SPHlvl2", "SPH", 1), ("SPHmodern", "SPH", 2)]


def flt(v):
    """the float32 the file holds, as the shortest C literal that reads back as it"""
    packed = struct.pack("<f", v)
    for digits in range(1, 10):
        s = "%.*g" % (digits, v)
        if struct.pack("<f", float(s)) == packed:
            break
    if "." not in s and "e" not in s:
        s += ".0"
    return s + "f"


def vec3(v):
    return [v["x"], v["y"], v["z"]]


class Extractor:
    def __init__(self, game):
        self.g = game
        self.files = {}

    def origin(self, key):
        f = key[0]
        if f not in self.files:
            self.files[f] = sha256_file(os.path.join(self.g.data_dir, f))
        return {"file": "KSP_x64_Data/" + f, "pathID": key[1], "sha256": self.files[f]}

    def scripts(self, cls):
        out = []
        for key in sorted(self.g.objs):
            if self.g.objs[key].type.name != "MonoBehaviour":
                continue
            try:
                c = self.g.mb_class(key)
            except Exception:  # noqa: BLE001 (objects whose script is not one of the game's assemblies)
                continue
            if c == cls:
                out.append(key)
        return out

    def one(self, cls):
        hits = self.scripts(cls)
        if len(hits) != 1:
            raise SystemExit("%s: %d objects in the game data" % (cls, len(hits)))
        return hits[0], self.g.mb_fields(hits[0], cls)

    def fields(self, cls, names):
        key, f = self.one(cls)
        return dict({n: f[n] for n in names}, origin=self.origin(key))

    def ksc_camera_position(self):
        """SpaceCenterCamera2.initialPositionTransformName under the PQS "Kerbin": its local pose under the KSC object"""
        hits = [k for k in self.g.all("GameObject") if self.g.tt(k)["m_Name"] == "SpaceCenterCameraPosition"]
        if len(hits) != 1:
            raise SystemExit("SpaceCenterCameraPosition: %d objects" % len(hits))
        t = self.g.transform_of(hits[0])
        tt = self.g.tt(t)
        parent = self.g.ptr(t[0], tt["m_Father"])
        ptt = self.g.tt(parent)
        pname = self.g.tt(self.g.ptr(parent[0], ptt["m_GameObject"]))["m_Name"]
        if pname != "KSC" or self.g.ptr(parent[0], ptt["m_Father"]) is not None:
            raise SystemExit("SpaceCenterCameraPosition is not a direct child of the KSC prefab's root")
        q = tt["m_LocalRotation"]
        s = vec3(tt["m_LocalScale"])
        if not s[0] == s[1] == s[2]:
            raise SystemExit("SpaceCenterCameraPosition has a non-uniform scale")
        return {"path": "KSC/SpaceCenterCameraPosition", "localPosition": vec3(tt["m_LocalPosition"]),
                "localRotation": [q["x"], q["y"], q["z"], q["w"]], "localScale": s[0], "origin": self.origin(t)}

    def editor_bounds(self):
        scenes = self.g.tt(self.g.first("BuildSettings"))["scenes"]
        level = {os.path.splitext(os.path.basename(s))[0]: "level%d" % i for i, s in enumerate(scenes)}
        hits = {k[0]: k for k in self.scripts("EditorBounds")}
        out = []
        for scene, facility, lvl in EDITOR_SCENES:
            key = hits[level[scene]]
            f = self.g.mb_fields(key, "EditorBounds")
            box = f["cameraOffsetBounds"]
            out.append({"scene": scene, "facility": facility, "level": lvl, "cameraStartDistance": f["cameraStartDistance"],
                        "cameraMaxDistance": f["cameraMaxDistance"], "cameraMinDistance": f["cameraMinDistance"],
                        "cameraOffsetCenter": vec3(box["m_Center"]), "cameraOffsetExtent": vec3(box["m_Extent"]),
                        "rootPartSpawnPoint": vec3(f["rootPartSpawnPoint"]), "origin": self.origin(key)})
        return out


def extract(game):
    e = Extractor(game)
    fx_key, fx = e.one("CameraFXModules.FlightCameraFX")
    flight_fx = {"origin": e.origin(fx_key)}
    for n in WOBBLES:
        flight_fx[n] = fx[n]
    for n in FADES:
        flight_fx[n] = fx[n]
    for n in RANGES:
        flight_fx[n] = fx[n]
    flight_fx["engineVibrations"] = fx["engineVibrations"]
    return {
        "tool": "core/tools/wp47b/extract_cameras.py",
        "VABCamera": e.fields("VABCamera", VAB_FIELDS),
        "SPHCamera": e.fields("SPHCamera", SPH_FIELDS),
        "SpaceCenterCamera2": e.fields("SpaceCenterCamera2", KSC_FIELDS),
        "SpaceCenterCameraPosition": e.ksc_camera_position(),
        "EditorBounds": e.editor_bounds(),
        "FlightCameraFX": flight_fx,
        "AerodynamicsFX": e.fields("AerodynamicsFX", ["cameraFXmach", "cameraFXreentry"]),
        # recorded only: the flight and internal cameras of WP-UE-03 / WP-34a start from the C# field initializers
        "InternalCamera": e.fields("InternalCamera", INTERNAL_FIELDS),
        "FlightCamera": e.fields("FlightCamera", FLIGHT_FIELDS),
    }


def inc_text(d):
    out = ["// Generated by core/tools/wp47b/extract_cameras.py from the game's scene and prefab files. Do not edit.",
           "// Values: core/tests/data/wp47b_prefabs.json.", "#pragma once", "", '#include "ksp/cameras/camera_fx.hpp"', "",
           "namespace ksp::cameras {", ""]

    def origin(o):
        out.append("// origin %s pathID %d" % (o["file"], o["pathID"]))
        out.append("//        sha256 %s" % o["sha256"])

    def block(name, fields, values, extra=()):
        origin(values["origin"])
        out.append("struct %s {" % name)
        for n in fields:
            v = values[n]
            if n in ("mode", "keyModeSwitch", "keyReset"):
                out.append("    static constexpr int %s = %d;" % (n, v))
            elif n == "useAlphaNumKeysFactor":
                out.append("    static constexpr bool %s = %s;" % (n, "true" if v else "false"))
            else:
                out.append("    static constexpr float %s = %s;" % (n, flt(v)))
        out.extend(extra)
        out.append("};")

    block("VABCameraPrefab", VAB_FIELDS, d["VABCamera"])
    block("SPHCameraPrefab", SPH_FIELDS, d["SPHCamera"])
    block("SpaceCenterCamera2Prefab", KSC_FIELDS, d["SpaceCenterCamera2"])
    p = d["SpaceCenterCameraPosition"]
    origin(p["origin"])
    out.append("struct SpaceCenterCameraPositionPrefab {")
    out.append("    static constexpr float localPosition[3] = {%s};" % ", ".join(map(flt, p["localPosition"])))
    out.append("    static constexpr float localRotation[4] = {%s};" % ", ".join(map(flt, p["localRotation"])))
    out.append("    static constexpr float localScale = %s;" % flt(p["localScale"]))
    out.append("};")
    out.append("struct EditorCameraBoundsPrefab {")
    out.append("    float cameraStartDistance, cameraMaxDistance, cameraMinDistance;")
    out.append("    float offsetCenter[3], offsetExtent[3], rootPartSpawnPoint[3];")
    out.append("};")
    for b in d["EditorBounds"]:
        origin(b["origin"])
        out.append("// %s level %d (scene %s)" % (b["facility"], b["level"], b["scene"]))
        out.append("inline constexpr EditorCameraBoundsPrefab kEditorBounds%s%d = {%s, %s, %s, {%s}, {%s}, {%s}};" % (
            b["facility"], b["level"], flt(b["cameraStartDistance"]), flt(b["cameraMaxDistance"]), flt(b["cameraMinDistance"]),
            ", ".join(map(flt, b["cameraOffsetCenter"])), ", ".join(map(flt, b["cameraOffsetExtent"])),
            ", ".join(map(flt, b["rootPartSpawnPoint"]))))

    def mm(v):
        return "{%s, %s}" % (flt(v["min"]), flt(v["max"]))

    def wobble(w):
        return "{%s, %s, %s, %s, %s}" % (mm(w["amplitude"]), mm(w["frequency"]), flt(w["slope"]), flt(w["fxPars"]["rotFactor"]),
                                         flt(w["fxPars"]["linFactor"]))

    fx = d["FlightCameraFX"]
    origin(fx["origin"])
    out.append("// {amplitude {min, max}, frequency {min, max}, slope, rotFactor, linFactor}")
    for n in WOBBLES:
        out.append("inline constexpr WobbleFXParams k%s = %s;" % (n[0].upper() + n[1:], wobble(fx[n])))
    for n in FADES:
        out.append("inline constexpr FadeWobbleFXParams k%s = {%s, %s, %s};" % (
            n[0].upper() + n[1:], flt(fx[n]["duration"]), flt(fx[n]["falloff"]), wobble(fx[n]["wobblePars"])))
    for n in RANGES:
        out.append("inline constexpr MinMaxFloat k%s = %s;" % (n[0].upper() + n[1:], mm(fx[n])))
    out.append("inline constexpr EngineVibrations kEngineVibrations = {%s};" %
               ", ".join(flt(fx["engineVibrations"][n]) for n in ENGINES))
    a = d["AerodynamicsFX"]
    origin(a["origin"])
    out.append("inline constexpr WobbleFXParams kCameraFXmach = %s;" % wobble(a["cameraFXmach"]))
    out.append("inline constexpr WobbleFXParams kCameraFXreentry = %s;" % wobble(a["cameraFXreentry"]))
    out.extend(["", "}  // namespace ksp::cameras"])
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="a KSP 1.12.5 install (read only)")
    ap.add_argument("--lib", help="harness/lib")
    ap.add_argument("--check", action="store_true", help="compare with the committed files instead of writing them")
    args = ap.parse_args()
    d = extract(Game(args.game, args.lib))
    texts = {JSON: json.dumps(d, indent=1, sort_keys=True) + "\n", INC: inc_text(d)}
    for path, text in texts.items():
        if args.check:
            with open(path, "r", encoding="utf-8") as f:
                if f.read() != text:
                    raise SystemExit("%s differs from the game data" % path)
        else:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
    print("checked" if args.check else "written", len(texts), "files")


if __name__ == "__main__":
    main()
