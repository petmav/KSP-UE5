---
name: two-vessel-scenes
description: Traps when a hosted test puts one vessel inside or on another (bays, ramps, docking) and when a real-model scene is laid out by hand
metadata:
  type: project
---

Learnt in WP-FIX-17 (2026-12-24, colliders that follow their model):

- A packed vessel has no physics bodies here, though KSP keeps its colliders. Anything that asks the physics world "what is below / near me" while a neighbour is still
  packed must look at that neighbour's parts itself (`ContactHost`, `PackedPartHit`). Test it with a warp or a load, not only with a fresh release.
- A button of another vessel cannot be pressed (`KSPEvent.externalToEVAOnly` defaults to true): give the carrier its own probe core and switch to it.
- A quicksave that KSP's rules refuse still answers true when an older one exists; in tests use named saves.
- `tests/data` already holds reduced rigs for some stock parts (`aero_models`, `wheel_models`) and they win over a model the test writes.
- Before calling a strange motion a physics fault, print the CARRIER's speed too: a "launched" rover was my stand toppling over.

**Why:** each of these cost a wrong first diagnosis.

**How to apply:** when writing or debugging a scene with two vessels. A variant with a feature switched off for a benchmark must be restored before any `git add -A`,
also when the build runs in the background: it slipped into a commit once. See [[host-seams-unset]], [[frame-timing]].
