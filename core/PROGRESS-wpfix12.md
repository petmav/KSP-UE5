# WP-FIX-12 progress: the game's vessels at the space center

- [x] test through the C ABI that crashed before (`capi.space_center_vessels`, phase flag)
- [x] `RailsVessels`: one implementation for the space center and the tracking station; a save made there is a new `FlightState`
- [x] the same class of fault elsewhere: 12 of the 13 rows in STATUS "WP-FIX-12"
- [x] `onVesselDestroy` for every vessel
- [x] a game loaded from a running scene
- [x] second part, the spacewalk on the game's own pod: the wait in the water from the clip's length; the ragdoll in orbit comes from the launch
      clamps of the test's save (KSP does the same), the test takes them off; all three sections pass on the game's data
- [x] row 13: crash at the shutdown after a flight with a kerbal outside; the EVA test ends its simulation now
- [ ] open: time warp at the space center, asteroids spawned there
