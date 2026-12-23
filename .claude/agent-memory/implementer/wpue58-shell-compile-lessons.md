---
name: wpue58-shell-compile-lessons
description: Writing UE shell code that cannot be run - compile pitfalls and how the compile was run (WP-UE-58)
metadata:
  type: project
---

- `FCString` has no `Strtod`; validate the text by hand and use `Atod`.
- Changing a public return type (input device `KeyDown` void to bool) broke existing tests that use it in a `?:`; keep signatures.
- `build.ps1` passes no `-MaxParallelActions`; call `Build.bat` from a script that dot-sources `common.ps1` (source engine: add `-NoEngineChanges`). A fresh worktree needs the two `UnrealEditor.modules` copied from the main checkout.
- A new world subsystem beside `UKspSimSubsystem` / `UKspSceneDirector` avoids touching files other agents edit.

**How to apply:** Unreal work packages while Unreal starts are on hold. See [[wpue16b-effects-shell-lessons]].
