# PROGRESS WP-UE-04 (HUD and map view-models in core)

Branch `wpue04` from main `54fab965`, worktree `/root/wt/wpue04`. Implementer (cloud, Linux).

## Steps
1. Spec read: NavBall.cs, NavBallBurnVector.cs, SpeedDisplay.cs, AltitudeTumbler.cs, Tumbler.cs, uGUITumblerObject.cs,
   VerticalSpeedGauge.cs, OrbitRendererBase.cs, ScaledSpace.cs. Done.
2. Core port: `include/ksp/ui/flight_hud.hpp`, `src/ui/navball.cpp`, `src/ui/flight_readouts.cpp`, `src/ui/orbit_renderer_view.cpp`,
   `src/ui/hud_gather.cpp` (FlightGlobals -> inputs, `ksp::ui::UpdateFlightHud`). No change in `src/capi/`, `include/kspcore/`,
   `src/host/`. Done.
3. Python reference `tools/wpue04/hud_ref_math.py` + `hud_reference.py` -> `tests/data/wpue04_reference.json`. Done.
   Finding: Unity's native LookRotation with a degenerate up vector is NOT identity in the game (15 of 49 C3 rows), and
   eulerAngles differs from the documented geometrictools formulation (13 of 56 + 1 of 4 C3 rows; up to 0.1 deg near +-90 pitch).
   Both are pre-existing core natives (WP-40), shared with other gates: not changed here, documented.
4. Gate `tests/test_hud_view.cpp` (5 cases): all pass (numbers in STATUS.md). Done. Bug found by the live case: `CelestialBody::transformUp`
   is never set in core; the navball now derives the body's transform.up from `rotation` (CelestialBody.cs:558).
5. STATUS / README / progress.csv (0.5) / check_cites aliases. Done. Fresh suite, random-order runs, pr_review: see STATUS.md
   "Verification".

## Remaining (next package step, the C ABI)
See core/STATUS.md "WP-UE-04", section "Remaining ABI step".
