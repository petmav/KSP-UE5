# WP-FIX-10 progress (branch wpfix10): flight at the Mun

- Reproduced in core with a correct save: the Mun moves 59.13 m per tick through the world. Cause: `OrbitPhysicsManager` was made after `FlightDriver.Start`, and
  `Kerbin.inverseRotation` was set for every flight (`game_host.cpp`). Fixed in `src/host/flight_frame.cpp`.
- Resumed flights no longer depend on what was flown before (world axes, the Sun's place); vessels are placed before the first snapshot.
- `Vessel::env.pqsLevels` connected: landed craft keep their place on resume.
- SAS follows the navball's speed mode (it held the orbital vectors in the Surface mode): found with the powered descent.
- The tipping Kerbal 1 at 15 S 100 E: the save's attitude was the pad's, 164 deg off the vertical there. `capi_scatter.c` corrected.
- Gates: `capi.moon_flight`, `_landed`, `_descent` and their references. Numbers: STATUS.md, "WP-FIX-10".
- Open: legged craft creep on steep ground (KSP's tyre law; the part at Tylo is not settled), see STATUS.md.
