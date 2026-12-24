# WP-FIX-18: stock ships that break apart on the runway or the pad (branch `wpfix18`, from int13 `463fbf5b`)

State 2026-12-24: cause of five of the six cases found and fixed, sweep done, STATUS section written; final gate green on b490ff2c (numbers in STATUS), PR to main.

## Found

1. Where the ships break: `tools/wpfix18/spawn_probe.cpp` (every step: loads, wheels, contacts, breaks). Real models, vanilla install.
2. The cause (Albatross 3 on both sites, Stearwing A300 on the pad, the FAR SkyEye's four breaks on the runway): the load model's graph solve
   held the joints to be rigid (`kLinear` 1e8 kN/m, a number of the spike, not of KSP). An autostrut starts at the attach point of its part, so
   it lies in a flat loop with the joints beside it, and a perfectly rigid loop carries bending as huge force pairs on a lever of centimetres.
   Albatross at rest: 1,200 kN on a gear joint whose wheel carries about 100 kN.
3. The solve itself is right for that model (numpy, dense: the same 1,199 kN). PhysX is another model: 50 sweeps from zero impulses a step.
4. N sweeps answer an error on a slow path like a spring 2 N m_eff / h^2. Checked against a solver of single bodies at N = 10, 50, 200, 1,000
   and 5,000 on three planes at rest: difference at most 0.03 of the break limit at N = 50 (rigid: 0.65).
5. Not the cause: spawn height, the wheels' travel stop (its rows need 524 / 330 kN where the joint read 12,966), missing bending of joints
   (single bodies with locked angles: at most 510 kN).

## Wrong turns (do not repeat)

- "The missing bending of the joints is the cause": the control with locked angles refuted it.
- "The one-step stop makes the force": the stop's rows are small, the load solve made the rest.

## Done since

- The stiffness follows the masses: the model is built again when a body's mass has moved by more than 10% (a rocket drained in place loads its
  joints exactly as one built empty; without it 0.0062 instead of 0.0120 of the limit).
- Sweep on the merged tree (`tools/wpfix18/sweep_results.tsv`): no craft that was whole loses a part.
- Red before: the three `capi.plane_reload_*` and 3 of the 18 structure cases fail with the old joints.
- State hashes not moved: `capi.flight_slice_twin` `2c4ae66445a41c81`, `capi.kerbalx_orbit` `1d5bfde53474dab6`.

## Open

- FAR SkyEye on the pad: another cause. Its root stands 22.5 m ahead of the spawn point, past the platform's edge; `Vessel.CheckGroundCollision`
  (Vessel.cs:2493-2576) measures the ground under the root alone and lowers the ship 5.27 m into the pad. KSP's code does the same: a capture.
- Stearwing A300 on the pad after a reload (real models): falls 1.7 m after the load, the nose gear hits the platform's edge. A capture.
- The captures themselves: listed in STATUS, "WP-FIX-18", "Captures needed".
