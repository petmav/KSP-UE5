# PROGRESS-wpperf1: frame time of the flight host since #70 (branch `wpperf1`)

Results, method and tables: `STATUS.md` "WP-PERF-1".

| step | state |
|---|---|
| `tools/perf/frame_bench.c` / `.py`, stage timers behind `KSPCORE_FRAME_PROFILE` | done |
| the seven merges built and measured in turns | done: +0.144 ms #70, +0.043 #80, +0.016 #73, the rest nothing |
| sampling profile of today's frame (own tool, not committed) | done: 15.6 % field names, 13.1 % `dynamic_cast`, 11.5 % drag curves, 5.3 % sines of the orbit spline |
| name index, module roles, SoA kernel in the host, spline table, terrain check, kept body captions | done, all bit-identical |
| #84 (legacy effects) measured after its merge, its three maps per part replaced by one list | done: +0.068 ms before, +0.027 after |
| digest of everything the C ABI publishes, main `7036ebc7` against this branch, 10 crafts | equal |
| 457 parts, open map | measured |
| resource panel: format only the rows that changed | not done, about 5 us, below the noise |
| #91 merged: docking and grapple nodes got a flight role | done, `capi.docking` equal in both builds |
| `unit.random_order.11` failed in CI: cause found (tests sharing a folder below %TEMP%), fixed, with a check | done |
| `capi.flight_followups` ended in one of four states: terrain bodies removed in address order, fixed, with a gate | done |
| `origin/main` up to `7036ebc7` (#85, #91, #92, #93, #97) merged, fresh suite, timed again | done, see STATUS |
