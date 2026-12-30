---
name: wpue69-lesson-play-lessons
description: Playing editor lessons in Unreal tests - stale UE DLL after a core change, static filters across sessions, hover sources blocking clicks
metadata:
  type: project
---

WP-UE-69 (2026-12-31), traps that cost many runs:

- A core change reaches the editor only if `KspCoreBridge` is among the built modules; building `KspUe5` alone leaves the old core in the DLL.
- A click the core ignores in the VAB is often "pointer over UI": log each term of `bUiHover` in `KspSimSubsystem` rather than guessing.
- Process-wide statics in core (lesson part filter, career building levels) leak into the next session and show up only when groups run in one process.
- Undo/redo in the editor gives every part a new id; a test that keeps ids must find them again by name and place.

**How to apply:** check these before adding diagnostics to a failing lesson or editor test.
