---
name: wp54d-mission-system-lessons
description: WP-54d facts: game_settings.hpp cannot sit next to mission headers, build output dir, PQSCity2 lat/lon/alt, HighLogic in World38b tests
metadata:
  type: project
---

- `ksp/input/game_settings.hpp` redeclares `Editor::ValidatorMode`: never include it in a TU with mission headers; put the reads in a small separate .cpp.
- `core/run_tests.ps1 -Ci` builds into `core/build/RelWithDebInfo/` (not `core/build/`); test binary `.../tests/kspcore_tests.exe`; filter with `-sf=*file.cpp`.
- A doctest `CAPTURE(i++)` is evaluated only on failure; keep the index in a variable.
- `PQSCity2::Orientate` ends with `LatLonAlt`, so lat/lon/alt come from the float32 local position, not the prefab values.
- `World38b` tests need their own `HighLogic` (ResetStatics, Awake, CurrentGame) for ported code that reads `HighLogic.CurrentGame`.
- Write line cites from a grep of the C#, not from memory; `pr_review.py` rejects them on changed lines.

Testing MissionSystem (follow-up): set MissionsEnvironment::createSituationDefaults and craftFileBookkeeping true (default false = empty craft list, spawns fail); PotatoRoid is not in World38b's part set, flag.cfg is (needs the createPartNode seam); a coroutine that throws only shows via log::SetSink ("Coroutine threw"). Writing tests for "ported but unrun" paths found 3 real bugs: do it before reporting. Unit binary random-order runs take 7 to 25 min each when other agents build.
