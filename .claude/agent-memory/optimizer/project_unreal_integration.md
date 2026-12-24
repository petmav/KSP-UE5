---
name: unreal-integration
description: Combining several Unreal branches (branch uenext, 2026-12-24) - faults that no compiler or text conflict shows, and how the merges were prepared while builds waited
metadata:
  type: project
---

Six Unreal branches were combined without starting Unreal. What only reading found:

- `fly.ps1` got a parameter `$Editor`; `common.ps1` sets `$Global:Editor` (the engine's path). With `powershell -File` the script scope is the global one, so
  `ValidateSet` rejects the path and every start fails. New script parameters must not have a name of `common.ps1`.
- A changed meaning of a shared material value (`Color` became a display value) merges cleanly and is wrong in every branch made before it.
- Scene-wide values (`MPC_Ksp`) outlive the scene: each scene that writes one must put the default back.
- A bridge call written when a screen did not exist passes a constant for it (`editor_facility` 0): look at every constant when the screen arrives.
- `MPC_Ksp` has fixed parameter ids in its generator, so materials of one branch work with the collection of another; the engine renews the state id when an
  uncooked material loads (`UMaterial::UpdateCachedExpressionData`).

- From 32 sources on (generated ones count) UBT joins a game module into one file: equal names in anonymous namespaces then clash. `bUseUnity = false` in the module.
- A merge done in the same second as the end of the last compile kept UBT's old file list (new sources not compiled, linker errors). Delete `Makefile.bin` under
  `ue5/Intermediate/Build/Win64/x64/KspUe5Editor/Development` before each compile of another commit.

**Why:** text conflicts were a tenth of the work; these would have been found only in the first Unreal session, which may stop the PC.
**How to apply:** after each merge, list what both sides assume about shared values and scripts. Prepare later merges in a `git clone --shared` with a sparse
checkout in the scratchpad while a build holds the worktree, then `git merge --ff-only`. Do not cut the output of `git merge` with `tail`: it hid a conflict;
check the whole tree with `git grep -E "^(<<<<<<<|>>>>>>>) "`. See [[shell-quirks-wp20f]].
