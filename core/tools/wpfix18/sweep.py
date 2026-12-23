#!/usr/bin/env python3
"""WP-FIX-18: every stock craft of harness/inputs/Ships launched, 10 s on the site, saved, loaded, 10 s more (tests/capi/capi_pad_reload.c with
`report`), beside the parts counts of an earlier sweep. The columns are those of tools/wpfix15/sweep_results.tsv.

Usage: sweep.py <build dir> <work dir> <out.tsv> --mirror <GameData-mirror> [--real <game install, read only>] [--before <earlier.tsv>] [--jobs 3]
A craft loses a part = its counts are not all the count at the launch. The exit code is 1 when a craft that was whole before loses one now.
"""
import argparse
import concurrent.futures
import os
import pathlib
import re
import shutil
import subprocess
import sys

CORE = pathlib.Path(__file__).resolve().parents[2]
SHIPS = CORE.parent / "harness" / "inputs" / "Ships"


def run(exe, root, work, craft, site, label):
    # the game's root is the parent of its saves folder: each run needs a root of its own, or runs at one time load each other's quicksave
    home = work / f"{label}_{craft.parent.name}_{site}_{craft.stem}".replace(" ", "_")
    shutil.rmtree(home, ignore_errors=True)
    saves = home / "ksp" / "saves"
    saves.mkdir(parents=True)
    (home / "temp").mkdir()
    cmd = [str(exe), str(root), str(CORE / "data"), str(CORE / "tests" / "data"), str(saves), str(craft), "report", site]
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=900, 
                           env=dict(os.environ, KSP_GAMEDATA_ROOT=str(root), TEMP=str(home / "temp"), TMP=str(home / "temp")))
    except subprocess.TimeoutExpired:
        return "timeout"
    text = p.stdout.decode("utf-8", "replace")
    (home / "run.log").write_text(text, encoding="utf-8")
    counts = [re.search(e, text, re.M) for e in (r"^spawn: parts (\d+)", r"^before: parts (\d+)", r"^loaded: parts (\d+)", r"^after: parts (\d+)")]
    if all(counts) and p.returncode == 0:
        return "/".join(c.group(1) for c in counts)
    if "launch failed" in text:
        return "refused"
    return f"rc {p.returncode}"


def whole(cell):
    n = cell.split("/")
    return len(n) == 4 and len(set(n)) == 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build"), ap.add_argument("work"), ap.add_argument("out")
    ap.add_argument("--mirror"), ap.add_argument("--real"), ap.add_argument("--before"), ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--only", help="only crafts whose name holds this text")
    a = ap.parse_args()
    exe = next(p for p in pathlib.Path(a.build).rglob("capi_pad_reload*") if p.is_file() and p.suffix in ("", ".exe"))
    before = {}
    if a.before:
        for line in open(a.before, encoding="utf-8"):
            t = line.rstrip("\n").split("\t")
            if len(t) == 8 and t[0] != "craft":
                before[tuple(t[:3])] = (t[3], t[5], t[7])
    roots = [(n, pathlib.Path(r)) for n, r in (("mirror", a.mirror), ("real", a.real)) if r]
    cases = [(c, s) for h, sites in (("SPH", ("Runway", "LaunchPad")), ("VAB", ("LaunchPad",))) for c in sorted((SHIPS / h).glob("*.craft")) for s in sites
             if not a.only or a.only in c.stem]
    out = {}
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        jobs = {pool.submit(run, exe, r, pathlib.Path(a.work), c, s, n): (c, s, n) for c, s in cases for n, r in roots}
        for f in concurrent.futures.as_completed(jobs):
            out[jobs[f]] = f.result()
    lost = 0
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("craft\thangar\tsite\tparts_in_file\tmirror_before\tmirror\treal_before\treal\n")
        for c, s in cases:
            key = (c.stem, c.parent.name, s)
            n, m0, r0 = before.get(key, ("", "", ""))
            m, r = out.get((c, s, "mirror"), ""), out.get((c, s, "real"), "")
            f.write("\t".join([*key, n, m0, m, r0, r]) + "\n")
            for label, old, new in (("mirror", m0, m), ("real", r0, r)):
                if new and old != new:
                    print(f"{c.stem} {s} {label}: {old} -> {new}")
                if new and whole(old) and not whole(new):
                    lost += 1
    for label, i in (("mirror", "mirror"), ("real", "real")):
        cells = [v for k, v in out.items() if k[2] == i]
        if cells:
            print(f"{label}: {len(cells)} runs, {sum(map(whole, cells))} whole, {cells.count('refused')} refused, "
                  f"{sum(not whole(v) and v != 'refused' for v in cells)} not whole")
    print(f"whole before and not now: {lost}")
    return 1 if lost else 0


sys.exit(main())
