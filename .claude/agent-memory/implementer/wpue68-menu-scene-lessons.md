---
name: wpue68-menu-scene-lessons
description: Unreal lessons from the menu scene / dialog skin / loading screen package
metadata:
  type: project
---

- Dialog pictures: menu dialogs (new game, load, training, settings) are KspPanel widgets using KspStyle::Window(), not KspMenu; over a 3D backdrop a translucent window is unreadable, so Window() switches on SetSceneBehind.
- A sky mesh placed for the flight view shows UE's "skydome mesh does not cover" text in a scene capture unless it is scaled and moved with the capture camera as UKspSkyView::UpdateSky does.
- Test pictures are Slate only: the 3D view behind VAB/flight screens is black.
- Core library must be rebuilt (scratchpad core.ps1) after merging main when core changed.

**Why:** each cost a build-and-test round (about 10 minutes with the PC-wide turn).
**How to apply:** check these before the first rendered run of a screen package. See [[wpue57-tutorial-shell-lessons]].
