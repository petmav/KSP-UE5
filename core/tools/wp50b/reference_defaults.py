#!/usr/bin/env python3
"""WP-50b: the defaults of GameSettings, read from the decompiled C# independently of the core's generated SetDefaultValues.

Reads the literal assignments of GameSettings.SetDefaultValues (GameSettings.cs:957) into
core/tests/data/settings_defaults_reference.json: numbers, booleans, strings and the key codes of `new KeyBinding(...)`.
Assignments that are no literal (enum values, axis bindings, lists) are left out; the test says how many rows it compared.

Usage: python -I core/tools/wp50b/reference_defaults.py
"""
import hashlib
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
SOURCE = "decompiled/KSP-Decompiled/Assembly-CSharp/GameSettings.cs"
OUT = ROOT / "core/tests/data/settings_defaults_reference.json"


def main() -> int:
    data = (ROOT / SOURCE).read_bytes()
    text = data.decode("utf-8-sig")
    start = text.index("public static void SetDefaultValues()")
    body = text[start:text.index("\n\t}", start)]
    scalars, keys = {}, {}
    for line in body.splitlines():
        m = re.fullmatch(r"\s*([A-Za-z_]\w*) = (.+);", line.rstrip())
        if not m:
            continue
        name, value = m.groups()
        if value in ("true", "false"):
            scalars[name] = value == "true"
        elif re.fullmatch(r"-?\d+", value):
            scalars[name] = int(value)
        elif re.fullmatch(r"-?\d*\.?\d+(E-?\d+)?f", value):
            scalars[name] = float(value[:-1])
        elif re.fullmatch(r'"[^"\\]*"', value):
            scalars[name] = value[1:-1]
        elif value.startswith("new KeyBinding("):
            codes = re.findall(r"KeyCode\.(\w+)", value)
            keys[name] = [codes[0] if codes else "None", codes[1] if len(codes) > 1 else "None"]
    out = {"origin": SOURCE, "sha256": hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest(),
           "sha256_of": "the file with LF line ends", "scalars": scalars, "keys": keys}
    OUT.write_text(json.dumps(out, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{OUT.name}: {len(scalars)} scalars, {len(keys)} key bindings")
    return 0


if __name__ == "__main__":
    sys.exit(main())
