# WP-UE-16b: engine plumes and sound

## State
- Core written: `.mu` emitter values, `ksp::host::FxHost`, `kspcore_fx.h`, C gate `capi.fx` + `capi.fx_reference`. Syntax-checked with g++ (WSL).
- Shell written: `KspEffectsView`, `KspEffectsAudio`, `KspFx` (bridge), particle materials, `Tools/extract_fx_sounds.py`, `KspUe5.Effects.*` tests.
- Next: core build and gates, per-frame cost on PhysProf-M2, Unreal build + materials + automation tests, docs, verification, PR.

## Notes
- The host's PlayerLoop does not stop physics while paused (existing gap, outside this package).
- Legacy `fx_*` particle prefabs and bare-name sounds are Unity Resources, not GameData. Sounds: user-run extraction. Prefab particles: not drawn.
