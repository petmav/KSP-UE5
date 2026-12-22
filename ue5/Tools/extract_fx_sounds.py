"""Writes the AudioClips of the player build (Unity Resources) as WAV files for the shell (WP-UE-16b).

Legacy `sound_*` effect lines name clips that live in KSP_x64_Data, not in GameData: the shell looks for them as
ue5/GameAssets/sounds/<clip name>.wav. Run by the user (see ue5/STATUS.md "Effects"):

    harness\\tools-cache\\venv\\Scripts\\python.exe -I ue5\\Tools\\extract_fx_sounds.py --game <repo>\\decompiled\\KSP-dev --out ue5\\GameAssets\\sounds

UnityPy 1.25 (the harness venv). Output is gitignored game content. manifest.json records origin file, pathID and sha256 per clip.
"""
import argparse
import hashlib
import json
import os
import sys

import UnityPy


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="game copy root (decompiled/KSP-dev)")
    ap.add_argument("--out", required=True, help="output directory (ue5/GameAssets/sounds)")
    args = ap.parse_args()
    data = os.path.join(args.game, "KSP_x64_Data")
    if not os.path.isdir(data):
        sys.exit("no KSP_x64_Data under " + args.game)
    os.makedirs(args.out, exist_ok=True)

    manifest, missing = {}, []
    for root, _, files in os.walk(data):
        for name in sorted(files):
            if not (name.endswith(".assets") or name.startswith("level")):
                continue
            path = os.path.join(root, name)
            env = UnityPy.load(path)
            for obj in env.objects:
                if obj.type.name != "AudioClip":
                    continue
                clip = obj.read()
                origin = {"file": os.path.relpath(path, args.game).replace("\\", "/"), "path_id": obj.path_id}
                try:
                    samples = clip.samples
                except Exception as e:  # a codec UnityPy cannot decode: recorded, not substituted
                    missing.append(dict(origin, name=clip.m_Name, error=str(e)))
                    continue
                if len(samples) != 1:
                    missing.append(dict(origin, name=clip.m_Name, error="%d sub-samples" % len(samples)))
                    continue
                wav = next(iter(samples.values()))
                file_name = clip.m_Name + ".wav"
                if os.path.basename(file_name) != file_name or clip.m_Name in manifest:
                    missing.append(dict(origin, name=clip.m_Name, error="unusable or repeated name"))
                    continue
                with open(os.path.join(args.out, file_name), "wb") as f:
                    f.write(wav)
                manifest[clip.m_Name] = dict(origin, sha256=hashlib.sha256(wav).hexdigest(), bytes=len(wav))

    with open(os.path.join(args.out, "manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"clips": manifest, "missing": missing}, f, indent=1, sort_keys=True)
    print("%d clips written, %d not written" % (len(manifest), len(missing)))


if __name__ == "__main__":
    main()
