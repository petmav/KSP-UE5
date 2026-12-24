---
name: wp38e-space-objects-lessons
description: Asteroids now spawn in every hosted game; how that affects tests, state hashes and saves built from a flight quicksave
metadata:
  type: project
---

Since WP-38e, ScenarioDiscoverableObjects runs in flight, space center and tracking station, so vessel lists hold asteroids/comets.

**Why:** KSP does this in every game; 19 ctests broke when it was hosted.

**How to apply:**
- Count craft, not vessels (`core/tests/capi/capi_craft.h`); a fleet built from a flight quicksave needs `drop_space_objects` first, or index-addressed VESSEL nodes shift.
- A test asteroid with an old `DISCOVERY.lastObservedTime` expires at the first update.
- UnityEngine.Random is shared with the spawner: random outcomes (overheat explosion) move.
- To prove a hash change comes from spawning only, build once with the scenario's `Start` switched off (temporary, not committed).
- `ctest --rerun-failed` follows the last ctest run, including a hand-run single test; name tests with `-R`.
