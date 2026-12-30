# WP-FIX-30 progress (biome maps)

- [x] `ue5/Tools/extract_biome_maps.py`; all 15 maps in `ue5/GameAssets/biomes` and `core/testdata/biomes`
- [x] core reader `terrain/biome_map`, `CBAttributeMapSO::GetAtt`; independent reference `core/tools/wpfix30/biome_reference.py`
- [x] the four biome hooks answered by core; host loads the maps; debug-window biome overlay
- [x] unit cases (GetAtt, ore, reach-biome) and hosted test `capi.biomes` written
- [x] merged origin/wpue72 (PR #180); OPEN-WORK rows
- [ ] core build and tests
- [ ] Unreal: build, overlay and experiment window pictures, groups
- [ ] STATUS, README, progress.csv, pr_review, PR
