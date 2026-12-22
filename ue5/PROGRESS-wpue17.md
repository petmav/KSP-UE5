# WP-UE-17 progress (branch wpue17)

- core: kspcore_game.h "scene flow" block (resume_flight, exit_to_main_menu, pause_menu, scene_events, localize), pause wired into
  the host (timeScale / gamePause lock), ctest capi.scene_flow (core/tests/capi/capi_scene_flow.c).
- shell: KspShell/KspSceneDirector.*, KspUi/KspMenu.*, KspCoreBridge KspSceneFlow.*, test KspUe5/Tests/KspSceneFlowTests.cpp;
  small edits in KspSimSubsystem (StartSim, SceneLoadHandler, bHold, ReleaseSceneViews, CompleteSceneLoad).
- runs: core/build/wpue17/{locked.sh,core.sh} (scratch, gitignored).
- todo: core run, UE build editor + game, tests, shots, core fresh suite, pr_review, STATUS, README, progress.csv, PR.
