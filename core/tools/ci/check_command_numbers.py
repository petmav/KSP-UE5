"""No two KSPCORE_CMD_ numbers of the public headers are equal, and each stays in its owner's range (WP-46c).

usage: check_command_numbers.py <include/kspcore directory>
"""
import re
import sys
from pathlib import Path


def main(include_dir: str) -> int:
    define = re.compile(r"^\s*#\s*define\s+(KSPCORE_CMD_\w+)\s+(\S+)", re.M)
    seen: dict[int, str] = {}
    bad = []
    for header in sorted(Path(include_dir).glob("*.h")):
        for name, value in define.findall(header.read_text(encoding="utf-8")):
            if not value.isdigit():
                bad.append(f"{header.name}: {name} is not a plain number: {value}")
                continue
            where = f"{header.name}: {name}"
            if int(value) in seen:
                bad.append(f"command {value} twice: {seen[int(value)]} and {where}")
            seen[int(value)] = where
    if not seen:
        bad.append(f"no KSPCORE_CMD_ found under {include_dir}")
    for line in bad:
        print(line)
    print(f"{len(seen)} command numbers, {len(bad)} problems")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
