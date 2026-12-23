# WP-FIX-16: memory faults in the core, searched with AddressSanitizer

Branch `wpfix16`, worktree `D:/Projects/wt-wpfix16`, base int12 (`66d1f2e0`).

## 2026-12-24
- Tools: WSL Ubuntu 24.04 has clang 18 and gcc 13 with their sanitizer runtimes; nothing had to be installed.
- Preset `linux-asan` (clang, address + undefined, `-O1`), only cache variables: the other presets and the CMake lists are untouched.
- `-fsanitize-recover=address`: a run goes on after a report and lists all of them (`ASAN_OPTIONS=halt_on_error=0`).
- By reading, before the first run: references that Unity turns into null when the object is destroyed, but C++ does not. Fixed with a test: routines of
  milestones, science lab, deployed science, prebuilt vessels, missions; decouplers' delayed forces; docking port and claw partners; the target
  vessel that docking takes over; the ship below a wheel; vessels kept by mission tests. Animation clips that the model lacks are logged.
- `tests/capi/capi_lifetime.c`: nine scenes, the sim destroyed in each, the game restarted three times in one process, plus a generated probe that
  lists the statics that still point to something afterwards (`tools/wpfix16/static_probe.py`).
- 05:59: the sanitizer build of the UNTOUCHED code (int12) is complete: 870 steps, 27 minutes at -j3, 9.8 GB. Next: all `capi.*` under it, then the unit
  binary, then the same with the fixes.
- 06:29: the untouched code under the sanitizers: all 65 `capi.*` without `capi.lifetime` (462 s, two skipped for want of the game's data) and the other 60
  tests (1,236 s: unit shards, random orders 11, 27 and 42, corpus, golden and capture gates). No test fails; the reports: the ladder part of a kerbal
  (WP-FIX-14 and WP-33b have it), a dropped booster's fuel line in the flow graph (WP-FIX-14 has it), a terrain test's own counters, `(int)infinity`
  for the repair kits of a wheel.
- The crash of `capi.eva_pod` at 03:53 is explained: the test ended with the sim alive, and `exit()` destroyed the flying vessels after the ladder part,
  the module lists and events they use. The same program without its last two calls reports 12 different faults inside `exit()`. The list of vessels is
  not destroyed by `exit()` any more.
- 06:29: rebuild with the fixes started.
