---
name: wpue46-career-shell-lessons
description: WP-UE-46 career shell - core host traps found by a shell-order C test, unity-build name clashes, mirror craft facts
metadata:
  type: project
---

- `kspcore_sc_set_prefab_data` fails before the first game call (the game host is made lazily): load the main menu first.
- Opening a craft with locked or missing parts in the hidden editor leaves an empty ship whose root-part lock makes `kspcore_editor_launch` say "launching is locked".
- In the reduced-model mirror, Kerbal X and Kerbal 1 have parts that are not loaded; "Jumping Flea" (start node only) and "Orbiter One" (needs research) load.
- Leaving for the main menu with a save is `kspcore_game_exit_to_main_menu`; `kspcore_game_load_scene(MAINMENU)` does not save.
- KspCoreBridge compiles as a unity file: a new file's anonymous-namespace helpers must not share names with other files'. Adaptive unity hides this until the file is committed; check with `-DisableAdaptiveUnity`.
- A shell-order pure-C test (`capi.career_shell`) found two real core bugs (null vessel in DeltaVEngineInfo after launch, craft list not marking unresearched parts) that unit gates did not.

**Why:** each cost a build cycle; the UE side could not be run.
**How to apply:** for any shell flow that cannot be run, write the same call order as a C test first. See [[wpue02b-host-flight-lessons]].
