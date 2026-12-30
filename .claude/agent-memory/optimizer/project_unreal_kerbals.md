---
name: unreal-kerbals
description: WP-UE-32 (2026-12-24) - drawing the kerbals of the game's Unity prefabs in Unreal; what the prefab does without code, how the pose was checked, how to live with slow compiles
metadata:
  type: project
---

- **Prefab facts that no C# shows:** helmet, lamp, jetpack, packs, parachute, flags and the jets' holder are not children of their bones but follow them
  (`TrackRigObject`, half of them with the offset taken at Awake); skins with all weights 0 hang on bone 0; shaders and flag pictures are put on at Start, by tag (`FlagDecal`).
- **Blend rules of Unity's legacy `Animation`** were written twice from its documentation (C++ in `KspEvaPose.cpp`, Python in `eva_pose_reference.py`). They agree, which says
  nothing about the engine itself: see [[shared-misreading]]. Only a capture from the running game would.
- **A new check that was never run is a guess.** `capi_eva` expected only the backward jets in the first frame; the turning PID gives a command in the same tick. Compute the
  expectation from the commands of that frame instead of from what "should" happen.
- `jetpack_angular` of `kspcore_eva_state` is in world axes, `jetpack_linear` in the kerbal's.
- `ctest -R eva` also takes `golden.curves_eval`, which fails when `golden_runner` was not built.

**Slow Unreal compiles:** with the memory nearly all reserved, Unreal's build runs one compiler at a time (113 steps, one to two minutes each). Read the code against the engine's
headers first (`FJsonObject::Values` has `FSharedString` keys in 5.8: use `const auto&`). Build only the target `kspcore` for Unreal; the 90 test programs are not needed.
Hard links (`cp -al`) give a worktree the main checkout's `ue5/GameAssets` without space; never run an extraction over linked files, it writes through into the main checkout.

**Why:** the package cost one failed CI round and several hours of compile queue that reading could have saved.
**How to apply:** for the next prefab (portraits, cockpit crew, hall crew) reuse `extract_eva_models.py` and `KspEva::FRig`; they are not bound to EVA. See [[eva-host]], [[unreal-integration]].
