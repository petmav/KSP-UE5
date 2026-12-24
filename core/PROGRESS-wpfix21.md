# WP-FIX-21: every engine pushes

Branch `wpfix21`, worktree `D:/Projects/wt-wpfix21`, base wp28c (`869a9844`, #142), `wpfix20` merged (owner of `core/src/host/part_transforms.*` before; this package owns it now).

## 2026-12-24
- Cause: the host read thrust and gimbal transforms from `core/data/engine_thrust_transforms.json` only, which listed 19 engines; the others burned and pushed nothing, without a word.
- The model of the part comes first now, the tables only stand in where no model is readable (the repository's mirror). Tables: 39 engines (was 19; one value of the old entries changed: omsEngine's nozzle x by 2e-14 m), 6 parts with RCS (new).
- Correction: WP-28c counted 48 engines, 29 of them silent. 9 of those are old versions in folders called `zDeprecated`, which KSP does not enter (UrlDir.cs:627). The game loads 39
  (its captured part database says the same); 20 of them pushed nothing.
- One warning per part type when a model lacks the transform or cannot be read.
- Tests written before the first build: a ship for every engine and RCS variant with an independent judge, model against table bit for bit, lift-off with LV-T45 and LV-T30.
- Other modules that name a transform (decoupler anchors, clamps, parachutes, panels, drills, ports, claws, control surfaces): none reads a list, all look in the live model; a read-only
  survey of the unmodded install found every named transform in its model.
- By hand over the unmodded install (read only): 41 engine, 22 gimbal and 6 RCS modules, 122 transforms, every one the same bits in the model and in the tables; of 20 other named
  transforms on stock parts none is missing in its model (the EVA kerbals' parachutes have no `.mu`; the magnetometer has no pivot in KSP either).
- The test over all engines found more: `omsEngine` (no body of its own) pushed nothing although listed; W A S D and Shift also translated the ship with RCS on, because the host
  never set the flight's UI mode. Both fixed. The judge had missed the spool-down of a switched-off engine and `carryOverThrottle`.
- Merged `wpfix20` 924ea2ec (with main c35ee408): no conflict.
- Seen, not of this package: three construction contract types (`ContractDefs::PreBuiltCraftDefs`, `constructionParts`) and the firework presets (`FireworkEnvironment`) have data that
  nothing loads in the hosted game.
- Merged main 77e910e4 (WP-FIX-18) and wpfix20 a18e8f0b (#146). Fresh gate: 150 passed, 3 skipped, 1 failed (`capi.inventory` pressed A where KSP wants J; corrected). Hashes accepted.
- Red check with the old table: 33 of 35 cases without a force, both lift-off crafts stay on the pad. ComSat Lx carries the old LV-T45, which was listed; the test flies it with the new one.
- Merged int16 7ec37195 (#148). Final gate at 75c56fe0: 158 tests, 0 failed, 3 skipped; random orders green; hashes accepted; real models checked again. PR #147.
