---
name: wpfix11-unique-ids-lessons
description: guid_seed for repeatable ids, fresh-sim load trap, fresh-worktree Unreal compile per module, E disk slowness
metadata:
  type: project
---

- C tests and C++ tests of the hosted game set `kspcore_game_config.guid_seed = 4242` (0 = random ids, for players). A new test program must set it if it needs repeatable runs. Contract guids are random even with a seed.
- `kspcore_game_load` as the first call on a fresh sim throws "ScenarioRunner.Instance is null": load the main menu scene first (`kspcore_game_load_scene(MAINMENU)`, a frame, `kspcore_scene_loaded`).
- A second launch into a save that holds the first vessel does not repeat its ids even with a fixed seed (redraws on taken part ids shift the sequence); show sequence faults with two sessions that load the same base save.
- 2026-12-24: in a fresh worktree `Build.bat KspUe5Editor ... -NoEngineChanges` stopped with FailedDueToEngineChange (engine NetCore); `-Module=KspCoreBridge -Module=KspUe5` built (65 actions, 15 min with the E: disk at 100 %). Never drop -NoEngineChanges.

**Why:** WP-FIX-11 lost time on each of these.
**How to apply:** when writing hosted-game tests or compiling ue5 modules. See [[wpfix9-leftovers-lessons]].
