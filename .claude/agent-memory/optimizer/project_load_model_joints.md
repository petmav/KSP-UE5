---
name: load-model-joints
description: Joint loads of the reduced model (ComputeLoads) - why ships broke apart with sane contact forces, how to check them, and traps of the stock-craft sweep (WP-FIX-18, 2026-12-24)
metadata:
  type: project
---

A ship that breaks at the spawn although its wheels carry sane forces: suspect the load solve, not the contacts. Compute the same joint at two or three joint
stiffnesses; if the load follows the invented number (1,199 / 264 / 49 kN at 1e8 / 1e7 / 1e6), the joint lies in a flat loop (autostruts start at the attach point).

**Why:** arguments about contacts, bending and spawn height led to two wrong causes; the question was settled by two independent solvers: a dense numpy solve (is our solve right for its
model?) and a solver of single bodies with PhysX's sweeps (is the model right?). PhysX stops after 50 sweeps and never reaches the rigid answer.

**How to apply:**
- Tools: `core/tools/wpfix18/` (spawn_probe, single_body_solver.hpp, loads_statics.py, sweep.py). `solverIterations = 0` is the old converged model; WP-20c gates pin it.
- PhysX's row order is unknown and decides how parallel joints share a load: compare with both orders, claim nothing finer than their difference.
- Runs in parallel need a game root each: the game root is the parent of the saves folder, otherwise they load each other's quicksave and the sweep shows false losses.
- KSP's "Heaviest" autostrut cache is keyed by the step count: a second binding of the same vessel in one test has no autostruts. New vessel per run.
- A test that drains tanks must call `Vessel::UpdateMassStats()`; amounts alone never reach the bodies' masses.
- No capture holds a joint force. Do not tune against "looks right"; the wanted captures are listed in STATUS, "WP-FIX-18".
- New test cases change every random order, so an old fault of other cases can show up in your gate. `kspcore_tests -ltc --order-by=rand -rs=27` lists the order; run the crashing case with the suspected one through `-tc="A*,B*"` and the same seed (20 of 20 crashes instead of one in several full runs).
See [[project_shared_misreading]] and [[project_save_side_effects]].
