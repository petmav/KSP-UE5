"""WP-UE-11f: which of Unity's built-in lighting formulas a compiled shader of the game holds.

Reads one Shader object of the clean game install (read only), takes the Direct3D 11 programs out of it and disassembles them with
fxc (Windows SDK) into a folder outside the repository. Prints, per pixel program, the constants that tell the formulas apart:
  1e-4 and 0.28   Unity's Standard highlight in gamma space, desktop variant (BRDF1: GGX, square root of the term)
  0.32 and 1.5    its reduced variant (BRDF2)
  128             Blinn-Phong (the Legacy shaders: power _Shininess * 128)
No shader text belongs in the repository. Needs UnityPy and lz4.

    python -I ue5/Tools/print_shader.py <game>/KSP_x64_Data/sharedassets9.assets 2376 <fxc.exe> <folder>
"""
import os
import re
import struct
import subprocess
import sys

import lz4.block
import UnityPy

D3D11 = 4   # ShaderCompilerPlatform


def flat(values):
    for v in values:
        if isinstance(v, (list, tuple)):
            yield from flat(v)
        else:
            yield v


def programs(shader):
    """The D3D11 programs (DXBC containers) of a Shader object, without repeats."""
    blob, seen = bytes(shader.compressedBlob), set()
    for i, platform in enumerate(shader.platforms):
        if platform != D3D11:
            continue
        offsets, packed, sizes = (list(flat([getattr(shader, n)[i]])) for n in ("offsets", "compressedLengths", "decompressedLengths"))
        for at, length, size in zip(offsets, packed, sizes):
            data = lz4.block.decompress(blob[at:at + length], uncompressed_size=size)
            for m in re.finditer(b"DXBC", data):
                code = data[m.start():m.start() + struct.unpack_from("<I", data, m.start() + 24)[0]]
                if code not in seen:
                    seen.add(code)
                    yield code


def main():
    assets, path_id, fxc, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    os.makedirs(out, exist_ok=True)
    shader = next(o for o in UnityPy.load(assets).objects if o.path_id == path_id).read()
    print(shader.m_ParsedForm.m_Name)
    for n, code in enumerate(programs(shader)):
        binary, text = os.path.join(out, "%03d.dxbc" % n), os.path.join(out, "%03d.txt" % n)
        with open(binary, "wb") as f:
            f.write(code)
        subprocess.run([fxc, "/nologo", "/dumpbin", "/Fc", text, binary], check=True, stdout=subprocess.DEVNULL)
        with open(text, encoding="latin-1") as f:
            lines = f.read()
        if "ps_" not in lines:
            continue
        found = [k for k, p in (("1e-4", r"0\.000100"), ("0.28", r"0\.280000"), ("0.32", r"0\.320000"), ("1.5", r"1\.500000"), ("128", r"128\.000000"))
                 if re.search(p, lines)]
        print("%03d: %4d instructions, %2d sqrt, constants %s" % (n, len(re.findall(r"^\s*(?!dcl_|ps_)[a-z]\w*", lines, re.M)), len(re.findall(r"^\s*sqrt", lines, re.M)), " ".join(found)))


if __name__ == "__main__":
    main()
