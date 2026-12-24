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

From WP-FIX-19 (claws, ports, fairings):

- Something that hangs in the air is most likely ANCHORED, not weightless: a vessel that lay still for 1.5 s is joined to the world (`Vessel.AddRBAnchor`), also when it lies
  on another vessel, and only a terrain contact's end removes the joint (Part.cs:3498). Look at `anchors_` in `ContactHost` before looking at gravity.
- Jolt takes an overlap out without a force, and leaves up to 2 cm (`mPenetrationSlop`). So a joint never feels an animated collider that pushes, and a ray that
  starts on a surface may start inside what lies on it. PhysX rests at zero overlap and pushes with a force.
- A vessel that splits keeps the controls at the first command part below its root in LINK order. Give the carrier's core that place; a switch of the active vessel
  is refused while the active one is in flight in air (lying on another craft counts as that).
- Hand-made craft files need a MODULE node for every module whose `OnLoad` prepares something (a docking port without one docks with nothing).
- After a crash of a Windows test the last printed line is not where it died: run it under AddressSanitizer or number the steps.
- What a running KSP would do is only known from the code here; say so in STATUS when code and expectation differ.

**Why:** each of these cost a wrong first diagnosis.

**How to apply:** when writing or debugging a scene with two vessels. A variant with a feature switched off for a benchmark must be restored before any `git add -A`,
also when the build runs in the background: it slipped into a commit once. See [[host-seams-unset]], [[frame-timing]].
