"""WP-FIX-24: a game root for capi.construction, in the build folder.

usage: craft_root.py <mirror root> <unmodded KSP install> <out dir> <command...>

The mirror's *.craft files below GameData/Squad/Contracts/PrebuiltCraft are empty. This copies the mirror's GameData to <out dir>, puts the
install's craft files over the empty ones (read only from the install; nothing of them goes into the repository) and runs <command> with
every argument "{root}" replaced by <out dir>.
"""
import shutil
import subprocess
import sys
from pathlib import Path

CRAFTS = Path("GameData/Squad/Contracts/PrebuiltCraft")


def main(mirror: str, install: str, out: str, command: list) -> int:
    root = Path(out)
    shutil.rmtree(root, ignore_errors=True)
    shutil.copytree(Path(mirror) / "GameData", root / "GameData")
    crafts = list((Path(install) / CRAFTS).rglob("*.craft"))
    if not crafts:
        print(f"no craft files below {Path(install) / CRAFTS}")
        return 1
    for craft in crafts:
        target = root / CRAFTS / craft.relative_to(Path(install) / CRAFTS)
        if not target.exists():
            print(f"not in the mirror: {target.name}")
            return 1
        shutil.copyfile(craft, target)
    print(f"{len(crafts)} craft files from the install")
    return subprocess.call([root.as_posix() if a == "{root}" else a for a in command])


if __name__ == "__main__":
    if len(sys.argv) < 5:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]))
