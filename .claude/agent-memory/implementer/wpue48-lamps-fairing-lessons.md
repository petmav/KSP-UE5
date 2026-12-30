---
name: wpue48-lamps-fairing-lessons
description: Unreal lamps/colours/fairing tests - which stock lamps have the colour picker, night via time warp, fresh worktree build, fairing and heat shield quirks
metadata:
  type: project
---

- A fresh worktree's `build.ps1` without `-Module` stops with FailedDueToEngineChange (NetCore); copy the two `UnrealEditor.modules` from the main checkout and build with the module list.
- Night in a flight test: rails warp (command 5) until `Sky->SunFactor()` is 0; aircraft on the runway need brakes (command 6, group 32) and a settle first.
- `spotLight1`/`spotLight2` of the stock crafts have no colour picker (only the `_v2` parts, `spotLight3`, ground/dome/strip/nav lights); a lamp part alone has no power.
- `ModuleAblator` reads the amount only above 500 K: for a charred shield on the pad, set the persistent `nominalAmountRecip` in the craft.
- A test must copy a `FKspFairingPanel` before reading the list again (a reference into the array dangles and crashes the editor).
- ComSat Lx's lower fairing halves stay beside the part after Deploy (core collisions, not examined).
- `create_materials.ps1` of main puts the unfinished scene light into the part masters (ShaderFormula fails); they were made with the commandlet of 8aec582c2 plus the new lines, see ue5/STATUS.md WP-UE-48.
