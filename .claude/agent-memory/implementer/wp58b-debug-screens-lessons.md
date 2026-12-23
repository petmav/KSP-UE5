---
name: wp58b-debug-screens-lessons
description: WP-58b (debug screens): combo.sh wants the bare worktree name, hosted space center has no Vessel objects, autoLOC texts carry newlines
metadata:
  type: project
---

- `Temp/combo.sh` takes the bare worktree name (`wt-wp58b`), not a path. A full path makes its `cd` fail and it builds and tests the main checkout instead (__FILE__ paths under D:\Projects\KSP-UE5 are the sign).
- At the hosted space center `ProtoVessel.vesselRef` is null (and was `flightState` for a new game): contract generation there crashed, depending on the random seed.
- Segfault in a pure-C capi test: vectored handler with CaptureStackBackTrace, link with `_LINK_=/MAP`, resolve RVAs against the map (the second trace is the static destructors after `exit`).
- Refusal texts from autoLOC can contain newlines; flatten before writing one-line facts.
