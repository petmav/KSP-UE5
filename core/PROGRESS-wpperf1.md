# PROGRESS-wpperf1: frame time of the flight host since #70 (branch `wpperf1`)

Results, method and tables: `STATUS.md` "WP-PERF-1".

| step | state |
|---|---|
| `tools/perf/frame_bench.c` / `.py`, stage timers behind `KSPCORE_FRAME_PROFILE` | done |
| the seven merges built and measured in turns | done: +0.144 ms #70, +0.043 #80, +0.016 #73, the rest nothing |
| sampling profile of today's frame (own tool, not committed) | done: 15.6 % field names, 13.1 % `dynamic_cast`, 11.5 % drag curves, 5.3 % sines of the orbit spline |
| name index, module roles, SoA kernel in the host, spline table, terrain check, kept body captions | done, all bit-identical |
| digest of everything the C ABI publishes, old build against new, 10 crafts | equal |
| 457 parts, open map | measured |
| resource panel: format only the rows that changed | not done, about 5 us, below the noise |
| `origin/main` `be73b9fa` (#81, #82) merged, fresh suite | see STATUS |
