# WP-UE-64 progress: the worlds of the Unreal shell

Branch `wpue64`. Newest entry last.

- Core: `PQSMod_RemoveQuadMap` (Eve, Laythe), loaded with the ocean settings; independent reference `core/tools/wpue64/remove_quad_reference.py`; tests written, not run yet.
- Core: the ground, sea and scatter of the space center scene (`kspcore_space_center_terrain`, off by default); test `capi.home_ground` written, not run yet.
- Core: a test that looks for cracks between drawn quads (ocean and land), not run yet.
- Unreal: the full editor build stops with `FailedDueToEngineChange` as in WP-UE-10; built with `-Module` instead, the engine folder is not touched.
- Ground shader of the 14 other bodies read: the one of Kerbin with a tiling per layer, one normal map for the flat layers, and cliffs laid over the planet's direction at two tilings.
