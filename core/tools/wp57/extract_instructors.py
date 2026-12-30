#!/usr/bin/env python3
"""WP-57a: the instructor prefabs (KerbalInstructor) as data: core/data/instructors.cfg.

Reads the game copy only (UnityPy over KSP_x64_Data, MonoBehaviour type trees from harness/lib), writes the one output file.
For every GameObject with a KerbalInstructor: prefab name, CharacterName and, per CharacterAnimationState field, the clip's name,
length and wrap mode and the name of its audio clip.

  python -I core/tools/wp57/extract_instructors.py <game root> <harness/lib>
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "ue5", "Tools"))
from ksp_unity import Game, sha256_file  # noqa: E402


def clip_length(clip):
    """AnimationClip.length: the end of the muscle clip, or of the last key of a legacy clip."""
    muscle = clip.get("m_MuscleClip") or {}
    stop = float(muscle.get("m_StopTime", 0.0)) - float(muscle.get("m_StartTime", 0.0))
    last = 0.0
    for name in ("m_RotationCurves", "m_CompressedRotationCurves", "m_EulerCurves", "m_PositionCurves", "m_ScaleCurves", "m_FloatCurves"):
        for c in clip.get(name) or []:
            keys = (c.get("curve") or {}).get("m_Curve") or []
            if keys:
                last = max(last, float(keys[-1]["time"]))
    return last if last > 0.0 else stop


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game = Game(sys.argv[1], sys.argv[2])
    found = {}
    for key in game.all("MonoBehaviour"):
        try:
            t = game.tt(key)
        except Exception:  # classes whose type tree cannot be generated are not KerbalInstructor
            continue
        if "CharacterName" not in t or "anim_idle" not in t:
            continue
        go = game.ptr(key[0], t["m_GameObject"])
        name = game.tt(go)["m_Name"]
        if not name.startswith(("Instructor_", "Strategy_")):
            continue
        anims = []
        for field in sorted(f for f in t if f.startswith("anim_")):
            state = t[field]
            clip_key = game.ptr(key[0], state["clip"])
            audio_key = game.ptr(key[0], state["audioClip"])
            clip = game.tt(clip_key) if clip_key else None
            anims.append((field, clip["m_Name"] if clip else "", clip_length(clip) if clip else 0.0,
                          int(clip.get("m_WrapMode", 0)) if clip else 0, game.name_of(audio_key) if audio_key else ""))
        entry = (t["CharacterName"], key[0], anims)
        if name in found and found[name][::2] != entry[::2]:
            print("differing duplicate of %s: kept the first" % name)
            continue
        found.setdefault(name, entry)

    out = ["// WP-57a: KerbalInstructor prefabs of KSP 1.12.5, extracted by core/tools/wp57/extract_instructors.py from",
           "// KSP_x64_Data (sharedassets), read only. wrapMode: the clip's (UnityEngine.WrapMode). Do not edit by hand."]
    for name in sorted(found):
        character, source, anims = found[name]
        src = os.path.join(game.data_dir, source)
        out += ["INSTRUCTOR", "{", "\tname = %s" % name, "\tCharacterName = %s" % character, "\torigin = KSP_x64_Data/%s" % source,
                "\torigin_sha256 = %s" % sha256_file(src)]
        for field, clip, length, wrap, audio in anims:
            out += ["\tANIM", "\t{", "\t\tname = %s" % field, "\t\tclip = %s" % clip, "\t\tlength = %.9g" % length,
                    "\t\twrapMode = %d" % wrap, "\t\taudio = %s" % audio, "\t}"]
        out += ["}"]
    path = os.path.join(ROOT, "core", "data", "instructors.cfg")
    with open(path, "wb") as f:
        f.write(("\n".join(out) + "\n").encode("utf-8"))
    print("%d instructors -> %s" % (len(found), path))


if __name__ == "__main__":
    main()
