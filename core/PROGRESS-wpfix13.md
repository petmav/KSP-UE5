# WP-FIX-13 progress (branch wpfix13, from int10 b4f23f07): faults of the flight host that WP-FIX-10 measured

- Super-Heavy Lander: the craft tips to 29.6 deg on the pad; cause found (drag-cube fallback box of the retracted ladder is the extended pose).
  The fix moves the `capi.kerbalx_orbit` state hash, so it is a patch (`tools/wpfix13/ladder_stowed_box.patch`), not applied.
- Tylo creep: 0.4419 m/s on 11.79 deg is what the leg's tyre curve gives (0.4418); right as it is.
- `capi.pad_reload_two_stage`: a craft on the pad saved and loaded comes to rest where it was.
- Sweep of all stock crafts: tables in STATUS.md, "WP-FIX-13".

2026-12-24: gates green on 37861d8e (ctest 113/113, random orders 11 and 27, pr_review), PR opened. Open: the ladder patch (hash), Albatross 3 and FAR SkyEye.
