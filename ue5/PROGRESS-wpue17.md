# WP-UE-17 progress (branch wpue17)

- core: kspcore_game.h "scene flow" block (resume_flight, exit_to_main_menu, pause_menu, scene_events, localize), pause wired into
  the host (timeScale / gamePause lock), ctest capi.scene_flow (core/tests/capi/capi_scene_flow.c).
- shell: KspShell/KspSceneDirector.*, KspUi/KspMenu.*, KspCoreBridge KspSceneFlow.*, test KspUe5/Tests/KspSceneFlowTests.cpp;
  small edits in KspSimSubsystem (StartSim, SceneLoadHandler, bHold, ReleaseSceneViews, CompleteSceneLoad).
- runs: helper scripts in ue5/Saved/wpue17 (locked.sh, core.sh, core_full.sh, ue1-3.sh; gitignored).
- done: core tests, UE shell test, shots, STATUS. Staging / orbit faults of loaded flights found and fixed.
- todo: final runs (fresh core, UE suite, render tests, SceneFlow x3, shots), push, PR; merge origin/wpue16b when pushed.
