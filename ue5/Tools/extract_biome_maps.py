#!/usr/bin/env python3
"""WP-FIX-30: the game's biome maps (CBAttributeMapSO._data of the 15 bodies that have one), written losslessly and small.

    <harness>/tools-cache/venv/Scripts/python.exe -I ue5/Tools/extract_biome_maps.py <game root> [--out ue5/GameAssets/biomes]
        [--testdata core/testdata/biomes] [--lib <harness lib>]

Read-only on the game. Origin of every map: KSP_x64_Data/sharedassets9.assets, MonoBehaviour CBAttributeMapSO, the PathID in
manifest.json (the same ids that core/src/celestial/kerbol_system_data.cpp records). The rasters are RGB with 3 to 17 colours; every
colour is kept, also one that no attribute has (CBAttributeMapSO.GetAtt blends pixels and searches by colour distance).

File format <body>_biome.kspbiome (little endian), read by core/src/terrain/biome_map.cpp:
    8 bytes  "KSPBIOM1"
    u32 width, u32 height, u32 colours (<= 256)
    colours * 3 bytes  R, G, B
    per row, y = 0 first:  u16 runs, then runs * (u8 colour index, u16 length)
"""
import argparse
import json
import os
import re
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ksp_unity  # noqa: E402

ASSET = "sharedassets9.assets"
CATALOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "core", "src", "celestial", "kerbol_system_data.cpp")


def map_ids():
    """(pathID, object name) of every body's BiomeMap, from the catalog core builds its bodies from."""
    src = open(CATALOG, encoding="utf-8").read()
    hits = re.findall(r'GameAssetRef\{"BiomeMap", "KSP_x64_Data/sharedassets9.assets", (\d+), "CBAttributeMapSO", "([A-Za-z0-9_]+)"', src)
    return sorted({(int(p), n) for p, n in hits})


def fnv1a64(data):
    h = 0xcbf29ce484222325
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def encode(data, width, height):
    palette = []
    index = {}
    rows = []
    for y in range(height):
        row = data[y * width * 3:(y + 1) * width * 3]
        runs = []
        prev = None
        for x in range(0, width * 3, 3):
            c = row[x:x + 3]
            if c == prev:
                runs[-1][1] += 1
                continue
            prev = c
            if c not in index:
                index[c] = len(palette)
                palette.append(c)
            runs.append([index[c], 1])
        rows.append(runs)
    if len(palette) > 256:
        raise SystemExit("more than 256 colours: %d" % len(palette))
    out = bytearray(b"KSPBIOM1")
    out += struct.pack("<III", width, height, len(palette))
    for c in palette:
        out += c
    for runs in rows:
        out += struct.pack("<H", len(runs))
        for c, n in runs:
            out += struct.pack("<BH", c, n)
    return bytes(out), len(palette), sum(len(r) for r in rows)


def decode(blob):
    """The inverse of encode (the round trip is checked for every map)."""
    width, height, colours = struct.unpack_from("<III", blob, 8)
    pos = 20
    palette = [blob[pos + 3 * i:pos + 3 * i + 3] for i in range(colours)]
    pos += 3 * colours
    out = bytearray()
    for _ in range(height):
        (runs,) = struct.unpack_from("<H", blob, pos)
        pos += 2
        for _ in range(runs):
            c, n = struct.unpack_from("<BH", blob, pos)
            pos += 3
            out += palette[c] * n
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("game_root")
    ap.add_argument("--out", default="ue5/GameAssets/biomes")
    ap.add_argument("--testdata", help="also copy the files here (tests and CI)")
    ap.add_argument("--lib")
    a = ap.parse_args()
    game = ksp_unity.Game(a.game_root, a.lib)
    os.makedirs(a.out, exist_ok=True)
    maps = []
    for pid, name in map_ids():
        t = game.tt((ASSET, pid))
        data = bytes(t["_data"])
        w, h, bpp = t["_width"], t["_height"], t["_bpp"]
        if t["m_Name"] != name or bpp != 3 or len(data) != w * h * bpp:
            raise SystemExit("unexpected map %s %d" % (name, pid))
        blob, colours, runs = encode(data, w, h)
        if decode(blob) != data:
            raise SystemExit("round trip failed: " + name)
        path = os.path.join(a.out, name + ".kspbiome")
        with open(path, "wb") as f:
            f.write(blob)
        maps.append({"name": name, "mapName": t["_name"], "file": "KSP_x64_Data/" + ASSET, "pathID": pid, "width": w, "height": h,
                     "bytesPerPixel": bpp, "rawBytes": len(data), "rawSha256": ksp_unity.sha256_bytes(data),
                     "rawFnv1a64": "%016x" % fnv1a64(data), "colours": colours, "runs": runs, "bytes": len(blob),
                     "sha256": ksp_unity.sha256_bytes(blob)})
        print(name, len(blob))
    manifest = {"tool": "ue5/Tools/extract_biome_maps.py",
                "assetSha256": {ASSET: ksp_unity.sha256_file(os.path.join(game.data_dir, ASSET))}, "maps": maps}
    with open(os.path.join(a.out, "manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, indent=1)
        f.write("\n")
    if a.testdata:
        os.makedirs(a.testdata, exist_ok=True)
        for m in maps:
            shutil.copyfile(os.path.join(a.out, m["name"] + ".kspbiome"), os.path.join(a.testdata, m["name"] + ".kspbiome"))
        shutil.copyfile(os.path.join(a.out, "manifest.json"), os.path.join(a.testdata, "manifest.json"))
    print("total bytes", sum(m["bytes"] for m in maps), "maps", len(maps))


if __name__ == "__main__":
    main()
