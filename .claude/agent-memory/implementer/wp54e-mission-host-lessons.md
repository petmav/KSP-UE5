---
name: wp54e-mission-host-lessons
description: WP-54e (mission system in the game host): test-mission format traps, registries a host must call, main-menu state, crash tracing without a debugger
metadata:
  type: project
---

- A synthetic `.mission` needs `FROMNODES` as well as `TONODEIDS` (the graph walk and objective list use fromNodes); `maxScore` comes from the file.
- Ported registries are not self-registering: without `RegisterScoreModules()` an `ActionMissionScore` loads nothing and silently awards 0.
- A mission start needs `HighLogic::CurrentGame(nullptr)` first (main menu): a left-over mission game redirects ships/banner paths to the old save folder.
- The host has no CommNet network: a game with CommNet on makes every probe uncontrollable (throttle set, `currentThrottle` 0, save says `ctrl = False`).
- `colliderBounds` is filled by the host's launch path only; `PutShipToGround` without it logs `3.402823E+38` and leaves the ship misplaced.
- Mission craft files are loaded without the upgrade pipeline (as the C#): harness crafts with old part names fail; `analysis/physics/craft/PhysProf-S.craft` is current.
- No cdb on this PC: for a segfault in a pure-C capi test, add a temporary vectored exception handler with `SymFromAddr` (dbghelp) and run the exe directly.
