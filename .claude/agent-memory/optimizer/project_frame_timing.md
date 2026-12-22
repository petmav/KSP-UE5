---
name: frame-timing
description: How to measure core's frame time on this shared PC so that 0.01 ms counts, and which old per-frame figures are wall time
metadata:
  type: project
---

Core frame time is measured with `core/tools/perf/frame_bench.py` (WP-PERF-1, 2026-12-23): builds run in turns on one pinned core, per frame the minimum over the rounds. Repeats differ by about 0.01 ms even with seven agents building.

**Why:** `clock()` in MSVC is wall time, so the "CPU time" that `capi.flight_slice` prints, and every ms-per-frame figure in STATUS before WP-PERF-1, is wall time on whatever machine it ran. Medians of whole runs move by 0.1 to 1 ms with the load.

**How to apply:** For a claim about speed, build before and after, copy the executables away, and compare them in one session; never compare with a figure from another day. For "same results" use the bench's `digest` argument on both builds: `kspcore_snapshot_hash` covers the simulation only, not the views. A `bad allocation` in unrelated unit tests here meant that the PC's commit limit (68 GB) was reached by other sessions; rerun before searching. See [[shell-quirks-wp20f]].
