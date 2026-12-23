"""Reads which AudioClip belongs to which field of the game's audio components and writes <out>/audio_map.json (WP-49b).

Components read (serialized values of the player's own copy, never guessed): MusicLogic (level0; MusicLogic.cs:25-69),
AmbienceControl with its five AudioSources (AmbienceControl.cs:5-27), EditorLogic's eight clips (EditorLogic.cs:61-75),
StageManager's two (StageManager.cs:66-68) and the inventory window's two (UIPartActionControllerInventory.cs:119-122).
The clips themselves are the WAV files of extract_fx_sounds.py (ue5/GameAssets/sounds); this file only names them and records
their length (AudioClip.m_Length). Output is gitignored game content.

    harness\\tools-cache\\venv\\Scripts\\python.exe -I ue5\\Tools\\extract_audio_map.py --game <game copy> --out ue5\\GameAssets\\audio

UnityPy 1.25 (the harness venv). The game copy is only read.
"""
import argparse
import json
import os
import sys

VERSION = 1

# name in the map -> MusicLogic field
MUSIC_CLIPS = ["menuTheme", "menuAmbience", "credits", "trackingAmbience", "spaceCenterAmbienceDay", "spaceCenterAmbienceNight",
               "VABAmbience", "SPHAmbience", "astroComplexAmbience", "researchComplexAmbience", "missionControlAmbience",
               "adminFacilityAmbience"]
MUSIC_LISTS = ["constructionPlaylist", "spacePlaylist", "missionBuilderPlayList"]
MUSIC_CURVES = ["dayVolumeCurve", "nightVolumeCurve"]
AMBIENCE_SOURCES = ["editorAmbience", "flightAmbienceHigh", "flightAmbienceLow", "airspeed", "gForceNoise"]
AMBIENCE_CURVES = ["flightLowAltitudeCurve", "flightHighAltitudeCurve"]
CUES = {
    "EditorLogic": ["attachClip", "deletePartClip", "partGrabClip", "partReleaseClip", "cannotPlaceClip", "tweakGrabClip",
                    "tweakReleaseClip", "reRootClip"],
    "KSP.UI.Screens.StageManager": ["nextStageClip", "cannotSeparateClip"],
    "UIPartActionControllerInventory": ["pickupPart", "droppedPart"],
}


class Source:
    """The game as this tool sees it. `lookup` is ksp_unity.Game (or the test's stand-in): all(type), mb_class(key),
    mb_fields(key), ptr(file, pptr), type_of(key), name_of(key), tt(key)."""

    def __init__(self, lookup):
        self.g = lookup
        self.missing = []
        self.clips = {}
        self._byclass = None

    def behaviours(self, cls):
        if self._byclass is None:
            self._byclass = {}
            for k in self.g.all("MonoBehaviour"):
                self._byclass.setdefault(self.g.mb_class(k), []).append(k)
        return self._byclass.get(cls, [])

    def active(self, key, fields):
        """The GameObject and all its parents are active."""
        go = self.g.ptr(key[0], fields.get("m_GameObject"))
        while go is not None:
            d = self.g.tt(go)
            if not d.get("m_IsActive"):
                return False
            parent = None
            for c in d.get("m_Component", []):
                k = self.g.ptr(go[0], c["component"])
                if k is not None and self.g.type_of(k) in ("Transform", "RectTransform"):
                    f = self.g.ptr(k[0], self.g.tt(k).get("m_Father"))
                    if f is not None:
                        parent = self.g.ptr(f[0], self.g.tt(f)["m_GameObject"])
            go = parent
        return True

    def component(self, cls, file=None):
        """(key, fields) of the live instances of `cls` (active GameObject, optionally in `file`)."""
        out = []
        for k in self.behaviours(cls):
            if file is not None and k[0] != file:
                continue
            f = self.g.mb_fields(k)
            if self.active(k, f):
                out.append((k, f))
        return out

    def clip(self, file, pptr, what):
        """Clip name of a PPtr<AudioClip>, None when unset. Records its length."""
        k = self.g.ptr(file, pptr) if pptr else None
        if k is None:
            self.missing.append({"what": what, "why": "no clip is set on the component"})
            return None
        if self.g.type_of(k) != "AudioClip":
            self.missing.append({"what": what, "why": "points at a %s" % self.g.type_of(k)})
            return None
        d = self.g.tt(k)
        name = d["m_Name"]
        length = float(d.get("m_Length", 0.0))
        known = self.clips.get(name)
        if known is None:
            self.clips[name] = {"length": length, "file": k[0], "path_id": k[1]}
        elif abs(known["length"] - length) > 1e-3:
            self.missing.append({"what": what, "why": "two clips named %s differ in length" % name})
        return name

    def curve(self, value):
        """Keys [time, value, inSlope, outSlope] of a serialized AnimationCurve or FloatCurve."""
        if value and "fCurve" in value:
            value = value["fCurve"]
        keys = (value or {}).get("m_Curve", [])
        return [[k["time"], k["value"], k["inSlope"], k["outSlope"]] for k in keys]


def build_map(lookup):
    s = Source(lookup)
    out = {"version": VERSION}

    # MusicLogic: the loading scene's object is the one that lives (DontDestroyOnLoad, later ones destroy themselves, MusicLogic.cs:110-126)
    music = s.component("MusicLogic", "level0") or s.component("MusicLogic")
    if len(music) == 1:
        key, f = music[0]
        m = {}
        for n in MUSIC_CLIPS:
            m[n] = s.clip(key[0], f.get(n), "MusicLogic." + n)
        for n in MUSIC_LISTS:
            names = [s.clip(key[0], p, "MusicLogic.%s[%d]" % (n, i)) for i, p in enumerate(f.get(n, []))]
            m[n] = [c for c in names if c is not None]
        for n in MUSIC_CURVES:
            m[n] = s.curve(f.get(n))
            if not m[n]:
                s.missing.append({"what": "MusicLogic." + n, "why": "the curve has no keys"})
        m["flightMusicSpaceAltitude"] = f.get("flightMusicSpaceAltitude")
        out["music"] = m
    else:
        s.missing.append({"what": "MusicLogic", "why": "%d live components" % len(music)})

    amb = s.component("AmbienceControl")
    if len(amb) == 1:
        key, f = amb[0]
        sources = {}
        for n in AMBIENCE_SOURCES:
            src = s.g.ptr(key[0], f.get(n))
            if src is None or s.g.type_of(src) != "AudioSource":
                s.missing.append({"what": "AmbienceControl." + n, "why": "no AudioSource is set"})
                continue
            d = s.g.tt(src)
            sources[n] = {"clip": s.clip(src[0], d.get("m_audioClip"), "AmbienceControl." + n), "volume": d.get("m_Volume"),
                          "pitch": d.get("m_Pitch")}
        a = {"sources": sources, "ambienceGain": f.get("ambienceGain")}
        for n in AMBIENCE_CURVES:
            a[n] = s.curve(f.get(n))
        out["ambience"] = a
    else:
        s.missing.append({"what": "AmbienceControl", "why": "%d live components" % len(amb)})

    cues = {}
    for cls, names in CUES.items():
        short = cls.rsplit(".", 1)[-1]
        found = {}
        for k in s.behaviours(cls):   # the stage list is inactive until its scene shows it: no active() test
            f = s.g.mb_fields(k)
            for n in names:
                c = s.clip(k[0], f.get(n), "%s.%s" % (short, n))
                if c is not None:
                    found.setdefault(n, set()).add(c)
        for n in names:
            values = found.get(n, set())
            if len(values) == 1:
                cues["%s.%s" % (short, n)] = next(iter(values))
            else:
                s.missing.append({"what": "%s.%s" % (short, n), "why": "%d different clips" % len(values)})
    out["cues"] = cues
    out["clips"] = s.clips
    out["missing"] = s.missing
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="game copy root (read only)")
    ap.add_argument("--out", required=True, help="output directory (ue5/GameAssets/audio)")
    ap.add_argument("--lib", help="harness/lib (default: found from the game copy or this checkout)")
    args = ap.parse_args()
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # -I leaves the script's directory off the path
    from ksp_unity import Game
    result = build_map(Game(args.game, args.lib))
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "audio_map.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(result, f, indent=1, sort_keys=True)
    print("%d clips named, %d cues, %d missing" % (len(result["clips"]), len(result["cues"]), len(result["missing"])))


if __name__ == "__main__":
    main()
