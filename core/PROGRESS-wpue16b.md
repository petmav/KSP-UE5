# WP-UE-16b: engine plumes and sound

## State
- Core done: `capi.fx` / `capi.fx_reference` 0 mismatches; cost measured. origin/main (#76) merged.
- Shell written: `KspEffectsView`, `KspEffectsAudio`, `KspFx`, particle materials, `Tools/extract_fx_sounds.py`, `KspUe5.Effects.*`.
- Next: fresh core suite, Unreal build + materials + automation tests, merge origin/main again (#75, #77), PR.

## Notes
- The host's PlayerLoop does not stop physics while paused (existing gap, outside this package).
- Legacy `fx_*` particle prefabs and bare-name sounds are Unity Resources, not GameData.
