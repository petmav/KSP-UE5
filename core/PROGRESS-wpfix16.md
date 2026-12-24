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
- 07:17: complete rebuild (the one of 06:47 had mixed old and new objects, its run does not count). `exit()` with the sim alive still crashed in every
  scene: `ProcessState` with the parts database went before the module lists. It is never destroyed now.
- 07:24-07:49: the fixed code under the sanitizers: `capi.*` clean except the kerbal's ladder part (fixed in main). The unit tests found one more real
  fault, in deployed science: modules and clusters refer to each other and each may be freed first. They are `UnityLink`s now.
- 07:50: main `0f96ec3a` merged (int13: inventories). Reading its new code: an inventory grid outlived a container that was unloaded or deleted in the
  editor; the answers of three questions to the player ran on destroyed parts. Fixed with tests.
- Next: the same tests on this branch together with int14 (WP-FIX-17's colliders), for the crash that WP-FIX-17 reported with a kerbal outside.

## 09:45 (2026-12-24)

- Merged tree with int14 (main, WP-33b, #131, #133) built again, 24 min. `capi.lifetime` with three rounds: 0 reports. Unit binary and the other tests (65):
  64 of 65 pass (1,358 s); one report (a kerbal test frees its colliders before the kerbal, seen only with #131: the fixture forgets them now); one failure: my
  new lab test had a wrong expectation (it had never run), ModuleScienceLab.cs:322 leaves 90 of 100 units for the next cleaning.
- With both corrected: 18 `capi.*` tests pass, one skipped (`career_real`), 0 reports. Leak pass over 7 tests: only `capi_eva.c` itself does not free its config node
  handles (12.7 MB); the core leaks nothing.
- New from the main session: `capi.fx_legacy` crashed once on GitHub (`linux-rel`, `uenext` c1524938, after 5 s) and passed on the repeat of the same job. In my
  runs without #133 (int12; int12 + this branch; int14 before #133 + this branch) the sanitizers report nothing in `capi_fx`. Next: 60 plain runs of c1524938 under gdb,
  valgrind memcheck (uninitialised memory, which AddressSanitizer does not see) and DRD (threads).

## 16:40 (2026-12-24)

- 10:02: main `630088bd` (#137: WP-FIX-17, WP-FIX-14) merged, Windows gates started. 10:14: the PC stopped. Nothing committed was lost; all build trees from before the
  stop are deleted (Windows and `~/fix16`), the gates start again.
- `capi.fx_legacy`: 60 runs of `c1524938` under gdb, all normal, one and the same dump. Cause 4 of WP-FIX-14 cannot be it: the first boosters drop 5 s before the end and are
  never freed. The sanitizers are silent with and without #133. Still to do: ThreadSanitizer, and memcheck for unset values.
- valgrind ended three times by itself (SIGILL): version 3.22 does not know one encoding of `vmovq` (C5 79 D6 CB) that clang uses in Jolt. No finding in our code.

## 19:35 (2026-12-24)

- Causes of the three crashes on GitHub: `capi.processing` (freed physics binding, confirmed under AddressSanitizer on the unfixed wp28c), `unit.random_order.42` (a
  facility's routine ran on in the shared scheduler, confirmed), `capi.fx_legacy` (two tests wrote one `persistent.sfs`; from reading, not reproduced yet).
- Main `c35ee408` merged (f2f183f6). Gate there, 18:56-19:16: ctest 142 of 142 (3 skipped), order 11 all 1,282 cases, order 27 CRASHED in the inventory case. Cause
  found: the static crew manifest of a mission outlives its owner. Tests written, fix prepared; heavy work is on hold for an Unreal run since about 19:30.
- WP-FIX-18 (be72c924) fixed the test side of the facility routine too. This branch has the fix in the game's code as well and cleans all three schedulers between cases:
  this one should stay.

## 21:40 (2026-12-24)

- `int16` (main session: this branch, WP-28c, WP-FIX-18, WP-FIX-20; PR #148) passed its gate at 20:33: ctest 153 (3 skipped), orders 11 and 27 with 1,286 cases.
- AddressSanitizer on `int16`: `capi_processing` (all 11 flights), `capi_damaged_save` and `capi_mission` without a report. With the crew manifest's fix taken out,
  `capi_mission` reports the read of freed memory in the editor: a player can get there.
- `capi.fx_legacy`: the shared folder is proven (33 of 40 pairs disturb each other), the crash is NOT. My explanation of 19:35 is wrong in its last step: a damaged save
  ends in return code 1, never in a crash (37 runs).
