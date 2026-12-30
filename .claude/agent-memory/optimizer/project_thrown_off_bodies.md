---
name: thrown-off-bodies
description: Bodies thrown off a craft (fairing panels, later shrouds) - when a Unity force acts, KSP's exploding drag, prefab colliders that modules move, stock craft oddities for tests
metadata:
  type: project
---

What WP-FIX-26 (2026-12-30) taught about bodies that leave a craft:

- Unity's `AddForce(.., ForceMode.Force)` acts in the NEXT simulate. Setting the finished speed at creation looks equal but is not: the drag of `IntegratePhysicalObjects` in the same tick reads the speed. **Why:** ComSat Lx' halves flew inward through the payload. **How to apply:** use `physicalObject::AddForceAtPosition`, also for shrouds (`ModuleJettison`) and broken panels when they become bodies.
- More than 1 km/s after a deploy on the pad is KSP's own arithmetic (explicit drag force, reverses and grows when k v dt / m > 2), not a collision fault. Compute F * 0.02 / m first, before suspecting overlaps.
- A collider "in the open" can be a prefab place a module would have changed (`CModuleLinkedMesh`: a strut's far end). The mirror has no such models, so CI cannot see it: run `core/tools/wpfix26/fairing_dump.c` with the vanilla install.
- For tests: ComSat Lx is saved leaning by 4.4 degrees (take the mean of the two halves); Z-MAP has launch clamps that hold it in the air; the mirror's boxes have corners a round shell touches.

Related: [[host-seams-unset]], [[every-part-tests]]
