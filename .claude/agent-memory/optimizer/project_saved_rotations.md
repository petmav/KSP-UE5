---
name: saved-rotations
description: Stock saves hold rotations that are no unit quaternions; Unity's transform setter normalises, raw fields do not - how a wrong thrust direction shows up as an "unstable SAS" (WP-FIX-28)
metadata:
  type: project
---

A ship that the SAS "loses" above some throttle: check first whether the thrust leaves the nozzle along its gimbal angle (force against nose, less the gimbal), before
comparing the controller. In "Go For Orbit" the controller was right; one part's saved rotation had |q|^2 = 1.33 and core kept the length.

**Why:** Unity's `Transform.rotation = q` keeps NormalizeSafe(q); the C# shows nothing of it, and `q * v` with a longer q is `v + |q|^2 (R v - v)`: an error that depends
on how the ship lies in the world, so it looks like a control fault. "Only this craft" was the clue: look at the craft's data before the shared code.

**How to apply:**
- New code that makes a pose from `orgRot`, a craft's `rot` or a save's `rotation` goes through `UnityNative::TransformRotation`; the field itself stays raw (it is saved back).
- To test a hold, use an SAS mode with a fixed direction (prograde, maneuver). Stability assist locks on to a new attitude above 0.1 rad/s and only drifts, which hides the fault.
- A cheap proof of such a cause: the same save with only the suspect number corrected, flown by the unchanged build.
- `capi_sas_hold <..> <craft or save> <engine part> <dump.tsv>` logs the whole attitude loop per tick and prints a state hash per flight.
See [[shared-misreading]] and [[host-seams-unset]].
