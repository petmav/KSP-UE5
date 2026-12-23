---
name: wpfix15-real-models-probe-lessons
description: "Checking flight faults against the real part models: vanilla install as game_root, animated colliders, wheel spring law; debug-print method"
metadata:
  type: project
---

`capi_pad_reload <game_root> ... report <site>` runs in about 3 s even with the unmodded install as game_root (read only; saves go to the scratchpad;
compare a `find -printf` snapshot of the folder afterwards). Use it to separate mirror artefacts from real faults (WP-FIX-13/15).

**Why:** box stand-ins of the mirror and real model data give different failures.

**How to apply:** planes go on the Runway. Contacts are silent while `IgnoreCollisionsFrames > 0` (Part::HandleCollision returns early): print in
contact_host MakeCollision instead. Wheel suspension forces are native (vessel_wheels.cpp SimulateNativeWheel), not VPWheelCollider::ApplyForce.
Animated part colliders take the pose at body build only.
