# WP-FIX-21: every engine pushes

Branch `wpfix21`, worktree `D:/Projects/wt-wpfix21`, base wp28c (`869a9844`, #142), `wpfix20` merged (owner of `core/src/host/part_transforms.*` before; this package owns it now).

## 2026-12-24
- Cause: the host read thrust and gimbal transforms from `core/data/engine_thrust_transforms.json` only, which listed 19 engines; the others burned and pushed nothing, without a word.
- The model of the part comes first now, the tables only stand in where no model is readable (the repository's mirror). Tables: 39 engines (was 19; the 19 old entries unchanged, byte
  for byte per entry), 6 parts with RCS (new).
- Correction: WP-28c counted 48 engines, 29 of them silent. 9 of those are old versions in folders called `zDeprecated`, which KSP does not enter (UrlDir.cs:627). The game loads 39
  (its captured part database says the same); 20 of them pushed nothing.
- One warning per part type when a model lacks the transform or cannot be read.
- Tests written before the first build: a ship for every engine and RCS variant with an independent judge, model against table bit for bit, lift-off with LV-T45 and LV-T30.
- Other modules that name a transform (decoupler anchors, clamps, parachutes, panels, drills, ports, claws, control surfaces): none reads a list, all look in the live model; a read-only
  survey of the unmodded install found every named transform in its model.
- The build waited in the queue for a slot (three running).
