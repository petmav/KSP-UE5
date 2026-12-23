# WP-28c progress: the part modules nobody called

- 2026-12-24: `tools/wp28c/module_ticks.py`: 150 part modules, 104 on stock parts, 93 per-frame methods; every one called or listed with a reason (ctest `tools.wp28c_module_ticks`).
- 2026-12-24: `physics/part_processing`, `host/processing_host`, `modules/overheat_display`: generators, alternators, converters, drills, lab, ablators, radiators, core
  heat, sensors, drain valve, scanners run in the hosted flight, in module order, on rails, in warp and after a load.
- 2026-12-24: `capi.processing` (11 flights) against `tools/wp28c/processing_flight_reference.py`; the same flights fail on the library of `463fbf5b`.
- 2026-12-24: engine exhaust (`physics/exhaust_damage`). State hash of `capi.flight_slice_twin` unchanged; that of `capi.kerbalx_orbit` moves to `1bf3edcdaef15470` (the heat shield's ablator burns on the way up; STATUS.md).
- 2026-12-24: found, not fixed: 29 of 48 stock engine parts have no thrust transform data and push nothing (`core/STATUS.md`, WP-28c).
- 2026-12-24: three older tests followed the C# (debug cheat with an alternator, hidden charge buffer in a save, translated label); main merged; full gates; PR.
