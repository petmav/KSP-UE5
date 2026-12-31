---
name: wpue73-playthrough-lessons
description: Play-through harness (ue5/Scripts/play.ps1, KspPlay.* tests) - real game driven by Slate events, and traps it hit
metadata:
  type: project
---

`ue5/Scripts/play.ps1 -Part A1|A2|A3|B1|C1` runs the real game offscreen with a coroutine script (`KspPlayDriver.h`, `KspPlayTests.cpp`);
results in `ue5/PLAYTHROUGH.md`. A2/A3 need `-Fps 50`; A1 then A2 then A3 share a save.

Traps found (2026-12-31):
- Unity's `Animation.Play` sets weight 1; a core model of a Unity call that skips it draws nothing (no parachute canopy) while all physics gates pass.
  Look at pictures, not only hashes.
- A clone made in the editor gets `Start` from Unity; a "started" marker that is a serialized field is copied with the clone.
- The career panel is remade whenever a time text changes: look a widget up again after moving the pointer.
- `Sim->Nodes()`/`Parts()` views are rebuilt each step: keep ids, not pointers, across `co_await`.
- Core `log::Info` does not show in the UE log; use `log::Warning` for a temporary probe.
- Waits by frame count run out on a busy PC (menu frames are under 2 ms): bound them by time too.
