# WP-UE-18a progress (branch wpue18)

- Headless flight ctest `capi.kerbalx_orbit` (core/tests/capi/kerbalx_pilot.h, capi_kerbalx_orbit.c): passes, Kerbal X to 90.4 x 77.7 km.
- Core glue fault fixed: the host never set Kerbin's CelestialBody.pqsController, so rails time warp threw (game_host.cpp).
- Unreal test `KspUe5.Slice.KerbalXToOrbit` written (ue5/Source/KspUe5/Tests/KspOrbitTests.cpp); build waits for the engine to be free.

## Unreal flight and close-out

- Editor modules built one at a time (whole-target build stops with FailedDueToEngineChange).
- `KspUe5.Slice` passed; KerbalXToOrbit state hash equals the ctest twin's (10cd0340ab6b02bf, 15,211 frames).
- Mutation: without `pqsController` the ctest fails both rails checks; with it, passes.
- Not done: rendered run, RTX frame times, screenshots; the person's playtest.
