"""The part variants of the GameData mirror, read with a parser of its own, against what kspcore_variants.h gave (capi_variants).

  python -I variants_reference.py --mirror <game_root> --dump <dump.tsv>

Rules: ModulePartVariants.cs:380 (the base variant comes first unless `baseVariant` names one of the list), PartVariant.cs:263 (TEXTURE,
GAMEOBJECTS), PartMaterialInfo.cs:31 and :119 (colour, else number, else texture; the four renamed values).
"""
import argparse
import pathlib
import struct
import sys

RENAMED = {"backColor": "_BackColor", "backTextureURL": "_BackTex", "color": "_Color", "mainTextureURL": "_MainTex"}


def parse(path):
    """ConfigNode tree: (name, [(key, value)], [children])."""
    root = ("", [], [])
    stack, pending = [root], None
    for raw in path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        line = raw.split("//")[0].strip()
        while line:
            if line.startswith("{"):
                node = (pending or "", [], [])
                stack[-1][2].append(node)
                stack.append(node)
                pending, line = None, line[1:].strip()
            elif line.startswith("}"):
                if len(stack) > 1:
                    stack.pop()
                line = line[1:].strip()
            elif "=" in line:
                key, value = line.split("=", 1)
                stack[-1][1].append((key.strip(), value.strip()))
                line = ""
            else:
                brace = line.find("{")
                if brace < 0:
                    pending, line = line, ""
                else:
                    pending, line = line[:brace].strip(), line[brace:]
    return root


def get(node, key, default=None):
    return next((v for k, v in node[1] if k == key), default)


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def command(value):
    """(kind, url, rgba)."""
    if value.startswith("#") and len(value) in (4, 5, 7, 9):
        digits = value[1:]
        if len(digits) < 6:
            digits = "".join(c * 2 for c in digits)
        if all(c in "0123456789abcdefABCDEF" for c in digits):
            rgba = [int(digits[i:i + 2], 16) / 255.0 for i in range(0, len(digits), 2)]
            return 1, "", (rgba + [1.0])[:4]
    try:
        return 2, "", [float(value), 0.0, 0.0, 0.0]
    except ValueError:
        return 0, value, [0.0, 0.0, 0.0, 0.0]


def variant(node):
    commands, objects = [], []
    for child in node[2]:
        if child[0] == "TEXTURE":
            material = get(child, "materialName", "")
            shader = get(child, "shader", "")
            values = [(RENAMED.get(k, k), v) for k, v in child[1] if k not in ("shader", "materialName")]
            for prop, value in values:
                kind, url, rgba = command(value)
                commands.append((kind, material, shader, prop, url, rgba))
            if not values and shader:
                commands.append((3, material, shader, "", "", [0.0] * 4))
    boxes = [c for c in node[2] if c[0] == "GAMEOBJECTS"]
    if boxes:
        for k, v in boxes[0][1]:
            if v.strip().lower() in ("true", "false"):
                objects.append((k, 1 if v.strip().lower() == "true" else 0))
    return get(node, "name", ""), commands, objects


def expected(mirror):
    parts = {}
    for cfg in sorted(pathlib.Path(mirror).rglob("*.cfg")):
        for part in parse(cfg)[2]:
            if part[0] != "PART":
                continue
            for module in part[2]:
                if module[0] != "MODULE" or get(module, "name") != "ModulePartVariants":
                    continue
                listed = [variant(n) for n in module[2] if n[0] == "VARIANT"]
                base = get(module, "baseVariant")
                default = 0
                if base is None:
                    listed.insert(0, (None, [], []))  # its name is the module's, or a localised text: not compared
                else:
                    default = next((i for i, v in enumerate(listed) if v[0] == base), 0)
                chosen = get(module, "selectedVariant")
                if chosen:
                    default = next((i for i, v in enumerate(listed) if v[0] == chosen), 0)
                parts[get(part, "name", "").replace("_", ".")] = (default, listed)
    return parts


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mirror", required=True)
    ap.add_argument("--dump", required=True)
    args = ap.parse_args()
    got = {}
    for line in pathlib.Path(args.dump).read_text(encoding="utf-8").splitlines():
        f = line.split("\t")
        if f[0] == "part":
            got[f[1]] = [None] * int(f[2])
        elif f[0] == "variant":
            got[f[1]][int(f[2])] = (f[3], int(f[4]), [], [])
        elif f[0] == "cmd":
            got[f[1]][int(f[2])][2].append((int(f[3]), f[4], f[5], f[6], f[7], [float(x) for x in f[8:12]], int(f[12])))
        elif f[0] == "object":
            got[f[1]][int(f[2])][3].append((f[3], int(f[4])))
    want = expected(args.mirror)
    failures = []
    if set(want) != set(got):
        failures.append(f"parts differ: only in cfgs {sorted(set(want) - set(got))}, only in core {sorted(set(got) - set(want))}")
    commands = objects = variants = 0
    missing = []
    for part, (default, listed) in want.items():
        have = got.get(part)
        if have is None:
            continue
        if len(have) != len(listed):
            failures.append(f"{part}: {len(have)} variants, {len(listed)} in the cfg")
            continue
        for i, ((name, cmds, objs), (gname, gdefault, gcmds, gobjs)) in enumerate(zip(listed, have)):
            variants += 1
            where = f"{part}[{i}]"
            if name is not None and name != gname:
                failures.append(f"{where}: name {gname!r}, {name!r} in the cfg")
            if gdefault != (1 if i == default else 0):
                failures.append(f"{where}: is_default {gdefault}")
            if objs != gobjs:
                failures.append(f"{where}: objects {gobjs} != {objs}")
            objects += len(gobjs)
            if len(cmds) != len(gcmds):
                failures.append(f"{where}: {len(gcmds)} commands, {len(cmds)} in the cfg")
                continue
            for c, g in zip(cmds, gcmds):
                commands += 1
                same = c[:5] == g[:5] and [f32(x) for x in c[5]] == [f32(x) for x in g[5]]
                if not same:
                    failures.append(f"{where}: command {g[:6]} != {c}")
                if not g[6]:
                    missing.append((part, g[4]))
    print(f"{len(want)} part types, {variants} variants, {commands} material commands, {objects} object switches")
    for part, url in sorted(set(missing)):
        print(f"no texture for {url} ({part})")
    for f in failures[:40]:
        print("FAIL", f)
    return 1 if failures or missing or not want else 0


if __name__ == "__main__":
    sys.exit(main())
