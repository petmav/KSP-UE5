---
name: wp58a-debug-console-lessons
description: traps found building the debug console and cheat gate (HighLogic.CurrentGame in unit tests, rotating frames, splashdown, craft files without resources, set position)
metadata:
  type: project
---

- `HighLogic::CurrentGame(...)` is a silent no-op (and reads null) without a `HighLogic` instance: unit tests need `HighLogic hl; hl.Awake();` and `OnDestroy()`.
- Snapshot world axes turn with the body below its inverse-rotation altitude (Mun 100 km): orbit references must apply the body's rotation rate there.
- `PartBuoyancy` does not ask `CheatOptions.NoCrashDamage`; a crash test must fall onto land.
- `PhysProf-M2.craft` has no RESOURCE nodes: parts carry their prefab's resources.
- `SetVesselPosition` places the centre of mass (not the root), pitch 0 lays the craft horizontal, and `asl` still adds terrain above sea level.
- The port's `CelestialBody::minOrbitalDistance` is a constant 100000: use `Contracts::Lite::CelestialUtilities::GetMinimumOrbitalDistance`.
