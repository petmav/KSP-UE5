#!/usr/bin/env python3
"""WP-PERF-1: interleaved runs of frame_bench builds, per-frame minimum over the runs, and their paired differences.

  python -I core/tools/perf/frame_bench.py --rounds 7 [--craft PhysProf-M2] [--frames 1500] [--map 200] before=a.exe after=b.exe

Every round runs all builds once, in rotating order, pinned to one core. The simulation is deterministic, so frame k is the same work in
every run of a build; the time of a build is the mean over the frames of (minimum over the rounds). The range printed is that estimate
from each half of the rounds alone; the paired column is the median over the rounds of (this build - the first build), per run.
"""
import argparse
import os
import statistics
import struct
import subprocess
import sys
import tempfile

FIXED = ['kspcore_frame', 'view getters', 'fx getter', 'hud probe (test only)']
COLUMNS = 44


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    core = os.path.normpath(os.path.join(here, '..', '..'))
    ap = argparse.ArgumentParser()
    ap.add_argument('builds', nargs='+', help='name=path of frame_bench executable')
    ap.add_argument('--core-dir', default=core)
    ap.add_argument('--craft', default='PhysProf-M2')
    ap.add_argument('--frames', type=int, default=1500)
    ap.add_argument('--skip', type=int, default=20, help='first frames left out (scene start)')
    ap.add_argument('--rounds', type=int, default=6)
    ap.add_argument('--cpu', type=int, default=8)
    ap.add_argument('--map', type=int, default=-1, help='frame at which the map view opens; only later frames count')
    ap.add_argument('--probe', action='store_true')
    ap.add_argument('--noviews', action='store_true')
    ap.add_argument('--stages', action='store_true')
    ap.add_argument('--game', help='a KSP install in place of the mirror (read only; by hand)')
    ap.add_argument('--rest', action='store_true', help='the craft stays on the pad')
    ap.add_argument('--toggle', type=int, default=0, help='press Toggle of every part every N frames')
    a = ap.parse_args()
    builds = [b.split('=', 1) for b in a.builds]
    craft = a.craft if a.craft.endswith('.craft') else os.path.join(core, '..', 'analysis', 'physics', 'craft', a.craft + '.craft')
    first = max(a.skip, a.map + 2 if a.map >= 0 else 0)
    runs = {n: [] for n, _ in builds}
    info, stages = {}, {}
    with tempfile.TemporaryDirectory() as tmp:
        for r in range(a.rounds):
            order = builds[r % len(builds):] + builds[:r % len(builds)]
            for name, exe in order:
                out = os.path.join(tmp, 'out.bin')
                cmd = [exe, a.game or os.path.join(core, 'testdata', 'GameData-mirror'), os.path.join(core, 'data'), os.path.join(core, 'tests', 'data'),
                       os.path.join(tmp, name, 'ksp', 'saves'), craft, str(a.frames), out, 'core=%d' % a.cpu]
                if a.map >= 0:
                    cmd.append('map=%d' % a.map)
                if a.probe:
                    cmd.append('probe')
                if a.rest:
                    cmd.append('rest')
                if a.toggle:
                    cmd.append('toggle=%d' % a.toggle)
                if a.noviews:
                    cmd.append('noviews')
                p = subprocess.run(cmd, capture_output=True, text=True)
                if p.returncode != 0:
                    sys.exit('%s failed (%d):\n%s%s' % (name, p.returncode, p.stdout[-2000:], p.stderr[-2000:]))
                data = open(out, 'rb').read()
                v = struct.unpack('<%dd' % (len(data) // 8), data)
                runs[name].append([v[i::COLUMNS][first:] for i in range(COLUMNS)])
                for line in p.stdout.splitlines():
                    if line.startswith('HASH'):
                        info.setdefault(name, set()).add(line.split(' CPU_MS')[0])
                    if line.startswith('STAGE'):
                        _, i, label = line.split(' ', 2)
                        stages.setdefault(name, {})[int(i)] = label

    def estimate(name, column, rounds):
        rows = [runs[name][r][column] for r in rounds]
        return sum(map(min, zip(*rows))) / len(rows[0]) / 1e6

    everything = range(a.rounds)
    halves = (range(0, a.rounds, 2), range(1, a.rounds, 2)) if a.rounds > 1 else (everything,)
    print('%d rounds, %d frames, %s%s' % (a.rounds, a.frames - first, os.path.basename(craft), ', map view open' if a.map >= 0 else ''))
    base = builds[0][0]
    for c in range(FIXED.index('hud probe (test only)') + (1 if a.probe else 0)):
        print('\n%-24s %9s %-19s %9s %-19s %9s' % (FIXED[c], 'ms/frame', 'range (halves)', 'vs first', 'paired, median run', 'mean run'))
        for name, _ in builds:
            e = estimate(name, c, everything)
            h = sorted(estimate(name, c, x) for x in halves)
            means = [sum(x[c]) / len(x[c]) / 1e6 for x in runs[name]]
            pair = [m - sum(b[c]) / len(b[c]) / 1e6 for m, b in zip(means, runs[base])]
            print('%-24s %9.4f %8.4f - %8.4f %+9.4f %+9.4f            %9.4f' %
                  (name, e, h[0], h[-1], e - estimate(base, c, everything), statistics.median(pair), statistics.median(means)))
    if a.stages:
        labels = []
        for name in stages:
            for x in stages[name].values():
                if x not in labels:
                    labels.append(x)
        labels.sort(key=lambda x: ['fixed', 'updat', 'loop:', 'late:', 'snaps', 'views'].index(x[:5]))
        print('\n%-36s' % 'stage, us per frame' + ''.join('%12s' % n for n, _ in builds))
        total = {n: 0.0 for n, _ in builds}
        for label in labels:
            line = '%-36s' % label
            for name, _ in builds:
                column = [i for i, x in stages.get(name, {}).items() if x == label]
                t = sum(1e3 * estimate(name, len(FIXED) + i, everything) for i in column)  # a label at several places in the code
                total[name] += t
                line += '%12.2f' % t
            print(line)
        print('%-36s' % 'sum' + ''.join('%12.2f' % total[n] for n, _ in builds))
    print()
    for name, _ in builds:
        print(name, sorted(info.get(name, set())))


if __name__ == '__main__':
    main()
