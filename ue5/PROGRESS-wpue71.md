# WP-UE-71: map view extras and the resource overlay

## Core (done)
- `kspcore_map.h`: site and waypoint nodes, contract orbits, nav waypoint marker, click menus, overlay select/style/colour/cutoff and texture.
- `ksp/resources/resource_overlay.hpp`: OverlayGenerator port; `test_map_overlay.cpp` against `core/tools/wpue71/overlay_reference.py`.
- FinePrint seams installed in the game host (they were unset: no waypoints, no contract orbits).
- `capi.map` passes.

## Unreal (next)
