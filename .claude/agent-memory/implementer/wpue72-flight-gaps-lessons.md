---
name: wpue72-flight-gaps-lessons
description: hand-written test crafts need MODULE blocks for docking ports, UE full build by module list, HDR shot values, Mapped master draws metals black
metadata:
  type: project
---

- A hand-written `.craft` must list `MODULE { name = ModuleDockingNode }`, else the port has no reference node (never PreAttached).
- A port's "Rotation" items need ADVANCED_TWEAKABLES and the part window open.
- `ue5/Scripts/build.ps1` without -Module failed with FailedDueToEngineChange; give the project's module list.
- `FKspShot::Take` returns HDR scene values (tiny at night); count bright pixels on `TakeFinal()`.
- The `(Mapped)` part master has no reflection, so bright specular maps render black.
