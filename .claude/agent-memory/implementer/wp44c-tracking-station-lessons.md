---
name: wp44c-tracking-station-lessons
description: Hosting a new scene with career modules in the core game host; test-save traps (ScenarioUpgradeableFacilities level, crew inventory in recovery funds, flight saves drop unhosted SCENARIO data)
metadata:
  type: project
---

- ScenarioModuleFactory registrations are process-wide: a scene that registers career modules must put the previous ones back
  (`ScenarioModuleFactory::Swap`), or the next flight creates them without their seams and segfaults.
- The generic ScenarioModule writes only schema fields; `ScenarioRunner::UpdateModules` now carries the rest over (WP-44c).
  Flights still do not earn anything in a career.
- A core-made new career has empty SCENARIO nodes: no `ScenarioUpgradeableFacilities` entry means facility level 1.0 (max). Add
  `SpaceCenter/TrackingStation { lvl = 0 }` to test an unupgraded station.
- Recovery funds (Funding.cs:127) are without module costs but include parts in the crew's own INVENTORY (evaChute 10 + jetpack 25).
- A craft in PRELAUNCH has launchTime = now (Vessel.cs:2997), so it sorts as newest.
- Save from a career flight for a test fixture: use the quicksave as base; `kspcore_confignode_set_value(.., create=1)` returns 0
  when it creates.
- After `kspcore_game_exit_to_main_menu`, call `kspcore_scene_loaded(MAINMENU)` before `kspcore_game_load`.
