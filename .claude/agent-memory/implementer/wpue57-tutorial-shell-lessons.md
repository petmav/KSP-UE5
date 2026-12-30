---
name: wpue57-tutorial-shell-lessons
description: Unreal shell tests - keep them off KSP-dev, wait for shaders, draw scene captures without alpha, pause menu of trainings
metadata:
  type: project
---

- `export KSP_GAME_ROOT=C:/none` before `ue5/Scripts/test.ps1`: in a worktree the script otherwise passes the main checkout's KSP-dev as `-KspGameRoot`.
- A test that loads a flight through the director must call `GShaderCompilingManager->FinishAllCompilation()` while the state is Loading: with
  `-Render` the loading screen waits for shaders and 900 ticks pass in two seconds.
- A scene capture's render target has alpha 0: a Slate brush of it is invisible unless drawn with `NoBlending | IgnoreTextureAlpha`. Test the
  widget picture, not only the target's pixels.
- Core's `kspcore_tutorial_get_window` returns 0 after a lesson ends: clear the caller's struct first.
- Trainings are SCENARIO_NON_RESUMABLE: `main_menu_shown` is 0 and the pause menu needs "Quit to main menu".

**How to apply:** any further Unreal screen test or capture-based picture. See [[gameassets-hardlinked]].
