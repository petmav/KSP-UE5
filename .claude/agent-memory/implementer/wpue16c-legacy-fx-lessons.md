---
name: wpue16c-legacy-fx-lessons
description: WP-UE-16c legacy fx_* plumes - C test implicit declaration gives garbage floats, host Part.Start order, shared objects, build times
metadata:
  type: reference
---

- In a pure-C capi test, a `float`-taking helper used above its definition is implicitly declared (MSVC only warns C4013): printed floats are garbage while the struct reads fine. Grep the build log for C4013 before suspecting the core.
- `tools/wpue16b/fx_reference.py` replays host calls only; it did not notice that the host ran `fxGroups.begin` before the modules' OnStart, so groups added in OnStart were dead. Check host call ORDER against Part.Start by hand.
- Kerbal X has no solids: a scripted flight that stages twice at zero throttle destroys it. Full throttle, one launch stage, climb, then sweep.
- A second full core build on the shared PC took over an hour (ccache at its 5 GB cap, several agents building): start it early.
