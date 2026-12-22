# PROGRESS WP-UE-04 second part (view-models and their C ABI)

Branch `wpue04b` from `wpue04` (`da284d4b`), `origin/main` `6d0fecde` merged (same tree). Implementer, Windows / MSVC.

## Steps
1. Baseline twin hash on the unmodified tree: `0x2c4ae66445a41c81` (same as STATUS "WP-UE-04"). Done.
2. C ABI `kspcore_view.h` / `src/capi/kspcore_view.cpp` (navball, readouts, orbit lines, screen messages, staging stack, resource panel;
   commands 48-50), state in `ksp/ui/hud_host`, ScreenMessages and ResourceDisplay ports. Two call sites in `game_host.cpp`. Done.
3. Reference `tools/wpue04/panel_reference.py`, unit `tests/test_hud_panels.cpp`, `capi.view` + probe in `capi.flight_slice`. Written;
   fresh suite 62/62, full random-order runs -rs=11 / 27 pass, STATUS written. Done.

## Left (decided, not started)
- Per-stage delta-v and NavBallBurnVector's burn time: core creates no `VesselDeltaV` for a flight vessel (Vessel.Start's job, host /
  vessel code owned elsewhere) and its flight-mode update (`VesselDeltaV.cs:234-300`, `:943`) has no golden.
- SOI / encounter markers: no `PatchedConicSolver` is attached to vessels in the flight host.
