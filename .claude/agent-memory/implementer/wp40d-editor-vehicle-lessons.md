---
name: wp40d-editor-vehicle-lessons
description: Editor action groups / subassemblies (WP-40d) pitfalls - PartModule.part type, source list, path helpers, teardown, old stock crafts get upgraded
metadata:
  type: project
---

- `PartModule::part` is `PartPrefab*`; dynamic_cast to `Part*`.
- `ShipConstruction::GetShipsPathFor(...)` returns a trailing slash, so `parent_path()` does not go up a level.
- A pure-C gate program must end with `kspcore_sim_destroy` + `kspcore_game_shutdown`, else it segfaults after PASS.
- Stock `Kerbal X.craft` (1.6): no AXISGROUPS, empty part ACTIONS, and its Mainsail is replaced by the upgrade pipeline on load.
- New source files go in the explicit list in `core/src/CMakeLists.txt`; a sed anchored on a guessed name fails silently (link errors).

Related: [[wp40c-editor-leftovers-lessons]]
