# WP-UE-18a progress (branch wpue18)

- Headless flight ctest `capi.kerbalx_orbit` (core/tests/capi/kerbalx_pilot.h, capi_kerbalx_orbit.c): passes, Kerbal X to 90.4 x 77.7 km.
- Core glue fault fixed: the host never set Kerbin's CelestialBody.pqsController, so rails time warp threw (game_host.cpp).
- Unreal test `KspUe5.Slice.KerbalXToOrbit` written (ue5/Source/KspUe5/Tests/KspOrbitTests.cpp); build waits for the engine to be free.
