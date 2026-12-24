"""WP-FIX-19: the stock crafts of an unmodded KSP install that carry a fairing, one path a line (for contacts_by_hand; reads only)

  python -I fairing_crafts.py <KSP install>
"""
import pathlib
import sys

for craft in sorted((pathlib.Path(sys.argv[1]) / "Ships").rglob("*.craft")):
    text = craft.read_text(encoding="utf-8-sig", errors="replace")
    if "name = ModuleProceduralFairing" in text and "XSECTION" in text:
        print(craft.as_posix())
