---
name: delayed-calls-and-destroyed
description: Two silent fault classes of the host outside flight - Unity Invoke / coroutine queues nobody plays, and references to destroyed vessels; plus traps of edited test saves (clamps, ids)
metadata:
  type: project
---

WP-FIX-12 (2026-12-24) found 12 faults with one search: "who reads vesselRef / FlightGlobals / the active vessel outside flight" and "who
calls `RunDelayedCalls`, `RunDeferred`, `PCMUpdate`". Ported classes keep Unity's `Invoke` and `StartCoroutine` in such queues; each unit gate
plays its own, so nothing fails when no host does.

**Why:** the effect is only something that never happens (a second change of the sphere of influence, a crew's log, a failed contract).

**How to apply:** after porting a class with an Invoke or a deferred queue, grep `core/src/host` for the call that plays it. For a kept `Vessel*`
use `VesselLink`. In tests:
- Contracts stop without a word when a template throws: count "Coroutine threw" in the log callback (`capi_space_center_vessels.c`). Without
  `CREW_NAMES` in the prefab data the first rescue contract ends the system.
- An edited pad save put into orbit keeps its launch clamps: the ship counts as landed, the Krakensbane stays off, a kerbal that touches it
  "lands" and falls over. Take the clamps off (`drop_clamps` in `capi_eva.c`).
- Copies of a vessel in a save need their own part ids and `persistentId`, or the load gives new ones and every comparison differs.
- End a C ABI test with `kspcore_sim_destroy`, then `kspcore_game_shutdown`. `capi_eva.c` left the first out, which hid a crash at the end of every
  flight with a kerbal outside: a sub-host saved a global pointer and wrote it back after its owner had reset it. Put a saved hook back only when
  the current value is still your own.
See [[host-seams-unset]], [[shared-misreading]].
