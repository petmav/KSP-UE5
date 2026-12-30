---
name: wpue62-parts-look-lessons
description: UE test traps with part windows, material names, flight pictures; slow-answering engine glow
metadata:
  type: project
---

- Tick a few frames between a part-window button's SimulateClick and Host.Close, or the event is lost (engine stayed Off).
- Flight part ids differ from editor ids; MID auto names are not stable identity, compare `Instance->Base(node, material)`.
- A flight picture from the camera's side hides small parts under the craft; take a level view from the side the thing lies on.
- FXModuleAnimateThrottle with responseSpeed 0.001 needs about 1500 ticks to glow visibly (Spark: 0.62).
- Unity-build/shadowing: a second local named `Engine` in KspEditorTests fails with C4456.
