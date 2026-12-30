---
name: wpue71-map-extras-lessons
description: Unreal map view work (WP-UE-71) - HUD covers the map widget, focusing a body in tests, menu constants in a dll class
metadata:
  type: project
---

- The map view lies under the HUD: anything it draws near the navball or the top bars cannot be clicked. Keep menus between them.
- To focus a body in a hosted map test, Tab until `FKspMapData::TargetIndex` is the body id (asteroids are vessels in the list), then
  zoom with `GetInputDevice()->MouseWheel` until `CameraDistance` suits; otherwise the planet is a dot.
- Click widgets through Slate by putting them in an `SWindow` of `FSlateApplication` (see `KspMapExtrasTests.cpp`).
- The host had left every `FinePrintEnvironment` seam unset: check seams are installed before believing a contract feature works.
- `static constexpr double A = 1, B = 2;` in a `KSPUI_API` class gives C2487: one constant per line.

**Why:** each cost a build-and-test round, and builds wait for the PC-wide turn.
**How to apply:** UE shell packages that touch the map view or the flight HUD.
