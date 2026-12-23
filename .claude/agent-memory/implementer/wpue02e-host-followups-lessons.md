---
name: wpue02e-host-followups-lessons
description: game host gotchas found by WP-UE-02e (docking dead in host, inline port geometry, flight tests through the C ABI)
metadata:
  type: project
---

Facts about the hosted flight found while gating save / docking / switching (2026-12-23).

**Why:** unit-gated modules can be completely dead in the host: ModuleDockingNode had no model transforms, no Unity Update / FixedUpdate calls.

**How to apply:**
- When a module works in unit tests but not through the C ABI, check its `*Environment` seams are filled in game_host.cpp and that
  its Update / FixedUpdate is called (part_forces.cpp dispatches FixedUpdate by type).
- Only `dockingPortLateral` has a model in the repo (data/aero_models). Its face is on the side: dockingNode at local -z 0.6812,
  not on the stack axis; it has no referenceAttachNode (never PreAttached) and starts Disabled until its cover is opened.
- Right after a scene load, vessel CoM in the snapshot is stale: run ~10 frames before measuring. Snapshot part ids are flightID.
- Debug inside kspcore with a temporary printf and read `Testing/Temporary/LastTest.log` with `grep -a`.
