# WP-UE-16b: engine plumes and sound

## State
- Core done: `capi.fx` / `capi.fx_reference` 0 mismatches; cost measured. origin/main (#76) merged.
- Shell written: `KspEffectsView`, `KspEffectsAudio`, `KspFx`, particle materials, `Tools/extract_fx_sounds.py`, `KspUe5.Effects.*`.
- Unreal build, materials, automation tests (35/36, StockSweep needs the game copy; Sky rendered 6/6), screenshots (no plume with the mirror) done. PR.

## Notes
- The host's PlayerLoop does not stop physics while paused (existing gap, outside this package).
- Legacy `fx_*` particle prefabs and bare-name sounds are Unity Resources, not GameData.
