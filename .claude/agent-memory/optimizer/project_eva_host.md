---
name: eva-host
description: "WP-32b EVA host: which kerbal behaviours look like bugs but are KSP's own, traps in the prefab data, and what the gates cannot show"
metadata:
  type: project
---

CI gates run on SYNTHETIC kerbals; `core/tools/wp32b/eva_real.py` runs the same test on an extracted `eva/kerbals.json` (never committed). As of
2026-12-24 the game's own pod has not been flown, and the extracted file on this PC is still of the first schema (refused by the loader).

**Why:** the prefab values live only in the game's Unity files; the extraction runs in the user's session, not in an agent's.
**How to apply:** when a kerbal misbehaves in the shell, first look at the extraction's "missing" list, then the port.
- Prefab traps: a prefab's root and ragdoll nodes are inactive in the file; a solid collider can be on a layer that meets nothing; wrap mode Default is not Loop.
- A stand-in that is tidier than the real thing hides faults (centre of mass above the sole, hatch where the test aims): vary it on purpose.
- KSP's own oddities: shift + space on a ladder snaps back to it, boarding refills the jetpack, B acts on key-up, a downed kerbal gets up only
  on a movement key, crew indices change after boarding.
See also [[flight-fixture-lifecycle]], [[shared-misreading]].
