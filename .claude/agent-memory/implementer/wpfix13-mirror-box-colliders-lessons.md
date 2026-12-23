---
name: wpfix13-mirror-box-colliders-lessons
description: "Craft tipping / breaking on the pad or runway in tests is usually the mirror's drag-cube box colliders; how to probe, and pitfalls"
metadata:
  type: project
---

The GameData mirror has empty model.mu files, so most parts collide as the box of `DragCubes.Cubes().front()`, which is the LAST cube in the config
(LoadCubes reads last to first): deployed/extended poses. A retracted telescopicLadderBay tips craft over and breaks planes (WP-FIX-13).

**Why:** flight faults seen in ctest may not exist with the game's models; check the colliders before blaming the host.

**How to apply:** probe with `capi_pad_reload ... report [Runway]`; print the lowest collider point per part (`kspcore_part_collider_proxies`).
The save dir argument must be `<x>/ksp/saves`. In Git Bash an env value starting with `/` (console commands) needs `MSYS2_ENV_CONV_EXCL`.
`capi.kerbalx_orbit` passes even when its state hash moves: read `capi_kerbalx_orbit_work/final.hash` yourself.
