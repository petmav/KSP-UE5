---
name: host-seams-unset
description: Hosted-flight faults are often an env/hook seam that the game host never installs, or a wrong creation order; how to find them quickly
metadata:
  type: project
---

When the hosted flight misbehaves but the ported class passes its unit gates, first list the seams the class reads (`X::env.*`,
`AutopilotEnvironment::*`) and grep `core/src/host` for who sets them. In WP-FIX-10 (2026-12-23) three of four faults were of this kind:
`OrbitPhysicsManager` made after `FlightDriver.Start`, `Vessel::env.pqsLevels` never set, `AutopilotEnvironment::speedDisplayMode` never set
(SAS retrograde held the orbital vector in Surface mode).

**Why:** unset hooks fall back silently to a default that is right at Kerbin's pad, so all launch tests pass.

**How to apply:** fly the feature from another body or in another mode (a scripted descent found the SAS fault within minutes), and make
test saves the way `ProtoVessel.CreateVesselNode` writes them: `rot` is relative to the body, `PQSMin/PQSMax` 0, `hgt` -1. A save that only
changes lat/lon stands the rocket on its nose. See [[flight-fixture-lifecycle]].

**Since WP-FIX-20 (2026-12-24)** the ctest `tools.wpfix20_unset_hooks` lists them all: `python -I core/tools/wpfix20/unset_hooks.py --list` names
where each is filled, `--table` what a player misses. Three kinds it finds only partly or not at all:
- Static lists of messages that core writes and no host shows (it looks for `*messages`; `flightLog` lists are another name).
- A null `public T[]` of a prefab: Unity's Instantiate makes it an empty array, `CopySerializedFrom` with a `std::optional` keeps "none", and the copy throws later in a
  coroutine, which only logs. An antenna without `DeployFxModules` could send nothing for that reason.
- Filled hooks turn on rewards or limits that older expectations lack (the first science of the home world pays 3200 funds): correct the independent reference from the C#.
