---
name: wpue16b-effects-shell-lessons
description: Effects host + Unreal plume/audio work - fx() name shadowing, unity-build helper clashes, lock starvation, test-script pitfalls
metadata:
  type: project
---

- A class member named `fx` hides the `fx()` float helper (MSVC C2064 far from the member). Do not name members `fx`.
- The KspCoreBridge plugin compiles as one unit: anonymous-namespace helpers with common names (`Sized`, `Vec`) clash. Use a named namespace.
- `FSoundQualityInfo` is declared in `Developer/TargetPlatform` `Interfaces/IAudioFormat.h`: add it as an include-path-only module.
- A C test must call `kspcore_game_shutdown()` or it segfaults in static destructors after passing.
- `core/run_tests.ps1` runs ctest with `-j <all CPUs>`; for the `-j 4` rule use `-BuildOnly`, then call ctest with `--preset relwithdebinfo -j 4`.
- Core and Unreal locks are contended by several worktrees; waits of 30 to 100 minutes happen. Queue the run in the background and write code meanwhile.
