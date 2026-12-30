# WP-UE-64 progress: the worlds of the Unreal shell

Branch `wpue64`. Newest entry last.

- Core: `PQSMod_RemoveQuadMap` (Eve, Laythe), loaded with the ocean settings; independent reference `core/tools/wpue64/remove_quad_reference.py`; tests written, not run yet.
- Core: the ground, sea and scatter of the space center scene (`kspcore_space_center_terrain`, off by default); test `capi.home_ground` written, not run yet.
- Core: a test that looks for cracks between drawn quads (ocean and land), not run yet.
- Unreal: the full editor build stops with `FailedDueToEngineChange` as in WP-UE-10; built with `-Module` instead, the engine folder is not touched.
- Ground shader of the 14 other bodies read: the one of Kerbin with a tiling per layer, one normal map for the flat layers, and cliffs laid over the planet's direction at two tilings.
- Core tests run: `capi.home_ground` and the `PQSMod_RemoveQuadMap` cases pass. The ground of the space center scene costs 0.35 s the first time and 2 ms after a visit to the editor.
- Shell: the space center scene draws core's ground, sea and scatter (`ksp.SpaceCenterGround 0` switches it off); second ground material `M_KspGroundZoom`; `Tools/extract_ground_pqs.py` for the 14 other bodies.
- The thin line in the sea: not in core (the two quads there have the same edge to 0.8 cm). Unreal keeps the rotation of a primitive in 16 bit numbers, so each quad was turned a little about its own middle and the edges stood 15 cm apart. `FKspRenderAnchor::SurfaceFrame` turns the whole body to a rotation that is packed without loss.
- Pictures of the space center, the shore, and a landing and a low orbit on Mun, Minmus, Duna, Eve and Laythe (`KspUe5.Worlds.*`) looked at. Found on the way: the first delivery of the ground was lost (taken every frame now), and Eve and Duna had Kerbin's blue air (each body has its own wavelengths now).
- `origin/main` (WP-UE-57, WP-UE-62) merged. Core tests after it: 11 of 11, among them the unit suite in the random orders 11, 27 and 42; state hashes unchanged.
- Done: all tests of the neighbouring groups pass on the merged branch (59 in Unreal), `STATUS.md`, OPEN-WORK row 21 and `progress.csv` written.
