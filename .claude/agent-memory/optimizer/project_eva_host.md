---
name: eva-host
description: "WP-32b EVA host: which kerbal behaviours look like bugs but are KSP's own, and what the gates cannot show"
metadata:
  type: project
---

`capi.eva` runs on SYNTHETIC prefab shapes (no kerbal prefab in the repo); the real `eva/kerbals.json` has never been read.

**Why:** the prefab values live only in the game's Unity files, which agents may not open; the user runs `core/tools/wp32b/extract_eva_kerbals.py`.
**How to apply:** when a kerbal misbehaves in the shell, first compare the extracted file's "missing" list and shapes, then the port. KSP's own
oddities: shift + space on a ladder snaps back to it, boarding refills the jetpack, B acts on key-up, a downed kerbal gets up only on a
movement key, crew indices change after boarding. See also [[flight-fixture-lifecycle]].
